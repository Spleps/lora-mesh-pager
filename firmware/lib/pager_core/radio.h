// Інтерфейс радіо. Зараз реалізації: USB-міст (ESP32 ↔ емулятор на ноуті), ESP-NOW, UDP (емулятор).
// Наступна — SX1262 через RadioLib; mesh-код від цього не зміниться.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pager {

class IRadio {
public:
    virtual ~IRadio() = default;
    // Передати готовий кадр в ефір. false — радіо зайняте або помилка.
    virtual bool transmit(const uint8_t* frame, size_t len) = 0;
};

}  // namespace pager
