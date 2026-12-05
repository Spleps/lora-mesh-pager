// Вузол пейджера на ESP32 без LoRa-модуля (етап до плати / dev-плат).
// «Ефір» поки двох видів, обидва працюють одночасно:
//   1) USB: рядки "#RF <хто передав> <кадр hex>" — tools/hub.py з'єднує плату з емульованими вузлами на ноуті;
//   2) ESP-NOW: широкомовні кадри між платами ESP32 (знадобиться, коли з'явиться друга плата).
// Усе інше в USB-порту — текстова консоль (/help).
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_mac.h>
#include <esp_now.h>

#include "console.h"
#include "mesh.h"

using namespace pager;

static constexpr int LED_PIN = 2;  // синій світлодіод на більшості плат ESP32 DevKit
static constexpr uint32_t ID_BLOCK = 64;  // ID пакетів зберігаються у flash блоками, щоб не зношувати її

static uint16_t selfId = 0;
static bool espNowOk = false;
static Mesh* mesh = nullptr;
static Preferences prefs;
static uint32_t idReservedUntil = 0;
static uint32_t ledOffAt = 0;

static void println(const char* s) { Serial.println(s); }

// ---------- радіо 1: USB-міст ----------
class SerialRadio : public IRadio {
public:
    bool transmit(const uint8_t* f, size_t n) override {
        static const char hex[] = "0123456789abcdef";
        char line[10 + 2 * MAX_FRAME + 2];
        int k = snprintf(line, sizeof line, "#RF %04x ", selfId);
        for (size_t i = 0; i < n; ++i) {
            line[k++] = hex[f[i] >> 4];
            line[k++] = hex[f[i] & 15];
        }
        line[k++] = '\n';
        Serial.write(reinterpret_cast<const uint8_t*>(line), k);
        return true;
    }
};

// ---------- радіо 2: ESP-NOW ----------
struct RxItem {
    uint8_t len;
    uint8_t data[MAX_FRAME];
};
static RxItem rxq[8];
static volatile uint8_t rxHead = 0, rxTail = 0;
static portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
static const uint8_t BCAST[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static void pushRx(const uint8_t* d, int n) {
    if (n <= 0 || n > int(MAX_FRAME)) return;
    portENTER_CRITICAL(&rxMux);
    const uint8_t next = (rxHead + 1) % 8;
    if (next != rxTail) {
        rxq[rxHead].len = uint8_t(n);
        memcpy(rxq[rxHead].data, d, n);
        rxHead = next;
    }
    portEXIT_CRITICAL(&rxMux);
}

#if ESP_IDF_VERSION_MAJOR >= 5
static void onEspNowRecv(const esp_now_recv_info_t*, const uint8_t* d, int n) { pushRx(d, n); }
#else
static void onEspNowRecv(const uint8_t*, const uint8_t* d, int n) { pushRx(d, n); }
#endif

class EspNowRadio : public IRadio {
public:
    bool transmit(const uint8_t* f, size_t n) override { return esp_now_send(BCAST, f, n) == ESP_OK; }
};

class BothRadios : public IRadio {
public:
    bool transmit(const uint8_t* f, size_t n) override {
        usb.transmit(f, n);
        if (espNowOk) air.transmit(f, n);
        return true;
    }
    SerialRadio usb;
    EspNowRadio air;
};
static BothRadios radio;

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    if (esp_now_init() != ESP_OK) return false;
    esp_now_register_recv_cb(onEspNowRecv);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BCAST, 6);
    peer.channel = 0;
    peer.encrypt = false;
    return esp_now_add_peer(&peer) == ESP_OK;
}

// ---------- USB-рядки ----------
static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void handleRfLine(const char* s) {  // "#RF tttt hexhex..."
    s += 4;
    while (*s && *s != ' ') ++s;  // пропустити ID того, хто передав (його враховує хаб)
    while (*s == ' ') ++s;
    uint8_t buf[MAX_FRAME];
    size_t n = 0;
    while (s[0] && s[1] && n < sizeof buf) {
        const int hi = hexNibble(s[0]), lo = hexNibble(s[1]);
        if (hi < 0 || lo < 0) break;
        buf[n++] = uint8_t(hi << 4 | lo);
        s += 2;
    }
    mesh->onFrame(buf, n, millis());
}

static void pollSerial() {
    static char line[16 + 2 * MAX_FRAME];
    static size_t len = 0;
    while (Serial.available()) {
        const char c = char(Serial.read());
        if (c == '\r') continue;
        if (c != '\n') {
            if (len < sizeof line - 1) line[len++] = c;
            continue;
        }
        line[len] = 0;
        len = 0;
        if (!strncmp(line, "#RF ", 4))
            handleRfLine(line);
        else
            handleCommand(*mesh, line, millis(), println);
    }
}

static void persistIdCounter() {
    if (mesh->nextId() < idReservedUntil) return;
    idReservedUntil = mesh->nextId() + ID_BLOCK;
    prefs.putUInt("next", idReservedUntil);
}

void setup() {
    Serial.setRxBufferSize(2048);
    Serial.begin(115200);
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    selfId = uint16_t(mac[4] << 8 | mac[5]);

    espNowOk = initEspNow();

    // Лічильник ID не має повторюватись навіть після перезавантаження (одноразові пакети):
    // беремо збережене значення і одразу резервуємо наступний блок.
    prefs.begin("pager", false);
    const uint32_t next = prefs.getUInt("next", 1);
    idReservedUntil = next + ID_BLOCK;
    prefs.putUInt("next", idReservedUntil);

    MeshConfig cfg;
    cfg.self = selfId;
    snprintf(cfg.name, sizeof cfg.name, "esp32-%04x", selfId);
    mesh = new Mesh(cfg, radio, esp_random());
    mesh->setNextId(next);
    mesh->onMessage = [](const Packet& p) {
        printMessage(p, println);
        digitalWrite(LED_PIN, HIGH);
        ledOffAt = millis() + 150;
    };
    mesh->onAck = [](uint16_t from, uint32_t id, bool ok) { printAck(from, id, ok, println); };

    delay(50);
    Serial.printf("\n#ID %04x\n", selfId);
    printBanner(*mesh, println);
    Serial.printf("ESP-NOW: %s\n", espNowOk ? "увімкнено" : "помилка ініціалізації");
}

void loop() {
    pollSerial();
    while (rxTail != rxHead) {
        RxItem item;
        portENTER_CRITICAL(&rxMux);
        item = rxq[rxTail];
        rxTail = (rxTail + 1) % 8;
        portEXIT_CRITICAL(&rxMux);
        mesh->onFrame(item.data, item.len, millis());
    }
    mesh->tick(millis());
    persistIdCounter();
    if (ledOffAt && int32_t(millis() - ledOffAt) >= 0) {
        digitalWrite(LED_PIN, LOW);
        ledOffAt = 0;
    }
    delay(1);
}
