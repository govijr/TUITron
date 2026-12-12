# AXTUI

A small C++20 library for making terminal apps that are drawn with real pixels, and a prototype of the interface for GX
(the new name for ax) built with it.
The idea comes from [PixelGUI](https://pixelgui.com/). The code is new, with no Node, React or Rust.

**The GX prototype's agent is scripted.** It reads, runs and changes nothing. It doesn't use or change `../ax`.

```
cmake -S . -B build && cmake --build build -j
./build/hello                                # the smallest app
./build/gallery                              # everything the library can draw
./build/gx-ui                                # the GX prototype
./build/gx-ui --shot approval approval.png   # or start, writing, working, menu, done; no terminal needed
ctest --test-dir build --output-on-failure   # about a minute
```

It needs macOS and a terminal with the kitty graphics protocol. Elsewhere it says why it can't start and leaves the
screen alone. tmux and screen aren't supported. For `gx-ui`, `--font`, `--light`, `--dark` and `--no-motion` change how it looks.

| GX keys | |
|---|---|
| Enter; Shift-Enter or Ctrl-J | send; new line |
| `/` | commands |
| ↑ ↓; Page Up, Page Down or the wheel | earlier prompts; scroll |
| Drag; click a tool call, or Ctrl-O | copy text; show or hide output |
| Esc or Ctrl-C; Ctrl-D | stop; quit |

## The library

This is a whole app ([`examples/hello.cpp`](examples/hello.cpp)):

```cpp
#include "axtui/axtui.hpp"
using namespace axtui;

int main() {
  int count = 0;
  return run([&](Ui& ui) {
    if (ui.pressed('q')) ui.quit();
    return col({text("Hello, pixels", ui.theme.strong, true).scale(2), button(ui, "Clicked " + std::to_string(count), [&] { ++count; }, true, "count")})
        .gap(ui.lh).pad(ui.ch * 4, ui.lh * 2);
  });
}
```

Run `./build/gallery` to see everything below. Link to `axtui` in CMake, and include `axtui/axtui.hpp`.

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
- **Tests:** `axtui/test.hpp` has a `Tester`, which types, clicks, moves time forward and saves screenshots, without a
  terminal.
- **More control:** implement `App` (`loop.hpp`) instead, as GX does.

### Speed and size

Measured on an Apple Silicon Mac, with the gallery. Times are averages for building and drawing a frame, but not for
sending it to the terminal. At 60 frames a second there are 16.7 ms for both.

| Page | 1870×1296 | 3400×2160 |
|---|---|---|
| Controls | 1.0 ms | 1.8 ms |
| Four charts, animated | 2.2 ms | 6.0 ms |
| A million rows, scrolling | 0.4 ms | 0.8 ms |
| 1,380 glowing dots, an image and shapes, animated | 2.0 ms | 6.3 ms |

`hello` is 155 KB, and the gallery and GX are about 300 KB each (stripped). They only use libraries that come with macOS.

## Living Earth

[`examples/globe`](examples/globe) is a globe with real day and night, and the earthquakes reported by the US
Geological Survey (USGS) in the last day, week or month. It asks USGS for new data once a minute, and only gets it again if
it has changed.

```
cmake -S examples/globe -B build-globe && cmake --build build-globe -j
./build-globe/globe                                  # live
./build-globe/globe --file all_day.csv               # a saved feed, without the network
ctest --test-dir build-globe --output-on-failure     # never contacts USGS
```

| Keys | |
|---|---|
| Drag, ← → | turn it |
| Wheel, + − | zoom |
| Click a spike, ↑ ↓ | choose an earthquake, and fly to it |
| 1 2 3 | the last 24 hours (all), 7 days (2.5 and up), or 30 days (4.5 and up) |
| Space; r; q | spin or stop; check now; quit |

- **What it shows:** each earthquake is a spike, taller and redder the stronger it is. Rings pulse around the ones from
  the last hour. While it's spinning, a new one of 4.5 or more takes it there for 12 seconds.
- **The map** is Natural Earth's public domain land map, made into a compact one at half a degree by
  [`make_land.py`](examples/globe/make_land.py). The sun's position is calculated to within about a degree.
- **Data:** columns are found by name, because the feed's order isn't the documented one. Rows other than earthquakes,
  such as quarry blasts, are left out, and names can't hide characters.
- **When things go wrong:** if USGS can't be reached, or sends something it can't use, it keeps the data it has and says
  why. It tries again less often each time, up to every five minutes. It only uses HTTPS, doesn't follow redirects, and
  sends nothing about you.
- **Speed:** at 3400×2160, drawing a frame takes 11 ms with the whole globe in view, and 6 ms zoomed in. While it only
  spins, it draws 30 frames a second, and 60 while you drag it. It's 358 KB, and needs libcurl, which comes with macOS.

### How it works

1. `node` lays out rows and columns, and `canvas` and `font` draw them into a pixel buffer. Core Text draws each
   character once. Its size comes from the terminal's cell width, so text matches the terminal's zoom.
2. `presenter` splits the buffer into tiles and sends only those that changed. It compresses them on several cores
   and sends them in the terminal's input. Each new tile is shown before the old one is deleted, so nothing flickers.
   Apps draw at most 60 frames a second, or 20 over SSH.

### When nothing shows

- **Shared memory** is faster, but only used with `AXTUI_SHM=1`. Some terminals say they can read it, then show
  nothing and report no error: Rex 1.0.2 does. If a terminal does report errors, the library switches back by itself.
- **`AXTUI_LOG=<file>`** writes what the terminal said during its checks, which way images are sent, and the size of
  the first frames. Send it along with a bug report.
3. `loop` sleeps until there is input, a `wake()` or the next animation frame. It does nothing while the screen is still.
4. `terminal` checks what the terminal supports before changing anything. It puts everything back on exit, on SIGTERM,
   SIGHUP and SIGINT, and after a crash. It can't after SIGKILL.

| Folder | |
|---|---|
| `lib/axtui/` | the library, which knows nothing about GX |
| `examples/` | the smallest app, and the gallery |
| `app/` | the interface (`view`), the wordmark (`logo`), what it needs from an agent (`agent.hpp`) and the scripted agent (`demo`) |
| `tests/` | unit tests, and a small terminal that decodes the images and compares them with the renderer's output |

## sysmon

[`examples/sysmon`](examples/sysmon) watches this Mac in the chip style of the video: the CPU cores, memory, network,
CPU cycles, and the processes with their connections. It reads public system interfaces (libproc, Mach and sysctl), plus
`nettop`, which comes with macOS. Nothing needs root, and it contacts no server.

The wall (`w`) is the playful view: a field of chips lit into a shape that keeps moving. The shape is seeded from this
Mac's chip, memory and boot time, so it's the same on every run until a reboot. Each core lights its own band, memory
sets the colours, network sets the network color and arrows, cycles set how fast it morphs, and the chips are labelled with the
busiest process names and the ports of open connections.

```
cmake -S . -B build && cmake --build build -j
./build/examples/sysmon/sysmon                                  # live, in a terminal with the kitty graphics protocol
./build/examples/sysmon/sysmon --dump                           # one reading, as text
./build/examples/sysmon/sysmon --shot sysmon.png --size 120x40  # a picture, without a terminal
./build/examples/sysmon/sysmon --shot wall.png --view wall --at 3  # the wall, three seconds into its motion
ctest --test-dir build -R sysmon --output-on-failure            # the rate maths, the wall, and a check of this Mac's readings
```

### Benchmark an app or command

`sysmon bench` saves a local report containing elapsed time, sampled CPU time, summed process memory
footprint, disk I/O, process count, and a timeline. It tracks the selected process and descendants.

```sh
sysmon bench --output before.bench --scenario 'production build' -- npm run build
sysmon bench --repeat 3 --output after.bench --image after.png --scenario 'production build' -- npm run build
sysmon bench compare before.bench after.bench
sysmon bench --app "Visual Studio Code" --duration 60 --scenario 'idle'
sysmon bench --pid 1234 --duration 60 --scenario 'open and search project'
```

The app must already be running. App matching uses the executable or outer `.app` bundle name; if multiple
roots match, choose a PID. For an unattended timed run use `--no-prompt`. Reports default to a unique
`sysmon-bench-*.bench` file in the current directory. `--image` exports a visual report. With `--repeat`,
the reported numbers are per-metric medians and the timeline and process count come from one representative run.
The command exit status is propagated; failed commands stop repeats.

Samples are estimates, not energy measurements. Very short-lived processes, detached helpers and processes
that exit between samples can be missed; the command root's CPU time also uses its exit accounting. Memory is
the sum of process footprints, so shared usage may be counted more than once. Network counters are off by default;
`--network` opts into `nettop`, and unavailable data is reported as partial. A timed app run ends early if the
selected root exits. Comparisons work best with the same machine, scenario, duration and sampling settings.
CPU, disk and network totals reflect the entire observed run and aren't normalized for duration. Reports include
the command or scenario supplied by the user, so review them before sharing.

In the live dashboard, click a card or press `1`–`4` to inspect it; use left/right in the CPU view to change core.
Select a process and press Enter for its history, related processes and connections. `/` filters by name or PID
(Enter applies, Escape clears), `e` shows recent threshold events, and `s` changes sort. On the wall, `f` changes
the emphasis and `l` toggles its legend. Space pauses, `w` switches views, and `q` quits. Process histories and
events are kept only for this run; their chart times are approximate when sampling intervals vary.

Sysmon checks terminal colors every two seconds. It uses the reported foreground, background and ANSI palette;
when foreground or background is unavailable (including in Rex 1.0.2), it approximates them with ANSI colors 7 and 0.
Other missing colors use AXTUI defaults, and accents may be adjusted for readability. Screenshot mode uses the
default palette because it has no terminal to query.

| Keys | |
|---|---|
| `w` | switch between the dashboard and the wall |
| `s` | change the sort: CPU, cycles, memory, disk or network (dashboard) |
| `r` | start the wall again from a new seed (wall) |
| space | pause |
| `q` | quit |

- **Cycles and instructions** come from the CPU's own counters for each process, so IPC is real.
- **Memory reads** are page-ins and faults: the reads the kernel makes when memory has to be fetched. Hardware counters
  for DRAM traffic and cache misses need root and the kernel's performance counters, so they aren't shown.
- **Network requests** are the sockets each process has open, with their addresses and TCP state, and each process's
  bytes from `nettop`. The HTTP requests themselves need a proxy in the path, so they aren't visible here.
- **Other users' processes**, such as root's, can't be read without `sudo`, so they're left out of the table and totals.
- Addresses are shown as numbers. Names aren't looked up.

## mag

[`examples/mag`](examples/mag) reads Markdown set as magazine pages: a headline in a display face with its lines
balanced, a drop cap, columns justified on one baseline grid, pull quotes across the gutter that both columns wrap
around, pictures with captions, and a glowing circle you drag through the text with the mouse. With no file it shows an
essay about why this is possible in a terminal.

It follows [pretext](https://github.com/chenglou/pretext): every word is measured once, and laying the pages out again
is only arithmetic over those widths. All the pages take well under a millisecond, so they follow the window, the
settings and the circle on every frame.

```
./build/examples/mag/mag                                    # the essay
./build/examples/mag/mag notes.md                           # a file, or - for standard input
./build/examples/mag/mag --shot page.png --size 160x48 --orb  # a picture, without a terminal
ctest --test-dir build -R mag --output-on-failure           # line breaking, Markdown, and what lands on each page
```

| Keys | |
|---|---|
| ← →, space, Page Up and Down, the wheel, a click on either half | turn pages |
| `j` | justify with Knuth and Plass, greedily as browsers do, or not at all |
| `g` | tint each space by how far it stretches, to compare those three |
| `c`; `o`; `+` `-` | columns; the circle; the size |
| `q` | quit |

The Markdown: a short line before the `#` title is the kicker, a `##` right after the title is the deck, and a
paragraph starting `By ` is the byline. In the body, `##` is a heading, `>` a pull quote, `![caption](picture.jpg)` a
picture and `---` a break. Straight quotes become curly, and `--` a dash.

- **Type:** Iowan Old Style for the text, Didot for display and Avenir Next for labels, all with macOS.
  `--serif`, `--display` and `--sans` change them. `--light` sets it on paper.
- Lines break at spaces, and after hyphens and dashes. There is no hyphenation dictionary, so very narrow columns
  stretch more than a book's would.
- Text runs down both sides of the circle, and of a pull quote in one wide column: each line is set on the left, then
  goes on across the gap. A side narrower than seven ems is left empty. Pull quotes move out of the circle's way.

## The wordmark

`logo` holds the GX wordmark as pen strokes, traced from the 512-pixel original (99% overlap, measured as shared area
divided by combined area). It works at any size. The start screen draws it in dots and writes it in stroke order, with
smaller dots along its edges. The header, and windows too small for dots, use the solid version. `--no-motion` skips the
animation.

## Approvals in GX

- The whole command or diff is shown, with hidden and direction-changing characters made visible. A long one starts at
  its first line, and says when there is more to review.
- Answers need Enter, Enter alone does nothing, and pasting never presses it.
- Keys pressed in the first half second are ignored. An unfinished message is put aside, and comes back afterwards.

## Connecting it to ax

Write an `Agent` (`app/agent.hpp`) that runs ax's agent on another thread. Its `ax::Frontend` passes each call on with
`View::post()`, and `approve()` waits until `Agent::answer()` is called. Ctrl-C has to end that wait too.

Still to decide or build:

- **The name.** Only this prototype has been renamed. `../gx` is already a Rust project called `gx`, which uses `~/.gx`.
  ax reads `~/.gx/agents.json` too. Decide whether GX replaces that project before renaming ax's command or `~/.ax`.
- **Message queue.** ax's `composer` also has an editor and a queue, which can send messages *during* a turn
  (`take_messages()` and `send_now()`). The prototype only sends them afterwards. Only one of them can read the
  keyboard, so keep ax's queue rules, separate them from its drawing, and use this editor with them.
- **Where it's used.** Use this in an interactive terminal that supports it, and ax's text interface everywhere else,
  including scripts, pipes and tmux.
- **`Agent` gaps.** It has no thinking, plans, warnings, sign-in or the options that other agents offer for approvals.
- **Scrollback.** This takes over the whole screen, so the conversation isn't in the terminal's scrollback after
  quitting. ax could print it on exit.
- **Screen readers** can't read text that is drawn as pixels. The text interface has to stay available.
- **Linux** needs a FreeType version of `font.hpp`.
- **Long conversations.** Only changed entries are laid out again, but every frame goes through the list, and a long
  reply is laid out again for each piece that arrives.

## axtui: TUI programs as desktop apps

`axtui` packages any terminal UI program (AXTUI or not, in any language) as a desktop app that opens in its own window,
with no terminal app. `axtui-host` is what runs inside the app: it uses
[libghostty-vt](https://github.com/ghostty-org/ghostty) (pinned to `vt-1.1.0`) as the terminal, SDL3 for the window and
input, and SDL3_ttf for text. It draws kitty graphics, so AXTUI apps work in it. Both are written for macOS, Linux and
Windows, but so far only macOS has been built and run; the Windows ConPTY code is untested.

```
brew install zig sdl3 sdl3_ttf          # zig 0.17.x builds libghostty-vt
cmake -S . -B build && cmake --build build -j
export PATH="$PWD/build/host:$PATH"     # axtui and axtui-host

cd my-tui
axtui init ./my-tui                     # or: axtui init python3 -m myapp
axtui run                               # try it in a window
axtui build                             # dist/My-tui.app (a folder on Linux and Windows)
```

`axtui check` shows what the config resolves to. The repo's own gallery is packaged the same way, as
`build/AXTUI Gallery.app`, by `axtui_bundle()` in `host/CMakeLists.txt`.

### axtui.toml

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
```

A built app holds the host (renamed after the app), the program and its files under `app/`, and a copy of the config
with paths relative to it. On macOS that's `Name.app/Contents/{MacOS,Resources}`, signed ad hoc so it opens on this
Mac. It still loads SDL from Homebrew; bundling libraries, Developer ID signing and notarization come next.

In the window, Cmd (Ctrl+Shift elsewhere) with Q or W quits, V pastes, and = - 0 zoom. `axtui-host --help` lists the
host's own flags, which override the config. `AXTUI_HOST_LOG=path` logs input events and the bytes sent for them.
