"""Блок-схеми пакета «Логіка роботи плати» (SVG + PNG).

Запуск із папки пакета:  python3 tools/gen_diagrams.py
SVG малюється самим скриптом (без сторонніх бібліотек), PNG — через rsvg-convert.
Схему змінювати тут, а не в картинках: картинки перезаписуються.
"""
import subprocess
from pathlib import Path
from xml.sax.saxutils import escape

OUT = Path(__file__).resolve().parent.parent / "diagrams"
FONT = "Noto Sans, DejaVu Sans, Liberation Sans, sans-serif"

# кольори блоків
C = {
    "pwr": ("#fff1e0", "#d97706"),   # живлення
    "mcu": ("#e6f0ff", "#2563eb"),   # ESP32
    "rad": ("#e7f7ec", "#16a34a"),   # SX1262
    "rf":  ("#f3e8ff", "#7c3aed"),   # радіотракт
    "ui":  ("#f1f3f5", "#64748b"),   # інтерфейс
    "fw":  ("#e6f0ff", "#2563eb"),   # крок прошивки
    "end": ("#e7f7ec", "#16a34a"),   # початок / кінець
    "bad": ("#fde8e8", "#dc2626"),   # відкинути
    "dec": ("#fffbe6", "#ca8a04"),   # рішення
    "note": ("#ffffff", "#94a3b8"),
}


class D:
    def __init__(self, w, h, title=None):
        self.w, self.h, self.items, self.nodes = w, h, [], {}
        if title:
            self.text(w / 2, 30, title, size=19, bold=True)

    # ---- примітиви ----
    def text(self, x, y, s, size=13, bold=False, anchor="middle", color="#1f2937", italic=False):
        st = ' font-weight="bold"' if bold else ""
        st += ' font-style="italic"' if italic else ""
        self.items.append(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" text-anchor="{anchor}" '
                          f'fill="{color}"{st}>{escape(s)}</text>')

    def lines(self, cx, cy, txt, size=13):
        ls = txt.split("\n")
        lh = size * 1.3
        y0 = cy - (len(ls) - 1) * lh / 2 + size * 0.35
        for i, s in enumerate(ls):
            parts = s.split("**")  # непарні частини — жирні
            spans = "".join(f'<tspan font-weight="bold">{escape(t)}</tspan>' if k % 2 else escape(t)
                            for k, t in enumerate(parts) if t)
            self.items.append(f'<text x="{cx:.1f}" y="{y0 + i*lh:.1f}" font-size="{size}" '
                              f'text-anchor="middle" fill="#1f2937">{spans}</text>')

    def box(self, id, x, y, w, h, txt, kind="mcu", shape="rect", size=13):
        fill, stroke = C[kind]
        if shape == "dec":
            pts = f"{x + w/2},{y} {x + w},{y + h/2} {x + w/2},{y + h} {x},{y + h/2}"
            self.items.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="1.8"/>')
        else:
            rx = h / 2 if shape == "term" else 8
            dash = ' stroke-dasharray="5 4"' if kind == "note" else ""
            self.items.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" '
                              f'stroke="{stroke}" stroke-width="1.8"{dash}/>')
        self.nodes[id] = (x, y, w, h)
        self.lines(x + w / 2, y + h / 2, txt, size)

    def anchor(self, id, side, off=0.0):
        x, y, w, h = self.nodes[id]
        return {"t": (x + w / 2 + off, y), "b": (x + w / 2 + off, y + h),
                "l": (x, y + h / 2 + off), "r": (x + w, y + h / 2 + off)}[side]

    def arrow(self, a, b, label="", sa="b", sb="t", via=None, oa=0.0, ob=0.0, dashed=False,
              both=False, color="#334155", lpos=0.5, ldx=6, ldy=-6, lanchor="start"):
        p1, p2 = self.anchor(a, sa, oa), self.anchor(b, sb, ob)
        pts = [p1]
        if via:
            pts += via
        else:
            if sa in "tb" and sb in "tb":
                my = (p1[1] + p2[1]) / 2
                pts += [(p1[0], my), (p2[0], my)]
            elif sa in "lr" and sb in "lr":
                mx = (p1[0] + p2[0]) / 2
                pts += [(mx, p1[1]), (mx, p2[1])]
            elif sa in "tb":
                pts += [(p1[0], p2[1])]
            else:
                pts += [(p2[0], p1[1])]
        pts.append(p2)
        pts = [p for i, p in enumerate(pts) if i == 0 or p != pts[i - 1]]
        d = " ".join(f"{x:.1f},{y:.1f}" for x, y in pts)
        dash = ' stroke-dasharray="6 4"' if dashed else ""
        ms = ' marker-start="url(#ah)"' if both else ""
        self.items.append(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="1.6"{dash}'
                          f' marker-end="url(#ah)"{ms}/>')
        if label:
            # підпис біля середини найдовшого відрізка (або в точці lpos першого)
            segs = list(zip(pts, pts[1:]))
            (x1, y1), (x2, y2) = max(segs, key=lambda s: abs(s[0][0] - s[1][0]) + abs(s[0][1] - s[1][1]))
            lx, ly = x1 + (x2 - x1) * lpos, y1 + (y2 - y1) * lpos
            self.text(lx + ldx, ly + ldy, label, size=11.5, anchor=lanchor, color="#475569", italic=True)

    def save(self, name):
        OUT.mkdir(exist_ok=True)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" '
               f'viewBox="0 0 {self.w} {self.h}" font-family="{FONT}">\n'
               '<defs><marker id="ah" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="8" markerHeight="8" '
               'orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="#334155"/></marker></defs>\n'
               f'<rect width="{self.w}" height="{self.h}" fill="#ffffff"/>\n' + "\n".join(self.items) + "\n</svg>\n")
        (OUT / f"{name}.svg").write_text(svg, encoding="utf-8")
        subprocess.run(["rsvg-convert", "-z", "2", "-o", str(OUT / f"{name}.png"), str(OUT / f"{name}.svg")],
                       check=True)
        print("ok", name)


def legend(d, x, y, keys):
    names = {"pwr": "живлення", "mcu": "мікроконтролер", "rad": "радіочип", "rf": "радіотракт 433 МГц",
             "ui": "інтерфейс"}
    for i, k in enumerate(keys):
        fill, stroke = C[k]
        d.items.append(f'<rect x="{x + i*170}" y="{y}" width="22" height="14" rx="3" fill="{fill}" stroke="{stroke}"/>')
        d.text(x + i * 170 + 30, y + 12, names[k], size=12, anchor="start")


# ---------------------------------------------------------------- 1. загальна блок-схема
def block():
    d = D(1300, 790, "Загальна блок-схема плати v0.5")
    d.box("usb", 40, 60, 150, 60, "**USB-C (J1)**\n5 В + дані", "pwr")
    d.box("esd", 230, 60, 150, 60, "**Захист ESD**\nU5 USBLC6", "pwr")
    d.box("chg", 420, 60, 170, 60, "**Заряд Li-ion**\nU3 MCP73831, 500 мА", "pwr")
    d.box("bat", 640, 60, 170, 60, "**Акумулятор 1S**\nJ2, 3,0–4,2 В", "pwr")
    d.box("path", 420, 170, 170, 70, "**Автоперемикання**\nD1 (USB) / Q1 (батарея)", "pwr")
    d.box("ldo", 420, 290, 170, 70, "**Вимикач SW1 +**\n**LDO U4 → 3,3 В**", "pwr")
    d.box("fb", 640, 300, 130, 50, "**FB1** ферит\n→ 3V3_RF", "pwr")
    d.box("esp", 380, 420, 250, 290, "**ESP32-S3**\n**WROOM-1 (U1)**\n\n16 МБ flash, 8 МБ PSRAM\nWi-Fi / BLE, USB\n\n«мозок»: меню, пакети,\nшифрування, mesh", "mcu")
    d.box("sx", 800, 420, 200, 190, "**SX1262 (U2)**\nрадіомодем LoRa\n\nмодуляція, буфер\nпакета, CRC", "rad")
    d.box("tcxo", 800, 650, 95, 55, "**TCXO Y1**\n32 МГц", "rad", size=12)
    d.box("dcdc", 905, 650, 95, 55, "**DC-DC**\nL1 15 мкГн", "rad", size=12)
    d.box("bal", 800, 300, 200, 50, "**Балун RX**\nC24, L6, C25, L7", "rf")
    d.box("pa", 1060, 480, 210, 55, "**Узгодження PA**\nL2, L3, C17 (+C29)", "rf")
    d.box("lpf", 1060, 390, 210, 55, "**ФНЧ 5-го порядку**\nприбирає гармоніки", "rf")
    d.box("sw", 1060, 300, 210, 55, "**RF-ключ PE4259 (U6)**\nTX ↔ RX", "rf")
    d.box("pi", 1060, 210, 210, 55, "**π-узгодження антени**\nC27, L8, C28", "rf")
    d.box("sma", 1060, 120, 210, 55, "**SMA (J5) → антена**\n433 МГц, 50 Ом", "rf")
    for i, (id, t) in enumerate([("oled", "**OLED 128×64** (J3, I2C)"), ("btn", "**Кнопки** UP / DOWN / OK"),
                                  ("led", "**Світлодіод** зелений"), ("uart", "**UART** (J4) налагодження"),
                                  ("adc", "**АЦП батареї** VBAT/2")]):
        d.box(id, 40, 430 + i * 58, 230, 44, t, "ui", size=12)
        d.arrow(id, "esp", sa="r", sb="l", ob=452 + i * 58 - 565, both=(id in ("oled", "uart")))
    # живлення
    d.arrow("usb", "esd", sa="r", sb="l")
    d.arrow("esd", "chg", "", sa="r", sb="l")
    d.arrow("chg", "bat", sa="r", sb="l")
    d.arrow("esd", "path", "VBUS", sa="b", sb="l", oa=30, ldx=6)
    d.arrow("bat", "path", "VBAT", sa="b", sb="r", ldx=-20, ldy=-8)
    d.arrow("path", "ldo", "VSYS", sa="b", sb="t", ldx=8, ldy=4)
    d.arrow("ldo", "esp", "+3V3", sa="b", sb="t", ldx=8, ldy=4)
    d.arrow("ldo", "fb", sa="r", sb="l")
    d.arrow("fb", "sx", "3V3_RF", sa="b", sb="t", via=[(705, 385), (840, 385)], ob=-60, ldx=-30, ldy=-6)
    d.arrow("esd", "esp", "USB D+/D−", sa="b", sb="t", oa=-50, via=[(255, 395), (420, 395)], ob=-85, ldx=-6, lanchor="end")
    # MCU ↔ радіо
    d.arrow("esp", "sx", "SPI (4 лінії)", sa="r", sb="l", oa=-95, ob=-45, both=True, ldx=0, lanchor="middle")
    d.arrow("sx", "esp", "DIO1, BUSY", sa="l", sb="r", oa=5, ob=-45, ldx=0, lanchor="middle")
    d.arrow("esp", "sx", "NRST", sa="r", sb="l", oa=35, ob=85, ldx=0, lanchor="middle")
    d.arrow("tcxo", "sx", "", sa="t", sb="b", ob=-52)
    d.arrow("dcdc", "sx", "", sa="t", sb="b", ob=52, both=True)
    d.text(795, 690, "DIO3 живить TCXO", size=11.5, anchor="end", color="#475569", italic=True)
    # радіотракт
    d.arrow("sx", "pa", "RFO", sa="r", sb="l", oa=-8, ldx=0, lanchor="middle")
    d.arrow("pa", "lpf", sa="t", sb="b")
    d.arrow("lpf", "sw", sa="t", sb="b")
    d.arrow("sw", "pi", sa="t", sb="b", both=True)
    d.arrow("pi", "sma", sa="t", sb="b", both=True)
    d.arrow("sw", "bal", "RX", sa="l", sb="r", oa=-12, ob=-12, ldx=-8, ldy=-6, lanchor="end")
    d.arrow("bal", "sx", "RFI_P / RFI_N", sa="b", sb="t", ldx=8, ldy=4)
    d.arrow("sx", "sw", "", sa="r", sb="l", oa=-75, ob=14, dashed=True, via=[(1030, 440), (1030, 341)])
    d.text(1024, 372, "DIO2", size=11.5, anchor="end", color="#475569", italic=True)
    d.text(1024, 387, "1 = TX, 0 = RX", size=11.5, anchor="end", color="#475569", italic=True)
    legend(d, 40, 760, ["pwr", "mcu", "rad", "rf", "ui"])
    d.save("01-blok-skhema")


# ---------------------------------------------------------------- 2. живлення
def power():
    d = D(1240, 600, "Живлення: звідки береться 3,3 В")
    d.box("usb", 30, 70, 170, 70, "**USB-C J1**\nR1, R2 5,1 кОм на CC\n→ «дай 5 В»", "pwr", size=12)
    d.box("esd", 250, 70, 160, 70, "**U5 USBLC6**\nзахист від\nстатики", "pwr", size=12)
    d.box("chg", 470, 60, 210, 90, "**U3 MCP73831**\nзаряд 4,2 В, 500 мА (R3 2 кОм)\nSTAT → червоний D2\n«світиться = заряджається»", "pwr", size=12)
    d.box("bat", 740, 70, 190, 70, "**J2 акумулятор**\nLi-ion 1S, тільки\nз платою захисту", "pwr", size=12)
    d.box("d1", 250, 230, 160, 70, "**D1 B5819W**\nдіод Шотткі\nVBUS → VSYS", "pwr", size=12)
    d.box("q1", 740, 230, 190, 70, "**Q1 AO3401A**\nP-MOSFET, затвор = VBUS\nR5 10 кОм на землю", "pwr", size=12)
    d.box("vsys", 470, 240, 210, 50, "**VSYS**  (4,7 В від USB\nабо 3,0–4,2 В від батареї)", "pwr", size=12)
    d.box("ldo", 470, 360, 210, 80, "**U4 AP2112K-3.3**\nLDO, до 600 мА\nEN ← SW1 (вмикач)\nR6 100 кОм тримає EN = 0", "pwr", size=12)
    d.box("v33", 250, 480, 220, 70, "**+3V3**\nESP32, OLED, підтяжки\nI2C, RF-ключ U6", "mcu", size=12)
    d.box("fb", 560, 480, 170, 70, "**FB1** ферит 600 Ом\n→ **3V3_RF**\nSX1262 (окремо)", "rad", size=12)
    d.box("div", 970, 360, 230, 80, "**R7 / R8 100 кОм**\nділильник VBAT / 2\n→ IO1 (АЦП ESP32)\n≈ 21 мкА завжди", "ui", size=12)
    d.arrow("usb", "esd", sa="r", sb="l")
    d.arrow("esd", "chg", "VBUS 5 В", sa="r", sb="l", ldx=-28, ldy=-8)
    d.arrow("chg", "bat", "VBAT", sa="r", sb="l", ldx=-14, ldy=-8)
    d.arrow("esd", "d1", sa="b", sb="t")
    d.arrow("d1", "vsys", sa="r", sb="l")
    d.arrow("bat", "q1", sa="b", sb="t")
    d.arrow("q1", "vsys", sa="l", sb="r")
    d.arrow("esd", "q1", "VBUS на затвор: є USB → Q1 закритий", sa="b", sb="t", oa=50,
            via=[(380, 190), (800, 190)], ob=-35, dashed=True, ldx=-200, ldy=-6)
    d.arrow("vsys", "ldo", sa="b", sb="t")
    d.arrow("ldo", "v33", sa="b", sb="t", oa=-60)
    d.arrow("ldo", "fb", sa="b", sb="t", oa=70)
    d.arrow("bat", "div", sa="r", sb="t", via=[(1085, 105)])
    d.text(30, 200, "Від USB: струм іде через D1,", size=12, anchor="start")
    d.text(30, 216, "Q1 закритий, батарея лише", size=12, anchor="start")
    d.text(30, 232, "заряджається.", size=12, anchor="start")
    d.text(950, 480, "Без USB: затвор Q1 = 0 В,", size=12, anchor="start")
    d.text(950, 496, "Q1 відкритий → плата живиться", size=12, anchor="start")
    d.text(950, 512, "від батареї (спад ≈ 0,01 В).", size=12, anchor="start")
    d.save("02-zhyvlennia")


# ---------------------------------------------------------------- 3. радіотракт
def rf():
    d = D(1260, 470, "Радіотракт 433 МГц: шлях сигналу на передачу і прийом")
    d.box("sx", 30, 150, 150, 170, "**SX1262**\n\nRFO →\n\n← RFI_P\n← RFI_N", "rad")
    d.box("vr", 30, 60, 150, 55, "**VR_PA**\nC13 47 нФ, C14 47 пФ", "rad", size=11.5)
    d.box("l2", 220, 60, 160, 55, "**L2 47 нГн**\nживлення PA", "rf", size=12)
    d.box("pa", 220, 150, 160, 70, "**Узгодження PA**\nL3 (+C29 режектор)\n+ C17", "rf", size=12)
    d.box("lpf", 420, 150, 220, 70, "**ФНЧ**  C17–L4–C18–L5–C19\n6,8 п · 22 н · 12 п · 22 н · 6,8 п\n2f0: −26 дБ, 3f0: −46 дБ", "rf", size=11.5)
    d.box("c20", 680, 150, 90, 70, "**C20**\n100 пФ\nрозділ.", "rf", size=12)
    d.box("sw", 820, 190, 150, 110, "**U6 PE4259**\nRF1 ← TX\nRF2 → RX\nRFC ↔ антена", "rf", size=12)
    d.box("pi", 1010, 190, 110, 110, "**C26 →**\n**π-ланка**\nC27 / L8 0 Ом\n/ C28", "rf", size=11.5)
    d.box("sma", 1150, 210, 90, 70, "**J5**\nSMA", "rf")
    d.box("c23", 680, 330, 90, 60, "**C23**\n100 пФ", "rf", size=12)
    d.box("bal", 380, 330, 260, 90, "**Балун (ґратчастий LC)**\nC24 → RFI_P, L6 → RFI_N\nмісця C25 і L7 — на землю\n50 Ом → диференційний вхід", "rf", size=11.5)
    d.box("ctl", 820, 60, 150, 70, "**DIO2** → R15 100 Ом\n/ C21 1 нФ → CTRL\nVDD ← R16 / C22", "rad", size=11)
    d.arrow("vr", "l2", sa="r", sb="l")
    d.arrow("l2", "pa", sa="b", sb="t", ob=-50)
    d.arrow("sx", "pa", "", sa="r", sb="l", oa=-50, ob=0)
    d.arrow("pa", "lpf", sa="r", sb="l")
    d.arrow("lpf", "c20", sa="r", sb="l")
    d.arrow("c20", "sw", sa="r", sb="l", ob=-60)
    d.arrow("sw", "pi", sa="r", sb="l", both=True)
    d.arrow("pi", "sma", sa="r", sb="l", both=True)
    d.arrow("sw", "c23", "RX", sa="b", sb="r", oa=-30, ldx=4, ldy=-6)
    d.arrow("c23", "bal", sa="l", sb="r")
    d.arrow("bal", "sx", sa="l", sb="b", via=[(105, 375)])
    d.arrow("ctl", "sw", sa="b", sb="t", dashed=True)
    d.text(30, 450, "TBD 433 = номінал ще не підібрано (L3, C29, C24, L6, C25, L7, C27, C28). Стартові значення — "
           "docs/03-rozrakhunky-rf. Остаточно — NanoVNA.", size=12, anchor="start", color="#b45309")
    d.save("03-rf-trakt")


# ---------------------------------------------------------------- 4. команди SX1262
def radio_init():
    d = D(1240, 980, "SX1262: послідовність команд з прошивки")
    d.text(300, 66, "Ініціалізація (один раз після ввімкнення)", size=14, bold=True)
    steps = [
        ("end", "Старт: NRST = 0 на 1 мс → 1", "term"),
        ("fw", "Чекати BUSY = 0  (так — перед КОЖНОЮ командою)", "rect"),
        ("fw", "SetStandby(STDBY_RC)", "rect"),
        ("fw", "SetDIO3AsTCXOCtrl(1,8 В, ~5 мс)  — живлення TCXO", "rect"),
        ("fw", "Calibrate(0x7F)  — після вибору TCXO", "rect"),
        ("fw", "SetRegulatorMode(DC-DC)  — менший струм", "rect"),
        ("fw", "SetDIO2AsRfSwitchCtrl(1)  — DIO2 керує ключем", "rect"),
        ("fw", "SetPacketType(LoRa)", "rect"),
        ("fw", "SetRfFrequency(433,92 МГц) + CalibrateImage(0x6B, 0x6F)", "rect"),
        ("fw", "SetPaConfig(0x02, 0x02, 0x00, 0x01) — режим «+14 dBm»", "rect"),
        ("fw", "SetTxParams(+22 → ≈ +14 dBm; менше — нижче 22, за вимірюванням)", "rect"),
        ("bad", "Обхід 15.2 (після POR / cold start): TxClampConfig, біти 4–1 = 1111", "rect"),
        ("fw", "SetBufferBaseAddress(0, 0)", "rect"),
        ("fw", "SetModulationParams(SF7, BW 500 кГц, CR 4/5)", "rect"),
        ("fw", "SetPacketParams(преамбула 8, явний заголовок, CRC)", "rect"),
        ("fw", "SetDioIrqParams(TxDone, RxDone, Timeout, CrcErr → DIO1)", "rect"),
        ("end", "SetRx або SetRxDutyCycle (чергування)", "term"),
    ]
    y = 84
    for i, (k, t, sh) in enumerate(steps):
        d.box(f"s{i}", 60, y, 480, 34, t, k, shape=sh, size=12.5)
        if i:
            d.arrow(f"s{i-1}", f"s{i}", sa="b", sb="t")
        y += 52
    # передача
    d.text(900, 66, "Передача пакета", size=14, bold=True)
    tx = [("end", "Є що надіслати", "term"),
          ("bad", "Обхід 15.1: 0x0889 біт 2 = 0 (BW 500) / 1 (інші)", "rect"),
          ("fw", "WriteBuffer(0, дані)", "rect"),
          ("fw", "SetPacketParams(… довжина …)", "rect"),
          ("fw", "SetTx(тайм-аут)  → DIO2 = 1, ключ на TX", "rect"),
          ("fw", "Чекати DIO1 (TxDone або Timeout)", "rect"),
          ("fw", "ClearIrqStatus → назад у прийом", "rect")]
    y = 84
    for i, (k, t, sh) in enumerate(tx):
        d.box(f"t{i}", 640, y, 520, 34, t, k, shape=sh, size=12.5)
        if i:
            d.arrow(f"t{i-1}", f"t{i}", sa="b", sb="t")
        y += 52
    d.text(900, 490, "Прийом пакета", size=14, bold=True)
    rx = [("end", "DIO1 = 1  → ESP32 прокидається", "term"),
          ("fw", "GetIrqStatus: RxDone? CrcErr?", "rect"),
          ("fw", "GetRxBufferStatus → довжина, адреса", "rect"),
          ("fw", "ReadBuffer → байти пакета", "rect"),
          ("fw", "GetPacketStatus → RSSI, SNR", "rect"),
          ("fw", "ClearIrqStatus → пакет віддати обробці (розд. 05)", "rect")]
    y = 508
    for i, (k, t, sh) in enumerate(rx):
        d.box(f"r{i}", 640, y, 520, 34, t, k, shape=sh, size=12.5)
        if i:
            d.arrow(f"r{i-1}", f"r{i}", sa="b", sb="t")
        y += 52
    d.items.append('<rect x="640" y="850" width="22" height="14" rx="3" fill="#fde8e8" stroke="#dc2626"/>')
    d.text(670, 862, "= обхід помилки чипа з даташиту, розділ 15 «Known Limitations»", size=12, anchor="start")
    d.text(640, 892, "Бібліотека RadioLib робить ці кроки сама — але треба знати, що вона робить.", size=12,
           anchor="start", color="#475569")
    d.save("04-sx1262-komandy")


# ---------------------------------------------------------------- 5. головний цикл прошивки
def fw_main():
    d = D(1200, 790, "Прошивка (план): головний цикл")
    d.box("start", 470, 50, 260, 46, "Увімкнення / скидання", "end", shape="term")
    d.box("init", 420, 120, 360, 60, "Ініціалізація: годинник, кнопки (внутр. підтяжки),\nекран, SX1262 (розд. 04), налаштування з NVS", "fw", size=12)
    d.box("keys", 420, 205, 360, 50, "Завантажити ключі шифрування й лічильник пакетів", "fw", size=12)
    d.box("sleep", 420, 285, 360, 70, "**Сон**: радіо в RxDutyCycle (слухає «вікнами»)\nESP32 у light/deep sleep, екран вимкнено\nпрокидання: DIO1, кнопка, таймер", "fw", size=12)
    d.box("why", 495, 395, 210, 110, "Причина\nпрокидання?", "dec", shape="dec")
    d.box("rx", 60, 560, 300, 80, "**Прийом пакета**\nперевірка, показ, ретрансляція\n(див. схему 06)", "rad", size=12)
    d.box("ui", 450, 560, 300, 80, "**Меню**: вибрати фразу / адресата\n→ надіслати (див. схему 07)\nекран гасне через 20 с", "ui", size=12)
    d.box("tmr", 840, 560, 300, 80, "**Таймер**: виміряти батарею,\nмаяк «я в мережі» раз на N хв,\nзабути старі ID пакетів", "pwr", size=12)
    d.box("low", 450, 705, 300, 56, "Батарея < 3,4 В? → попередити,\n< 3,2 В → вимкнути радіо", "bad", size=12)
    d.arrow("start", "init")
    d.arrow("init", "keys")
    d.arrow("keys", "sleep")
    d.arrow("sleep", "why")
    d.arrow("why", "rx", "DIO1", sa="l", sb="t", ldx=-40, ldy=-8)
    d.arrow("why", "ui", "кнопка", sa="b", sb="t", ldx=6, ldy=4)
    d.arrow("why", "tmr", "таймер", sa="r", sb="t", ldx=0, ldy=-8)
    d.arrow("tmr", "low", sa="b", sb="r")
    d.arrow("rx", "sleep", "", sa="b", sb="l", via=[(210, 676), (30, 676), (30, 320)])
    d.arrow("ui", "sleep", "", sa="b", sb="l", via=[(600, 676), (30, 676), (30, 320)])
    d.arrow("low", "sleep", "", sa="l", sb="l", via=[(30, 733), (30, 320)])
    d.text(40, 312, "назад у сон", size=11.5, anchor="start", color="#475569", italic=True)
    d.save("05-proshyvka-tsykl")


# ---------------------------------------------------------------- 6. прийом і mesh
def fw_rx():
    d = D(1200, 1250, "Прошивка (план): прийом пакета і ретрансляція mesh")
    X, W = 380, 300
    d.box("in", X, 50, W, 44, "DIO1: RxDone", "end", shape="term")
    qs = [("crc", "CRC правильний?"), ("mac", "Підпис (MAC) і\nрозшифрування ок?"),
          ("seen", "Цей ID пакета\nвже бачили?"), ("ttl0", "Час пакета у вікні\n(напр. ±60 с)?")]
    y = 120
    prev = "in"
    for i, (id, t) in enumerate(qs):
        d.box(id, X + 50, y, 200, 96, t, "dec", shape="dec", size=12)
        d.arrow(prev, id, {0: "", 3: "ні"}.get(i, "так"), sa="b", sb="t", ldx=6, ldy=2)
        if id == "seen":
            d.box(f"x{id}", 840, y + 26, 200, 44, "відкинути (повтор)", "bad", size=12)
            d.arrow(id, f"x{id}", "так", sa="r", sb="l", ldx=-20)
        else:
            d.box(f"x{id}", 840, y + 26, 200, 44, "відкинути", "bad", size=12)
            d.arrow(id, f"x{id}", "ні", sa="r", sb="l", ldx=-20)
        prev = id
        y += 124
    d.box("mem", X, y, W, 46, "Запам'ятати ID (кільцевий буфер, ~256)", "fw", size=12)
    d.arrow("ttl0", "mem", "так", ldx=6, ldy=2)
    d.box("me", X + 50, y + 76, 200, 96, "Мені або\nмоїй групі?", "dec", shape="dec", size=12)
    d.arrow("mem", "me")
    d.box("show", 60, y + 100, 250, 50, "Показати, вібро, надіслати ACK", "ui", size=12)
    d.arrow("me", "show", "так", sa="l", sb="r", ldx=-30)
    d.box("ttl", X + 50, y + 205, 200, 96, "TTL > 0 ?", "dec", shape="dec", size=12)
    d.arrow("me", "ttl", "ні", sa="b", sb="t", ldx=6, ldy=2)
    d.arrow("show", "ttl", "", sa="b", sb="l", oa=0)
    d.box("xttl", 840, y + 231, 200, 44, "не ретранслювати", "bad", size=12)
    d.arrow("ttl", "xttl", "ні", sa="r", sb="l", ldx=-20)
    d.box("duty", X + 50, y + 330, 200, 96, "Ефірний час за\nгодину < ліміту?", "dec", shape="dec", size=12)
    d.arrow("ttl", "duty", "так", ldx=6, ldy=2)
    d.arrow("duty", "xttl", "ні", sa="r", sb="b", ldx=10, ldy=-6)
    d.box("rel", X, y + 455, W, 60, "Випадкова пауза 50–300 мс, TTL − 1,\nCAD (канал вільний?) → передати", "rad", size=12)
    d.arrow("duty", "rel", "так", ldx=6, ldy=2)
    d.text(40, 1225, "Ретрансляція «затопленням» (flooding): кожен вузол передає пакет далі один раз. Список побачених ID "
           "не дає пакетам ходити по колу.", size=12, anchor="start", color="#475569")
    d.save("06-proshyvka-pryiom-mesh")


# ---------------------------------------------------------------- 7. надсилання
def fw_tx():
    d = D(1100, 870, "Прошивка (план): надсилання повідомлення")
    X, W = 330, 320
    d.box("a", X, 50, W, 44, "Кнопка OK: вибрано фразу й адресата", "end", shape="term", size=12)
    d.box("b", X, 120, W, 60, "Пакет: кому, від кого, ID = лічильник+1,\nчас, TTL = 3, код фрази", "fw", size=12)
    d.box("c", X, 205, W, 50, "Зашифрувати + підпис (AES-128-CCM)", "fw", size=12)
    d.box("d", X + 60, 280, 200, 96, "Ефірний час\n< ліміту?", "dec", shape="dec", size=12)
    d.box("dq", 760, 304, 260, 48, "у чергу, показати «очікує»", "bad", size=12)
    d.arrow("a", "b"); d.arrow("b", "c"); d.arrow("c", "d")
    d.arrow("d", "dq", "ні", sa="r", sb="l", ldx=-20)
    d.box("e", X + 60, 400, 200, 96, "CAD:\nканал вільний?", "dec", shape="dec", size=12)
    d.arrow("d", "e", "так", ldx=-8, ldy=-2, lanchor="end")
    d.box("eq", 760, 424, 260, 48, "пауза 50–500 мс, ще раз", "fw", size=12)
    d.arrow("e", "eq", "ні", sa="r", sb="l", ldx=-20)
    d.arrow("eq", "e", "", sa="t", sb="t", via=[(890, 385), (490, 385)])
    d.box("f", X, 520, W, 50, "SetTx → чекати TxDone (розд. 04)", "rad", size=12)
    d.arrow("e", "f", "так", ldx=6, ldy=2)
    d.box("g", X + 60, 595, 200, 96, "ACK прийшов\nза 3 с?", "dec", shape="dec", size=12)
    d.arrow("f", "g")
    d.box("ok", X, 720, W, 46, "Показати «доставлено ✓»", "end", shape="term", size=12)
    d.arrow("g", "ok", "так", ldx=6, ldy=2)
    d.box("rt", 760, 619, 260, 48, "повтор, максимум 3 рази,\nпотім «не доставлено»", "fw", size=12)
    d.arrow("g", "rt", "ні", sa="r", sb="l", ldx=-20)
    d.arrow("rt", "d", "", sa="b", sb="l", via=[(890, 790), (300, 790), (300, 328)])
    d.text(40, 840, "Групові повідомлення (усім у загоні) — без ACK, щоб 5–10 відповідей не забили ефір.",
           size=12, anchor="start", color="#475569")
    d.save("07-proshyvka-nadsylannia")


if __name__ == "__main__":
    block(); power(); rf(); radio_init(); fw_main(); fw_rx(); fw_tx()
