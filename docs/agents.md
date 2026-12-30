# Agents

An app made with TUItron Desktop can let AI agents use it: read its screen, press its keys and run its menu commands,
through [MCP](https://modelcontextprotocol.io). It works with any TUI, unchanged.

It's **off unless the app's config turns it on**, and then **the user is asked** before each agent gets in.

```toml
[agent]
enabled = true
```

## Connecting an agent

The app is its own MCP server, started with `--mcp`. It passes calls to the copy that's open. For Claude Code:

```sh
claude mcp add my-app -- "/Applications/My App.app/Contents/MacOS/My-App" --mcp
```

On Windows it's the `.exe` in the app's folder. While developing, in the folder with `tuitron.toml`: `tuitron mcp`. The app has to be open; if it isn't, the agent is told so.

| Tool | |
|---|---|
| `read_screen` | What the app shows, as text, with the window's title and the cursor's position |
| `press_keys` | Keys such as `down`, `enter`, `ctrl+c` or `/`, one after another |
| `type_text` | Text; a line break presses Enter |
| `click` | A character cell, in apps that use the mouse |
| `wait_for` | Waits for some text to appear |
| `list_commands`, `run_command` | The menus the program made with the [native API](native-api.md). A reliable way in: they don't depend on what's on the screen. |

The ones that do something answer with the screen as it is once it settles. Programs that draw their own pixels
([drawing mode](drawing-mode.md)) can't be read as text; their keys and commands work.

## What keeps it safe

- **Consent.** The first time an agent calls, the app asks: Allow or Don't Allow. Return and Esc both mean no, and Allow can't be
  clicked for the first second. The name shown is what the agent calls itself; it isn't checked.
- **It ends.** The answer lasts for that connection. The window's title says "(agent connected)", and Disconnect Agents
  in the app menu
  (Ctrl+Shift+D on Linux and Windows) ends it. After Don't Allow, no agent can ask again until the app is reopened.
- **Only this user.** The socket is in `~/.tuitron/run`, which other users can't open; on Windows
  it's a named pipe only this user may use. Nothing listens on the network.

An agent that's let in can do whatever the program can do from its keyboard. Think before turning this on for a program
that runs commands, such as a shell. And what's on the screen reaches the agent: text there written by others may try to
instruct it.
