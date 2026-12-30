#!/usr/bin/env python3
"""End-to-end test of the phone-app relay: Hoptics Zero (PC build) on a simulated Hoptics Radio, a second simulated
radio on the air, and a stand-in for the MeshCore app on the relay.

  ARCH=host bash zero/build.sh && ARCH=sim bash zero/radio/build.sh && python3 zero/radio/test/app_sync_e2e.py

Checks: the app reads every channel (one at a time and all at once) and a long contact list, messages heard while no app was connected reach
it once, a channel joined in the app shows on the Zero, an app that goes quiet doesn't stop the Zero's messages, a
web page's request never reaches the radio, and the alerts bot starts as soon as its channel is joined.
"""
import hashlib, os, signal, socket, struct, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
Z = os.path.dirname(os.path.dirname(HERE))
RADIO = os.environ.get("RADIO", os.path.join(Z, "radio/build-sim/hoptics-radio-sim"))
sys.argv = [sys.argv[0], RADIO]
sys.path.insert(0, HERE)
import sim_e2e as T
from sim_e2e import Client, Radio, app_start, check


def join(c, idx, name):
    b = name.encode()
    return c.ask(bytes([32, idx]) + b.ljust(32, b"\0") + hashlib.sha256(b).digest()[:16], {0, 1})


def say(c, idx, text):
    return c.ask(bytes([3, 0, idx]) + struct.pack("<I", int(time.time())) + text.encode(), {0, 1, 6})


def sync(c):
    """the app's fetch: asks until there are no more"""
    out = []
    for _ in range(300):
        f = c.ask(bytes([10]), {7, 8, 10, 16, 17})
        if f is None or f[0] == 10:
            return out, f is not None
        out.append(f)
    return out, False


def text(f):
    return f[11:].decode(errors="replace") if f[0] == 17 else ""


def main():
    w = tempfile.mkdtemp(prefix="hz_app_")
    for d in "abz":
        os.mkdir(os.path.join(w, d), 0o700)
    A = Radio("A", 15400, 16400, [16401], os.path.join(w, "a"))
    B = Radio("B", 15401, 16401, [16400], os.path.join(w, "b"))
    A.start(), B.start()
    log = open(os.path.join(w, "zero.log"), "wb")
    # a stand-in for the alerts helper (run as python3): the same alert every time
    os.mkdir(os.path.join(w, "bin"))
    with open(os.path.join(w, "bin/python3"), "w") as f:
        f.write("#!/bin/sh\nprintf 'ALERT\\tid1\\tWX Test Advisory\\n'\n")
    os.chmod(f.name, 0o755)
    env = dict(os.environ, PATH=os.path.join(w, "bin") + ":" + os.environ["PATH"])
    zero = subprocess.Popen([os.path.join(Z, "build-host/hoptics-zero"), "--radio", "cap=tcp:127.0.0.1:15400", "--app-port", "15402",
                             "--fb", os.path.join(w, "fb.raw"), "--size", "320x170", "--data", os.path.join(w, "z"), "--gps", "off",
                             "--alerts", "--alerts-channel", "#alert", "--alerts-at", "38.58,-121.49"],
                            env=env, stdin=subprocess.PIPE, stderr=log, stdout=log)
    try:
        b = Client(15401)
        app_start(b)
        b.ask(bytes([8]) + b"Bravo", {0, 1})
        join(b, 1, "#one"), join(b, 2, "#late")
        time.sleep(5)  # the Zero has read its radio
        a = Client(15402)
        check(a.ask(bytes([22, 3]), {13}) is not None and app_start(a) is not None, "the app connects")
        check(join(a, 1, "#one") == b"\0", "the app joins #one")
        a.close()
        time.sleep(1)
        for i in range(3):
            say(b, 1, "while away %d" % i)
            time.sleep(1.5)
        a = Client(15402)
        a.ask(bytes([22, 3]), {13}), app_start(a)
        names = [a.ask(bytes([31, i]), {18, 1}) for i in range(40)]
        got = [f[2:34].rstrip(b"\0").split(b"\0")[0].decode() for f in names if f and f[0] == 18]
        check(len(got) == 40 and got[:2] == ["Public", "#one"], "the app reads every channel, one at a time")
        t = time.time()
        for i in range(40):
            a.send(bytes([31, i]))
        fs, end = [], time.time() + 6
        while time.time() < end and len(fs) < 40:
            fs += [f for f in a.frames(0.1) if f[0] == 18]
        check([f[1] for f in fs] == list(range(40)), "and all at once: %d of 40 (%.1f s)" % (len(fs), time.time() - t))
        msgs, ended = sync(a)
        seen = [text(f) for f in msgs]
        check(ended and [s for s in seen if "while away" in s] == ["Bravo: while away %d" % i for i in range(3)], "messages from while the app was away: %s" % seen)
        a.pushes.clear()
        say(b, 1, "live one")
        check(a.wait_push(0x83) is not None, "a new message is announced to the app")
        check([text(f) for f in sync(a)[0]] == ["Bravo: live one"], "and fetched, once")
        # a channel joined in the app, then a message on it; the Zero's Chats page is drawn
        check(join(a, 2, "#late") == b"\0", "the app joins #late")
        say(b, 2, "on the new channel")
        time.sleep(3)
        zero.stdin.write(b"5p"), zero.stdin.flush()
        # the app stays connected but asks for nothing (a phone asleep): the Zero still gets its messages
        say(b, 1, "phone asleep")
        time.sleep(3)
        zero.stdin.write(b"p"), zero.stdin.flush()
        time.sleep(1)
        check([text(f) for f in sync(a)[0]] == ["Bravo: on the new channel", "Bravo: phone asleep"], "which the app gets when it asks again")
        check(sync(a) == ([], True), "nothing comes twice")
        # a web page posting to the relay, a radio command (a new name) in its body: dropped, and the app stays connected
        cmd = bytes([8]) + b"Hacked"
        web = socket.create_connection(("127.0.0.1", 15402), 5)
        web.sendall(b"POST / HTTP/1.1\r\nHost: 127.0.0.1:15402\r\nContent-Type: text/plain\r\n\r\n<" + struct.pack("<H", len(cmd)) + cmd)
        web.settimeout(5)
        try:
            shut = web.recv(64) == b""
        except ConnectionResetError:
            shut = True
        except socket.timeout:
            shut = False
        web.close()
        me = app_start(a)
        check(shut and me is not None and b"Hacked" not in me, "a web page's request is dropped, and the app stays connected")
        a.close()
        zero.stdin.write(b"p"), zero.stdin.flush()  # #one has something unread...
        time.sleep(1)
        a = Client(15402)
        a.ask(bytes([22, 3]), {13}), app_start(a)
        check(say(a, 1, "answered on the phone") is not None, "the app answers on #one")
        time.sleep(2)
        zero.stdin.write(b"p"), zero.stdin.flush()  # ...and now it hasn't
        time.sleep(1)
        a.close()
        # an older app (before protocol 3): the older frames, while the Zero goes on reading the new ones
        time.sleep(1)
        say(b, 1, "for the old app")
        time.sleep(3)
        a = Client(15402)
        a.ask(bytes([22, 1]), {13}), app_start(a)
        old = sync(a)[0]
        check(len(old) == 1 and old[0][0] == 8 and old[0][1] == 1 and old[0][8:] == b"Bravo: for the old app", "an older app gets the older frames")
        say(b, 1, "after the old app")
        time.sleep(3)
        # a channel left in the app: its chat goes from the Zero, so no badge is left behind
        check(a.ask(bytes([32, 2]) + bytes(48), {0, 1}) == b"\0", "the app leaves #late")
        time.sleep(2)
        zero.stdin.write(b"p"), zero.stdin.flush()
        time.sleep(1)
        said = lambda: open(log.name, "rb").read().count(b"alerts: posted to #alert: WX Test Advisory")
        check(said() == 0, "no alert is posted before its channel is joined")
        check(join(a, 3, "#alert") == b"\0", "the app joins #alert")
        time.sleep(5)
        check(said() == 1, "the alerts start as soon as it is, not minutes later, and one is posted once")
        # a long contact list from a radio that takes its time: every one of them, and the end, reach the app
        for i in range(240):
            a.ask(bytes([9]) + hashlib.sha256(b"c%d" % i).digest() + bytes([1, 0, 0]) + bytes(64) + (b"Contact %d" % i).ljust(32, b"\0") + struct.pack("<I", 1), {0, 1})
        time.sleep(1)
        t = time.time()
        a.send(bytes([4]))
        fs, pauses = [], 0
        while time.time() < t + 30 and not any(f[0] == 4 for f in fs):
            fs += a.frames(0.02)
            if pauses < 4:
                A.proc.send_signal(signal.SIGSTOP)
                time.sleep(1.5)
                A.proc.send_signal(signal.SIGCONT)
                pauses += 1
        n = len({f[1:33] for f in fs if f[0] == 3})
        check(n >= 240 and any(f[0] == 4 for f in fs) and pauses >= 3, "the app gets a long contact list whole: %d, %.1f s with %d pauses" % (n, time.time() - t, pauses))
        t = time.time()
        a.send(bytes([4]))
        fs = []
        while time.time() < t + 10 and not any(f[0] == 4 for f in fs):
            fs += a.frames(0.05)
        check(time.time() - t < 3, "and quickly: %.1f s" % (time.time() - t))
        check(a.ask(bytes([5]), {9}) is not None, "and the next answer is the right one")
        a.close()
        b.close()
        check(zero.poll() is None, "Hoptics Zero is still running")
    finally:
        zero.terminate()
        zero.wait(10)
        A.stop(), B.stop()
    chats = b"".join(open(os.path.join(r, f), "rb").read() for r, _, fs in os.walk(os.path.join(w, "z")) for f in fs if not f.endswith(".jsonl"))
    check(b"phone asleep" in chats and b"after the old app" in chats, "the Zero kept every message, whatever the app was doing")
    check(b"on the new channel" not in chats, "and nothing of the channel that was left")
    print("work in", w)
    print("app sync: %s" % ("ok" if not T.fails else "%d FAILED" % T.fails))
    return 1 if T.fails else 0


if __name__ == "__main__":
    sys.exit(main())
