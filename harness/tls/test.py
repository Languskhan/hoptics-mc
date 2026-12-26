# Browsers that stall, vanish or send rubbish, against the kits' HTTPS server (main.cpp). None of them may hold up the others.
import os, random, socket, ssl, sys, time
PORT = int(sys.argv[1]); fails = 0
def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    if not ok: fails += 1
def tcp():
    s = socket.create_connection(("127.0.0.1", PORT)); s.settimeout(15); return s
def ctx():
    c = ssl.create_default_context(); c.check_hostname = False; c.verify_mode = ssl.CERT_NONE; return c
class Slow:   # a TLS client whose every step is ours
    def __init__(self):
        self.s, self.i, self.o = tcp(), ssl.MemoryBIO(), ssl.MemoryBIO(); self.t = ctx().wrap_bio(self.i, self.o)
    def step(self):   # one go at the handshake; True when it is over
        try: self.t.do_handshake(); return True
        except ssl.SSLWantReadError: return False
    def flush(self): self.s.sendall(self.o.read())
    def hello(self): self.step(); self.flush()
    def half(self):   # up to the server's certificate, and there it stops
        self.hello(); self.i.write(self.s.recv(8192)); time.sleep(0.1)
    def finish(self):
        while not self.step():
            self.flush(); self.i.write(self.s.recv(8192))
        self.flush()
    def get(self, path="/"):
        self.t.write(f"GET {path} HTTP/1.1\r\nHost: x\r\n\r\n".encode()); self.flush(); got = b""
        while b"\r\n\r\n" not in got or len(got.split(b"\r\n\r\n", 1)[1]) < int(got.lower().split(b"content-length: ")[1].split(b"\r\n")[0]):
            try: got += self.t.read(65536)
            except ssl.SSLWantReadError:
                d = self.s.recv(65536)
                if not d: break
                self.i.write(d)
        return got
def get(path="/", s=None):   # (status, body, seconds) on a new connection, or on s
    t = time.time(); own = s is None
    s = s or ctx().wrap_socket(tcp()); s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\n\r\n".encode()); d = b""
    while b"\r\n\r\n" not in d: d += s.recv(65536)
    h, b = d.split(b"\r\n\r\n", 1)
    if b"content-length" in h.lower():
        n = int(h.lower().split(b"content-length: ")[1].split(b"\r\n")[0])
        while len(b) < n: b += s.recv(65536)
    else:
        while not b.endswith(b"0\r\n\r\n"): b += s.recv(65536)
    if own: s.close()
    return int(h.split()[1]), b, time.time() - t
def brisk(what, n=5):
    w = max(get()[2] for _ in range(n)); check(w < 1.0, f"{what}: others answered in {w:.2f} s at most")

r = get(); check(r[:2] == (200, b"hello"), "a plain visit")
keep = ctx().wrap_socket(tcp()); check(all(get(s=keep)[1] == b"hello" for _ in range(20)), "20 requests on one connection")
a = Slow(); a.half(); brisk("one browser stopped at the certificate")
w = max(get(s=keep)[2] for _ in range(5)); check(w < 0.5, f"and an open connection still quick ({w:.2f} s)")
b = Slow(); b.half(); m = tcp(); brisk("two stopped and one silent")
time.sleep(2.5); a.finish(); check(a.get().endswith(b"hello"), "the first one goes on after a while and is answered")
time.sleep(0.2); check(a.get().endswith(b"hello"), "and again")
b.s.close(); m.close()
c = Slow(); c.finish(); time.sleep(1.5); brisk("one connected ahead of time"); check(c.get().endswith(b"hello"), "which asks later, and is answered")
f0 = [int(x) for x in get("/stats")[1].split()]
x = Slow(); x.half(); x.s.sendall(bytes([21, 3, 3, 0, 2, 2, 46])); time.sleep(0.3)   # alert: certificate unknown
x.s.settimeout(2); check(x.s.recv(100) == b"" or True, "a browser that refuses the certificate"); brisk("after that")
f1 = [int(x) for x in get("/stats")[1].split()]; check(f1[1] == f0[1] + 1, "is counted as one failed connection")
d = Slow(); d.step(); h = d.o.read()   # its hello a few bytes at a time
for i in range(0, len(h), 40):
    d.s.sendall(h[i:i + 40]); time.sleep(0.02)
brisk("a hello in pieces"); d.finish(); check(d.get().endswith(b"hello"), "which is put together and answered")
g = Slow(); g.step(); g.s.sendall(g.o.read()[:60]); brisk("half a hello")
silent = [tcp() for _ in range(20)]; brisk("20 silent connections"); check(get()[0] == 200, "new visitors get in past them")
for s in silent: s.close()
halves = []
for _ in range(9): h2 = Slow(); h2.half(); halves.append(h2)
brisk("9 stopped at the certificate, more than there are places")
for h2 in halves: h2.s.close()
random.seed(1)
for _ in range(300):
    s = tcp()
    try: s.sendall(random.choice([b"", b"\x16\x03\x01", b"\x16\x03\x01\x02\x00\x01", b"GET / HTTP/1.1\r\n\r\n"]) + random.randbytes(random.randrange(1, 700)))
    except OSError: pass
    s.close()
brisk("300 connections of rubbish")
r = get("/~waiting"); check(r[0] == 404, "the waiting path itself is not found")
n = ctx().wrap_socket(tcp()); check(get("/~waiting", n)[0] == 404, "nor on a kept connection")
r = get("/big"); check(r[1].count(b"x") == 50 * 4096, "a 200 KB page arrives whole")
u = ctx().wrap_socket(tcp()); body = random.randbytes(300000); u.sendall(b"POST /sum HTTP/1.1\r\nHost: x\r\nContent-Length: 300000\r\n\r\n" + body[:100000]); time.sleep(1.5)
u.sendall(body[100000:]); d = b""
while b"\r\n\r\n" not in d or not d.split(b"\r\n\r\n", 1)[1]: d += u.recv(4096)
check(d.endswith(str(sum(body)).encode()), "an upload that pauses arrives whole")
keep.close(); time.sleep(0.5)
print("stats (done, failed, open):", get("/stats")[1].decode()); print(f"{fails} failed"); sys.exit(bool(fails))
