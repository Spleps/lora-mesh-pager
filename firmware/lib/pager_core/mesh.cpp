#include "mesh.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "airtime.h"

namespace pager {

void trimUtf8(char* s) {
    size_t n = strlen(s), i = n;
    while (i > 0 && (uint8_t(s[i - 1]) & 0xC0) == 0x80) --i;  // байти-продовження
    if (i == 0) return;
    const uint8_t lead = uint8_t(s[i - 1]);
    const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (n - (i - 1) < need) s[i - 1] = 0;
}

Mesh::Mesh(const MeshConfig& cfg, IRadio& radio, uint32_t seed) : cfg_(cfg), radio_(radio), rng_(seed ? seed : 1) {
    trimUtf8(cfg_.name);
}

uint32_t Mesh::rand32() {  // xorshift32
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

void Mesh::trace(const char* fmt, ...) {
    if (!onTrace) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    onTrace(buf);
}

void Mesh::setClock(uint32_t unixSec, uint32_t nowMs) {
    clockBase_ = unixSec - nowMs / 1000;
    clockSynced_ = true;
}

uint32_t Mesh::airtimeLeftUs(uint32_t nowMs) {
    if (nowMs - airWindowStartMs_ >= 3600000UL) {
        airWindowStartMs_ = nowMs;
        airWindowUsedUs_ = 0;
    }
    const uint64_t limit = uint64_t(cfg_.airtimeLimitPermille) * 3600000ULL;  // ‰ від години, у мкс
    return airWindowUsedUs_ >= limit ? 0 : uint32_t(limit - airWindowUsedUs_);
}

bool Mesh::transmit(const uint8_t* frame, size_t len, uint32_t nowMs, bool isRelay) {
    const uint32_t air = loraAirtimeUs(len, cfg_.sf, cfg_.bwHz);
    if (isRelay && airtimeLeftUs(nowMs) < air) {
        stats_.airtimeDrop++;
        trace("ліміт ефіру: ретрансляцію пропущено");
        return false;
    }
    airtimeLeftUs(nowMs);  // оновити вікно
    if (!radio_.transmit(frame, len)) return false;
    airWindowUsedUs_ += air;
    stats_.airtimeUs += air;
    stats_.tx++;
    return true;
}

uint32_t Mesh::send(PktType type, uint16_t dst, const uint8_t* data, uint8_t len, uint32_t nowMs) {
    Packet p;
    p.type = type;
    p.dst = dst;
    p.src = cfg_.self;
    p.id = nextId_++;
    p.time = nowSec(nowMs);
    p.ttlInit = p.ttl = cfg_.defaultTtl;
    p.len = len;
    if (len) memcpy(p.payload, data, len);
    uint8_t frame[MAX_FRAME];
    const size_t n = encode(p, frame, sizeof frame);
    if (!n || !transmit(frame, n, nowMs, false)) return 0;

    if (dst != BROADCAST && (type == PktType::Text || type == PktType::Phrase)) {
        for (auto& a : acks_)
            if (!a.used) {
                a = {true, dst, p.id, nowMs + cfg_.ackTimeoutMs};
                break;
            }
    }
    return p.id;
}

uint32_t Mesh::sendText(uint16_t dst, const char* text, uint32_t nowMs) {
    size_t n = strlen(text);
    if (n > MAX_PAYLOAD) n = MAX_PAYLOAD;
    return send(PktType::Text, dst, reinterpret_cast<const uint8_t*>(text), uint8_t(n), nowMs);
}

uint32_t Mesh::sendPhrase(uint16_t dst, uint8_t code, uint32_t nowMs) {
    return send(PktType::Phrase, dst, &code, 1, nowMs);
}

uint32_t Mesh::sendBeacon(uint32_t nowMs) {
    return send(PktType::Beacon, BROADCAST, reinterpret_cast<const uint8_t*>(cfg_.name),
                uint8_t(strnlen(cfg_.name, sizeof cfg_.name)), nowMs);
}

void Mesh::sendAck(uint16_t to, uint32_t ackedId, uint32_t nowMs) {
    const uint8_t d[4] = {uint8_t(ackedId >> 24), uint8_t(ackedId >> 16), uint8_t(ackedId >> 8), uint8_t(ackedId)};
    send(PktType::Ack, to, d, 4, nowMs);
}

void Mesh::noteNode(const Packet& p, uint32_t nowMs) {
    NodeInfo* n = nullptr;
    for (size_t i = 0; i < nodeCount_; ++i)
        if (nodes_[i].id == p.src) n = &nodes_[i];
    if (!n) {
        if (nodeCount_ < MAX_NODES) {
            n = &nodes_[nodeCount_++];
        } else {  // замінити найдавніший
            n = &nodes_[0];
            for (size_t i = 1; i < nodeCount_; ++i)
                if (nodes_[i].lastMs < n->lastMs) n = &nodes_[i];
        }
        *n = NodeInfo{};
        n->id = p.src;
    }
    n->hops = p.hops();
    n->lastMs = nowMs;
    n->packets++;
    if (p.type == PktType::Beacon) {
        const size_t l = p.len < sizeof n->name - 1 ? p.len : sizeof n->name - 1;
        memcpy(n->name, p.payload, l);
        n->name[l] = 0;
        trimUtf8(n->name);
    }
}

void Mesh::scheduleRelay(const uint8_t* frame, size_t len, uint32_t nowMs) {
    for (auto& r : relays_)
        if (!r.used) {
            r.used = true;
            r.len = len;
            memcpy(r.frame, frame, len);
            const uint32_t span = cfg_.relayDelayMaxMs - cfg_.relayDelayMinMs + 1;
            r.dueMs = nowMs + cfg_.relayDelayMinMs + rand32() % span;
            return;
        }
    stats_.queueFull++;
}

void Mesh::onFrame(const uint8_t* frame, size_t len, uint32_t nowMs) {
    Packet p;
    if (!decode(frame, len, p)) {
        stats_.bad++;
        return;
    }
    if (p.src == cfg_.self) {  // мій пакет повернувся через ретранслятор
        stats_.ownEcho++;
        return;
    }
    const bool forMe = p.dst == cfg_.self;
    if (!seen_.checkAndInsert(p.src, p.id)) {
        stats_.dup++;
        // відправник не почув мого ACK і повторив — підтвердити ще раз, але не показувати вдруге
        if (forMe && (p.type == PktType::Text || p.type == PktType::Phrase)) sendAck(p.src, p.id, nowMs);
        return;
    }
    if (cfg_.timeWindowS && clockSynced_) {
        const int32_t diff = int32_t(p.time - nowSec(nowMs));
        if (diff > int32_t(cfg_.timeWindowS) || -diff > int32_t(cfg_.timeWindowS)) {
            stats_.tooOld++;
            trace("пакет %04x#%u поза вікном часу (%d с)", p.src, unsigned(p.id), int(diff));
            return;
        }
    }
    stats_.rx++;
    noteNode(p, nowMs);

    switch (p.type) {
        case PktType::Text:
        case PktType::Phrase:
            if (forMe || p.dst == BROADCAST) {
                stats_.delivered++;
                if (onMessage) onMessage(p);
            }
            if (forMe) sendAck(p.src, p.id, nowMs);
            break;
        case PktType::Ack:
            if (forMe && p.len == 4) {
                const uint32_t id = uint32_t(p.payload[0]) << 24 | uint32_t(p.payload[1]) << 16 |
                                    uint32_t(p.payload[2]) << 8 | p.payload[3];
                for (auto& a : acks_)
                    if (a.used && a.id == id && a.dst == p.src) {
                        a.used = false;
                        if (onAck) onAck(p.src, id, true);
                    }
            }
            break;
        case PktType::Beacon:
            break;
    }

    if (forMe) return;  // особисте мені — далі не пускати
    if (p.ttl == 0) {
        stats_.ttlEnd++;
        return;
    }
    scheduleRelay(frame, len, nowMs);
}

void Mesh::tick(uint32_t nowMs) {
    for (auto& r : relays_) {
        if (!r.used || int32_t(nowMs - r.dueMs) < 0) continue;
        r.used = false;
        const uint8_t ttl = r.frame[TTL_OFFSET] & 0x0F;
        setFrameTtl(r.frame, uint8_t(ttl - 1));
        if (transmit(r.frame, r.len, nowMs, true)) {
            stats_.relayed++;
            trace("ретранслював %02x%02x#%u, TTL %u→%u", r.frame[3], r.frame[4],
                  unsigned(uint32_t(r.frame[5]) << 24 | uint32_t(r.frame[6]) << 16 | uint32_t(r.frame[7]) << 8 |
                           r.frame[8]),
                  ttl, ttl - 1);
        }
    }
    for (auto& a : acks_) {
        if (!a.used || int32_t(nowMs - a.deadlineMs) < 0) continue;
        a.used = false;
        if (onAck) onAck(a.dst, a.id, false);
    }
    if (cfg_.beaconIntervalMs && (!beaconSent_ || nowMs - lastBeaconMs_ >= cfg_.beaconIntervalMs)) {
        beaconSent_ = true;
        lastBeaconMs_ = nowMs;
        sendBeacon(nowMs);
    }
}

}  // namespace pager
