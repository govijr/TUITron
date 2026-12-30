# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- The menu bar: `window.mode = "menubar"` makes any TUI a dropdown under an icon in the macOS menu bar, and
  `window.hotkey` shows and hides an app from anywhere ([docs/desktop.md](docs/desktop.md#in-the-menu-bar)).
- The native API ([docs/native-api.md](docs/native-api.md)): terminal programs can add menus, file dialogs, a settings
  window, a badge, progress and notifications with buttons. Clients for Python, Node, Go and Rust are in `clients/`.
- Agents ([docs/agents.md](docs/agents.md)): with `[agent] enabled = true`, AI agents can use an app through MCP once its
  user agrees. `axtui mcp`, or a built app with `--mcp`, is the server.
- `axtui build` and `axtui package` warn when an app runs something that isn't inside it, such as Python or Node.

- Windows: the tray (`mode = "menubar"`), global shortcuts, the native API and agents, over named pipes only the user can
  open. CI drives the real window there.

- Windows: `app.icon` and the app's name and version go into the `.exe`, and `axtui package` makes an installer
  (`Setup.exe`) when Inno Setup is there.
- Windows: apps update themselves from the same signed feed as on macOS and Linux ([docs/updates.md](docs/updates.md)).

### Fixed
- Windows: names and paths with letters outside English came out garbled.
- Windows: the window never noticed that its program had ended; tools installed as `.cmd` files (npm's) couldn't be started;
  opening an app also opened a console; and the title was the program's path.
- `axtui init python3 -m myapp` failed with "unknown option -m". Everything after the program is now passed to it, and
  a command that uses files in the project's folder is started there. So options for `init` go before the program.
- A program that failed closed its window at once. The window now stays open with its last output and the exit code.
- Apps said they ran on macOS 12 even when their libraries were built for a later one. The app now lists the version it
  really needs, and `axtui build` says so.

## [0.2.0] - 2026-12-14

### Added
- Releases: a `v*` tag builds AXTUI Desktop for macOS (arm64, x86_64; macOS 12+), Linux (x86_64, arm64) and Windows
  (x86_64) and makes a draft GitHub release of self-contained archives with checksums and a Homebrew formula.
  Install with `install.sh` or `brew install govijr/tap/axtui` ([docs/releasing.md](docs/releasing.md)).
- `axtui-dist` lays out such an archive: `bin/` with `axtui` and `axtui-host`, `lib/` with SDL3 and what it needs.
  `axtui build` bundles libraries from wherever the host's are, so apps built from a release are self-contained too.
- Title bar styles (`window.titlebar`, [docs/desktop.md](docs/desktop.md#title-bar)): `transparent` (the default)
  colours the bar like the app and drops its line, `inline` puts the window buttons in the program's first row, `none`
  hides both. With `inline` and `none` the blank parts of the first row drag the window. macOS only so far.
- Demos ([demos/](demos/README.md)): Claude Code, fix-storage and yazi as desktop apps, one `axtui.toml` each.
- AXTUI Desktop finds a font for characters its fonts don't have (symbols, other scripts, Nerd Font icons) by asking
  macOS, instead of showing boxes.
- The library runs on Linux: text is drawn with FreeType and shaped with HarfBuzz (kerning, ligatures, combining
  marks), fonts are found with Fontconfig, with fallback fonts for missing characters and colour emoji, and pictures
  are read with stb_image. `-DAXTUI_TEXT=freetype` uses it on macOS too. The examples except sysmon build there.
- Built-in updates ([docs/updates.md](docs/updates.md)): apps check a feed you host, download and verify the new
  version in the background, and ask to restart into it, or install it at quit. Updates are signed with Ed25519 over
  the archive, the app's id, the version and the platform. There's a Check for Updates… menu item. `axtui keygen` makes the
  signing key, and `axtui release` builds, signs and writes the feed. macOS and Linux (AppImage); not Windows yet.
- Drawing mode ([docs/drawing-mode.md](docs/drawing-mode.md)): inside AXTUI Desktop, programs draw their pixels into
  memory shared with the window and get input as JSON events over a socket, with no escape codes in between. Apps made
  with the library use it by themselves and still use the kitty graphics protocol in terminals; any language can use
  it from the documented protocol. The globe example uses about 2.7× less CPU this way (macOS and Linux; not Windows yet).
- AXTUI Desktop feels like a native app:
  - Text selection with the mouse (cells, words, lines, rectangles, scrolling while dragging), Copy and Select All.
  - A macOS menu bar: app, Edit, View and Window menus with the standard shortcuts.
  - Input methods: the text being composed is drawn at the cursor, and the candidate list opens beside it.
  - Dropping files onto the window types their quoted paths.
  - Desktop notifications from programs (OSC 9, OSC 777) on macOS, clipboard writes (OSC 52; reads are refused),
    and the bell bounces the Dock icon while the window is in the background.
  - Tests for AXTUI Desktop (`desktop/tests`).
- `axtui package`: bundles the shared libraries an app needs, signs with a Developer ID and the hardened runtime, and
  makes a `.dmg` (an AppImage on Linux, a zip on Windows).
- `axtui notarize`: notarizes with Apple using a keychain profile or CI credentials, with `--no-wait` and `--check`.
- MIT license, contributing guide, changelog and CI.

### Changed
- The repository is split into `lib/` (with `include/` and `src/`), `desktop/` (`config/`, `host/`, `cli/`) and one
  folder per example with its own tests. All programs are built into `build/bin`.
- The GX interface prototype moved out of this repository.

### Fixed
- AXTUI Desktop apps kept the display from sleeping (SDL's default for games).
- Emoji in AXTUI Desktop were drawn several times larger than a cell.
- Programs in AXTUI Desktop were given the `PWD` of whatever opened the app, so ones that trust it (such as yazi)
  started in the wrong folder.
- `axtui-host` ignored SIGTERM and SIGHUP on macOS; they now quit the app and the program inside it.

## [0.1.0]

### Added
- The AXTUI library, its examples (hello, gallery, globe, sysmon, mag), and `axtui-host` with the `axtui` CLI.
