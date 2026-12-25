#!/usr/bin/env python3
"""A stand-in MeshCore companion (like Hoptics Radio on 127.0.0.1:5000) for testing Hoptics Zero on a PC.
   mock_companion.py [port] [--hostile] [--team] [--reach]   --hostile also sends junk and malformed frames between the
   good ones; --reach: made-up repeaters pass on what is sent (needs python3-cryptography), and traces come back."""
import socket, struct, sys, time, threading, os, random, hashlib

PORT = int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 5055
HOSTILE = "--hostile" in sys.argv
TEAM = "--team" in sys.argv  # a made-up Chasqui team, "Ridge-7", on channel 4: it reports in, answers roll calls

def out(code, body=b""):
    p = bytes([code]) + body
    return b">" + struct.pack("<H", len(p)) + p

def name32(s):
    b = s.encode()[:31]
    return b + bytes(32 - len(b))

def contact(code, pub, typ, name, hops, lat=0, lon=0, last=0):
    return out(code, pub + bytes([typ, 0, 0xFF if hops < 0 else hops]) + bytes(64) + name32(name)
               + struct.pack("<IiiI", last, lat, lon, last))

NOW = int(time.time())
CONTACTS = [
    (bytes([0x11] * 32), 2, "Folsom Ridge Rptr", 0, 38690000, -121170000),
    (bytes([0x22] * 32), 2, "Auburn W6EK", 2, 38900000, -121070000),
    (bytes([0x33] * 32), 1, "Hilltop Base", 1, 38580000, -121440000),
    (bytes([0x44] * 32), 3, "SacMesh Room", 1, 0, 0),
    (bytes([0x55] * 32), 2, "\U0001F7E6BD6E sacmesh \u26A1\uFE0F", 1, 38640000, -121270000),  # emoji in names
    (bytes([0x66] * 32), 2, "\u019D\U0001D49B\U0001D7DE\u1D0B \u00B7 \U0001FAB6", 2, 38750000, -121300000),  # "fancy text"
]
REACH = "--reach" in sys.argv  # what is sent comes back, passed on by made-up repeaters with 2-byte codes
if REACH:
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    import hmac
    CONTACTS = [(bytes([a, b]) + bytes([a ^ b] * 30), t, n, h, la, lo) for a, b, t, n, h, la, lo in (
        (0x1A, 0xC4, 2, "Oak Ridge", 1, 38742000, -121135000), (0x4F, 0x02, 2, "Quarry Hill", 1, 38655000, -121290000),
        (0x9B, 0x7E, 2, "Water Tower 3", 2, 38812000, -121301000), (0xD3, 0x15, 2, "Lookout", 2, 38905000, -121062000),
        (0x60, 0xAA, 2, "South Fork", 3, 38560000, -121010000), (0xE8, 0x31, 2, "Levee Road", 2, 38571000, -121478000),
        (0x33, 0x33, 1, "Hilltop Base", 1, 38580000, -121440000), (0x72, 0x9D, 2, "New roof rptr", 1, 38701000, -121260000))]
if REACH:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    KEY = Ed25519PrivateKey.from_private_bytes(bytes(range(32)))
ROUTES = [["1AC4"], ["4F02"], ["1AC4", "9B7E"], ["4F02", "E831"], ["1AC4", "D315"], ["1AC4", "D315", "60AA"]]
SELF, NAME = KEY.public_key().public_bytes_raw() if REACH else bytes([0xAB] * 32), b"BLUFFS CARDPUTER ZERO PI"

def group_payload(key, ts, text):  # MeshCore's own way: AES-128-ECB, zero padded, a 2-byte HMAC over it, the channel's hash
    plain = ts + b"\0" + NAME + b": " + text
    plain += bytes(-len(plain) % 16)
    e = Cipher(algorithms.AES(key), modes.ECB()).encryptor()
    ct = e.update(plain) + e.finalize()
    return hashlib.sha256(key).digest()[:1] + hmac.new(key + bytes(16), ct, hashlib.sha256).digest()[:2] + ct

def echoes(typ, payload):
    for r in ROUTES:
        path = b"".join(bytes.fromhex(x) for x in r)
        yield out(0x88, bytes([random.randint(-10, 30) & 0xff, 0xA6, (typ << 2) | 1, 0x40 | len(r)]) + path + payload)

PUB_KEY = bytes.fromhex("8b3387e9c5cdea6ac9e5edbaa115cd72")
CHANNELS = {  # slot: name and key, as CMD_SET_CHANNEL leaves them
    0: name32("Public") + PUB_KEY,
    1: name32("#test") + hashlib.sha256(b"#test").digest()[:16],
    2: name32("smf") + bytes(range(16)),
    3: name32("#alerts") + hashlib.sha256(b"#alerts").digest()[:16],
}
TEAM_KEY = bytes((0xC3 ^ (i * 41)) & 255 for i in range(16))
if TEAM:
    CHANNELS[4] = name32("Ridge-7") + TEAM_KEY
def team(who, text, hops=1):  # a Chasqui line from a teammate
    return out(17, bytes([24, 0, 0, 4, hops, 0]) + struct.pack("<I", int(time.time())) + f"{who}: {text}".encode())
TEAM_LINES = [("Ridge Console", "^S OK command post up"), ("Mara", "^P 38.69000,-121.19500 MOVE"), ("Mara", "^P 38.69700,-121.18800 MOVE"),
    ("Mara", "^P 38.70120,-121.18050 MOVE"), ("Ana", "^P 38.68300,-121.17400 MOVE"), ("Ana", "^P 38.68920,-121.16240 MOVE"),
    ("Kai", "^P 38.66350,-121.18810 RALLY"), ("Ridge Console", "^P 38.67100,-121.16600 OK"),
    ("Ridge Console", "^M a1z WATER 38.68400,-121.17900 Spring by the oak"), ("Ridge Console", "^M c7k HAZ 38.69900,-121.19500 Washout"),
    ("Ridge Console", "^M r2p RALLY 38.67600,-121.17200 Lower lot"), ("Tomas", "^P 38.67810,-121.20530 OK"), ("Ridge Console", "^R 41"),
    ("Tomas", "^H 38.67810,-121.20530 twisted ankle")]
inbox = [
    out(17, bytes([40, 0, 0, 0, 2, 0]) + struct.pack("<I", NOW - 60) + b"Trail Tracker: Summit reached, all good"),
    out(16, bytes([-20 & 0xff, 0, 0]) + bytes([0x33] * 6) + bytes([1, 0]) + struct.pack("<I", NOW - 30) + b"Hey Bluffs, testing the Zero?"),
    out(17, bytes([40, 0, 0, 0, 2, 0]) + struct.pack("<I", NOW - 20) + "Lil_Meshy: Guess I\u2019m not heard \u2014 \u201Cneutered\u201D boards\u2026".encode()),
]

def advert_raw(pub, name, lat, lon, hops):
    app = bytes([0x92]) + struct.pack("<ii", lat, lon) + name.encode()  # flags: repeater + latlon + name
    payload = pub + struct.pack("<I", NOW) + bytes(64) + app
    hdr = (0x04 << 2) | 0x01  # advert, flood
    return bytes([hdr, hops]) + bytes(range(1, hops + 1)) + payload

def handle(c):
    buf = b""
    lock = threading.Lock()
    def send(b):
        with lock:
            c.sendall(b)
    def chatter():
        i = 0
        while True:
            time.sleep(2)
            i += 1
            pub, typ, nm, hops, la, lo = CONTACTS[i % len(CONTACTS)]
            raw = advert_raw(pub, nm, la, lo, i % 4)
            try:
                send(out(0x88, bytes([random.randint(-40, 40) & 0xff, random.randint(-120, -60) & 0xff]) + raw))
                if HOSTILE:
                    send(os.urandom(random.randint(1, 60)))                       # junk
                    send(b">" + struct.pack("<H", 0xFFFF))                        # absurd length
                    send(out(0x88, bytes([1])))                                   # too short
                    send(out(0x88, bytes([0, 0, 0x11, 0xFF])))                    # bad path length
                    send(out(3, bytes(10)))                                       # short contact
                    send(out(17, bytes([0, 0, 0, 99, 0xFF, 0]) + b"\x01\x02\xff\xfe" + os.urandom(150)))
                if TEAM and i == 3:
                    inbox.extend(team(w, t, 1 + k % 3) for k, (w, t) in enumerate(TEAM_LINES))
                    send(out(0x83))
                if i % 5 == 0 and not TEAM and not REACH:
                    inbox.append(out(17, bytes([12, 0, 0, 0, 3, 0]) + struct.pack("<I", int(time.time())) + f"Dennis Mobile: ping {i}".encode()))
                    send(out(0x83))
            except OSError:
                return
    threading.Thread(target=chatter, daemon=True).start()
    while True:
        d = c.recv(4096)
        if not d:
            return
        buf += d
        while len(buf) >= 3:
            if buf[0] != ord("<"):
                buf = buf[1:]
                continue
            n = struct.unpack("<H", buf[1:3])[0]
            if len(buf) < 3 + n:
                break
            f, buf = buf[3:3 + n], buf[3 + n:]
            cmd = f[0]
            if cmd == 22:
                send(out(13, bytes([9, 50, 8]) + bytes(4) + b"20-Nov-2026\0" + name32("RaspberryPiMC")[:32] + bytes(8)
                         + b"v1.12.0-rpi".ljust(20, b"\0") + bytes([0, 1]) + (bytes([1]) if REACH else b"")))
            elif cmd == 1:
                send(out(5, bytes([1, 22, 22]) + SELF + struct.pack("<ii", 38680000, -121210000) + bytes([0, 0, 0, 0])
                         + struct.pack("<II", 909875, 62500) + bytes([9, 5]) + b"BLUFFS CARDPUTER ZERO PI"))
            elif cmd == 4:
                send(out(2, struct.pack("<I", len(CONTACTS))))
                for pub, typ, nm, hops, la, lo in CONTACTS:
                    send(contact(3, pub, typ, nm, hops, la, lo, NOW - 300))
                send(out(4, struct.pack("<I", NOW)))
            elif cmd == 31:
                idx = f[1]
                send(out(18, bytes([idx]) + CHANNELS.get(idx, bytes(48))))  # not there: an empty slot
            elif cmd == 32:
                print("set channel", f[1], f[2:34].rstrip(b"\0").decode(errors="replace") or "(emptied)", flush=True)
                CHANNELS[f[1]] = f[2:50].ljust(48, b"\0")
                send(out(0))
            elif cmd == 10:
                send(inbox.pop(0) if inbox else out(10))
            elif cmd == 56:
                t = f[1]
                if t == 0: send(out(24, bytes([0]) + struct.pack("<HIHB", 4000, 3600, 0, 0)))
                if t == 1: send(out(24, bytes([1]) + struct.pack("<hbbII", -104, -92 & 0xff if False else -92, 28, 42, 900)))
                if t == 2: send(out(24, bytes([2]) + struct.pack("<7I", 812, 77, 50, 27, 700, 112, 3)))
            elif cmd == 2:
                ack = random.getrandbits(32)
                send(out(6, bytes([1]) + struct.pack("<II", ack, 3000)))
                def confirm(a=ack):
                    time.sleep(1.5)
                    send(out(0x82, struct.pack("<II", a, 1500)))
                threading.Thread(target=confirm, daemon=True).start()
            elif cmd == 3:
                said = f[7:].decode(errors="replace")
                print("channel send:", f[2], said, flush=True)
                if TEAM and f[2] == 4 and said.startswith("^R ") and len(said.split()) == 2:
                    inbox.append(team("Ana", f"^A {said.split()[1]} MOVE 38.68920,-121.16240", 2))
                    inbox.append(team("Mara", f"^A {said.split()[1]} MOVE", 2))
                    send(out(0x83))
                send(out(0))
                if REACH and f[2] in CHANNELS:
                    def pass_on(frames=tuple(echoes(5, group_payload(CHANNELS[f[2]][32:48], f[3:7], f[7:])))):
                        for x in frames:
                            time.sleep(0.4)
                            send(x)
                    threading.Thread(target=pass_on, daemon=True).start()
            elif cmd == 7 and REACH:
                send(out(0))
                head, tail = SELF + struct.pack("<I", int(time.time())), bytes([0x81]) + NAME
                for x in echoes(4, head + KEY.sign(head + tail) + tail):
                    send(x)
            elif cmd == 36 and REACH:  # a trace: every hop's SNR, and the last one home
                sz = 1 << (f[9] & 3)
                n = len(f[10:]) // sz
                send(out(6, bytes([0]) + f[1:5] + struct.pack("<I", 4000)))
                send(out(0x89, bytes([0, n * sz, f[9]]) + f[1:9] + f[10:] + bytes((x & 0xff) for x in ([22, -31, 6, 17, -8, 30, 12, 4, 9, 3, 2, 1][:n + 1]))))
            elif cmd in (7, 8, 11, 12, 13, 61):
                print("cmd", cmd, f.hex(), flush=True)
                send(out(0))
            elif cmd == 30:
                pub = f[1:33]
                for p, typ, nm, hops, la, lo in CONTACTS:
                    if p == pub:
                        send(contact(3, p, typ, nm, hops, la, lo, int(time.time())))
                        break
                else:
                    send(out(1, bytes([2])))
            else:
                send(out(1, bytes([1])))

s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("127.0.0.1", PORT))
s.listen(4)
print("mock companion on", PORT, flush=True)
while True:
    c, _ = s.accept()
    threading.Thread(target=handle, args=(c,), daemon=True).start()
