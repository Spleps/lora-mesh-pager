// Формат радіопакета пейджера (див. docs/04-logika-roboty/05-alhorytm-proshyvky.md).
//
//  байт  0      версія (4 біти) | тип (4 біти)
//  байт  1–2    кому (0xFFFF = усім)
//  байт  3–4    від кого
//  байт  5–8    ID пакета (лічильник відправника)
//  байт  9–12   час відправлення, с
//  байт  13     TTL: початковий (4 біти) | залишок (4 біти) — НЕ входить у контрольну суму,
//               щоб ретранслятор міг зменшити TTL, не перераховуючи її
//  далі         дані (0–200 байт)
//  кінець       CRC-16/CCITT (2 байти) — у v0.1 замість MAC; MAC з'явиться разом із AES-CCM
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pager {

constexpr uint8_t PROTO_VER = 1;
constexpr uint16_t BROADCAST = 0xFFFF;
constexpr size_t HDR_LEN = 14;
constexpr size_t TTL_OFFSET = 13;
constexpr size_t CRC_LEN = 2;
constexpr size_t MAX_PAYLOAD = 200;
constexpr size_t MAX_FRAME = HDR_LEN + MAX_PAYLOAD + CRC_LEN;
constexpr uint8_t MAX_TTL = 15;

enum class PktType : uint8_t {
    Text = 1,    // короткий текст
    Phrase = 2,  // код тактичної фрази (1 байт)
    Ack = 3,     // підтвердження особистого повідомлення (дані = ID, 4 байти)
    Beacon = 4,  // маяк «я в мережі» (дані = ім'я вузла)
};

struct Packet {
    PktType type = PktType::Text;
    uint16_t dst = BROADCAST;
    uint16_t src = 0;
    uint32_t id = 0;
    uint32_t time = 0;
    uint8_t ttlInit = 3;
    uint8_t ttl = 3;
    uint8_t len = 0;
    uint8_t payload[MAX_PAYLOAD] = {};

    uint8_t hops() const { return ttlInit >= ttl ? ttlInit - ttl : 0; }
};

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = 0xFFFF);

// Повертає довжину кадру або 0, якщо пакет не влазить у буфер чи має неправильні поля.
size_t encode(const Packet& p, uint8_t* out, size_t cap);

// false — кадр закороткий, задовгий, іншої версії або зіпсований (CRC).
bool decode(const uint8_t* in, size_t len, Packet& out);

// Змінює залишок TTL прямо в готовому кадрі (контрольна сума лишається правильною).
void setFrameTtl(uint8_t* frame, uint8_t ttl);

}  // namespace pager
