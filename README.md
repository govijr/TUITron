# AXTUI

**Ship terminal apps as real desktop apps, from any language, in a few megabytes.**

AXTUI has two parts that work together or on their own:

| | |
|---|---|
| **[AXTUI Desktop](docs/desktop.md)** (`axtui`, `axtui-host`) | Packages any terminal UI program (Python, Go, Rust, Node, C++…) as a signed desktop app with its own window, no terminal app needed. Builds `.app`/`.dmg` with signing and notarization on macOS, AppImages on Linux and zips on Windows. Built on [libghostty-vt](https://github.com/ghostty-org/ghostty) and SDL3. |
| **[The library](docs/library.md)** (`libaxtui`) | A small C++20 library for terminal apps drawn with real pixels: layout, text set with real fonts, controls, charts, images and animation, sent through the kitty graphics protocol. No Node, React or Rust. |

The packaged gallery app is about 11 MB, and `hello` is 155 KB.

> **Status: early.** macOS is where it's used and tested most. Windows is a beta: CI runs real programs in real windows
> there, with the tray, native API, agents and an installer, but it has had little use by hand, apps don't update themselves, and the
> library and drawing mode don't run. Linux is built and tested in CI, and hasn't been tried by hand.

## Install

```sh
brew install govijr/tap/axtui                                            # macOS or Linux
curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh   # or without Homebrew
```

On Windows, unzip `axtui-windows-x86_64.zip` from the [latest release](https://github.com/govijr/TUITron/releases/latest).
Releases run on macOS 12+, glibc 2.39+ Linux (Ubuntu 24.04, Fedora 40, Debian 13) and Windows 10+, and need nothing
else installed.

## Quick start

Ship an existing TUI as an app:

```sh
cd path/to/my-tui
axtui init python3 -m mytui                # writes axtui.toml
axtui run                                  # try it in a window
axtui package                              # dist/My-tui-0.1.0.dmg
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
#include "axtui/axtui.hpp"
using namespace axtui;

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
| [`gallery`](examples/gallery) | every widget, chart and drawing primitive; also packaged as `build/AXTUI Gallery.app` |
| [`globe`](examples/globe) | Living Earth: a globe with real day and night and live USGS earthquakes |
| [`sysmon`](examples/sysmon) | this Mac's CPU, memory, network and processes, and a benchmark tool |
| [`mag`](examples/mag) | Markdown set as magazine pages, with justified columns and pull quotes |

## Repository layout

```
lib/                 libaxtui
  include/axtui/       public headers
  src/                 implementation
desktop/             AXTUI Desktop (cross-platform)
  config/              reading axtui.toml, shared by the host and the CLI
  host/                axtui-host: the window (SDL3, SDL3_ttf, libghostty-vt, PTY)
  cli/                 axtui: init, run, check, build, package, notarize
clients/             the native API for Python, Node, Go and Rust
examples/<name>/     example apps, each with its own README and tests/
tests/               the library's tests, and a fake kitty-graphics terminal that checks what apps send
cmake/               shared build settings and axtui_bundle()
docs/                library and desktop guides
```

## Build options

| Option | Default | |
|---|---|---|
| `AXTUI_BUILD_LIBRARY` | on (macOS) | libaxtui |
| `AXTUI_BUILD_DESKTOP` | on | `axtui` and `axtui-host`; needs SDL3, SDL3_ttf and zig 0.17 |
| `AXTUI_BUILD_EXAMPLES` | on with the library | the example apps |
| `AXTUI_BUILD_TESTS` | on when top level | the tests |
| `AXTUI_SANITIZE` | off | ASan and UBSan |

Programs go in `build/bin`. To use the library in your own CMake project, `add_subdirectory(path/to/AXTUI)` and link
to `axtui::axtui`. On Linux and Windows, `cmake -S . -B build` builds AXTUI Desktop only.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

[MIT](LICENSE). AXTUI Desktop uses [libghostty-vt](https://github.com/ghostty-org/ghostty) (MIT),
[SDL3](https://libsdl.org) (zlib) and [toml++](https://github.com/marzer/tomlplusplus) (MIT). The globe's land map is
[Natural Earth](https://www.naturalearthdata.com) (public domain).
