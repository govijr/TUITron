#!/usr/bin/env python3
"""Tests Living Earth's feed against a local server that misbehaves. It never contacts USGS."""
import http.server, os, socket, subprocess, sys, threading, time

PROBE = os.path.abspath(sys.argv[1])
HEAD = "time,latitude,longitude,depth,mag,id,place,type,status\n"
failures = 0
requests = []
answer = None


def rows(*ids):
    return HEAD + "".join(f"2025-12-01T12:00:{59 - i:02d}.000Z,1,2,3,4,{q},Made up,earthquake,reviewed\n" for i, q in enumerate(ids))


def check(ok, name, detail=""):
    global failures
    print(("ok    " if ok else "FAIL  ") + name + ("" if ok else f": {detail}"))
    failures += not ok


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        requests.append((self.path, dict(self.headers), time.time()))
        try:
            answer(self)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def reply(self, body, status=200, headers=()):
        body = body.encode()
        self.send_response(status)
        for k, v in headers:
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def drop(h):
    h.close_connection = True
    h.connection.shutdown(socket.SHUT_RDWR)


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass  # the app hangs up early on purpose in some of these tests


class Probe:
    def __init__(self, base, every=100, mode="insecure"):
        self.p = subprocess.Popen([PROBE, "feed", base, str(every), mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.lines = []
        self.at = 0
        threading.Thread(target=lambda: self.lines.extend(l.rstrip("\n").split("|") for l in self.p.stdout), daemon=True).start()

    def say(self, s):
        self.at = len(self.lines)
        self.p.stdin.write(s + "\n")
        self.p.stdin.flush()

    def ready(self, seconds=5):
        """The next state that isn't loading."""
        end = time.time() + seconds
        while time.time() < end:
            for i in range(self.at, len(self.lines)):
                if len(self.lines[i]) == 6 and self.lines[i][1] == "ready":
                    self.at = i + 1
                    return self.lines[i]
            time.sleep(0.01)
        return ["", "nothing happened", "", "", "", str(self.lines[-3:])]

    def stop(self):
        self.p.stdin.close()
        start = time.time()
        self.p.wait(10)
        return time.time() - start


server = Server(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
base = f"http://127.0.0.1:{server.server_port}/"

# A normal answer, then one that hasn't changed, then one that has.
stamp = "Mon, 01 Dec 2025 12:00:00 GMT"
answer = lambda h: h.reply("", 304) if h.headers.get("If-Modified-Since") else h.reply(rows("a", "b"), headers=[("Last-Modified", stamp)])
p = Probe(base)
p.say("all_day")
s = p.ready()
check(s[2:] == ["2", "a", "updated", ""], "it reads a feed", s)
path, headers, _ = requests[-1]
check(path == "/all_day.csv" and headers.get("User-Agent") == "tuitron-globe/0.1" and set(headers) <= {"Host", "User-Agent", "Accept", "Accept-Encoding"},
      "it asks for it without sending anything personal", (path, headers))
p.say("refresh")
s = p.ready()
check(requests[-1][1].get("If-Modified-Since") == stamp and s[2:] == ["2", "a", "updated", ""], "unchanged data isn't sent again, and stays", s)
answer = lambda h: h.reply(rows("new", "a", "b"))
p.say("refresh")
check(p.ready()[2:4] == ["3", "new"], "new data replaces it")

# Everything that can go wrong keeps the last good data, and says why.
for name, bad, why in [
    ("a server error", lambda h: h.reply("oops", 503), "it answered with error 503"),
    ("a web page", lambda h: h.reply("<html>Sign in to this Wi-Fi</html>"), "expected format"),
    ("an empty answer", lambda h: h.reply(""), "expected format"),
    ("rows that make no sense", lambda h: h.reply(HEAD + "x,y\n"), "none of its rows"),
    ("a redirect", lambda h: h.reply("", 302, [("Location", base + "elsewhere.csv")]), "error 302"),
    ("too much data", lambda h: h.reply("x" * (17 << 20)), "too big"),
    ("a dropped connection", drop, ""),
]:
    answer = bad
    p.say("refresh")
    s = p.ready()
    check(s[1:5] == ["ready", "3", "new", "updated"] and s[5] and why in s[5], f"{name} keeps the old data", s)
check(not any(r[0] == "/elsewhere.csv" for r in requests), "redirects aren't followed")
answer = lambda h: h.reply(rows("back"))
p.say("refresh")
check(p.ready()[2:] == ["1", "back", "updated", ""], "it recovers")

# Changing feeds in the middle of a slow one.
def slow_or_not(h):
    if "slow" in h.path:
        time.sleep(8)
    h.reply(rows("wrong" if "slow" in h.path else "right"))

answer = slow_or_not
p.say("slow")
time.sleep(0.5)
check(p.lines[-1][:4] == ["slow", "loading", "0", ""], "choosing another feed clears the old data straight away", p.lines[-1])
start = time.time()
p.say("quick")
s = p.ready()
check(s[0] == "quick" and s[3] == "right" and time.time() - start < 3, "a slow download is dropped for the new feed", (s, time.time() - start))
p.say("slow")
time.sleep(0.5)
took = p.stop()
check(took < 3, "it stops straight away, even in the middle of a download", took)
time.sleep(0.2)
check(not any(l[0] == "slow" and len(l) > 3 and l[3] for l in p.lines), "the dropped data never shows up")

# It fetches by itself, and less often after failures.
answer = lambda h: h.reply(rows("a"))
requests.clear()
p = Probe(base, 0.5)
p.say("all_day")
time.sleep(2.3)
check(4 <= len(requests) <= 6, "it updates by itself", len(requests))
answer = lambda h: h.reply("", 500)
time.sleep(0.6)
requests.clear()
time.sleep(4)
check(1 <= len(requests) <= 4, "after failures, it asks less often", len(requests))
p.stop()

p = Probe("http://127.0.0.1:1/")
p.say("all_day")
s = p.ready()
check(s[2:] == ["0", "", "never", "can't connect to it"], "with no connection, it says so and shows nothing", s)
p.stop()
requests.clear()
p = Probe(base, 100, "secure")
p.say("all_day")
s = p.ready()
check(s[5] and not requests, "unencrypted connections are refused", (s, requests))
p.stop()
sys.exit(failures != 0)
