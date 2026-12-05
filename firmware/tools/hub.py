#!/usr/bin/env python3
"""Хаб емульованого ефіру: з'єднує вузли-емулятори на ноуті (UDP) і плату ESP32 (USB) в одну mesh-мережу.

Хто кого «чує», задає --links: без нього чують усі всіх. Так можна перевірити ретрансляцію,
наприклад ланцюжок 1001 — 1002 — esp, де 1001 не чує плату напряму:

    python3 tools/hub.py --serial /dev/ttyACM0 --links 1001-1002,1002-esp

Рядки, набрані тут, ідуть у консоль плати (/help). Вивід плати друкується з позначкою [esp].
"""
import argparse
import select
import socket
import sys
import threading
import time

try:
    import serial  # pyserial
except ImportError:  # хаб працює і без плати
    serial = None

lock = threading.Lock()
nodes = {}  # id вузла -> адреса UDP
esp_id = None
links = set()
args = None


def log(msg):
    with lock:
        print(msg, flush=True)


def parse_links(text):
    out = set()
    for pair in filter(None, (t.strip() for t in text.split(","))):
        a, b = pair.split("-")
        out.add(frozenset((a.lower(), b.lower())))
    return out


def name(node_id):
    return "esp" if node_id == esp_id else f"{node_id:04x}"


def hears(a, b):
    if not links:
        return True
    return frozenset((name(a), name(b))) in links


def forward(tx, frame, sock, ser):
    targets = []
    for nid, addr in list(nodes.items()):
        if nid != tx and hears(tx, nid):
            sock.sendto(tx.to_bytes(2, "big") + frame, addr)
            targets.append(name(nid))
    if ser and esp_id is not None and tx != esp_id and hears(tx, esp_id):
        with lock:
            ser.write(f"#RF {tx:04x} {frame.hex()}\n".encode())
        targets.append("esp")
    if args.verbose:
        log(f"[hub] {name(tx)} → {', '.join(targets) or 'нікого'} ({len(frame)} Б)")


def serial_reader(ser, sock):
    global esp_id
    while True:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", "replace").rstrip("\r\n")
        if line.startswith("#ID "):
            esp_id = int(line[4:8], 16)
            log(f"[hub] плата на зв'язку, вузол {esp_id:04x}")
        elif line.startswith("#RF "):
            try:
                _, tx, data = line.split(" ", 2)
                tx_id = int(tx, 16)
                if esp_id is None:
                    esp_id = tx_id
                forward(tx_id, bytes.fromhex(data), sock, ser)
            except ValueError:
                log(f"[hub] битий рядок від плати: {line[:60]}")
        elif line:
            log(f"[esp] {line}")


def stdin_reader(ser):
    for line in sys.stdin:
        if ser:
            with lock:
                ser.write(line.encode())


def main():
    global args, links
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=43300, help="UDP-порт для емульованих вузлів")
    ap.add_argument("--serial", help="порт плати, напр. /dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--links", default="", help="хто кого чує: 1001-1002,1002-esp (без нього — усі всіх)")
    ap.add_argument("--no-reset", action="store_true", help="не перезапускати плату при підключенні")
    ap.add_argument("-v", "--verbose", action="store_true", help="друкувати кожну передачу")
    args = ap.parse_args()
    links = parse_links(args.links)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", args.port))
    log(f"[hub] ефір на 127.0.0.1:{args.port}; зв'язки: {args.links or 'усі чують усіх'}")

    ser = None
    if args.serial:
        if serial is None:
            sys.exit("потрібен pyserial: pip install pyserial")
        ser = serial.Serial()
        ser.port, ser.baudrate, ser.timeout = args.serial, args.baud, 0.2
        ser.dtr = False
        ser.rts = False
        ser.open()
        if not args.no_reset:  # імпульс на EN, щоб побачити привітання плати
            ser.rts = True
            time.sleep(0.1)
            ser.rts = False
        threading.Thread(target=serial_reader, args=(ser, sock), daemon=True).start()
    threading.Thread(target=stdin_reader, args=(ser,), daemon=True).start()

    while True:
        r, _, _ = select.select([sock], [], [], 0.5)
        if not r:
            continue
        data, addr = sock.recvfrom(4096)
        if len(data) < 2:
            continue
        tx = int.from_bytes(data[:2], "big")
        if nodes.get(tx) != addr:
            nodes[tx] = addr
            log(f"[hub] емульований вузол {tx:04x} підключився")
        if len(data) > 2:
            forward(tx, data[2:], sock, ser)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
