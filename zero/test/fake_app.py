#!/usr/bin/env python3
"""Acts like the MeshCore phone app on Hoptics Zero's relay port: checks that its commands get their own answers."""
import socket, struct, sys, time
port = int(sys.argv[1])
s = socket.create_connection(("127.0.0.1", port), timeout=5)
def cmd(b): s.sendall(b"<" + struct.pack("<H", len(b)) + b)
buf = b""
def frames(wait):
    global buf
    end = time.time() + wait; out = []
    s.settimeout(0.2)
    while time.time() < end:
        try:
            d = s.recv(4096)
            if not d: break
            buf += d
        except socket.timeout:
            pass
        while len(buf) >= 3 and buf[0] == ord(">"):
            n = struct.unpack("<H", buf[1:3])[0]
            if len(buf) < 3 + n: break
            out.append(buf[3:3 + n]); buf = buf[3 + n:]
    return out
cmd(bytes([22, 3])); cmd(bytes([1, 3]) + bytes(6) + b"FakeApp"); cmd(bytes([4])); cmd(bytes([23]))
fs = frames(4)
codes = [f[0] for f in fs]
print("codes:", codes)
ans = [c for c in codes if c < 0x80]
ok = ans[:2] == [13, 5] and 2 in ans and ans.count(3) == 4 and 4 in ans and ans[-1] == 1 and 0x88 in codes
print("relay ok" if ok else "RELAY FAIL"); sys.exit(0 if ok else 1)
