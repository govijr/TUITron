"""The real app window on Windows: a terminal program in it, its tray icon, the native API, and an agent.

windows_app_test.py path/to/tuitron.exe folder/for/screenshots
"""
import ctypes
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import threading
import time
from ctypes import wintypes

TUITRON = os.path.abspath(sys.argv[1])
SHOTS = pathlib.Path(sys.argv[2])
SHOTS.mkdir(parents=True, exist_ok=True)
CLIENT = pathlib.Path(__file__).resolve().parents[2] / "clients" / "python"
user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.GetMenu.restype = user32.GetSubMenu.restype = user32.GetDlgItem.restype = user32.GetForegroundWindow.restype = wintypes.HANDLE
user32.GetSubMenu.argtypes = user32.GetMenuItemID.argtypes = [wintypes.HANDLE, ctypes.c_int]
user32.GetMenuItemCount.argtypes = [wintypes.HANDLE]
user32.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
user32.SetProcessDPIAware()
failures = 0


def check(ok, what):
    global failures
    print("ok    " if ok else "FAILED", what, flush=True)
    failures += not ok


def windows(pid, visible=True):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(w, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(w, ctypes.byref(owner))
        if owner.value == pid and (user32.IsWindowVisible(w) or not visible):
            title, kind = ctypes.create_unicode_buffer(256), ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(w, title, 256), user32.GetClassNameW(w, kind, 256)
            found.append((w, title.value, kind.value))
        return True

    user32.EnumWindows(each, 0)
    return found


def wait(what, seconds=15):
    until = time.time() + seconds
    while time.time() < until:
        if got := what():
            return got
        time.sleep(0.05)
    return what()


def shot(name):
    script = ("Add-Type -AssemblyName System.Windows.Forms,System.Drawing;$b=[System.Windows.Forms.SystemInformation]::VirtualScreen;"
              "$i=New-Object System.Drawing.Bitmap $b.Width,$b.Height;[System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location,[System.Drawing.Point]::Empty,$b.Size);"
              f"$i.Save('{SHOTS / (name + '.png')}')")
    subprocess.run(["powershell", "-NoProfile", "-Command", script], timeout=60, capture_output=True)


class App:
    def __init__(self, folder, name, program, extra=""):
        self.folder = pathlib.Path(folder) / name
        self.folder.mkdir()
        (self.folder / "app.py").write_text(program, encoding="utf-8")
        (self.folder / "tuitron.toml").write_text(
            f'[app]\nname = "{name}"\nid = "dev.tuitron.test.{name.lower()}"\ncommand = ["python", "app.py"]\ncwd = "."\n'
            f'[window]\nsize = "70x18"\n{extra}\n[env]\nPYTHONPATH = {json.dumps(str(CLIENT))}\n', encoding="utf-8")
        host = str(pathlib.Path(TUITRON).with_name("tuitron-host.exe"))
        self.process = subprocess.Popen([host, "--config", str(self.folder / "tuitron.toml")], stderr=subprocess.PIPE, text=True)

    def main(self, visible=True):
        return next((w for w, t, k in windows(self.process.pid, visible) if k == "SDL_app"), None)

    def said(self):
        f = self.folder / "said.txt"
        return f.read_text(encoding="utf-8") if f.exists() else ""


PROGRAM = """
import sys, time, tuitron_native
out = open("said.txt", "w", buffering=1, encoding="utf-8")
app = tuitron_native.connect()
for e in ("menu", "setting", "notify"):
    app.on(e, lambda m: print({k: v for k, v in m.items() if k != "t"}, file=out))
app.menu([{"title": "File", "items": [{"id": "go", "title": "Go", "key": "cmd+g"}, {"separator": True}, {"id": "off", "title": "Off", "enabled": False}]}])
app.settings([{"key": "n", "label": "Minutes", "type": "number", "value": 25}, {"key": "c", "label": "Color", "type": "choice", "options": ["Amber", "Blue"], "value": "Blue"},
              {"key": "s", "label": "Ring when done", "type": "toggle", "value": True}])
app.badge("3"); app.progress(0.4)
print("features", sorted(app.features), file=out)
print("Hello from a TUI: \\u2588\\u2593\\u2591 caf\\u00e9")
while True:
    line = input("> ")
    if line == "quit": sys.exit(0)
    if line == "crash": raise RuntimeError("boom")
    if line == "settings": app.send("settings", title="Settings", fields=[{"key": "n", "label": "Minutes", "type": "number", "value": 25}, {"key": "c", "label": "Color", "type": "choice", "options": ["Amber", "Blue"], "value": "Blue"}, {"key": "s", "label": "Ring when done", "type": "toggle", "value": True}], open=True)
    print("you said", line)
"""


class Agent:
    def __init__(self, app):
        self.p = subprocess.Popen([TUITRON, "mcp", "--config", str(app.folder / "tuitron.toml")], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.n = 0
        self.call("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "CI Agent"}})

    def call(self, method, params):
        self.n += 1
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params}) + "\n")
        self.p.stdin.flush()
        return json.loads(self.p.stdout.readline())["result"]

    def tool(self, name, **args):
        r = self.call("tools/call", {"name": name, "arguments": args})
        return ("ERROR " if r.get("isError") else "") + "\n".join(c["text"] for c in r["content"])

    def close(self):
        self.p.stdin.close()
        self.p.wait(10)


def answer(app, button, first):
    """Answers the permission prompt with one of its buttons, after trying `first` straight away."""
    w = wait(lambda: next((w for w, t, k in windows(app.process.pid) if k == "#32770"), None))
    if not w:
        return check(False, "the prompt appears")
    if first is not None:
        user32.SendMessageW(w, 0x0466, first, 0)  # TDM_CLICK_BUTTON
        time.sleep(0.3)
        check(user32.IsWindow(w), "Allow can't be clicked at once")
        shot("permission")
        time.sleep(1.2)
    user32.SendMessageW(w, 0x0466, button, 0)


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    # An ordinary window.
    app = App(tmp, "Windowed", PROGRAM, "[agent]\nenabled = true")
    main = wait(app.main)
    check(main, "the window opens")
    check(wait(lambda: "features" in app.said()) and "'menu'" in app.said(), "the program connects: " + app.said())
    menu = wait(lambda: user32.GetMenu(main))
    check(menu and user32.GetMenuItemCount(menu) == 1, "its menu is there")
    if menu:
        user32.PostMessageW(main, 0x0111, user32.GetMenuItemID(user32.GetSubMenu(menu, 0), 0), 0)  # WM_COMMAND
        check(wait(lambda: "'id': 'go'" in app.said()), "a menu item is told to the program")
    agent = Agent(app)
    threading.Thread(target=answer, args=(app, 100, 100)).start()
    screen = agent.tool("read_screen")
    check("Hello from a TUI: █▓░ café" in screen, "an agent that's allowed reads the screen: " + screen)
    check("Window title: Windowed\n70 columns, 18 rows" in screen, "the title and size are the config's, with a menu too")
    shot("window")
    screen = agent.tool("type_text", text="grüße\n")
    check("you said grüße" in screen, "and types: " + screen)
    check("go: File > Go" in agent.tool("list_commands"), "and sees the commands")
    agent.tool("type_text", text="settings\n")
    box = wait(lambda: next((w for w, t, k in windows(app.process.pid) if k == "TuitronSettings"), None))
    check(box, "the settings window opens")
    if box:
        time.sleep(0.5)
        shot("settings")
        user32.SendMessageW(user32.GetDlgItem(box, 202), 0x00F5, 0, 0)  # BM_CLICK on the checkbox
        check(wait(lambda: "{'key': 's', 'value': False}" in app.said()), "a setting is told to the program: " + app.said())
        user32.PostMessageW(box, 0x0010, 0, 0)  # WM_CLOSE
        check(wait(lambda: not user32.IsWindow(box)), "and closes")
    screen = agent.tool("type_text", text="crash\n")
    check("RuntimeError: boom" in screen and "stopped with exit code 1" in screen, "a crash stays on the screen: " + screen)
    shot("crash")
    agent.close()
    user32.PostMessageW(main, 0x0010, 0, 0)
    try:
        check(app.process.wait(10) == 1, "closing it gives the program's exit code")
    except subprocess.TimeoutExpired:
        check(False, "it closes")
        app.process.kill()

    # A program that ends by itself closes the window.
    app = App(tmp, "Brief", "print('bye')")
    try:
        check(app.process.wait(20) == 0, "a program that ends closes its window")
    except subprocess.TimeoutExpired:
        check(False, "a program that ends closes its window (it's still open)")
        app.process.kill()

    # In the tray.
    app = App(tmp, "Tray", PROGRAM, 'mode = "menubar"\nhotkey = "ctrl+alt+f9"\n[agent]\nenabled = true')
    main = wait(app.main)
    check(main, "the dropdown opens")
    wait(lambda: "features" in app.said())
    time.sleep(1)
    shot("tray")
    rect = wintypes.RECT()
    user32.GetWindowRect(main, ctypes.byref(rect))
    wide, high = user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)
    check(rect.right > wide / 2 and rect.bottom > high / 2 and rect.right <= wide and rect.bottom <= high, f"by the tray: {rect.left},{rect.top} {rect.right},{rect.bottom} of {wide}x{high}")

    def hotkey():
        for key, up in ((0x11, 0), (0x12, 0), (0x78, 0), (0x78, 2), (0x12, 2), (0x11, 2)):
            user32.keybd_event(key, 0, up, 0)
        time.sleep(0.8)

    was = bool(app.main())
    hotkey()
    check(bool(app.main()) != was, "the shortcut toggles it")
    hotkey()
    check(bool(app.main()) == was, "and back")
    if not app.main():
        hotkey()
    check(user32.GetForegroundWindow() == main, "it has the keyboard")
    agent = Agent(app)
    threading.Thread(target=answer, args=(app, 2, None)).start()  # IDCANCEL: Don't Allow
    check("doesn't allow" in agent.tool("read_screen"), "an agent that's refused gets nothing")
    agent.close()
    helper = next((w for w, t, k in windows(app.process.pid, False) if k == "TuitronHelper"), None)
    check(helper, "it has a tray icon")
    app.process.terminate()
    app.process.wait(10)

print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
