# Demos: popular TUIs as desktop apps

Each folder holds one `tuitron.toml`: all it takes to turn a TUI you already have into a Mac app with its own window,
Dock icon and menu bar. Nothing in the programs changes, and nothing is bundled; each app runs the command you have
installed.

| Demo | Program | What it shows |
|---|---|---|
| [claude-code](claude-code/tuitron.toml) | [Claude Code](https://docs.claude.com/en/docs/claude-code) (`claude`) | An AI coding CLI as an app |
| [fix-storage](fix-storage/tuitron.toml) | [fix-storage](https://github.com/govijr/fix-storage) | A Node TUI that draws with kitty graphics, shown in the window as in Ghostty or kitty |
| [yazi](yazi/tuitron.toml) | [yazi](https://github.com/sxyazi/yazi) (`brew install yazi`) | A Rust file manager |
| [native](native/tuitron.toml) | [a focus timer](native/timer.py), in Python | The menu bar, a global shortcut, menus, settings, notifications, and agents |

```sh
cmake -S . -B build && cmake --build build -j
export PATH="$PWD/build/bin:$PATH"

tuitron run --config demos/yazi/tuitron.toml                  # try it in a window
tuitron build --config demos/yazi/tuitron.toml --out demos/dist  # demos/dist/Yazi.app
open demos/dist/Yazi.app
```

Notes:

- `shell_env = true` takes PATH from your login shell, so apps opened from the Dock find `claude`, `node` and the rest.
- Each demo's app icon is `icon.png`, rendered from `icon.svg` with
  `rsvg-convert -w 1024 -h 1024 icon.svg -o icon.png`. They are stand-ins, not the projects' own logos: swap in any
  1024x1024 `.png` (or an `.icns`) and rebuild.
- yazi's file icons come from a [Nerd Font](https://www.nerdfonts.com). With one installed (for example
  `brew install --cask font-symbols-only-nerd-font`), TUItron Desktop finds it by itself; without one, icons show as boxes.
- Claude Code asks whether to trust the folder it starts in (`cwd`, your home folder here). Set `cwd` to a project to
  start there instead.
- To hand an app to someone else, add `[macos] sign` and `notarize` and run `tuitron package`
  ([docs/desktop.md](../docs/desktop.md#sharing-it)). The demos rely on the programs being installed; to ship a
  program inside its app, use `exec` instead of `command`.
