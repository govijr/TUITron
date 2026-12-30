"""The native API's clients (clients/), against a stand-in for the window at the other end of their socket.

clients_test.py path/to/repository
"""
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys

root = pathlib.Path(sys.argv[1]).resolve()
failures = 0

PYTHON = """
import sys, queue
sys.path.insert(0, sys.argv[1])
import tuitron_native
app = tuitron_native.connect()
q = queue.Queue()
app.on("menu", q.put)
print(app.available, app.badge("3"), app.send("progress", value=1), flush=True)
if app.available:
    print(q.get(timeout=5)["id"], app.open_file(title="Pick"), app.save_file(), flush=True)
"""
NODE = """
import { pathToFileURL } from 'node:url'
const { connect } = await import(pathToFileURL(process.argv[2] + '/tuitron-native.mjs'))
const app = await connect()
const alive = setTimeout(() => {}, 10000) // as reading the keyboard would
const menu = new Promise((done) => app.once('menu', (m) => { clearTimeout(alive); done(m) }))
if (!app.available) clearTimeout(alive)
const py = (b) => (b ? 'True' : 'False')
app.badge('3')
console.log(py(app.available), 'None', py(app.send('progress', { value: 1 })))
if (app.available) {
  const list = (l) => '[' + l.map((p) => `'${p}'`).join(', ') + ']'
  console.log((await menu).id, list(await app.openFile({ title: 'Pick' })), list(await app.saveFile()))
}
"""


class Window:
    """The window's end: one half of a socket pair, or a pair of named pipes on Windows."""

    def __init__(self):
        if os.name == "nt":
            import _winapi
            self.api = _winapi
            self.where = rf"\\.\pipe\tuitron-test-{os.getpid()}-{id(self)}"
            make = lambda name, access: _winapi.CreateNamedPipe(self.where + name, access, _winapi.PIPE_WAIT, 1, 65536, 65536, 0, 0)
            self.incoming, self.outgoing = make("-in", _winapi.PIPE_ACCESS_DUPLEX), make("-out", _winapi.PIPE_ACCESS_DUPLEX)
            self.popen, self.buffer = {}, b""
        else:
            self.ours, self.theirs = socket.socketpair()
            self.ours.settimeout(10)
            self.where, self.popen = str(self.theirs.fileno()), {"pass_fds": [self.theirs.fileno()]}

    def started(self):
        if os.name == "nt":
            for pipe in (self.outgoing, self.incoming):
                try:
                    self.api.ConnectNamedPipe(pipe)
                except OSError as e:
                    if e.winerror != 535:  # connected already
                        raise
        else:
            self.theirs.close()
            self.file = self.ours.makefile(encoding="utf-8")

    def readline(self):
        if os.name != "nt":
            return self.file.readline()
        while b"\n" not in self.buffer:
            self.buffer += self.api.ReadFile(self.incoming, 4096)[0]
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line.decode()

    def say(self, message):
        data = (json.dumps(message) + "\n").encode()
        if os.name == "nt":
            self.api.WriteFile(self.outgoing, data)
        else:
            self.ours.sendall(data)

    def close(self):
        if os.name == "nt":
            self.api.CloseHandle(self.incoming), self.api.CloseHandle(self.outgoing)
        else:
            self.ours.close()


def check(ok, what):
    global failures
    if not ok:
        failures += 1
        print("failed:", what)


def run(name, command, code):
    script = [*command, code]
    env = {k: v for k, v in os.environ.items() if k != "TUITRON_DIRECT"}
    # In a plain terminal: nothing happens, and nothing hangs.
    r = subprocess.run(script, env=env, capture_output=True, text=True, timeout=20)
    check(r.stdout.split() == ["False", "None", "False"], f"{name} alone: {r.stdout} {r.stderr}")

    window = Window()
    p = subprocess.Popen(script, env={**env, "TUITRON_DIRECT": window.where}, stdout=subprocess.PIPE, text=True, **window.popen)
    window.started()
    lines, say = window, window.say
    try:
        check(json.loads(lines.readline()) == {"t": "hello", "version": 1, "draw": False}, f"{name}: hello")
        say({"t": "hello", "version": 1, "features": ["badge", "dialog", "menu"]})
        check(json.loads(lines.readline()) == {"t": "badge", "text": "3"}, f"{name}: badge")
        say({"t": "something-later"})
        say({"t": "menu", "id": "go"})
        asked = json.loads(lines.readline())
        check(asked["kind"] == "open" and asked["title"] == "Pick", f"{name}: {asked}")
        say({"t": "dialog", "id": asked["id"], "paths": ["/a b"]})
        asked = json.loads(lines.readline())
        check(asked["kind"] == "save", f"{name}: {asked}")
        say({"t": "dialog", "id": asked["id"], "paths": []})
        out = p.communicate(timeout=20)[0]
        check(p.returncode == 0 and out.splitlines()[1] == "go ['/a b'] []", f"{name}: {out}")
    finally:
        p.kill()
        window.close()


run("python", [sys.executable, "-c"], PYTHON.replace("sys.argv[1]", repr(str(root / "clients/python"))))
if node := shutil.which("node"):
    run("node", [node, "--input-type=module", "-e"], NODE.replace("process.argv[2]", json.dumps(str(root / "clients/node"))))
print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
