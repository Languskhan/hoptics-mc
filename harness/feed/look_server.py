# A stand-in CoreScope for Reach's lookups. The feed (if asked for) opens first and must step aside for the lookup.
import base64, hashlib, json, socket, sys, time
mode, feed = sys.argv[1], sys.argv[2] == "feed"
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", 8765)); s.listen(4); s.settimeout(6)
def accept():
    c, _ = s.accept(); c.settimeout(6); r = b""
    while b"\r\n\r\n" not in r: r += c.recv(1024)
    print("REQUEST:", r.decode().split("\r\n")[0]); return c, r
if feed:
    c, r = accept()
    key = [l.split(": ")[1] for l in r.decode().split("\r\n") if l.lower().startswith("sec-websocket-key")][0]
    acc = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC11B87").encode()).digest()).decode()
    c.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
    assert c.recv(10) == b"", "the feed's connection must close first"
    print("FEED STEPPED ASIDE")
body = json.dumps({"traces": [{"observer": "ab" * 32, "n": i, "x": "y" * 90} for i in range(300)]}).encode()
h = 0
for b in body: h = (h * 31 + b) & 0xffffffff
print("SUM %x LEN %d" % (h, len(body)))
c, r = accept()
assert b"Upgrade" not in r and b"/api/traces/8f31c02a77de41b9 HTTP" in r
L = b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n"
if mode in ("chunked", "keepchunk"):
    c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
    for i in range(0, len(body), 1777): c.sendall(b"%x\r\n" % len(body[i:i + 1777]) + body[i:i + 1777] + b"\r\n")
    c.sendall(b"0\r\n\r\n")
elif mode == "close": c.sendall(b"HTTP/1.1 200 OK\r\n\r\n" + body)
elif mode == "cut": c.sendall(L % len(body) + body[:5000])
elif mode == "cutchunk": c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffff\r\nabc")
elif mode == "badchunk": c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffff\r\nabc")
elif mode == "huge": c.sendall(L % 99999999 + body)
elif mode == "hugechunk":
    c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
    try:
        for i in range(40): c.sendall(b"4000\r\n" + b"x" * 0x4000 + b"\r\n")
    except OSError: pass
elif mode == "404": c.sendall(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n")
elif mode == "busy": c.sendall(b"HTTP/1.1 503 Busy\r\nContent-Length: 0\r\n\r\n")
elif mode == "downgrade": c.sendall(b"HTTP/1.1 301 Moved\r\nLocation: http://127.0.0.1:8765/api/x\r\n\r\n")
else: c.sendall(L % len(body) + body)
if mode in ("keep", "keepchunk"):   # the second must come on the same connection
    r = b""
    while b"\r\n\r\n" not in r: r += c.recv(1024) or sys.exit("Error: it closed the connection")
    print("KEPT:", r.decode().split("\r\n")[0])
else:
    time.sleep(0.2); c.close()
    c, r = accept()
assert b"/api/observers HTTP" in r; c.sendall(L % 16 + b'{"observers":[]}'); time.sleep(0.2); c.close()
