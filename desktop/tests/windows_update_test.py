"""An app that updates itself on Windows, for real: 1.0.0 is running, finds 1.1.0 in its feed, asks, and restarts into it.

windows_update_test.py path/to/tuitron.exe folder/for/screenshots
"""
import ctypes
import functools
import http.server
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from ctypes import wintypes

TUITRON = os.path.abspath(sys.argv[1])
SHOTS = pathlib.Path(sys.argv[2])
SHOTS.mkdir(parents=True, exist_ok=True)
user32, kernel32 = ctypes.WinDLL("user32"), ctypes.WinDLL("kernel32")
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
user32.SendMessageW.argtypes = user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
Each = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumChildWindows.argtypes = [wintypes.HWND, Each, wintypes.LPARAM]
failures = 0


def check(ok, what):
    global failures
    print("ok    " if ok else "FAILED", what, flush=True)
    failures += not ok
    return ok


def wait(what, seconds=30):
    until = time.time() + seconds
    while not (got := what()) and time.time() < until:
        time.sleep(0.1)
    return got


def text(w):
    b = ctypes.create_unicode_buffer(256)
    user32.GetWindowTextW(w, b, 256)
    return b.value


def windows(exe, kind):
    """The visible windows of programs run from exe: (window, process id)."""
    found = []

    def each(w, _):
        pid, name, path, size = wintypes.DWORD(), ctypes.create_unicode_buffer(64), ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
        user32.GetClassNameW(w, name, 64)
        if name.value == kind and user32.IsWindowVisible(w):
            user32.GetWindowThreadProcessId(w, ctypes.byref(pid))
            p = kernel32.OpenProcess(0x1000, False, pid.value)
            if p:
                if kernel32.QueryFullProcessImageNameW(p, 0, path, ctypes.byref(size)) and os.path.normcase(path.value) == os.path.normcase(os.path.realpath(exe)):
                    found.append((w, pid.value))
                kernel32.CloseHandle(p)
        return True

    user32.EnumWindows(Each(each), 0)
    return found


def button(box, label):
    found = []
    user32.EnumChildWindows(box, Each(lambda w, _: (found.append(w) if text(w).replace("&", "") == label else None) or True), 0)
    return found[0] if found else None


def shot(name):
    subprocess.run(["powershell", "-NoProfile", "-Command",
                    "Add-Type -AssemblyName System.Windows.Forms,System.Drawing;$b=[System.Windows.Forms.SystemInformation]::VirtualScreen;"
                    "$i=New-Object System.Drawing.Bitmap $b.Width,$b.Height;[System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location,[System.Drawing.Point]::Empty,$b.Size);"
                    f"$i.Save('{SHOTS / (name + '.png')}')"], timeout=60, capture_output=True)


def tuitron(folder, *args):
    r = subprocess.run([TUITRON, *args], cwd=folder, capture_output=True, timeout=120)
    return r.returncode, (r.stdout + r.stderr).decode("utf-8", "replace")


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    tmp = pathlib.Path(os.path.realpath(tmp))
    project, site, home = tmp / "project", tmp / "site", tmp / "Prögrams" / "Updating Äpp"
    project.mkdir(), site.mkdir()
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(site)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    feed = f"http://127.0.0.1:{server.server_port}/feed.json"
    code, said = tuitron(project, "keygen", "--key", str(tmp / "test.key"))
    public = re.search(r'public_key = "([^"]+)"', said)
    check(code == 0 and public, "a key is made")
    (project / "hello.cmd").write_text("@echo off\necho This is version:\ntype version.txt\n:again\nset /p x=\ngoto again\n")

    def release(version):
        (project / "version.txt").write_text(version)
        (project / "tuitron.toml").write_text(
            f'[app]\nname = "Updating Äpp"\nid = "dev.tuitron.test.updating"\nversion = "{version}"\nexec = "hello.cmd"\ninclude = ["version.txt"]\ncwd = "app"\n'
            f'[window]\nsize = "60x14"\n[update]\nfeed = "{feed}"\npublic_key = "{public[1]}"\n', encoding="utf-8")
        shutil.rmtree(project / "dist", ignore_errors=True)
        code, said = tuitron(project, "release", "--key", str(tmp / "test.key"), "--notes", "Now with updates.")
        check(code == 0, f"{version} is released" + ("" if code == 0 else ": " + said))
        return project / "dist"

    dist = release("1.0.0")
    shutil.copytree(dist / "Updating-Äpp", home)
    (home / "mine.txt").write_text("the user's")
    shutil.copytree(release("1.1.0") / "update", site, dirs_exist_ok=True)

    exe = home / "Updating-Äpp.exe"
    app = subprocess.Popen([str(exe)])
    check(wait(lambda: windows(exe, "SDL_app")), "1.0.0 opens")
    box = wait(lambda: windows(exe, "#32770"), 40)
    if check(box, "it offers the update by itself"):
        time.sleep(0.5)
        shot("update")
        restart = button(box[0][0], "Restart Now")
        if check(restart, "with a Restart Now button"):
            user32.SendMessageW(restart, 0x00F5, 0, 0)  # BM_CLICK
    try:
        app.wait(20)
        check(True, "the old one ends")
    except subprocess.TimeoutExpired:
        check(False, "the old one ends")
        app.kill()
    new = wait(lambda: windows(exe, "SDL_app"))
    if check(new and new[0][1] != app.pid, "and the new one opens by itself"):
        time.sleep(1.5)
        shot("updated")
    check((home / "app" / "version.txt").read_text() == "1.1.0", "with the new files")
    check((home / "mine.txt").read_text() == "the user's", "leaving the user's")
    left = lambda: [p.name for p in home.iterdir() if p.name.startswith(".")]
    check(wait(lambda: not left(), 10), f"and nothing of the old version: {left()}")
    time.sleep(7)  # past its own first check
    check(not windows(exe, "#32770"), "it doesn't offer the version it has")
    if new:
        user32.PostMessageW(new[0][0], 0x0010, 0, 0)  # WM_CLOSE
        check(wait(lambda: not windows(exe, "SDL_app"), 10), "it closes")
    server.shutdown()

print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
