# AXTUI Desktop: TUI programs as desktop apps

`axtui` packages any terminal UI program (AXTUI or not, in any language) as a desktop app that opens in its own window,
with no terminal app. `axtui-host` is what runs inside the app: it uses
[libghostty-vt](https://github.com/ghostty-org/ghostty) (pinned to `vt-1.1.0`) as the terminal, SDL3 for the window and
input, and SDL3_ttf for text. It draws kitty graphics, so AXTUI apps work in it. Both are written for macOS, Linux and
Windows, but so far only macOS has been built and run; the Windows ConPTY code is untested.

```
brew install zig sdl3 sdl3_ttf          # zig 0.17.x builds libghostty-vt
cmake -S . -B build && cmake --build build -j
export PATH="$PWD/build/bin:$PATH"     # axtui and axtui-host

cd my-tui
axtui init ./my-tui                     # or: axtui init python3 -m myapp
axtui run                               # try it in a window
axtui build                             # dist/My TUI.app (a folder on Linux and Windows)
axtui package                           # dist/My-TUI-1.0.0.dmg (.AppImage on Linux, .zip on Windows)
```

`axtui check` shows what the config resolves to. The repo's own gallery is packaged the same way, as
`build/AXTUI Gallery.app`, by `axtui_bundle()` in [`cmake/AxtuiBundle.cmake`](../cmake/AxtuiBundle.cmake).

## axtui.toml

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
font = "fonts/Mono.ttf"       # default: Menlo, Consolas or DejaVu Sans Mono
font_size = 13
padding = 4
background = "16161a"
foreground = "e6e6e6"

[env]
MYTUI_MODE = "desktop"

[macos]
sign = "Developer ID Application: Your Name (TEAMID)"   # default "-": ad hoc, opens only on this Mac
notarize = "my-notary-profile" # keychain profile, or true for AXTUI_NOTARY_* variables only
entitlements = "entitlements.plist"
minimum_system_version = "12.0"
category = "public.app-category.developer-tools"
```

A built app holds the host (renamed after the app), the program and its files under `app/`, a copy of the config with
paths relative to it, and every shared library the host and a native program need that the OS doesn't provide (SDL,
FreeType, HarfBuzz and theirs), relinked by relative paths. So it runs on machines without Homebrew or any packages.
On macOS that's `Name.app/Contents/{MacOS,Resources,Frameworks}`; on Linux the libraries go in `lib/` (needs
`patchelf`), and on Windows the DLLs beside `axtui-host` are copied.

## Sharing it

`axtui build` signs the app with `macos.sign`, ad hoc by default. Macs other than yours refuse ad hoc apps. To hand
the app out you need a Developer ID Application certificate from Apple, and Apple has to notarize the app. Each
developer notarizes with their own Apple account; axtui only runs Apple's `notarytool` for them, and their
credentials never go in `axtui.toml`.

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

`axtui package` then signs every binary inside out with the hardened runtime and a secure timestamp, makes a disk image
with an Applications link, signs it, uploads it to Apple, waits for the verdict and staples the ticket, so it opens
without warnings, even offline. If Apple rejects it, Apple's report is printed.

In CI there's no keychain, so credentials come from environment variables (secrets), which win over a profile:

| | |
|---|---|
| `AXTUI_NOTARY_KEY`, `AXTUI_NOTARY_KEY_ID`, `AXTUI_NOTARY_ISSUER` | App Store Connect API key: the `.p8` file's path or its text; the issuer only for team keys. Preferred. |
| `AXTUI_NOTARY_APPLE_ID`, `AXTUI_NOTARY_TEAM_ID`, `AXTUI_NOTARY_PASSWORD` | Apple ID and an app-specific password |

Set `notarize = true` to notarize with these alone. Key text is written to a private temporary file for the run and
removed afterwards, including when the run is interrupted.

Notarizing can also be done on its own, or later:

```
axtui package --no-notarize                  # signed .dmg, not notarized yet
axtui notarize                               # notarize package's .dmg (or: axtui notarize path/to/file.dmg|.pkg|.zip|.app)
axtui notarize --no-wait                     # upload and return; the submission id is kept beside the file
axtui notarize --check                       # staple it once accepted; exits 3 while Apple is still checking
```

`axtui package --no-wait` uploads without waiting too. `--sign`, `--profile`, `--notarize` and `--no-notarize`
override the config for one run. On Linux `package` makes an AppImage (needs `appimagetool`), and on Windows a zip;
code signing there isn't done yet.

In the window, Cmd (Ctrl+Shift elsewhere) with Q or W quits, V pastes, and = - 0 zoom. `axtui-host --help` lists the
host's own flags, which override the config. `AXTUI_HOST_LOG=path` logs input events and the bytes sent for them.
