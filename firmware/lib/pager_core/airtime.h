// Час у ефірі одного LoRa-пакета (формула з даташиту SX1261/2, розд. 6.1.4).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pager {

// sf — 5…12, bwHz — смуга, cr — 1…4 (4/5…4/8), явний заголовок і CRC увімкнені.
inline uint32_t loraAirtimeUs(size_t payloadLen, uint8_t sf = 7, uint32_t bwHz = 500000, uint8_t cr = 1,
                              uint16_t preamble = 8) {
    const double tSym = double(1UL << sf) * 1e6 / double(bwHz);  // мкс
    const int de = tSym > 16000.0 ? 1 : 0;                        // оптимізація для низьких швидкостей
    const int num = 8 * int(payloadLen) - 4 * sf + 28 + 16;       // +16: CRC, явний заголовок
    const int den = 4 * (sf - 2 * de);
    int extra = num > 0 ? (num + den - 1) / den * (cr + 4) : 0;
    const double symbols = (preamble + 4.25) + 8 + extra;
    return uint32_t(symbols * tSym + 0.5);
}

}  // namespace pager
