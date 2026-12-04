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
ME = 0x0badf00d
NODES = {0x11111111: ("Roof Node", "ROOF", 2, 386900000, -1211700000), 0x22222222: ("Dave V4-R8", "DJ", 0, 386200000, -1213000000)}
def nodeinfo(num, l, s, role, la, lo):
    pos = fx32(1, la & 0xffffffff) + fx32(2, lo & 0xffffffff)
    return ln(4, vf(1, num) + ln(2, ln(1, b"!%08x" % num) + ln(2, l.encode()) + ln(3, s.encode()) + vf(7, role)) + ln(3, pos)
              + fx32(5, int(time.time()) - 120) + vf(9, 1))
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
                f32 = lambda f, v: tag(f, 5) + struct.pack("<f", v)
                dev = vf(1, 87) + f32(2, 4.05) + f32(3, 18.4) + f32(4, 2.1) + vf(5, 7200 + i)
                loc = vf(1, 7200 + i) + f32(2, 18.4) + f32(3, 2.1) + vf(4, 120 + i) + vf(5, 3400 + 10 * i) + vf(6, 12) + vf(7, 31) + vf(8, 214) + vf(9, 640) + vf(10, 88) + vf(15, -101 & 0xffffffffffffffff)
                c.sendall(frame(packet(ME, 0xffffffff, 67, ln(2, dev) if i % 2 else ln(6, loc))))
                if i == 2:
                    c.sendall(frame(packet(0x22222222, ME, 1, b"DM to the Zero from Dave")))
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
                for num, v in NODES.items(): c.sendall(frame(nodeinfo(num, *v)))
                c.sendall(frame(vf(7, 1)))
                threading.Thread(target=chatter, daemon=True).start()
            elif pb[:1] == tag(1, 2):
                print("text sent:", pb, flush=True)
                # a DM with want_ack (field 10): answer with ROUTING_APP naming its id (field 6), error_reason none
                k = pb.find(bytes([0x35]))  # MeshPacket.id = 6, fixed32 tag
                if b"\x50\x01" in pb and k > 0:
                    pid = struct.unpack("<I", pb[k + 1:k + 5])[0]
                    data = vf(1, 5) + ln(2, b"") + fx32(6, pid)
                    ack = ln(2, fx32(1, 0x22222222) + fx32(2, ME) + ln(4, data))
                    threading.Timer(1.0, lambda: c.sendall(frame(ack))).start()
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", PORT)); s.listen(2)
print("mock meshtastic on", PORT, flush=True)
while True:
    c, _ = s.accept(); threading.Thread(target=handle, args=(c,), daemon=True).start()
