#!/usr/bin/env python3
"""Runs gx-ui in a small terminal that understands kitty graphics, and checks what it would show."""
import base64, fcntl, mmap, os, pty, re, select, signal, struct, subprocess, sys, tempfile, termios, time, zlib
import _posixshmem

AX = os.path.abspath(sys.argv[1])
HELLO, KEYS, GLOBE = (os.path.abspath(p) for p in sys.argv[2:5])
FEED = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "quakes.csv")
COLS, ROWS, CW, CH = 80, 24, 10, 20
failures = 0


def check(ok, name, detail=""):
    global failures
    print(("ok    " if ok else "FAIL  ") + name + ("" if ok or not detail else f": {detail}"))
    failures += not ok


class Terminal:
    def __init__(self, shm=True, graphics=True, args=(), cols=COLS, rows=ROWS, early=b"", app=None, keyboard=False, broken_shm=False, env=()):
        self.shm, self.graphics, self.early, self.keyboard, self.broken_shm = shm, graphics, early, keyboard, broken_shm
        self.buf, self.raw, self.images, self.pending = b"", b"", {}, None
        self.cursor, self.alt, self.names, self.errors, self.kinds, self.clip = (1, 1), False, [], [], set(), None
        self.home = tempfile.TemporaryDirectory()
        cwd = os.path.join(self.home.name, "Desktop/x/ax")
        os.makedirs(cwd)
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            for k in ("TMUX", "STY", "AXTUI_FONT", "NO_MOTION", "AXTUI_SHM", "AXTUI_LOG", "SSH_CONNECTION", "SSH_CLIENT", "SSH_TTY"):
                os.environ.pop(k, None)
            os.environ["HOME"] = os.path.realpath(self.home.name)
            os.environ.update(dict(env))
            os.chdir(cwd)
            time.sleep(0.1)  # until the size is set
            os.execv(app or AX, [app or AX, *args])
        self.before = termios.tcgetattr(self.fd)
        self.resize(cols, rows)

    def resize(self, cols, rows):
        self.cols, self.rows = cols, rows
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, cols * CW, rows * CH))

    def send(self, s):
        os.write(self.fd, s if isinstance(s, bytes) else s.encode())

    def pump(self, seconds, until=None):
        """Returns how many bytes arrived."""
        end, got = time.time() + seconds, 0
        while (left := end - time.time()) > 0:
            if until and until():
                break
            if not select.select([self.fd], [], [], min(left, 0.05))[0]:
                continue
            try:
                data = os.read(self.fd, 1 << 16)
            except OSError:
                break
            if not data:
                break
            got += len(data)
            self.raw += data
            self.buf += data
            self.parse()
        return got

    def parse(self):
        while self.buf:
            if self.buf[:1] != b"\x1b":
                i = self.buf.find(b"\x1b")
                self.buf = b"" if i < 0 else self.buf[i:]
                continue
            if len(self.buf) < 2:
                return
            if self.buf[1:2] in (b"_", b"]"):
                i = self.buf.find(b"\x1b\\")
                if i < 0:
                    return
                body, self.buf = self.buf[2:i], self.buf[i + 2:]
                if body[:1] == b"G":
                    self.graphic(body[1:])
                elif body.startswith(b"11;?"):
                    self.send("\x1b]11;rgb:0b0b/0b0b/0b0b\x1b\\")
                elif body.startswith(b"52;c;"):
                    self.clip = base64.b64decode(body[5:]).decode()
            else:
                m = re.match(rb"\x1b\[([0-9;?<>]*)([$]?[A-Za-z])", self.buf)
                if not m:
                    if len(self.buf) > 64:
                        self.errors.append(self.buf[:64])
                        self.buf = self.buf[2:]
                        continue
                    return
                self.buf = self.buf[m.end():]
                self.csi(m[1].decode(), m[2].decode())

    def csi(self, args, final):
        if final == "H":
            y, _, x = args.partition(";")
            self.cursor = (int(x or 1), int(y or 1))
        elif final == "c":
            self.send(self.early + b"\x1b[?62;4c")
        elif final == "u" and args == "?" and self.keyboard:
            self.send("\x1b[?0u")
        elif final == "t" and args == "16":
            self.send(f"\x1b[6;{CH};{CW}t")
        elif final == "$p":
            self.send(f"{chr(27)}[{args};2$y")
        elif args == "?1049":
            self.alt = final == "h"

    def read_shm(self, name, size):
        try:
            fd = _posixshmem.shm_open(name, os.O_RDONLY, 0o600)
        except OSError as e:
            return self.errors.append(f"{name}: {e}")
        with mmap.mmap(fd, size, prot=mmap.PROT_READ) as m:
            data = bytes(m[:size])
        os.close(fd)
        _posixshmem.shm_unlink(name)
        self.names.append(name)
        return data

    def graphic(self, body):
        head, _, data = body.partition(b";")
        a = dict(kv.split("=") for kv in head.decode().split(",") if kv)
        if a.get("a") == "q":
            shared = a["t"] == "s"
            if shared:
                try:
                    _posixshmem.shm_unlink(base64.b64decode(data).decode())
                except OSError:
                    pass
            if self.graphics:
                ok = self.shm or not shared
                self.send(f"\x1b_Gi={a['i']};{'OK' if ok else 'EBADF:no'}\x1b\\")
            return
        if a.get("a") == "d":
            if a.get("d") == "A":
                self.images.clear()
            elif a.get("d") == "I":
                self.images.pop(int(a["i"]), None)
            return
        if len(data) > 4096:
            self.errors.append("a chunk is too long")
        if self.pending:
            first, at, sofar = self.pending
            self.pending = (first, at, sofar + data)
        else:
            self.pending = (a, self.cursor, data)
        if a.get("m") == "1":
            return
        a, at, data = self.pending
        self.pending = None
        w, h = int(a["s"]), int(a["v"])
        self.kinds.add(a["t"])
        pixels = base64.b64decode(data)
        if a["t"] == "s" and self.broken_shm:  # it said it could, but can't
            try:
                _posixshmem.shm_unlink(pixels.decode())
            except OSError:
                pass
            if a.get("q") != "2":
                self.send(f"\x1b_Gi={a['i']};EBADF:can't read it\x1b\\")
            return
        pixels = self.read_shm(pixels.decode(), w * h * 4) if a["t"] == "s" else zlib.decompress(pixels)
        if pixels is None or len(pixels) != w * h * 4:
            return self.errors.append("an image has the wrong size")
        self.images[int(a["i"])] = ((at[0] - 1) * CW, (at[1] - 1) * CH, w, h, pixels)

    def screen(self):
        """The assembled screen, and how many pixels are covered by exactly one image."""
        W, H = self.cols * CW, self.rows * CH
        out, area = bytearray(W * H * 4), 0
        for x, y, w, h, px in self.images.values():
            area += w * h
            if x + w > W or y + h > H:
                self.errors.append("an image is off the screen")
                continue
            for r in range(h):
                o = ((y + r) * W + x) * 4
                out[o:o + w * 4] = px[r * w * 4:(r + 1) * w * 4]
        return bytes(out), area == W * H

    def ready(self):
        self.pump(5, lambda: self.alt and self.images)
        self.pump(3.2)

    def restored(self):
        self.pump(0.5)
        now = termios.tcgetattr(self.fd)
        tail = self.raw[-400:]
        modes = all(m in tail for m in (b"?1049l", b"?25h", b"?1003l", b"?2004l", b"\x1b[<u"))
        return not self.alt and not self.images and modes and now[3] & (termios.ECHO | termios.ICANON) == self.before[3] & (termios.ECHO | termios.ICANON)

    def wait(self):
        end = time.time() + 5
        while time.time() < end:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return status
            self.pump(0.05)
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        return None


def png(path):
    d, i, idat = open(path, "rb").read(), 8, b""
    while i < len(d):
        n, kind = struct.unpack(">I4s", d[i:i + 8])
        if kind == b"IHDR":
            w, h = struct.unpack(">II", d[i + 8:i + 16])
        if kind == b"IDAT":
            idat += d[i + 8:i + 8 + n]
        i += n + 12
    raw = zlib.decompress(idat)
    return b"".join(raw[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)] for y in range(h))


def cpu(pid):
    t = subprocess.run(["ps", "-o", "time=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
    m, s = t.rsplit(":", 1)
    return int(m.split(":")[-1]) * 60 + float(s)


for shm in (True, False):
    how = "shared memory" if shm else "direct"
    t = Terminal(shm=shm, early=b"hi", env={"AXTUI_SHM": "1"})
    t.ready()
    screen, whole = t.screen()
    check(t.kinds == {"s" if shm else "d"}, f"{how}: is used", t.kinds)
    check(whole, f"{how}: images cover the screen once, with no gaps or leftovers", len(t.images))
    t.send("\x7f\x7f")  # what was typed during the checks isn't lost, so it can be deleted
    t.pump(0.6)
    after, _ = t.screen()
    check(screen != after, f"{how}: keys typed while starting are kept")
    with tempfile.NamedTemporaryFile(suffix=".png") as f:
        subprocess.run([AX, "--shot", "start", f.name, "--size", f"{COLS}x{ROWS}", "--cell", f"{CW}x{CH}"], check=True)
        check(after == png(f.name), f"{how}: the screen matches the renderer exactly")
    c0 = cpu(t.pid)
    idle = t.pump(2)
    check(idle == 0 and cpu(t.pid) - c0 <= 0.01, f"{how}: idle sends nothing and uses no CPU", (idle, cpu(t.pid) - c0))
    n = len(t.raw)
    t.send("x")
    t.pump(0.5)
    sent = t.raw[n:].count(b"a=T")
    check(1 <= sent <= 2, f"{how}: a key press only sends what changed", sent)
    t.resize(60, 30)
    os.kill(t.pid, signal.SIGWINCH)
    t.pump(1)
    check(t.screen()[1], f"{how}: resizing redraws everything once", len(t.images))
    t.send("\x7fgo\r")
    t.pump(2)
    check(t.screen()[1], f"{how}: animation leaves no gaps or leftovers")
    t.send("\x1b")
    t.pump(0.5)
    n = len(t.raw)
    check(t.pump(1.5) == 0, f"{how}: Escape stops the turn")
    t.send("\x03\x03")
    status = t.wait()
    check(status == 0 and t.restored(), f"{how}: quitting restores the terminal", status)
    check(not t.errors, f"{how}: no protocol errors", t.errors[:3])

for sig in (signal.SIGTERM, signal.SIGHUP, signal.SIGSEGV, signal.SIGABRT):
    t = Terminal()
    t.ready()
    os.kill(t.pid, sig)
    status = t.wait()
    check(status is not None and t.restored(), f"{sig.name} restores the terminal", status)

t = Terminal()
t.ready()
t.send("copy this line\r")
t.pump(1)
t.send("\x1b")
t.pump(0.5)
t.send("\x1b[<0;20;1M\x1b[<32;700;300M\x1b[<0;700;300m")
t.pump(0.5)
t.send("\x1b[<0;20;80M\x1b[<32;700;300M\x1b[<0;700;300m")
t.pump(0.5)
check(t.clip is not None and "copy this line" in t.clip, "dragging copies to the clipboard", t.clip)
os.close(t.fd)  # the window closes
end, gone = time.time() + 3, False
while time.time() < end and not gone:
    gone = os.waitpid(t.pid, os.WNOHANG)[0] != 0
    time.sleep(0.05)
check(gone, "closing the window ends it")
if not gone:
    os.kill(t.pid, signal.SIGKILL)

t = Terminal(app=HELLO)
t.ready()
before, whole = t.screen()
check(whole and t.pump(1) == 0, "the starter app draws, then does nothing")
t.send("\r")
t.pump(0.5)
check(t.screen()[0] != before, "the starter app's button works")
t.send("q")
check(t.wait() == 0 and t.restored() and not t.errors, "the starter app quits cleanly", t.errors)

for keyboard in (True, False):
    t = Terminal(app=KEYS, keyboard=keyboard)
    t.ready()
    how = "with key releases" if keyboard else "without key releases"
    check((b"\x1b[>27u" in t.raw) == keyboard and (b"\x1b[?1004h" in t.raw) == keyboard, f"held keys: {how}, it asks for what's supported")
    still = t.screen()[0]
    t.send("\x1b[119;1:1;119u" if keyboard else "w")
    t.pump(0.05)
    t.pump(1)
    check((t.screen()[0] != still) == keyboard, f"held keys: {how}, a key is {'held until released' if keyboard else 'let go by itself'}")
    if keyboard:
        t.send("\x1b[119;1:3u")
        t.pump(0.5)
        check(t.screen()[0] == still, "held keys: releasing it ends it")
        t.send("\x1b[122;5:3u")  # letting go of Ctrl-Z isn't pressing it
        t.pump(0.3)
        check(t.alt and t.screen()[0] == still, "held keys: a release does nothing else")
    t.send("\x1b[99;5u" if keyboard else "\x03")
    status = t.wait()
    check(status is not None and os.waitstatus_to_exitcode(status) == 130 and t.restored() and b"?1004l" in t.raw[-400:],
          f"held keys: {how}, Ctrl-C restores the terminal", status)

# A terminal that says it can read shared memory, and then can't: it says so, and the app
# sends everything again another way.
for app, name in ((AX, "gx-ui"), (GLOBE, "globe")):
    log = os.path.join(tempfile.mkdtemp(), "axtui.log")
    t = Terminal(app=app, broken_shm=True, args=["--file", FEED] if app == GLOBE else [], env={"AXTUI_LOG": log, "AXTUI_SHM": "1"})
    t.ready()
    whole = t.screen()[1]
    check(whole and "d" in t.kinds and not t.errors, f"{name}: when shared memory fails, it draws another way", (len(t.images), t.kinds, t.errors[:2]))
    t.send("q" if app == GLOBE else "\x03\x03")
    t.wait()
    text = open(log).read() if os.path.exists(log) else ""
    check("shared memory yes" in text and "switching to direct transfer" in text and "frame 0" in text, f"{name}: AXTUI_LOG says what happened", text[-300:])
# Like Rex 1.0.2: it says it can read shared memory, but shows nothing and says nothing.
# So it isn't used unless asked for.
for app, name in ((AX, "gx-ui"), (GLOBE, "globe")):
    t = Terminal(app=app, broken_shm=True, args=["--file", FEED] if app == GLOBE else [])
    t.ready()
    check(t.kinds == {"d"} and t.screen()[1], f"{name}: by default, images are sent directly", t.kinds)
    t.send("q" if app == GLOBE else "\x03\x03")
    t.wait()

t = Terminal(graphics=False)
status = t.wait()
check(status is not None and os.waitstatus_to_exitcode(status) == 1 and b"kitty graphics" in t.raw and b"?1049h" not in t.raw,
      "without graphics it explains why and leaves the screen alone", t.raw[-200:])
r = subprocess.run([AX], stdin=subprocess.DEVNULL, capture_output=True, text=True)
check(r.returncode == 1 and "needs a terminal" in r.stderr and not r.stdout, "without a terminal it says so")

sys.exit(failures != 0)
