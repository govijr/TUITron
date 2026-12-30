"""Native desktop features for terminal programs running in AXTUI Desktop (docs/native-api.md).

    import axtui_native
    app = axtui_native.connect()
    app.menu([{"title": "File", "items": [{"id": "open", "title": "Open…", "key": "cmd+o"}]}])
    app.on("menu", lambda m: open_file() if m["id"] == "open" else None)

In any other terminal connect() still returns an app: its `available` is False and its calls do nothing. Needs only the
standard library, so it can be copied into a project. Handlers run on a thread of their own.
"""
import itertools
import json
import os
import socket
import threading


def connect(timeout=2.0):
    """Connects to the window, or returns an app whose calls do nothing. Call it once, early on."""
    fd = os.environ.pop("AXTUI_DIRECT", None)  # so programs this one starts don't use it too
    if not fd or os.name != "posix":
        return App(None)
    try:
        os.set_inheritable(int(fd), False)
        return App(socket.socket(fileno=int(fd)), timeout)
    except (OSError, ValueError):
        return App(None)


class App:
    def __init__(self, sock, timeout=2.0):
        self.available = False
        self.features = frozenset()
        self._sock, self._handlers, self._waiting = sock, {}, {}
        self._ids, self._lock, self._ready = itertools.count(1), threading.Lock(), threading.Event()
        if sock:
            threading.Thread(target=self._read, daemon=True).start()
            self._send({"t": "hello", "version": 1, "draw": False})
            self._ready.wait(timeout)

    def on(self, event, handler):
        """Calls handler(message) for each "menu", "notify", "setting" or "close"."""
        self._handlers[event] = handler

    def menu(self, menus):
        self.send("menu", menus=menus)

    def badge(self, text=""):
        self.send("badge", text=str(text))

    def progress(self, value=None):
        """From 0 to 1; None takes it away."""
        self.send("progress", value=value)

    def notify(self, title, body="", id="", actions=()):
        self.send("notify", title=title, body=body, id=id, actions=list(actions))

    def settings(self, fields, title="Settings", open=False):
        self.send("settings", title=title, fields=list(fields), open=open)

    def show(self):
        self.send("window", action="show")

    def hide(self):
        self.send("window", action="hide")

    def open_file(self, **options):
        """Asks for a file, and waits. Returns the paths chosen: [] if none. Not to be called from a handler."""
        return self._dialog("open", options)

    def save_file(self, **options):
        return self._dialog("save", options)

    def choose_folder(self, **options):
        return self._dialog("folder", options)

    def send(self, t, **fields):
        """Any message, including ones this file doesn't know. True if this window acts on it."""
        if not self.available or t not in self.features:
            return False
        return self._send({"t": t, **fields})

    def _dialog(self, kind, options):
        id = f"dialog-{next(self._ids)}"
        done, answer = threading.Event(), {}
        self._waiting[id] = (done, answer)
        if self.send("dialog", id=id, kind=kind, **options):
            done.wait()
        self._waiting.pop(id, None)
        if answer.get("error"):
            raise OSError(answer["error"])
        return answer.get("paths", [])

    def _send(self, message):
        try:
            with self._lock:
                self._sock.sendall((json.dumps(message) + "\n").encode())
            return True
        except OSError:
            return False

    def _read(self):
        try:
            for line in self._sock.makefile(encoding="utf-8"):
                m = json.loads(line)
                t = m.get("t")
                if t == "hello":
                    self.features = frozenset(m.get("features", ()))
                    self.available = True
                    self._ready.set()
                elif t == "dialog" and m.get("id") in self._waiting:
                    done, answer = self._waiting[m["id"]]
                    answer.update(m)
                    done.set()
                elif t in self._handlers:
                    self._handlers[t](m)
        except (OSError, ValueError):
            pass
        self.available = False
        self._ready.set()
        for done, _ in list(self._waiting.values()):
            done.set()
