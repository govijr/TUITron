# The TUItron library

A small C++20 library for terminal apps drawn with real pixels, through the kitty graphics protocol. It runs on macOS
(text is drawn with Core Text) and Linux (FreeType, HarfBuzz and Fontconfig), in a terminal with the kitty graphics
protocol. Elsewhere it says why it can't start and
leaves the screen alone. tmux and screen aren't supported.

This is a whole app ([`examples/hello/main.cpp`](../examples/hello/main.cpp)):

```cpp
#include "tuitron/tuitron.hpp"
using namespace tuitron;

int main() {
  int count = 0;
  return run([&](Ui& ui) {
    if (ui.pressed('q')) ui.quit();
    return col({text("Hello, pixels", ui.theme.strong, true).scale(2), button(ui, "Clicked " + std::to_string(count), [&] { ++count; }, true, "count")})
        .gap(ui.lh).pad(ui.ch * 4, ui.lh * 2);
  });
}
```

Run `./build/bin/gallery` to see everything below. In CMake, `add_subdirectory(path/to/TUITron)` and link to `tuitron::tuitron`; then include `tuitron/tuitron.hpp`.

**The function you pass to `run()` returns what's on the screen.** It runs after input and for every frame, so keep it
quick. Keep state outside it, or in `ui.state<T>(id)`. Handlers such as `on_click` run later: capture your app's state by
reference, but anything declared inside the function by value.

| | |
|---|---|
| **Layout** | `row`, `col`, `layers`, `scroll`, `spacer`; then `.grow()`, `.gap()`, `.pad()`, `.width()`, `.height()`, `.align()`, `.center()`, `.fill()`, `.border()`, `.hover()` |
| **Text** | `text`, `rich`, `markdown`; `.scale(2)` for size, `.clip()` for one line |
| **Print type** | `Face` (`face.hpp`), a proportional font; `prepare` and `break_lines` (`flow.hpp`) set paragraphs in lines of any widths, greedily or with Knuth and Plass |
| **Controls** | `button`, `toggle`, `slider`, `tabs`, `input` (one line), `menu` |
| **Containers** | `panel`, `scroll_view`, `modal`, `key_hints` |
| **Data** | `list` and `table`, which only make the rows that show |
| **Charts** | `line_chart`, `bar_chart`, `dot_chart`, `ring_chart` |
| **Dots** | `dot_matrix`, `dot_meter`, `dot_spinner` |
| **Images** | `load_image` and `image` (a `Picture` keeps its scaled copy; share it between frames) |
| **Drawing** | `custom(width, height, draw)` gives you a `Canvas`: `rect`, `border`, `line`, `gradient`, `area`, `ring`, `dot`, `image`, `pixel`. Use `font.draw` for text |
| **Input** | `ui.pressed()`, `ui.down()`, `.on_click()`, `.on_mouse()` (with drags), `.on_key()` (when focused). Tab moves the focus |
| **Motion** | `ui.animate(id, target)`, `ui.next_frame()`, `ui.now`, `ui.dt` |
| **Other** | `ui.theme`, `ui.copy()`, and `ui.post()`, which is the only one other threads can call |

- **Sizes** are in pixels. Use `ui.ch` (the width of a character) and `ui.lh` (the height of a line), so that the app
  follows the terminal's zoom. Inside a panel, pass `ui.raised()` to widgets that only draw, so they stand out from it.
- **Focus:** the first control starts focused and gets keys first. If that's a text field, it types letters instead of
  using them as shortcuts. Ctrl-C always quits, unless `ctrl_c_quits` is off.
- **Lists, tables, charts and images** fill the height they're given. The window has a set height, so use `.grow()` all
  the way down to them, or `.height()`.
- **Games:** set `RunOptions::loop.held_keys`, use `ui.down('w')` and call `ui.next_frame()` each frame. It's exact in
  terminals with the kitty keyboard protocol (`ui.held_keys` says so). Elsewhere it's a guess from repeated key presses:
  holding a key can stutter, and usually only the last key pressed repeats. Frame rates go up to 120 (`loop.fps`).
- **Tests:** `tuitron/test.hpp` has a `Tester`, which types, clicks, moves time forward and saves screenshots, without a
  terminal.
- **More control:** implement `App` (`loop.hpp`) instead of passing a function to `run()`.

## Speed and size

Measured on an Apple Silicon Mac, with the gallery. Times are averages for building and drawing a frame, but not for
sending it to the terminal. At 60 frames a second there are 16.7 ms for both.

| Page | 1870×1296 | 3400×2160 |
|---|---|---|
| Controls | 1.0 ms | 1.8 ms |
| Four charts, animated | 2.2 ms | 6.0 ms |
| A million rows, scrolling | 0.4 ms | 0.8 ms |
| 1,380 glowing dots, an image and shapes, animated | 2.0 ms | 6.3 ms |

`hello` is 155 KB, and the gallery is about 300 KB (stripped). On macOS they only use libraries that come with it.

On Linux the library needs FreeType, HarfBuzz, Fontconfig and zlib (on Ubuntu, `libfreetype-dev libharfbuzz-dev
libfontconfig-dev zlib1g-dev`). Fonts come from Fontconfig: the terminal's font name if it's installed, or else
`monospace`; characters a font doesn't have come from one that does, and emoji in colour. Pictures are read with
stb_image (PNG, JPEG, the first frame of a GIF, BMP), so HEIC and the like are macOS only. `-DTUITRON_TEXT=freetype`
uses the Linux text on macOS too, to try it there.

## How it works

1. `node` lays out rows and columns, and `canvas` and `font` draw them into a pixel buffer. Core Text (on Linux,
   FreeType and HarfBuzz) draws each character once. Its size comes from the terminal's cell width, so text matches the terminal's zoom.
2. Inside TUItron Desktop, the buffer goes straight into memory shared with the window, and only the rows that changed
   are copied ([drawing mode](drawing-mode.md)); input arrives as events from the window. Nothing in the app changes.
   In a terminal, `presenter` splits the buffer into tiles and sends only those that changed. It compresses them on several cores
   and sends them in the terminal's input. Each new tile is shown before the old one is deleted, so nothing flickers.
   Apps draw at most 60 frames a second, or 20 over SSH.
3. `loop` sleeps until there is input, a `wake()` or the next animation frame. It does nothing while the screen is still.
4. `terminal` checks what the terminal supports before changing anything. It puts everything back on exit, on SIGTERM,
   SIGHUP and SIGINT, and after a crash. It can't after SIGKILL.

## When nothing shows

- **Shared memory** is faster, but only used with `TUITRON_SHM=1`. Some terminals say they can read it, then show
  nothing and report no error: Rex 1.0.2 does. If a terminal does report errors, the library switches back by itself.
- **`TUITRON_LOG=<file>`** writes what the terminal said during its checks, which way images are sent, and the size of
  the first frames. Send it along with a bug report.
- **`TUITRON_NO_DIRECT=1`** makes an app in TUItron Desktop draw through the terminal, as it would anywhere else, instead of
  in [drawing mode](drawing-mode.md).
