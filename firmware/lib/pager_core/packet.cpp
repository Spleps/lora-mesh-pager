#include "packet.h"

#include <string.h>

namespace pager {

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= uint16_t(data[i]) << 8;
        for (int b = 0; b < 8; ++b) crc = (crc & 0x8000) ? uint16_t((crc << 1) ^ 0x1021) : uint16_t(crc << 1);
    }
    return crc;
}

static void put16(uint8_t* p, uint16_t v) {
    p[0] = uint8_t(v >> 8);
    p[1] = uint8_t(v);
}
static void put32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v >> 24);
    p[1] = uint8_t(v >> 16);
    p[2] = uint8_t(v >> 8);
    p[3] = uint8_t(v);
}
static uint16_t get16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
static uint32_t get32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

// Контрольна сума всього кадру, крім байта TTL.
static uint16_t frameCrc(const uint8_t* f, size_t lenWithoutCrc) {
    uint16_t c = crc16(f, TTL_OFFSET);
    return crc16(f + TTL_OFFSET + 1, lenWithoutCrc - TTL_OFFSET - 1, c);
}

size_t encode(const Packet& p, uint8_t* out, size_t cap) {
    if (p.len > MAX_PAYLOAD || p.ttlInit > MAX_TTL || p.ttl > p.ttlInit) return 0;
    const size_t body = HDR_LEN + p.len;
    if (cap < body + CRC_LEN) return 0;
    out[0] = uint8_t(PROTO_VER << 4 | (uint8_t(p.type) & 0x0F));
    put16(out + 1, p.dst);
    put16(out + 3, p.src);
    put32(out + 5, p.id);
    put32(out + 9, p.time);
    out[TTL_OFFSET] = uint8_t(p.ttlInit << 4 | p.ttl);
    if (p.len) memcpy(out + HDR_LEN, p.payload, p.len);
    put16(out + body, frameCrc(out, body));
    return body + CRC_LEN;
}

bool decode(const uint8_t* in, size_t len, Packet& out) {
    if (len < HDR_LEN + CRC_LEN || len > MAX_FRAME) return false;
    if ((in[0] >> 4) != PROTO_VER) return false;
    const size_t body = len - CRC_LEN;
    if (get16(in + body) != frameCrc(in, body)) return false;
    out.type = PktType(in[0] & 0x0F);
    out.dst = get16(in + 1);
    out.src = get16(in + 3);
    out.id = get32(in + 5);
    out.time = get32(in + 9);
    out.ttlInit = in[TTL_OFFSET] >> 4;
    out.ttl = in[TTL_OFFSET] & 0x0F;
    out.len = uint8_t(body - HDR_LEN);
    if (out.len) memcpy(out.payload, in + HDR_LEN, out.len);
    return out.ttl <= out.ttlInit;
}

void setFrameTtl(uint8_t* frame, uint8_t ttl) {
    frame[TTL_OFFSET] = uint8_t((frame[TTL_OFFSET] & 0xF0) | (ttl & 0x0F));
}

}  // namespace pager
