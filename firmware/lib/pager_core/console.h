// Текстова консоль вузла (USB-порт на ESP32, термінал в емуляторі). Поки замість екрана й кнопок.
#pragma once
#include <functional>

#include "mesh.h"

namespace pager {

using Printer = std::function<void(const char*)>;

// Тактичні фрази: код 1 байт замість тексту — пакет ≈ 23 байти, ≈ 15 мс в ефірі на SF7 / 500 кГц.
const char* phraseText(uint8_t code);
constexpr uint8_t PHRASE_COUNT = 10;

void printBanner(Mesh& m, const Printer& out);
void printMessage(const Packet& p, const Printer& out);
void printAck(uint16_t from, uint32_t id, bool ok, const Printer& out);
void handleCommand(Mesh& m, const char* line, uint32_t nowMs, const Printer& out);

}  // namespace pager
