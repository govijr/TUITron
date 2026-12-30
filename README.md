# TUItron

**Desktop & terminal apps, without Electron.** Ship any TUI as a real desktop app, from any language, in a few megabytes.

**[Documentation](https://tuitron-docs.vercel.app)** · [29× smaller than Electron](bench/README.md)

TUItron has two parts that work together or on their own:

| | |
|---|---|
| **[TUItron Desktop](docs/desktop.md)** (`tuitron`, `tuitron-host`) | Packages any terminal UI program (Python, Go, Rust, Node, C++…) as a signed desktop app with its own window, no terminal app needed. Builds `.app`/`.dmg` with signing and notarization on macOS, AppImages on Linux and installers on Windows. Built on [libghostty-vt](https://github.com/ghostty-org/ghostty) and SDL3. |
| **[The library](docs/library.md)** (`libtuitron`) | A small C++20 library for terminal apps drawn with real pixels: layout, text set with real fonts, controls, charts, images and animation, sent through the kitty graphics protocol. No Node, React or Rust. |

The packaged gallery app is about 11 MB, and `hello` is 155 KB.

> **Status: early.** macOS is where it's used and tested most. Windows is a beta: CI runs real programs in real windows
> there, with the tray, native API, agents and an installer, but it has had little use by hand, and the library and
> drawing mode don't run. Linux is built and tested in CI, and hasn't been tried by hand.

## Install

```sh
brew install govijr/tap/tuitron                                          # macOS or Linux
curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh   # or without Homebrew
```

On Windows, unzip `tuitron-windows-x86_64.zip` from the [latest release](https://github.com/govijr/TUITron/releases/latest).
Releases run on macOS 12+, glibc 2.39+ Linux (Ubuntu 24.04, Fedora 40, Debian 13) and Windows 10+, and need nothing
else installed.

## Quick start

Ship an existing TUI as an app:

```sh
cd path/to/my-tui
tuitron init python3 -m mytui              # writes tuitron.toml
tuitron run                                # try it in a window
tuitron package                            # dist/My-tui-0.1.0.dmg
```

`init` with a command, as here, makes an app that runs the Python and `mytui` you have installed. To give the app to other
people, make your program a single file and [bundle that](docs/desktop.md#bundling-your-program).

To build from source instead (needed for the library and examples):

```sh
brew install zig sdl3 sdl3_ttf             # zig 0.17.x builds libghostty-vt
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure # about a minute and a half
export PATH="$PWD/build/bin:$PATH"
```

Or write a pixel app with the library ([`examples/hello/main.cpp`](examples/hello/main.cpp)):

```cpp
#include "tuitron/tuitron.hpp"
using namespace tuitron;

int main() {
  int count = 0;
  return run([&](Ui& ui) {
    if (ui.pressed('q')) ui.quit();
    return col({text("Hello, pixels", ui.theme.strong, true).scale(2),
                button(ui, "Clicked " + std::to_string(count), [&] { ++count; }, true, "count")})
        .gap(ui.lh).pad(ui.ch * 4, ui.lh * 2);
  });
}
```

```sh
./build/bin/hello      # needs a terminal with the kitty graphics protocol, such as Ghostty or kitty
./build/bin/gallery    # everything the library can draw
```

## More than a window

- **[In the menu bar](docs/desktop.md#in-the-menu-bar)**: `mode = "menubar"` turns any TUI into a dropdown with a global shortcut (macOS, and the tray on Windows).
- **[Native API](docs/native-api.md)**: menus, file dialogs, settings, badges and notifications for programs in Python,
  Node, Go, Rust or anything else. The same program still runs in any terminal.
- **[Agents](docs/agents.md)**: AI agents can use the app through MCP, if you turn it on and the user agrees.

## Examples

| | |
|---|---|
| [`hello`](examples/hello) | the smallest app |
| [`gallery`](examples/gallery) | every widget, chart and drawing primitive; also packaged as `build/TUItron Gallery.app` |
| [`globe`](examples/globe) | Living Earth: a globe with real day and night and live USGS earthquakes |
| [`sysmon`](examples/sysmon) | this Mac's CPU, memory, network and processes, and a benchmark tool |
| [`mag`](examples/mag) | Markdown set as magazine pages, with justified columns and pull quotes |

## Repository layout

```
lib/                 libtuitron
  include/tuitron/     public headers
  src/                 implementation
desktop/             TUItron Desktop (cross-platform)
  config/              reading tuitron.toml, shared by the host and the CLI
  host/                tuitron-host: the window (SDL3, SDL3_ttf, libghostty-vt, PTY)
  cli/                 tuitron: init, run, check, build, package, notarize
clients/             the native API for Python, Node, Go and Rust
bench/               TUItron and Electron, compared
site/                the documentation site
examples/<name>/     example apps, each with its own README and tests/
tests/               the library's tests, and a fake kitty-graphics terminal that checks what apps send
cmake/               shared build settings and tuitron_bundle()
docs/                library and desktop guides
```

## Build options

| Option | Default | |
|---|---|---|
| `TUITRON_BUILD_LIBRARY` | on (macOS) | libtuitron |
| `TUITRON_BUILD_DESKTOP` | on | `tuitron` and `tuitron-host`; needs SDL3, SDL3_ttf and zig 0.17 |
| `TUITRON_BUILD_EXAMPLES` | on with the library | the example apps |
| `TUITRON_BUILD_TESTS` | on when top level | the tests |
| `TUITRON_SANITIZE` | off | ASan and UBSan |

Programs go in `build/bin`. To use the library in your own CMake project, `add_subdirectory(path/to/TUITron)` and link
to `tuitron::tuitron`. On Linux and Windows, `cmake -S . -B build` builds TUItron Desktop only.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

[MIT](LICENSE). TUItron Desktop uses [libghostty-vt](https://github.com/ghostty-org/ghostty) (MIT),
[SDL3](https://libsdl.org) (zlib) and [toml++](https://github.com/marzer/tomlplusplus) (MIT). The globe's land map is
[Natural Earth](https://www.naturalearthdata.com) (public domain).
