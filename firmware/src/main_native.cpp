// Емульований вузол пейджера на ноуті. Той самий mesh-код, що й на ESP32; «ефір» — UDP через tools/hub.py.
//   .pio/build/native/program --id 1001 [--name Іван] [--ttl 3] [--hub 127.0.0.1:43300] [--trace] [--exit-after 20000]
#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "console.h"
#include "mesh.h"

using namespace pager;

static int sock = -1;
static uint16_t selfId = 0;
static std::string prefix;

static uint32_t nowMs() {
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return uint32_t(duration_cast<milliseconds>(steady_clock::now() - t0).count());
}

static void println(const char* s) {
    printf("%s%s\n", prefix.c_str(), s);
    fflush(stdout);
}

class UdpRadio : public IRadio {
public:
    bool transmit(const uint8_t* f, size_t n) override {
        uint8_t buf[2 + MAX_FRAME];
        buf[0] = uint8_t(selfId >> 8);
        buf[1] = uint8_t(selfId);
        memcpy(buf + 2, f, n);
        return send(sock, buf, n + 2, 0) == ssize_t(n + 2);
    }
};

static void registerAtHub() {
    const uint8_t hello[2] = {uint8_t(selfId >> 8), uint8_t(selfId)};
    send(sock, hello, 2, 0);
}

int main(int argc, char** argv) {
    MeshConfig cfg;
    std::string hub = "127.0.0.1:43300";
    bool trace = false;
    long exitAfter = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--id") cfg.self = uint16_t(strtoul(v, nullptr, 16)), ++i;
        else if (a == "--name") snprintf(cfg.name, sizeof cfg.name, "%s", v), ++i;
        else if (a == "--ttl") cfg.defaultTtl = uint8_t(atoi(v)), ++i;
        else if (a == "--hub") hub = v, ++i;
        else if (a == "--exit-after") exitAfter = atol(v), ++i;
        else if (a == "--beacon") cfg.beaconIntervalMs = uint32_t(atol(v)), ++i;
        else if (a == "--trace") trace = true;
        else {
            fprintf(stderr, "невідомий параметр %s\n", a.c_str());
            return 2;
        }
    }
    if (!cfg.self) {
        fprintf(stderr, "потрібен --id <hex>, напр. --id 1001\n");
        return 2;
    }
    selfId = cfg.self;
    if (!strcmp(cfg.name, "node")) snprintf(cfg.name, sizeof cfg.name, "sim-%04x", selfId);
    if (!isatty(0)) {
        char p[12];
        snprintf(p, sizeof p, "[%04x] ", selfId);
        prefix = p;
    }

    const auto colon = hub.rfind(':');
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(uint16_t(atoi(hub.substr(colon + 1).c_str())));
    inet_pton(AF_INET, hub.substr(0, colon).c_str(), &addr.sin_addr);
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0 || connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof addr) < 0) {
        perror("socket");
        return 1;
    }

    UdpRadio radio;
    Mesh mesh(cfg, radio, uint32_t(selfId) * 2654435761u ^ uint32_t(getpid()));
    mesh.onMessage = [](const Packet& p) { printMessage(p, println); };
    mesh.onAck = [](uint16_t from, uint32_t id, bool ok) { printAck(from, id, ok, println); };
    if (trace) handleCommand(mesh, "/trace", 0, println);
    registerAtHub();
    printBanner(mesh, println);

    std::string in;
    bool stdinOpen = true;
    uint32_t lastHello = nowMs();
    for (;;) {
        pollfd fds[2] = {{sock, POLLIN, 0}, {0, short(stdinOpen ? POLLIN : 0), 0}};
        poll(fds, 2, 10);
        const uint32_t now = nowMs();
        if (fds[0].revents & POLLIN) {
            uint8_t buf[2 + MAX_FRAME + 16];
            const ssize_t n = recv(sock, buf, sizeof buf, 0);
            if (n > 2) mesh.onFrame(buf + 2, size_t(n - 2), now);
        }
        if (stdinOpen && (fds[1].revents & (POLLIN | POLLHUP))) {
            char chunk[512];
            const ssize_t n = read(0, chunk, sizeof chunk);
            if (n <= 0) stdinOpen = false;
            else in.append(chunk, size_t(n));
            size_t pos;
            while ((pos = in.find('\n')) != std::string::npos) {
                const std::string line = in.substr(0, pos);
                in.erase(0, pos + 1);
                if (line == "/quit") return 0;
                handleCommand(mesh, line.c_str(), now, println);
            }
        }
        mesh.tick(now);
        if (now - lastHello > 3000) {  // хаб міг перезапуститись
            registerAtHub();
            lastHello = now;
        }
        if (exitAfter && now >= uint32_t(exitAfter)) return 0;
    }
}
