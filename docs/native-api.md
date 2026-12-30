# The native API

A terminal program running in TUItron Desktop can ask the window for things a terminal can't do: menus with shortcuts, file
dialogs, a settings window, a badge and progress on its icon, and notifications with buttons. It stays an ordinary TUI:
its screen is still the terminal, and in any other terminal the same program runs without them.

```python
import tuitron_native

app = tuitron_native.connect()
app.menu([{"title": "File", "items": [{"id": "open", "title": "Open…", "key": "cmd+o"}]}])
app.on("menu", lambda m: print(m["id"]))
```

There are small clients to copy into a project. Outside TUItron Desktop, their calls do nothing.

| | |
|---|---|
| Python | [`clients/python/tuitron_native.py`](../clients/python/tuitron_native.py), standard library only |
| Node | [`clients/node/tuitron-native.mjs`](../clients/node/tuitron-native.mjs), no dependencies |
| Go | [`clients/go`](../clients/go/native.go), standard library only |
| Rust | [`clients/rust`](../clients/rust/src/lib.rs), needs `serde_json` |

[`demos/native`](../demos/native/timer.py) is a focus timer that uses all of it (on macOS and Linux: it reads keys
the Unix way). On Linux only `dialog`, `window`, `copy` and `title` do something so far. Apps made with the TUItron library use the same socket for drawing,
and the library has no calls for these messages yet.

## Connecting

It uses the same socket as [drawing mode](drawing-mode.md#connecting): file descriptor 3, named in `TUITRON_DIRECT`, with one
JSON object on each line. `"draw":false` says the program keeps its terminal.

On Windows `TUITRON_DIRECT` starts with `\\.\pipe\` and names a pair of pipes: open that name with `-out` after it to read, and
with `-in` to write, both before sending `hello`. Ordinary blocking files will do.

```
→ {"t":"hello","version":1,"draw":false}
← {"t":"hello","version":1,"features":["menu","dialog","badge","progress","notify","settings","window","copy","title"]}
```

`features` lists the messages that do something in this window. Programs that draw their own pixels can send them too.
Everything a program added goes when it exits, closes the socket or sends `{"t":"end"}`.

## On Windows

- Cmd in a shortcut is Ctrl+Shift, as for the window's own shortcuts, and Cmd+Shift is Ctrl+Alt+Shift.
- The badge and progress are on the taskbar button. In the tray they're in the icon's tooltip, and the program's menus are in
  its right-click menu.
- Notifications have no buttons: only a click on the whole notification (`default`) comes back.
- Settings are in the tray icon's menu, or Ctrl+Shift+comma.

## Messages

| The program sends | |
|---|---|
| `{"t":"menu","menus":[{"title":"File","items":[…]}]}` | Its menus, in the menu bar between View and Window. Send all of them again to change anything. An item is `{"id","title","key","enabled","checked"}`, or `{"separator":true}`. `key` is a shortcut with `cmd` or `ctrl`, such as `"cmd+shift+e"`; the app's own (Cmd-C, Cmd-Q…) win. |
| `{"t":"dialog","id":"1","kind":"open"}` | A file dialog: `open`, `save` or `folder`. Optional: `title`, `path` (where it starts; for `save`, with the suggested name), `multiple`, and `filters`, such as `[{"name":"Images","extensions":["png","jpg"]}]`. |
| `{"t":"badge","text":"3"}` | On the Dock icon, or beside the icon in the menu bar. `""` removes it. |
| `{"t":"progress","value":0.4}` | A bar on the Dock icon, or a percentage in the menu bar when there's no badge. `null` removes it. |
| `{"t":"notify","id":"done","title":"…","body":"…","actions":[{"id":"again","title":"Go Again"}]}` | A notification, shown while the app isn't in front. One with the same `id` replaces it. Needs a built app (`tuitron build`), and macOS asks the user the first time. |
| `{"t":"settings","fields":[…]}` | What the settings window holds. The app menu then has Settings… (Cmd-,). `"open":true` opens it now. A field is `{"key","label","type","value"}` where `type` is `toggle`, `text`, `number`, or `choice` with `options`. |
| `{"t":"window","action":"show"}` | Or `hide`. |

| The window sends | |
|---|---|
| `{"t":"menu","id":"open"}` | The user, or an [agent](agents.md) they let in, chose an item. |
| `{"t":"dialog","id":"1","paths":["/…"]}` | What was chosen; `[]` if the user cancelled. `error` says why a dialog couldn't open. |
| `{"t":"notify","id":"done","action":"again"}` | A notification's button was clicked, or `default` for the notification itself. |
| `{"t":"setting","key":"sound","value":true}` | The user changed a setting. Saving it is up to the program. |
| `{"t":"close"}` | The app is closing. |

Ignore messages and fields you don't know: later versions add them.
