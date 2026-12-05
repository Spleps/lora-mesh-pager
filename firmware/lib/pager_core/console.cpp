#include "console.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "airtime.h"

namespace pager {

static const char* const PHRASES[PHRASE_COUNT] = {
    "Прийом",
    "Контакт",
    "Рухаюсь",
    "Зайняв позицію",
    "Стоп",
    "Тихо",
    "Потрібна допомога",
    "Повертаюсь",
    "Бачу ціль",
    "Все добре",
};

const char* phraseText(uint8_t code) { return code < PHRASE_COUNT ? PHRASES[code] : "?"; }

static void outf(const Printer& out, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void outf(const Printer& out, const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    out(buf);
}

static void addrText(uint16_t a, char* buf, size_t n) {
    if (a == BROADCAST)
        snprintf(buf, n, "всім");
    else
        snprintf(buf, n, "%04x", a);
}

void printBanner(Mesh& m, const Printer& out) {
    const auto& c = m.config();
    outf(out, "LoRa mesh-пейджер, прошивка v0.1. Вузол %04x «%s», TTL %u, SF%u / %u кГц", c.self, c.name,
         c.defaultTtl, c.sf, unsigned(c.bwHz / 1000));
    out("Команди: /help");
}

void printMessage(const Packet& p, const Printer& out) {
    char to[16];
    addrText(p.dst, to, sizeof to);
    if (p.type == PktType::Phrase && p.len == 1)
        outf(out, "<< %04x → %s [%u хоп]: «%s» (фраза %u)", p.src, to, p.hops(), phraseText(p.payload[0]),
             p.payload[0]);
    else
        outf(out, "<< %04x → %s [%u хоп]: %.*s", p.src, to, p.hops(), int(p.len), p.payload);
}

void printAck(uint16_t from, uint32_t id, bool ok, const Printer& out) {
    if (ok)
        outf(out, "✓ %04x отримав повідомлення #%u", from, unsigned(id));
    else
        outf(out, "✗ %04x не підтвердив #%u (немає ACK)", from, unsigned(id));
}

static void printHelp(const Printer& out) {
    out("/all <текст>      — усім (або просто текст без /)");
    out("/to <id> <текст>  — особисто, з підтвердженням (ACK)");
    out("/f <код> [id]     — тактична фраза (список: /phrases)");
    out("/nodes            — кого чути в мережі");
    out("/stat             — лічильники й ефірний час");
    out("/ttl <1–15>       — скільки разів пакет можна ретранслювати");
    out("/name <ім'я>      — ім'я вузла в маяках");
    out("/trace            — показувати ретрансляції");
    out("/id               — про вузол");
}

static bool parseAddr(const char* s, uint16_t& a) {
    if (!strcmp(s, "all") || !strcmp(s, "*")) {
        a = BROADCAST;
        return true;
    }
    char* end;
    const unsigned long v = strtoul(s, &end, 16);
    if (end == s || *end || v > 0xFFFF) return false;
    a = uint16_t(v);
    return true;
}

static void reportSend(uint32_t id, uint16_t dst, const Printer& out) {
    char to[16];
    addrText(dst, to, sizeof to);
    if (id)
        outf(out, ">> #%u → %s", unsigned(id), to);
    else
        out("! не вдалося передати");
}

void handleCommand(Mesh& m, const char* line, uint32_t nowMs, const Printer& out) {
    while (*line == ' ') ++line;
    if (!*line) return;
    if (*line != '/') {
        reportSend(m.sendText(BROADCAST, line, nowMs), BROADCAST, out);
        return;
    }
    char cmd[16] = {};
    const char* rest = line + 1;
    size_t i = 0;
    while (*rest && *rest != ' ' && i < sizeof cmd - 1) cmd[i++] = *rest++;
    while (*rest == ' ') ++rest;

    if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) {
        printHelp(out);
    } else if (!strcmp(cmd, "id")) {
        printBanner(m, out);
        outf(out, "наступний ID пакета: %u", unsigned(m.nextId()));
    } else if (!strcmp(cmd, "all")) {
        if (*rest) reportSend(m.sendText(BROADCAST, rest, nowMs), BROADCAST, out);
    } else if (!strcmp(cmd, "to")) {
        char a[8] = {};
        size_t k = 0;
        while (*rest && *rest != ' ' && k < sizeof a - 1) a[k++] = *rest++;
        while (*rest == ' ') ++rest;
        uint16_t dst;
        if (!parseAddr(a, dst) || !*rest) {
            out("формат: /to a1b2 текст");
            return;
        }
        reportSend(m.sendText(dst, rest, nowMs), dst, out);
    } else if (!strcmp(cmd, "f")) {
        char* end;
        const unsigned long code = strtoul(rest, &end, 10);
        if (end == rest || code >= PHRASE_COUNT) {
            out("формат: /f <код 0–9> [id]; список — /phrases");
            return;
        }
        while (*end == ' ') ++end;
        uint16_t dst = BROADCAST;
        if (*end && !parseAddr(end, dst)) {
            out("невірна адреса");
            return;
        }
        reportSend(m.sendPhrase(dst, uint8_t(code), nowMs), dst, out);
    } else if (!strcmp(cmd, "phrases")) {
        for (uint8_t c = 0; c < PHRASE_COUNT; ++c) outf(out, "%u — %s", c, phraseText(c));
    } else if (!strcmp(cmd, "nodes")) {
        size_t n;
        const NodeInfo* nodes = m.nodes(n);
        if (!n) out("поки нікого не чути");
        for (size_t k = 0; k < n; ++k)
            outf(out, "%04x %-24s %u хоп, %u пакетів, %u с тому", nodes[k].id, nodes[k].name, nodes[k].hops,
                 unsigned(nodes[k].packets), unsigned((nowMs - nodes[k].lastMs) / 1000));
    } else if (!strcmp(cmd, "stat")) {
        const auto& s = m.stats();
        outf(out, "передано %u, прийнято %u, доставлено %u, ретрансльовано %u", unsigned(s.tx), unsigned(s.rx),
             unsigned(s.delivered), unsigned(s.relayed));
        outf(out, "дублі %u, биті %u, своє відлуння %u, TTL вичерпано %u, поза часом %u", unsigned(s.dup),
             unsigned(s.bad), unsigned(s.ownEcho), unsigned(s.ttlEnd), unsigned(s.tooOld));
        outf(out, "ефір: %.1f мс усього; ліміт ретрансляції лишилось %.1f с/год; пропущено %u",
             double(s.airtimeUs) / 1000.0, double(m.airtimeLeftUs(nowMs)) / 1e6, unsigned(s.airtimeDrop));
        outf(out, "типова фраза (23 байти) = %.1f мс в ефірі", double(loraAirtimeUs(23)) / 1000.0);
    } else if (!strcmp(cmd, "ttl")) {
        const int v = atoi(rest);
        if (v < 1 || v > MAX_TTL) {
            out("TTL 1–15");
            return;
        }
        m.config().defaultTtl = uint8_t(v);
        outf(out, "TTL = %d", v);
    } else if (!strcmp(cmd, "name")) {
        if (!*rest) return;
        strncpy(m.config().name, rest, sizeof m.config().name - 1);
        m.config().name[sizeof m.config().name - 1] = 0;
        trimUtf8(m.config().name);
        m.sendBeacon(nowMs);
        outf(out, "ім'я: %s", m.config().name);
    } else if (!strcmp(cmd, "trace")) {
        if (m.onTrace) {
            m.onTrace = nullptr;
            out("трасування вимкнено");
        } else {
            Printer copy = out;
            m.onTrace = [copy](const char* s) {
                char buf[200];
                snprintf(buf, sizeof buf, "   · %s", s);
                copy(buf);
            };
            out("трасування увімкнено");
        }
    } else {
        out("невідома команда, /help");
    }
}

}  // namespace pager
