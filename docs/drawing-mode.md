# Drawing mode

Drawing mode lets a program draw its own pixels straight into a TUItron Desktop window. The program and the window share
memory for the picture, and talk over a socket in JSON lines. Nothing goes through the terminal: no escape codes, no
compression, no base64.

Programs made with the TUItron library use it by themselves when they run inside `tuitron-host`, and use the kitty graphics
protocol in other terminals, with no change to their code. Any other program, in any language, can use it by following
this page. Programs that don't ask for it run in the terminal as before.

This is version 1. POSIX only for now (macOS and Linux); on Windows the host doesn't offer it yet.

**Why:** the globe example, animating in a 2560×1395 window on an Apple Silicon Mac, uses 4.4 s of CPU in 10 s this
way (window and app together) against 11.9 s through the terminal, for the same 285 frames. A terminal frame is
compressed, base64-encoded, written to the terminal, decoded and decompressed; here the app copies the rows that
changed and the window uploads them. To compare, `TUITRON_NO_DIRECT=1` makes a library app use the terminal.

## Connecting

The host starts every program with a socket already open on file descriptor 3 and `TUITRON_DIRECT=3` in its environment.
A program that wants drawing mode sends `hello` on it. Until it does, the window shows the program's terminal as usual. (With `"draw":false` it keeps the terminal and uses only the
[native API](native-api.md).)
A program that doesn't want it can ignore both, or close fd 3.

```
→ {"t":"hello","version":1}
← {"t":"hello","version":1,"features":["menu",…]}
← {"t":"surface","generation":1,"path":"/…/surface-1","width":1600,"height":1024,"stride":6400,
   "cell_w":16,"cell_h":32,"scale":2,"background":"16161a","foreground":"e6e6e6"}
```

`→` is from the program, `←` from the host. Each message is one JSON object on one line, ended by `\n`, in UTF-8. Every
message has `t`, its type. Ignore types and fields you don't know: later versions add them.

## The surface

`surface` describes the picture the program draws:

- **`path`** is a file the host made, `stride × height` bytes long. Map it shared and read-write (`mmap` with
  `MAP_SHARED`), or write to it at offsets if your language can't map files.
- **Pixels** are RGBA, 8 bits each, not premultiplied, rows `stride` bytes apart, top row first. The size is in the
  screen's own pixels. `scale` is pixels per point, 2 on Retina screens.
- **`cell_w`, `cell_h`** are the size of one character in the window's font, in pixels. They change when the user zooms
  (Cmd-+, Cmd--), so size text and spacing from them to follow the zoom. The surface is always a whole number of cells.
- **`background`, `foreground`** are the window's colors, as `rrggbb`.

A new `surface` comes whenever the window changes size, zooms or moves to a screen of another density. Its
`generation` goes up by one each time. The old file is deleted: draw into the newest surface you've been told about.
The new surface starts out transparent (all zeros), so draw all of it before your first `present` on it.

## Showing a frame

Draw into the surface, then say which parts changed:

```
→ {"t":"present","generation":3,"rects":[[0,0,1600,1024]]}
← {"t":"presented","generation":3}
```

`rects` are `[x, y, width, height]` in pixels. The host copies those parts to the screen and answers `presented`. **Don't
change the surface between `present` and `presented`**: draw the next frame in memory of your own, or wait. A `present`
with an old `generation` is ignored and still answered, so you're never left waiting.

## Input

The host sends what the user does. Positions are in the surface's pixels, from its top left corner; `mods` is a list of
`"shift"`, `"ctrl"`, `"alt"` and `"super"` (Cmd on macOS).

| | |
|---|---|
| `{"t":"key","action":"press","key":"Char","char":"a","text":"A","mods":["shift"]}` | `action` is `press`, `repeat` or `release`. `key` is `Char` for keys that type, or `Enter`, `Tab`, `Backspace`, `Delete`, `Escape`, `Up`, `Down`, `Left`, `Right`, `Home`, `End`, `PageUp`, `PageDown`, `F1`–`F12`. `char` is the key's own character, unshifted (`a` for Shift-A and Ctrl-A). `text` is what it typed, after the keyboard layout, or `""`. |
| `{"t":"text","text":"日本"}` | Text with no key behind it: what an input method finished composing. |
| `{"t":"mouse","action":"press","button":0,"x":120.5,"y":44,"mods":[]}` | `action` is `press`, `release` or `move`. `button` is 0 left, 1 middle, 2 right; on `move`, the button held, or -1. |
| `{"t":"wheel","dx":0,"dy":1,"x":120.5,"y":44,"mods":[]}` | One notch; `dy` > 0 is up. |
| `{"t":"paste","text":"…"}` | Cmd-V, or a file dropped on the window (its path). |
| `{"t":"focus","focused":false}` | The window lost or got the keyboard. |
| `{"t":"close"}` | The user closed the window. Save what you need: the program is ended shortly after. |

## Asking the host

| | |
|---|---|
| `{"t":"title","text":"Report.md"}` | The window's title, unless the app's config locks it. |
| `{"t":"caret","x":200,"y":40,"w":2,"h":32}` | Where text is typed, so input methods open their suggestions beside it. |
| `{"t":"copy","text":"…"}` | Puts text on the clipboard. Programs can't read the clipboard; they get pastes. |
| `{"t":"notify","title":"Done","body":"Exported 3 files"}` | A desktop notification, shown while the app isn't in front. |

## Ending

The program ends drawing mode with `{"t":"end"}`, or by exiting, or by closing the socket; the window then shows its
terminal again. Send `end` before exiting when other programs might still hold the socket, such as the shell that
started yours: until every copy is closed, the window can't tell that you've gone. After `end`, a new `hello` on the
same socket starts again with a new surface. If the socket closes without a `hello`, nothing changes.

The socket and `TUITRON_DIRECT` pass on to programs yours starts. Close fd 3 in them, or remove the variable, unless
you mean them to draw in the window once you've sent `end`. The TUItron library does both.

## Example

A program in Python that fills its window with a color, and redraws when the window changes:

```python
import json, mmap, os, socket

sock = socket.socket(fileno=int(os.environ["TUITRON_DIRECT"]))
send = lambda m: sock.sendall((json.dumps(m) + "\n").encode())
send({"t": "hello", "version": 1})
for line in sock.makefile():
    m = json.loads(line)
    if m["t"] == "surface":
        with open(m["path"], "r+b") as f:
            pixels = mmap.mmap(f.fileno(), m["stride"] * m["height"])
        pixels[:] = bytes([40, 90, 200, 255]) * (len(pixels) // 4)
        send({"t": "present", "generation": m["generation"], "rects": [[0, 0, m["width"], m["height"]]]})
    elif m["t"] == "key" and m.get("char") == "q":
        break
```
