# Contributing to TUItron

Thanks for helping. Bug reports, fixes, ports and examples are all welcome.

## Building

On macOS:

```sh
brew install zig sdl3 sdl3_ttf
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
ctest --test-dir build --output-on-failure
```

On Linux, install FreeType, HarfBuzz and Fontconfig, and build SDL3 and SDL3_ttf as the `linux` job in
[`.github/workflows/ci.yml`](.github/workflows/ci.yml) does (Ubuntu doesn't package SDL3 yet).

`-DTUITRON_SANITIZE=ON` builds with ASan and UBSan. A local checkout of Ghostty in `third_party/ghostty` is used instead
of downloading it.

## Where things go

- **Library** code goes in `lib/src`, its public headers in `lib/include/tuitron`. The library knows nothing about the
  examples or the desktop runtime.
- **TUItron Desktop** goes in `desktop/`. Keep platform code behind small interfaces such as `pty.hpp`
  (`pty_posix.cpp`, `pty_windows.cpp`).
- **Examples** each get a folder in `examples/` with a `CMakeLists.txt`, a `README.md` and their tests in `tests/`.
  Add it to `examples/CMakeLists.txt`.
- **Tests:** library unit tests go in `tests/unit.cpp`, and `tests/terminal_test.py` runs apps in a fake terminal.
  `tuitron/test.hpp` has a `Tester` that types, clicks, moves time forward and saves screenshots, without a terminal.

## Pull requests

- Keep each pull request to one change, with a test when the behavior changes.
- The build must stay free of warnings, and `ctest` must pass.
- Follow the style of the code around your change: C++20, two-space indents, lines up to 120 columns.
- Update the docs (`docs/`, or the example's README) when you change something people use.
- Add a line to the Unreleased section of `CHANGELOG.md`.

## Help wanted

- **Linux:** running TUItron Desktop and the examples there by hand, and drawing mode and updates on Wayland and X11.
- **Windows:** running and fixing the ConPTY code in `desktop/host/pty_windows.cpp`, and code signing.

By contributing you agree that your contributions are licensed under the [MIT License](LICENSE).
