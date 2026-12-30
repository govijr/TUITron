"""tuitron package on Windows: the .exe's icon and details, and the installer, which is run for real: installed, opened,
upgraded while open, and uninstalled.

windows_package_test.py path/to/tuitron.exe folder/for/screenshots

It installs an app called "Café Timer" for the current user and takes it away again. Without Inno Setup only the first
half runs, unless TUITRON_TEST_INSTALLER is set.
"""
import ctypes
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import time
import winreg
import zlib
from ctypes import wintypes

TUITRON = os.path.abspath(sys.argv[1])
SHOTS = pathlib.Path(sys.argv[2])
SHOTS.mkdir(parents=True, exist_ok=True)
NAME, FILE, ID = "Café Timer", "Café-Timer", "dev.tuitron.test.setup"
user32 = ctypes.WinDLL("user32")
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
failures = 0


def check(ok, what):
    global failures
    print("ok    " if ok else "FAILED", what, flush=True)
    failures += not ok
    return ok


def wait(what, seconds=20):
    until = time.time() + seconds
    while not (got := what()) and time.time() < until:
        time.sleep(0.1)
    return got


def powershell(script):
    r = subprocess.run(["powershell", "-NoProfile", "-Command", "[Console]::OutputEncoding=[Text.Encoding]::UTF8;" + script],
                       capture_output=True, timeout=90)
    return (r.stdout + r.stderr).decode("utf-8", "replace").strip()


def shot(name):
    powershell("Add-Type -AssemblyName System.Windows.Forms,System.Drawing;$b=[System.Windows.Forms.SystemInformation]::VirtualScreen;"
               "$i=New-Object System.Drawing.Bitmap $b.Width,$b.Height;[System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location,[System.Drawing.Point]::Empty,$b.Size);"
               f"$i.Save('{SHOTS / (name + '.png')}')")


def png(path, size=512):
    """A teal disc on a clear background."""
    rows = b"".join(b"\0" + b"".join(bytes((20, 150, 140, 255)) if (x - size / 2) ** 2 + (y - size / 2) ** 2 < (size * 0.48) ** 2 else bytes(4)
                                     for x in range(size)) for y in range(size))
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b""))


def window(process):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(w, _):
        owner, kind = wintypes.DWORD(), ctypes.create_unicode_buffer(64)
        user32.GetWindowThreadProcessId(w, ctypes.byref(owner)), user32.GetClassNameW(w, kind, 64)
        if owner.value == process.pid and kind.value == "SDL_app" and user32.IsWindowVisible(w):
            found.append(w)
        return True

    user32.EnumWindows(each, 0)
    return found


def package(folder, version):
    (folder / "tuitron.toml").write_text(
        f'[app]\nname = "{NAME}"\nid = "{ID}"\nversion = "{version}"\nexec = "hello.cmd"\ninclude = ["version.txt"]\nicon = "icon.png"\ncwd = "app"\n'
        '[window]\nsize = "60x14"\nmode = "menubar"\n', encoding="utf-8")
    (folder / "version.txt").write_text(version)
    r = subprocess.run([TUITRON, "package"], cwd=folder, capture_output=True, timeout=200)
    return r.returncode, (r.stdout + r.stderr).decode("utf-8", "replace")


def uninstall_key():
    try:
        return winreg.OpenKey(winreg.HKEY_CURRENT_USER, rf"Software\Microsoft\Windows\CurrentVersion\Uninstall\{ID}_is1")
    except FileNotFoundError:
        return None


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    folder = pathlib.Path(tmp) / "projet é"
    folder.mkdir()
    png(folder / "icon.png")
    (folder / "hello.cmd").write_text("@echo off\necho Version:\ntype version.txt\n:again\nset /p x=\ngoto again\n")
    code, said = package(folder, "1.2.3")
    check(code == 0, "it's packaged: " + said)
    exe = folder / "dist" / FILE / f"{FILE}.exe"
    check(exe.is_file() and (folder / "dist" / f"{FILE}-1.2.3.zip").is_file(), "with its name, accent and all: " + str([p.name for p in (folder / "dist").iterdir()]))
    names = {p.name.lower() for p in exe.parent.iterdir()}
    check({"msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"} <= names, "with the libraries a new PC doesn't have")
    details = powershell(f"$v=(Get-Item -LiteralPath '{exe}').VersionInfo;$v.FileDescription+'|'+$v.ProductName+'|'+$v.ProductVersion+'|'+$v.FileVersionRaw")
    check(details == f"{NAME}|{NAME}|1.2.3|1.2.3.0", "the .exe has its name and version: " + details)
    pixel = powershell(f"Add-Type -AssemblyName System.Drawing;$b=[System.Drawing.Icon]::ExtractAssociatedIcon('{exe}').ToBitmap();"
                       "$p=$b.GetPixel($b.Width/2,$b.Height/2);$c=$b.GetPixel(0,0);\"$($b.Width) $($p.R) $($p.G) $($p.B) $($p.A) $($c.A)\"")
    check(pixel.split()[1:] == ["20", "150", "140", "255", "0"], "and its icon: " + pixel)

    setup = folder / "dist" / f"{FILE}-1.2.3-Setup.exe"
    if not setup.is_file():
        print("no installer was made; Inno Setup isn't installed")
        check(not os.environ.get("TUITRON_TEST_INSTALLER"), "but it should be here")
    else:
        quiet = ["/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"]
        run = lambda *command: subprocess.run([str(c) for c in command], timeout=120).returncode
        home = pathlib.Path(os.environ["LOCALAPPDATA"]) / "Programs" / NAME
        menu = pathlib.Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs"
        check(run(setup, *quiet, "/TASKS=startup") == 0, "it installs, without an administrator")
        installed = home / f"{FILE}.exe"
        check(installed.is_file(), f"into {home}")
        check((menu / f"{NAME}.lnk").is_file(), "with a Start menu entry")
        check((menu / "Startup" / f"{NAME}.lnk").is_file(), "and opens at sign-in, if asked to")
        key = uninstall_key()
        check(key and winreg.QueryValueEx(key, "DisplayVersion")[0] == "1.2.3", "and an entry in Settings > Apps")
        app = subprocess.Popen([str(installed)])
        if check(wait(lambda: window(app)), "the installed app opens"):
            time.sleep(1.5)
            shot("installed")
        remover = home / "unins000.exe"
        run(remover, *quiet)
        time.sleep(1)
        check(installed.is_file() and app.poll() is None, "it isn't uninstalled while it's open")

        code, said = package(folder, "1.3.0")
        check(code == 0, "a new version is packaged" + ("" if code == 0 else ": " + said))
        check(run(folder / "dist" / f"{FILE}-1.3.0-Setup.exe", *quiet) == 0, "and installs over the open one")
        try:
            app.wait(5)
            check(True, "which closed")
        except subprocess.TimeoutExpired:
            check(False, "which closed")
            app.kill()
        check((home / "app" / "version.txt").read_text() == "1.3.0", "leaving the new one's files")
        app = subprocess.Popen([str(installed)])
        opened = wait(lambda: window(app))
        check(opened, "the new version opens")
        # Quit it as Windows does at sign-out. Killed, it would leave its program running for a moment, in the folder
        # that's about to be deleted.
        if opened:
            user32.PostMessageW(opened[0], 0x0016, 1, 0)  # WM_ENDSESSION
        try:
            app.wait(15)
            check(True, "and quits when asked")
        except subprocess.TimeoutExpired:
            check(False, "and quits when asked")
            app.kill()
        run(remover, *quiet)
        check(wait(lambda: not home.exists() and not uninstall_key()), "it uninstalls: " + (str(list(home.rglob("*"))) if home.exists() else "nothing left"))
        check(not (menu / f"{NAME}.lnk").exists() and not (menu / "Startup" / f"{NAME}.lnk").exists(), "shortcuts and all")

print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
