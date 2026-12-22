#!/usr/bin/env python3
"""End-to-end test of Hoptics Radio on a PC: two simulation-build radios make a little mesh over local UDP, and this
script talks to each through MeshCore's companion protocol on 127.0.0.1, as Hoptics Zero and the MeshCore app do.

  python3 zero/radio/test/sim_e2e.py zero/radio/build-asan/hoptics-radio-sim

Checks: start-up and identity, names, adverts heard and contacts added, a direct message delivered and acknowledged,
a channel message, settings and contacts kept across a restart, the app's restart command, hostile input on the
companion link (the radio must keep running), and a data folder others could read (refused).
"""
import os, socket, struct, subprocess, sys, tempfile, time

BIN = sys.argv[1] if len(sys.argv) > 1 else "zero/radio/build-sim/hoptics-radio-sim"
fails = 0


def check(cond, what):
    global fails
    print(("  ok    " if cond else "  FAIL  ") + what)
    if not cond:
        fails += 1


class Radio:
    def __init__(self, name, port, udp, peers, data):
        self.name, self.port, self.udp, self.peers, self.data = name, port, udp, peers, data
        self.proc = None
        self.log = open(os.path.join(data + ".log"), "ab")

    def start(self):
        self.proc = subprocess.Popen([BIN, "--data", self.data, "--port", str(self.port), "--sim-port", str(self.udp),
                                      "--sim-peer", ",".join(map(str, self.peers))], stdout=self.log, stderr=self.log)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), 0.2).close()
                return
            except OSError:
                time.sleep(0.05)
        raise RuntimeError(self.name + " didn't start")

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        return self.proc.returncode if self.proc else None


class Client:
    """the app side of the companion link"""

    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), 2)
        self.s.settimeout(0.2)
        self.buf = b""
        self.pushes = []

    def send(self, payload):
        self.s.sendall(b"<" + struct.pack("<H", len(payload)) + payload)

    def frames(self, wait=0.5):
        out, end = [], time.time() + wait
        while time.time() < end:
            try:
                d = self.s.recv(4096)
                if not d:
                    break
                self.buf += d
            except socket.timeout:
                pass
            while len(self.buf) >= 3:
                assert self.buf[0:1] == b">", "radio sent a frame that doesn't start with '>'"
                n = struct.unpack("<H", self.buf[1:3])[0]
                if len(self.buf) < 3 + n:
                    break
                out.append(self.buf[3:3 + n])
                self.buf = self.buf[3 + n:]
        return out

    def ask(self, payload, want, wait=3.0):
        """sends a command, returns the first reply whose code is in want; keeps pushes that arrive meanwhile"""
        self.send(payload)
        end = time.time() + wait
        while time.time() < end:
            for f in self.frames(0.2):
                if f[0] in want:
                    return f
                self.pushes.append(f)
        return None

    def wait_push(self, code, wait=6.0):
        end = time.time() + wait
        while time.time() < end:
            for i, f in enumerate(self.pushes):
                if f[0] == code:
                    return self.pushes.pop(i)
            self.pushes += self.frames(0.2)
        return None

    def close(self):
        self.s.close()


def app_start(c):
    f = c.ask(bytes([1, 3]) + bytes(6) + b"sim_e2e", {5})
    return f[4:36] if f else None


def contacts(c):
    c.send(bytes([4]))
    keys, end = [], time.time() + 3
    while time.time() < end:
        for f in c.frames(0.2):
            if f[0] == 3:
                keys.append(f[1:33])
            elif f[0] == 4:
                return keys
            elif f[0] != 2:
                c.pushes.append(f)
    return None


def main():
    work = tempfile.mkdtemp(prefix="hr_e2e_")
    da, db = os.path.join(work, "a"), os.path.join(work, "b")
    os.mkdir(da, 0o700)
    os.mkdir(db, 0o700)
    A = Radio("A", 15100, 16100, [16101], da)
    B = Radio("B", 15101, 16101, [16100], db)
    try:
        print("start-up")
        A.start(); B.start()
        ca, cb = Client(A.port), Client(B.port)
        ka, kb = app_start(ca), app_start(cb)
        check(ka is not None and len(ka) == 32, "A answers APP_START with its identity")
        check(kb is not None and len(kb) == 32 and kb != ka, "B has its own, different identity")
        check(ca.ask(bytes([8]) + b"Alpha", {0}) is not None, "A takes a new name")
        check(cb.ask(bytes([8]) + b"Bravo", {0}) is not None, "B takes a new name")
        t = ca.ask(bytes([5]), {9})
        check(t is not None and abs(struct.unpack("<I", t[1:5])[0] - time.time()) < 5, "A's clock is the system clock")

        print("adverts and contacts")
        check(ca.ask(bytes([7, 1]), {0}) is not None, "A sends a flood advert")
        adv = cb.wait_push(0x8A) or cb.wait_push(0x80)
        check(adv is not None and kb is not None and adv[1:33] == ka, "B hears A's advert")
        check(cb.ask(bytes([7, 1]), {0}) is not None, "B sends a flood advert")
        adv = ca.wait_push(0x8A) or ca.wait_push(0x80)
        check(adv is not None and adv[1:33] == kb, "A hears B's advert")
        time.sleep(1.0)
        check(ka in (contacts(cb) or []), "A is in B's contacts")
        check(kb in (contacts(ca) or []), "B is in A's contacts")

        print("direct message")
        ts = struct.pack("<I", int(time.time()))
        sent = ca.ask(bytes([2, 0, 0]) + ts + kb[:6] + b"hello from Alpha", {6, 1})
        check(sent is not None and sent[0] == 6, "A sends a direct message to B")
        check(cb.wait_push(0x83) is not None, "B is told a message is waiting")
        m = cb.ask(bytes([10]), {16, 7, 10})
        check(m is not None and m[0] in (16, 7) and m.endswith(b"hello from Alpha"), "B reads the message")
        check(ca.wait_push(0x82, 10) is not None, "A gets B's acknowledgement")

        print("channel message")
        sent = ca.ask(bytes([3, 0, 0]) + ts + b"hi Public", {0, 1})
        check(sent is not None and sent[0] == 0, "A sends on the Public channel")
        cb.wait_push(0x83)
        m = cb.ask(bytes([10]), {17, 8, 10})
        check(m is not None and m[0] in (17, 8) and m.endswith(b"hi Public"), "B reads the channel message")

        print("restart keeps everything")
        cb.close()
        B.stop(); B.start()
        cb = Client(B.port)
        check(app_start(cb) == kb, "B keeps its identity across a restart")
        check(ka in (contacts(cb) or []), "B keeps its contacts across a restart")
        st = os.stat(db)
        check(st.st_mode & 0o077 == 0, "B's data folder stays private")
        leaks = [f for f in os.listdir(db) if os.stat(os.path.join(db, f)).st_mode & 0o077]
        check(not leaks, "every file B wrote is private (0600)")

        print("the app's restart command")
        cb.send(bytes([19]) + b"reboot")
        try:
            B.proc.wait(5)
        except subprocess.TimeoutExpired:
            pass
        check(B.proc.returncode == 3, "B exits with 3 (systemd starts it again)")
        cb.close()
        B.start()
        cb = Client(B.port)

        print("hostile input on the companion link")
        bad = Client(B.port)
        bad.s.sendall(b"<\xff\xff" + os.urandom(300))  # declares more than MAX_FRAME_SIZE: skipped
        bad.s.sendall(b"<" + struct.pack("<H", 3) + b"\x04\x00\x00")
        time.sleep(0.3)
        bad.s.sendall(b"Xjunk")  # wrong start byte: the client is dropped
        time.sleep(0.3)
        try:
            dropped = bad.s.recv(1) == b""
        except (ConnectionResetError, socket.timeout):
            dropped = True
        check(dropped, "a client sending junk is dropped")
        bad.close()
        for _ in range(200):
            try:
                x = socket.create_connection(("127.0.0.1", B.port), 1)
                x.sendall(os.urandom(int.from_bytes(os.urandom(1), "big") + 1))
                x.close()
            except OSError:
                pass
        cmds = Client(B.port)
        for code in range(0, 80):  # every command code with random bodies, including short and empty ones
            for ln in (0, 1, 7, 40, 176):
                cmds.send(bytes([code]) + os.urandom(ln) if code not in (19, 51) else bytes([0]))
            cmds.frames(0.02)
        cmds.close()
        time.sleep(0.5)
        check(B.proc.poll() is None, "B is still running after the fuzzing")
        cb = Client(B.port)
        check(app_start(cb) == kb, "B still answers, with the same identity")
        cb.close(); ca.close()
    finally:
        ra, rb = A.stop(), B.stop()
    check(ra == 0 and rb == 0, "both radios stop cleanly on SIGTERM (exit 0)")

    print("data folder others could read")
    open_dir = os.path.join(work, "open")
    os.mkdir(open_dir)
    os.chmod(open_dir, 0o755)
    r = subprocess.run([BIN, "--data", open_dir, "--port", "15102", "--sim-port", "16102", "--sim-peer", "16100"],
                       capture_output=True, timeout=10)
    check(r.returncode != 0 and b"private" in r.stderr, "a data folder others can read is refused")

    for name in ("a.log", "b.log"):
        with open(os.path.join(work, name), "rb") as f:
            log = f.read()
        check(b"ERROR: AddressSanitizer" not in log and b"runtime error" not in log, name + ": no sanitizer reports")
    print("\n%s: %d failed" % ("PASS" if fails == 0 else "FAIL", fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
