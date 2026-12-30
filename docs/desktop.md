# TUItron Desktop: TUI programs as desktop apps

`tuitron` packages any terminal UI program (TUItron or not, in any language) as a desktop app that opens in its own window,
with no terminal app. `tuitron-host` is what runs inside the app: it uses
[libghostty-vt](https://github.com/ghostty-org/ghostty) (pinned to `vt-1.1.0`) as the terminal, SDL3 for the window and
input, and SDL3_ttf for text. It draws kitty graphics, so TUItron apps work in it. macOS is the one used every day; Linux and
Windows are tested in CI, on Windows with a real window, but have had little use by hand.

```
brew install zig sdl3 sdl3_ttf          # zig 0.17.x builds libghostty-vt
cmake -S . -B build && cmake --build build -j
export PATH="$PWD/build/bin:$PATH"     # tuitron and tuitron-host

cd my-tui
tuitron init ./my-tui                   # or: tuitron init python3 -m myapp
tuitron run                             # try it in a window
tuitron build                           # dist/My TUI.app (a folder on Linux and Windows)
tuitron package                         # dist/My-TUI-1.0.0.dmg (.AppImage on Linux, .zip on Windows)
```

`tuitron check` shows what the config resolves to. The repo's own gallery is packaged the same way, as
`build/TUItron Gallery.app`, by `tuitron_bundle()` in [`cmake/TuitronBundle.cmake`](../cmake/TuitronBundle.cmake).

## tuitron.toml

```toml
[app]
name = "My TUI"               # shown in the Dock, menu bar and title bar
id = "com.example.mytui"      # reverse DNS
version = "1.0.0"
exec = "target/release/mytui" # the program to bundle, relative to this file
# command = ["python3", "-m", "mytui"]   # or an installed command, not bundled
args = []
include = ["assets"]          # bundled next to the program
icon = "icon.png"             # 1024x1024 .png, or .icns
cwd = "home"                  # home, app (the program's folder) or a path
shell_env = true              # take PATH from the login shell; apps opened from the Dock get a minimal one

[window]
title = "My TUI"              # default: name; lock_title = true stops the program changing it
size = "100x32"               # columns x rows
titlebar = "transparent"      # native, transparent, inline or none (see Title bar below)
font = "fonts/Mono.ttf"       # default: Menlo, Consolas or DejaVu Sans Mono
font_size = 13
padding = 4
background = "16161a"
foreground = "e6e6e6"

[env]
MYTUI_MODE = "desktop"

[macos]
sign = "Developer ID Application: Your Name (TEAMID)"   # default "-": ad hoc, opens only on this Mac
notarize = "my-notary-profile" # keychain profile, or true for TUITRON_NOTARY_* variables only
entitlements = "entitlements.plist"
minimum_system_version = "12.0"
category = "public.app-category.developer-tools"
```

A built app holds the host (renamed after the app), the program and its files under `app/`, a copy of the config with
paths relative to it, and every shared library the host and a native program need that the OS doesn't provide (SDL,
FreeType, HarfBuzz and theirs), relinked by relative paths. So with a program that's bundled (`exec`), it runs on machines without Homebrew or any
packages.
On macOS that's `Name.app/Contents/{MacOS,Resources,Frameworks}`; on Linux the libraries go in `lib/` (needs
`patchelf`), and on Windows the DLLs beside `tuitron-host` are copied.

The oldest macOS an app runs on is `minimum_system_version`, or the newest one any program or library in it was built
for, if that's later; `tuitron build` says so when it is. The `tuitron` from a release is built for macOS 12. One built from
source with Homebrew's SDL makes apps for your version of macOS and later.

## Bundling your program

`exec` puts one file in the app. `command` puts nothing in: the app runs what's installed, so it only works on machines
that have it, and `tuitron build` warns about that. The same goes for an `exec` that's a script needing Python or Node.
To share an app, make the program a single file first and point `exec` at it:

| Written in | Make one file with |
|---|---|
| Go, Rust, C++ | the normal build |
| Python | [PyInstaller](https://pyinstaller.org): `pyinstaller --onefile` |
| Node, Bun | [Bun](https://bun.sh/docs/bundler/executables): `bun build --compile` |
| Deno | [`deno compile`](https://docs.deno.com/runtime/reference/cli/compile/) |

## Title bar

`window.titlebar` sets how the top of the window looks:

| Style | What you see |
|---|---|
| `transparent` (default) | The bar takes the app's own background, with no line under it, so the window is one surface. The title stays in the middle. The program starts below the bar. |
| `inline` | No bar. The window buttons sit in the program's first row, centred on it, like a modern app's toolbar. |
| `none` | No bar and no window buttons. ⌘W and ⌘Q still close the app. |
| `native` | The system's own title bar. |

With `inline` and `none`, pressing where the program's first row has nothing drawn drags the window, and a double-click
there zooms it (or minimises it, as set in System Settings), as on a title bar. Where the program drew something,
the click goes to the program.

Programs are told the style in `TUITRON_TITLEBAR`, and for `inline`, how many columns of the first row the window
buttons cover in `TUITRON_TITLEBAR_COLS`, so ones that know about TUItron can start their first row after them or leave it
for a title. Programs that don't know (most TUIs) look best with `transparent`, or `inline` when their first row is
empty, as Claude Code's is.

The styles are macOS only for now. On Linux and Windows `transparent` and `inline` keep the system's bar, and `none`
removes the window's frame (drag the blank first row to move it).

## In the menu bar

`mode = "menubar"` makes the app a dropdown under an icon in the menu bar, with no Dock icon. It needs no change to the
program. On Windows it's the notification area (the tray), with no taskbar button. Windows puts new icons in
the overflow behind the ^ until the user drags them out. On Linux the app opens a window.

```toml
[window]
mode = "menubar"
hotkey = "ctrl+alt+g"           # optional: shows and hides it from any app
menubar_icon = "menubar.png"    # optional: black on clear, about 36x36; the default is a terminal symbol
```

Clicking the icon, the shortcut, or a click in another app hides it, and the program keeps running. When the program quits
(`q` in most TUIs), the app stays in the menu bar and opening it starts the program again. Right-click the icon for Quit.
`hotkey` works for ordinary windows too.

## Native features and agents

Programs can add menus, file dialogs, settings, badges and notifications: see [the native API](native-api.md). AI agents
can use the app, if you turn that on and the user agrees: see [agents](agents.md).

## Sharing it

`tuitron build` signs the app with `macos.sign`, ad hoc by default. Macs other than yours refuse ad hoc apps. To hand
the app out you need a Developer ID Application certificate from Apple, and Apple has to notarize the app. Each
developer notarizes with their own Apple account; tuitron only runs Apple's `notarytool` for them, and their
credentials never go in `tuitron.toml`.

On your own Mac, save credentials in the keychain once and name the profile in the config:

```
security find-identity -v -p codesigning                 # your identity's name
xcrun notarytool store-credentials my-notary-profile     # asks for Apple ID, team and an app-specific password
```

```toml
[macos]
sign = "Developer ID Application: Your Name (TEAMID)"
notarize = "my-notary-profile"
```

`tuitron package` then signs every binary inside out with the hardened runtime and a secure timestamp, makes a disk image
with an Applications link, signs it, uploads it to Apple, waits for the verdict and staples the ticket, so it opens
without warnings, even offline. If Apple rejects it, Apple's report is printed.

In CI there's no keychain, so credentials come from environment variables (secrets), which win over a profile:

| | |
|---|---|
| `TUITRON_NOTARY_KEY`, `TUITRON_NOTARY_KEY_ID`, `TUITRON_NOTARY_ISSUER` | App Store Connect API key: the `.p8` file's path or its text; the issuer only for team keys. Preferred. |
| `TUITRON_NOTARY_APPLE_ID`, `TUITRON_NOTARY_TEAM_ID`, `TUITRON_NOTARY_PASSWORD` | Apple ID and an app-specific password |

Set `notarize = true` to notarize with these alone. Key text is written to a private temporary file for the run and
removed afterwards, including when the run is interrupted.

Notarizing can also be done on its own, or later:

```
tuitron package --no-notarize                # signed .dmg, not notarized yet
tuitron notarize                             # notarize package's .dmg (or: tuitron notarize path/to/file.dmg|.pkg|.zip|.app)
tuitron notarize --no-wait                   # upload and return; the submission id is kept beside the file
tuitron notarize --check                     # staple it once accepted; exits 3 while Apple is still checking
```

`tuitron package --no-wait` uploads without waiting too. `--sign`, `--profile`, `--notarize` and `--no-notarize`
override the config for one run. On Linux `package` makes an AppImage (needs `appimagetool`).
On Windows it makes a zip and an installer: see below.

### On Windows

`tuitron build` puts `app.icon` (the same `.png` as elsewhere) and the app's name and version inside the `.exe`, so Explorer,
the taskbar, the tray and Task Manager show them.

`tuitron package` makes `My-TUI-1.0.0.zip`, and, with [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3 or later on your machine
(`winget install JRSoftware.InnoSetup`), `My-TUI-1.0.0-Setup.exe`. The installer:

- installs for the current user, into `%LOCALAPPDATA%\Programs`, so it doesn't ask for an administrator;
- adds a Start menu entry, and offers a desktop icon and, for tray apps, opening at sign-in;
- closes the app if it's open and replaces it, when it's run again with another version;
- uninstalls from Settings > Apps. Files the app itself made elsewhere stay.

Don't change `app.id` between versions: it's how Windows knows they're the same app. `tuitron` doesn't sign either file yet, so
SmartScreen may warn people. If you have a certificate, sign them with `signtool`.

## Updates

Apps can update themselves from a feed you host: add an `[update]` section, then publish each version with
`tuitron release`. See [updates.md](updates.md).

## In the window

On macOS the app has a menu bar of its own: the app menu (About, Hide, Quit), Edit (Copy, Paste, Select All, plus the
system's Dictation and Emoji & Symbols), View (zoom and full screen) and Window. Linux and Windows have none of
their own, only what [programs add](native-api.md) on Windows; the same commands are on Ctrl+Shift with the letter.

| | macOS | Linux, Windows |
|---|---|---|
| Copy, paste, select all | Cmd-C, Cmd-V, Cmd-A | Ctrl+Shift+C, V, A |
| Zoom in, out, actual size | Cmd-=, Cmd--, Cmd-0 | Ctrl+Shift+=, -, 0 |
| Full screen; minimize | Ctrl-Cmd-F; Cmd-M | Ctrl+Shift+M (minimize) |
| Quit; close | Cmd-Q; Cmd-W | Ctrl+Shift+Q; W |

- **Selecting text:** drag to select, double-click for a word, triple-click for a line, and hold Option (Alt) for a
  rectangle. Dragging past the top or bottom scrolls. When the program reads the mouse itself, hold Shift to select.
  Typing or clicking clears the selection. Apps made with the TUItron library draw their text as pixels, so they handle
  selection themselves.
- **Typing in other languages:** input methods (Japanese, Chinese, Korean, held-down accents) work, with the text being
  composed drawn at the cursor and the system's candidate list beside it. Keys the input method uses aren't sent to
  the program.
- **Dropping files** onto the window types their paths, quoted for a shell, as terminals do.
- **From the program:** desktop notifications (OSC 9 and OSC 777) show through the Notification Center while the app
  isn't in front; macOS asks the user once whether the app may notify. They need a bundled app (`tuitron build`) and
  aren't shown on Linux yet. Programs can write text to the clipboard (OSC 52) but never read it. The bell
  bounces the Dock icon (flashes the taskbar elsewhere) when the window is in the background.
- **Drawing its own pixels:** a program can skip the terminal and draw straight into the window, with input as events
  ([drawing mode](drawing-mode.md)). Apps made with the TUItron library do this by themselves. In drawing mode, Paste
  and dropped files reach the program as paste events, and the window has no text selection of its own.
- **When the program fails:** if it exits with an error or crashes, the window stays open with its last output and the
  exit code, so it can be read and copied. Return or Esc closes it. A normal exit, or Ctrl-C, closes the window.
- **Quitting:** closing the window, Quit, or SIGTERM, SIGHUP or SIGINT to the host ends the program too.

`tuitron-host --help` lists the host's own flags, which override the config. `TUITRON_HOST_LOG=path` logs input events and
the bytes sent for them.
