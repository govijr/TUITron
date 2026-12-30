# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.2.0] - 2026-12-30

The first release. TUItron turns terminal programs into desktop apps, without Electron.

The same app is **9 MB with TUItron and 263 MB with Electron**, and prints a million lines 4.4 times faster
([how that was measured](https://github.com/govijr/TUITron/blob/main/bench/README.md)). Documentation: **[tuitron-docs.vercel.app](https://tuitron-docs.vercel.app)**

```sh
brew install govijr/tap/tuitron
```

Or `curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh`. On Windows, unzip
`tuitron-windows-x86_64.zip`.

### Desktop apps
- **Any TUI, in any language.** `tuitron init`, `run` and `package` make a real app from a command or a program: a `.dmg` on
  macOS, a `Setup.exe` on Windows (with Inno Setup) and an AppImage on Linux. Libraries go inside, and signing and Apple's
  notarization are built in ([guide](https://github.com/govijr/TUITron/blob/main/docs/desktop.md)).
- **In the menu bar.** `mode = "menubar"` makes it a dropdown with a global shortcut, on macOS and in the Windows tray.
- **[Native API](https://github.com/govijr/TUITron/blob/main/docs/native-api.md).** Menus, file dialogs, a settings window, badges, progress and notifications for
  programs that stay TUIs, with clients for Python, Node, Go and Rust.
- **[Agents](https://github.com/govijr/TUITron/blob/main/docs/agents.md).** Switched on, an app is an MCP server that AI agents can use once its user agrees.
- **[Updates](https://github.com/govijr/TUITron/blob/main/docs/updates.md).** Apps update themselves from a signed feed you host.
- **At home on the desktop.** Text selection, input methods, dropped files, zoom, four title bar styles, kitty graphics, and
  fonts for the symbols yours don't have. A program that crashes leaves its output on the screen.

### Terminal apps
- **[The library](https://github.com/govijr/TUITron/blob/main/docs/library.md).** C++20, drawn with real pixels: layout, proportional type, controls, tables, charts,
  images and animation. For macOS and Linux, built from source.
- **[Drawing mode](https://github.com/govijr/TUITron/blob/main/docs/drawing-mode.md).** In TUItron's own window, programs can draw straight to the screen.

### Known limits
- Windows is a beta: it's tested in real windows on every change, but few people have used it by hand. Its files aren't
  signed, so SmartScreen may warn. Drawing mode and the library don't run there yet.
- On Linux there's no menu bar mode, and the native API has only file dialogs. Its archives need glibc 2.39 or later.
- The macOS commands aren't notarized. Homebrew and the install script aren't affected; an archive downloaded with a browser
  needs `xattr -dr com.apple.quarantine tuitron`.

## [0.1.0]

### Added
- The TUItron library, its examples (hello, gallery, globe, sysmon, mag), and `tuitron-host` with the `tuitron` CLI.
