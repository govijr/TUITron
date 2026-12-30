#!/usr/bin/env python3
"""A focus timer: a small TUI that uses every part of the native API, and still works in a plain terminal."""
import os
import pathlib
import queue
import select
import sys
import termios
import time
import tty

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "clients" / "python"))
import tuitron_native

app = tuitron_native.connect()
events = queue.Queue()  # handlers run on another thread: the main loop does the work
for name in ("menu", "notify", "setting"):
    app.on(name, events.put)

minutes, sound, theme = 25.0, True, "Amber"
colors = {"Amber": "33", "Green": "32", "Blue": "34"}
left, ends, log = minutes * 60, None, []


def menus():
    app.menu([{"title": "Timer", "items": [
        {"id": "toggle", "title": "Pause" if ends else "Start", "key": "cmd+return"},
        {"id": "reset", "title": "Reset", "key": "cmd+r", "enabled": ends is not None or left != minutes * 60},
        {"separator": True},
        {"id": "save", "title": "Save Log…", "key": "cmd+s", "enabled": bool(log)},
    ]}])


def settings():
    app.settings([
        {"key": "minutes", "label": "Minutes", "type": "number", "value": minutes},
        {"key": "theme", "label": "Color", "type": "choice", "options": list(colors), "value": theme},
        {"key": "sound", "label": "Ring when done", "type": "toggle", "value": sound},
    ])


def act(what):
    global left, ends
    if what == "toggle":
        left, ends = (max(0, ends - time.time()), None) if ends else (left or minutes * 60, time.time() + (left or minutes * 60))
    elif what == "reset":
        left, ends = minutes * 60, None
    elif what == "save" and log:
        for path in app.save_file(title="Save the log", path=str(pathlib.Path.home() / "focus.txt")):
            pathlib.Path(path).write_text("\n".join(log) + "\n")
    menus()


def draw():
    now = max(0, ends - time.time()) if ends else left
    done = 1 - now / (minutes * 60) if minutes else 0
    width = max(10, os.get_terminal_size().columns - 8)
    bar = "█" * round(done * width) + "░" * (width - round(done * width))
    where = "native features on" if app.available else "plain terminal: no native features"
    rows = ["", f"    \x1b[1mFocus\x1b[0m   {'running' if ends else 'paused'}", "", f"    \x1b[1;{colors[theme]}m{int(now // 60):02}:{int(now % 60):02}\x1b[0m",
            "", f"    \x1b[{colors[theme]}m{bar}\x1b[0m", "", "    space start/pause   r reset   q quit", f"    \x1b[2m{where}\x1b[0m", ""]
    rows += [f"    {entry}" for entry in log[-5:]]
    sys.stdout.write("\x1b[H" + "".join(r + "\x1b[K\r\n" for r in rows) + "\x1b[J")
    sys.stdout.flush()
    app.progress(done if ends else None)
    app.badge(f"{int(now // 60 + 1)}m" if ends else "")


saved = termios.tcgetattr(0)
try:
    tty.setcbreak(0)
    sys.stdout.write("\x1b[?1049h\x1b[?25l")
    menus()
    settings()
    while True:
        draw()
        if select.select([0], [], [], 0.2)[0]:
            key = os.read(0, 1).decode(errors="ignore")
            if key == "q":
                break
            act({" ": "toggle", "r": "reset"}.get(key))
        while not events.empty():
            m = events.get()
            if m["t"] == "menu":
                act(m["id"])
            elif m["t"] == "notify":
                if m["action"] == "again":
                    act("toggle")
                app.show()
            elif m["key"] == "minutes" and m["value"] > 0:
                minutes = m["value"]
                act("reset")
            elif m["key"] == "theme":
                theme = m["value"]
            elif m["key"] == "sound":
                sound = m["value"]
        if ends and time.time() >= ends:
            left, ends = minutes * 60, None
            log.append(f"{time.strftime('%H:%M')}  {minutes:g} minutes done")
            app.notify("Time's up", f"{minutes:g} minutes done.", id="done", actions=[{"id": "again", "title": "Go Again"}])
            if sound:
                sys.stdout.write("\a")
            menus()
finally:
    sys.stdout.write("\x1b[?25h\x1b[?1049l")
    sys.stdout.flush()
    termios.tcsetattr(0, termios.TCSADRAIN, saved)
