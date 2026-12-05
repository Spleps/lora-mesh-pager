// Mesh-рівень: прийом, відсіювання дублів, доставка, ретрансляція затопленням, ACK, маяки.
// Не залежить від Arduino: той самий код працює на ESP32 і в емуляторі на ноуті.
#pragma once
#include <functional>

#include "packet.h"
#include "radio.h"
#include "seen_cache.h"

namespace pager {

struct MeshConfig {
    uint16_t self = 0;
    char name[25] = "node";  // до 24 байт UTF-8 (≈ 12 кириличних літер)
    uint8_t defaultTtl = 3;
    uint32_t timeWindowS = 0;  // 0 — вимкнено (поки немає синхронного годинника, див. недолік про кварц 32 кГц)
    uint32_t relayDelayMinMs = 50;
    uint32_t relayDelayMaxMs = 300;
    uint32_t airtimeLimitPermille = 100;  // ліміт ефіру на ретрансляцію: 100 ‰ = 10 % за годину
    uint32_t ackTimeoutMs = 5000;
    uint32_t beaconIntervalMs = 60000;  // 0 — без маяків
    uint8_t sf = 7;
    uint32_t bwHz = 500000;
};

struct NodeInfo {
    uint16_t id = 0;
    uint8_t hops = 0;
    uint32_t lastMs = 0;
    uint32_t packets = 0;
    char name[25] = "";
};

struct MeshStats {
    uint32_t tx = 0, rx = 0, delivered = 0, relayed = 0;
    uint32_t dup = 0, bad = 0, ownEcho = 0, tooOld = 0, ttlEnd = 0, airtimeDrop = 0, queueFull = 0;
    uint64_t airtimeUs = 0;
};

// Обрізає незавершений UTF-8 символ у кінці рядка (після обрізання за довжиною).
void trimUtf8(char* s);

class Mesh {
public:
    static constexpr size_t MAX_NODES = 16;
    static constexpr size_t RELAY_SLOTS = 8;
    static constexpr size_t ACK_SLOTS = 8;

    std::function<void(const Packet&)> onMessage;                    // текст або фраза для мене / для всіх
    std::function<void(uint16_t from, uint32_t id, bool ok)> onAck;  // ok=false — не дочекались
    std::function<void(const char*)> onTrace;                        // налагоджувальні рядки

    Mesh(const MeshConfig& cfg, IRadio& radio, uint32_t seed = 1);

    void onFrame(const uint8_t* frame, size_t len, uint32_t nowMs);
    void tick(uint32_t nowMs);

    uint32_t sendText(uint16_t dst, const char* text, uint32_t nowMs);
    uint32_t sendPhrase(uint16_t dst, uint8_t code, uint32_t nowMs);
    uint32_t sendBeacon(uint32_t nowMs);

    void setNextId(uint32_t id) { nextId_ = id; }
    uint32_t nextId() const { return nextId_; }
    void setClock(uint32_t unixSec, uint32_t nowMs);
    uint32_t nowSec(uint32_t nowMs) const { return clockBase_ + nowMs / 1000; }

    MeshConfig& config() { return cfg_; }
    const MeshStats& stats() const { return stats_; }
    const NodeInfo* nodes(size_t& count) const {
        count = nodeCount_;
        return nodes_;
    }
    uint32_t airtimeLeftUs(uint32_t nowMs);

private:
    struct RelaySlot {
        bool used = false;
        uint32_t dueMs = 0;
        size_t len = 0;
        uint8_t frame[MAX_FRAME];
    };
    struct AckSlot {
        bool used = false;
        uint16_t dst = 0;
        uint32_t id = 0;
        uint32_t deadlineMs = 0;
    };

    uint32_t send(PktType type, uint16_t dst, const uint8_t* data, uint8_t len, uint32_t nowMs);
    void sendAck(uint16_t to, uint32_t ackedId, uint32_t nowMs);
    bool transmit(const uint8_t* frame, size_t len, uint32_t nowMs, bool isRelay);
    void scheduleRelay(const uint8_t* frame, size_t len, uint32_t nowMs);
    void noteNode(const Packet& p, uint32_t nowMs);
    void trace(const char* fmt, ...);
    uint32_t rand32();

    MeshConfig cfg_;
    IRadio& radio_;
    SeenCache seen_;
    MeshStats stats_;
    NodeInfo nodes_[MAX_NODES];
    size_t nodeCount_ = 0;
    RelaySlot relays_[RELAY_SLOTS];
    AckSlot acks_[ACK_SLOTS];
    uint32_t nextId_ = 1;
    uint32_t clockBase_ = 0;
    bool clockSynced_ = false;
    uint32_t rng_;
    uint32_t lastBeaconMs_ = 0;
    bool beaconSent_ = false;
    uint32_t airWindowStartMs_ = 0;
    uint64_t airWindowUsedUs_ = 0;
};

}  // namespace pager
