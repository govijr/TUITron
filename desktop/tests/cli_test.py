"""What tuitron init writes, and what tuitron build says about an app that can't run elsewhere.

cli_test.py path/to/tuitron
"""
import os
import pathlib
import plistlib
import re
import subprocess
import sys
import tempfile

TUITRON = os.path.abspath(sys.argv[1])
failures = 0


def check(ok, what):
    global failures
    if not ok:
        failures += 1
        print("failed:", what)


def tuitron(folder, *args):
    r = subprocess.run([TUITRON, *args], cwd=folder, capture_output=True, text=True, encoding="utf-8", timeout=60)
    return r.returncode, r.stdout, r.stderr


def init(folder, *args):
    code, out, err = tuitron(folder, "init", "--force", *args)
    check(code == 0, f"init {args}: {err}")
    code, out, err = tuitron(folder, "check")
    check(code == 0, f"check after init {args}: {err}")
    return (folder / "tuitron.toml").read_text(encoding="utf-8")


with tempfile.TemporaryDirectory() as tmp:
    folder = pathlib.Path(tmp) / "my-tui"
    (folder / "mytui").mkdir(parents=True)
    (folder / "mytui" / "__main__.py").write_text("print('hi')\n")
    (folder / "app.js").write_text("")
    (folder / "tool").write_text("#!/usr/bin/env python3\n")

    # The program's flags are its own, and a module in the folder is found from there.
    t = init(folder, "python3", "-m", "mytui")
    check('command = ["python3", "-m", "mytui"]' in t and 'cwd = "."' in t and "shell_env = true" in t, t)
    check('command = ["python3", "-m", "mytui"]' in init(folder, "--", "python3", "-m", "mytui"), "init --")
    check('command = ["htop", "--force", "--", "-c"]' in init(folder, "htop", "--force", "--", "-c"), "flags init also has")
    check('cwd = "."' in init(folder, "node", "app.js"), "a script in the folder")
    check('cwd = "home"' in init(folder, "python3", "-m", "http.server"), "a module that isn't in the folder")
    check(r'command = ["x", "a \"b\" \\d"]' in init(folder, "x", 'a "b" \\d'), "quotes and backslashes")
    t = init(folder, "tool", "--fast")
    check('exec = "tool"' in t and 'args = ["--fast"]' in t, t)
    # The menu bar, the global shortcut and agents.
    t = init(folder, "htop")
    config = folder / "tuitron.toml"
    extra = '[window]\nmode = "menubar"\nhotkey = "cmd+shift+g"\n'
    config.write_text(t.replace("[window]\n", extra) + "\n[agent]\nenabled = true\n", encoding="utf-8")
    code, out, err = tuitron(folder, "check")
    check(code == 0 and 'mode = "menubar"' in out and "cmd+shift+g" in out and "[agent]\nenabled = true" in out, out + err)
    if sys.platform == "darwin":
        code, _, err = tuitron(folder, "build")
        plist = plistlib.loads((next((folder / "dist").glob("*.app")) / "Contents" / "Info.plist").read_bytes())
        check(code == 0 and plist.get("LSUIElement") is True, f"a menu bar app has no Dock icon: {err}")
    for good, bad in [("menubar", "tray"), ("cmd+shift+g", "shift+g"), ("cmd+shift+g", "cmd+")]:
        config.write_text(t.replace("[window]\n", extra.replace(good, bad)), encoding="utf-8")
        check(tuitron(folder, "check")[0] == 1, f"{bad} is refused")
    config.write_text(t, encoding="utf-8")
    if os.name == "posix":
        r = subprocess.run([TUITRON, "mcp"], cwd=folder, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
        check(r.returncode == 1 and "[agent] enabled = true" in r.stderr, f"agents are off by default: {r.stderr}")

    code, _, err = tuitron(folder, "init", "htop")
    check(code == 1 and "already exists" in err, "init doesn't overwrite")

    if os.name == "posix":
        init(folder, "tool")
        code, _, err = tuitron(folder, "build")  # tool: a Python script
        check(code == 0 and "runs python3, which isn't inside it" in err, f"build of a script: {err}")
        init(folder, "python3", "-m", "mytui")
        code, _, err = tuitron(folder, "build")
        check(code == 0 and "runs python3, which isn't inside it" in err, f"build of a command: {err}")
        (folder / "tool").write_text("#!/bin/sh\n")
        init(folder, "tool")
        code, _, err = tuitron(folder, "build")
        check(code == 0 and "isn't inside it" not in err, f"build of a shell script: {err}")

    if sys.platform == "darwin":
        def version(v):
            return ([int(n) for n in v.split(".")] + [0, 0])[:3]

        contents = next((folder / "dist").glob("*.app")) / "Contents"
        listed = plistlib.loads((contents / "Info.plist").read_bytes())["LSMinimumSystemVersion"]
        built_for = []
        for f in [*(contents / "MacOS").iterdir(), *(contents / "Frameworks").iterdir()]:
            text = subprocess.run(["otool", "-l", str(f)], capture_output=True, text=True).stdout
            built_for += [version(v) for v in re.findall(r"minos ([\d.]+)", text)]
        check(built_for and version(listed) == max(built_for + [version("12.0")]), f"minimum macOS {listed}, built for {built_for}")

print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
