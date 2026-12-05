// Тести ядра на ноуті: pio test -e native
#include <string.h>
#include <unity.h>

#include <vector>

#include "airtime.h"
#include "mesh.h"
#include "packet.h"
#include "seen_cache.h"

using namespace pager;

// ---------- віртуальна мережа: хто кого чує задається списком зв'язків ----------
struct Net;
struct FakeRadio : IRadio {
    Net* net;
    int idx;
    bool transmit(const uint8_t* f, size_t n) override;
};
struct Net {
    struct Frame {
        int from;
        std::vector<uint8_t> data;
    };
    std::vector<Mesh*> nodes;
    std::vector<std::pair<int, int>> links;
    std::vector<Frame> air;
    uint32_t now = 0;
    bool hears(int a, int b) const {
        for (auto& l : links)
            if ((l.first == a && l.second == b) || (l.first == b && l.second == a)) return true;
        return false;
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) {
            now += 10;
            auto batch = air;
            air.clear();
            for (auto& f : batch)
                for (int i = 0; i < int(nodes.size()); ++i)
                    if (i != f.from && hears(f.from, i)) nodes[i]->onFrame(f.data.data(), f.data.size(), now);
            for (auto* m : nodes) m->tick(now);
        }
    }
};
bool FakeRadio::transmit(const uint8_t* f, size_t n) {
    net->air.push_back({idx, std::vector<uint8_t>(f, f + n)});
    return true;
}

struct Rig {
    Net net;
    FakeRadio radios[5];
    Mesh* m[5] = {};
    std::vector<Packet> got[5];
    std::vector<std::pair<uint32_t, bool>> acks[5];
    Rig(int n, std::vector<std::pair<int, int>> links, uint8_t ttl = 3) {
        net.links = links;
        for (int i = 0; i < n; ++i) {
            radios[i].net = &net;
            radios[i].idx = i;
            MeshConfig c;
            c.self = uint16_t(0x1000 + i);
            c.defaultTtl = ttl;
            c.beaconIntervalMs = 0;
            m[i] = new Mesh(c, radios[i], uint32_t(i + 7));
            m[i]->onMessage = [this, i](const Packet& p) { got[i].push_back(p); };
            m[i]->onAck = [this, i](uint16_t, uint32_t id, bool ok) { acks[i].push_back({id, ok}); };
            net.nodes.push_back(m[i]);
        }
    }
    ~Rig() {
        for (auto* x : m) delete x;
    }
};

// ---------- пакет ----------
void test_roundtrip() {
    Packet p;
    p.type = PktType::Text;
    p.dst = 0xa1b2;
    p.src = 0x0102;
    p.id = 123456;
    p.time = 1700000000;
    p.ttlInit = 5;
    p.ttl = 4;
    p.len = 5;
    memcpy(p.payload, "hello", 5);
    uint8_t f[MAX_FRAME];
    const size_t n = encode(p, f, sizeof f);
    TEST_ASSERT_EQUAL(HDR_LEN + 5 + CRC_LEN, n);
    Packet q;
    TEST_ASSERT_TRUE(decode(f, n, q));
    TEST_ASSERT_EQUAL_HEX16(0xa1b2, q.dst);
    TEST_ASSERT_EQUAL_HEX16(0x0102, q.src);
    TEST_ASSERT_EQUAL_UINT32(123456, q.id);
    TEST_ASSERT_EQUAL_UINT32(1700000000, q.time);
    TEST_ASSERT_EQUAL(5, q.ttlInit);
    TEST_ASSERT_EQUAL(4, q.ttl);
    TEST_ASSERT_EQUAL(1, q.hops());
    TEST_ASSERT_EQUAL_MEMORY("hello", q.payload, 5);
}

void test_corrupted_rejected() {
    Packet p;
    p.len = 3;
    memcpy(p.payload, "abc", 3);
    uint8_t f[MAX_FRAME];
    const size_t n = encode(p, f, sizeof f);
    Packet q;
    f[HDR_LEN + 1] ^= 0x40;
    TEST_ASSERT_FALSE(decode(f, n, q));
    TEST_ASSERT_FALSE(decode(f, 5, q));
}

void test_ttl_change_keeps_crc() {
    Packet p;
    p.ttlInit = p.ttl = 3;
    uint8_t f[MAX_FRAME];
    const size_t n = encode(p, f, sizeof f);
    setFrameTtl(f, 2);
    Packet q;
    TEST_ASSERT_TRUE(decode(f, n, q));
    TEST_ASSERT_EQUAL(2, q.ttl);
    f[3] ^= 1;  // а підміна адреси відправника — ловиться
    TEST_ASSERT_FALSE(decode(f, n, q));
}

void test_airtime_phrase_about_15ms() {
    const uint32_t us = loraAirtimeUs(23);  // з 05-alhorytm-proshyvky.md: ≈ 15 мс
    TEST_ASSERT_UINT32_WITHIN(1500, 15000, us);
    TEST_ASSERT_TRUE(loraAirtimeUs(23, 12, 125000) > 900000);  // SF12 / 125 кГц ≈ 1 с
}

void test_seen_cache() {
    SeenCache c;
    TEST_ASSERT_TRUE(c.checkAndInsert(1, 10));
    TEST_ASSERT_FALSE(c.checkAndInsert(1, 10));
    TEST_ASSERT_TRUE(c.checkAndInsert(2, 10));
    for (uint32_t i = 0; i < SeenCache::SIZE; ++i) c.insert(9, 1000 + i);
    TEST_ASSERT_FALSE(c.contains(1, 10));  // витіснено
}

// ---------- mesh ----------
void test_broadcast_reaches_over_two_hops_once() {
    Rig r(3, {{0, 1}, {1, 2}});  // A — B — C, A не чує C
    r.m[0]->sendText(BROADCAST, "контакт", r.net.now);
    r.net.run(2000);
    TEST_ASSERT_EQUAL(1, r.got[1].size());
    TEST_ASSERT_EQUAL(1, r.got[2].size());
    TEST_ASSERT_EQUAL(1, r.got[2][0].hops());
    TEST_ASSERT_EQUAL(0, r.got[0].size());
    TEST_ASSERT_TRUE(r.m[0]->stats().ownEcho >= 1);
    TEST_ASSERT_EQUAL(1, r.m[1]->stats().relayed);
}

void test_ttl_limits_range() {
    Rig r(4, {{0, 1}, {1, 2}, {2, 3}}, 1);  // ланцюжок із 4, TTL 1 — далі C не піде
    r.m[0]->sendText(BROADCAST, "x", r.net.now);
    r.net.run(2000);
    TEST_ASSERT_EQUAL(1, r.got[2].size());
    TEST_ASSERT_EQUAL(0, r.got[3].size());
    TEST_ASSERT_TRUE(r.m[2]->stats().ttlEnd >= 1);
}

void test_full_mesh_no_duplicates() {
    Rig r(5, {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {1, 3}, {1, 4}, {2, 3}, {2, 4}, {3, 4}});
    r.m[0]->sendPhrase(BROADCAST, 1, r.net.now);
    r.net.run(3000);
    for (int i = 1; i < 5; ++i) TEST_ASSERT_EQUAL(1, r.got[i].size());
    TEST_ASSERT_TRUE(r.m[4]->stats().dup > 0);
}

void test_direct_message_ack_via_relay() {
    Rig r(3, {{0, 1}, {1, 2}});
    const uint32_t id = r.m[0]->sendText(0x1002, "особисто", r.net.now);
    r.net.run(3000);
    TEST_ASSERT_EQUAL(1, r.got[2].size());
    TEST_ASSERT_EQUAL(0, r.got[1].size());  // ретранслятор не показує чуже особисте
    TEST_ASSERT_EQUAL(1, r.acks[0].size());
    TEST_ASSERT_EQUAL_UINT32(id, r.acks[0][0].first);
    TEST_ASSERT_TRUE(r.acks[0][0].second);
}

void test_ack_timeout_when_unreachable() {
    Rig r(3, {{0, 1}});
    r.m[0]->sendText(0x1002, "нікого", r.net.now);
    r.net.run(6000);
    TEST_ASSERT_EQUAL(1, r.acks[0].size());
    TEST_ASSERT_FALSE(r.acks[0][0].second);
}

void test_replay_is_dropped() {
    Rig r(2, {{0, 1}});
    r.m[0]->sendText(BROADCAST, "раз", r.net.now);
    auto saved = r.net.air;  // «перехоплений» кадр
    r.net.run(1000);
    r.net.air = saved;  // повтор запису
    r.net.run(1000);
    TEST_ASSERT_EQUAL(1, r.got[1].size());
    TEST_ASSERT_TRUE(r.m[1]->stats().dup >= 1);
}

void test_time_window() {
    Rig r(2, {{0, 1}});
    r.m[1]->config().timeWindowS = 60;
    r.m[1]->setClock(1700000000, r.net.now);
    r.m[0]->setClock(1700000000 - 600, r.net.now);  // годинник відправника відстає на 10 хв
    r.m[0]->sendText(BROADCAST, "старе", r.net.now);
    r.net.run(500);
    TEST_ASSERT_EQUAL(0, r.got[1].size());
    TEST_ASSERT_EQUAL(1, r.m[1]->stats().tooOld);
}

void test_airtime_limit_blocks_relay() {
    Rig r(3, {{0, 1}, {1, 2}});
    r.m[1]->config().airtimeLimitPermille = 0;
    r.m[0]->sendText(BROADCAST, "x", r.net.now);
    r.net.run(1000);
    TEST_ASSERT_EQUAL(0, r.got[2].size());
    TEST_ASSERT_EQUAL(1, r.m[1]->stats().airtimeDrop);
}

void test_trim_utf8() {
    char s[8];
    memcpy(s, "ab\xd0\x9f\xd1", 5);  // "abП" + перший байт наступної літери
    s[5] = 0;
    trimUtf8(s);
    TEST_ASSERT_EQUAL_STRING("abП", s);
    char ok[] = "Святослав";
    trimUtf8(ok);
    TEST_ASSERT_EQUAL_STRING("Святослав", ok);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_corrupted_rejected);
    RUN_TEST(test_ttl_change_keeps_crc);
    RUN_TEST(test_airtime_phrase_about_15ms);
    RUN_TEST(test_seen_cache);
    RUN_TEST(test_broadcast_reaches_over_two_hops_once);
    RUN_TEST(test_ttl_limits_range);
    RUN_TEST(test_full_mesh_no_duplicates);
    RUN_TEST(test_direct_message_ack_via_relay);
    RUN_TEST(test_ack_timeout_when_unreachable);
    RUN_TEST(test_replay_is_dropped);
    RUN_TEST(test_time_window);
    RUN_TEST(test_airtime_limit_blocks_relay);
    RUN_TEST(test_trim_utf8);
    return UNITY_END();
}
