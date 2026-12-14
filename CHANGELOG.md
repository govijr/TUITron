# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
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
- `axtui-host` ignored SIGTERM and SIGHUP on macOS; they now quit the app and the program inside it.

## [0.1.0]

### Added
- The AXTUI library, its examples (hello, gallery, globe, sysmon, mag), and `axtui-host` with the `axtui` CLI.
