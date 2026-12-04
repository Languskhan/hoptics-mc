#!/usr/bin/env python3
"""A stand-in Meshtastic node on its TCP API (like port 4403) for testing Hoptics Zero.  mock_meshtastic.py [port]"""
import socket, struct, sys, threading, time
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 4499
def vint(v):
    o = b""
    while v >= 0x80: o += bytes([(v & 0x7f) | 0x80]); v >>= 7
    return o + bytes([v])
def tag(f, wt): return vint(f << 3 | wt)
def ln(f, b): return tag(f, 2) + vint(len(b)) + b
def fx32(f, v): return tag(f, 5) + struct.pack("<I", v & 0xffffffff)
def vf(f, v): return tag(f, 0) + vint(v & 0xffffffffffffffff)
def frame(pb): return b"\x94\xc3" + struct.pack(">H", len(pb)) + pb
ME, NODES = 0x0badf00d, {0x11111111: ("Roof Node", "ROOF"), 0x22222222: ("Dave V4-R8", "DJ")}
def nodeinfo(num, l, s): return ln(4, vf(1, num) + ln(2, ln(1, b"!%08x" % num) + ln(2, l.encode()) + ln(3, s.encode())))
def packet(frm, to, port, payload, snr=6.25, rssi=-97, hs=3, hl=1):
    data = vf(1, port) + ln(2, payload)
    return ln(2, fx32(1, frm) + fx32(2, to) + ln(4, data) + fx32(6, int(time.time()) & 0xffff) + fx32(8, struct.unpack("<I", struct.pack("<f", snr))[0])
              + vf(9, hl) + vf(12, rssi) + vf(15, hs))
def handle(c):
    buf = b""; started = False
    def chatter():
        i = 0
        while True:
            time.sleep(2); i += 1
            try:
                c.sendall(b"[debug text the radio prints between frames]\r\n")
                c.sendall(frame(packet(0x22222222, 0xffffffff, 1, f"MT ping {i} from Dave".encode())))
                pos = fx32(1, 386700000) + fx32(2, -1211700000 & 0xffffffff)
                c.sendall(frame(packet(0x11111111, 0xffffffff, 3, pos, snr=-3.5, rssi=-110, hs=0, hl=3)))
            except OSError:
                return
    while True:
        d = c.recv(4096)
        if not d: return
        buf += d
        while True:
            j = buf.find(b"\x94\xc3")
            if j < 0 or len(buf) < j + 4: break
            n = struct.unpack(">H", buf[j + 2:j + 4])[0]
            if len(buf) < j + 4 + n: break
            pb, buf = buf[j + 4:j + 4 + n], buf[j + 4 + n:]
            if pb[:1] == tag(3, 0) and not started:
                started = True
                c.sendall(frame(ln(3, vf(1, ME))))
                for num, (l, s) in NODES.items(): c.sendall(frame(nodeinfo(num, l, s)))
                c.sendall(frame(vf(7, 1)))
                threading.Thread(target=chatter, daemon=True).start()
            elif pb[:1] == tag(1, 2):
                print("text sent:", pb, flush=True)
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", PORT)); s.listen(2)
print("mock meshtastic on", PORT, flush=True)
while True:
    c, _ = s.accept(); threading.Thread(target=handle, args=(c,), daemon=True).start()
