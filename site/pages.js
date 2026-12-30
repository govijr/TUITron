// The documentation: [group, id, title, lead, ...sections], and each section is [heading, ...blocks]. A block is a
// paragraph, or [language, code], ["Note", text], ["Table", rows] or ["Image", {...}].
const intro = "Getting started";
const desktop = "Desktop apps";
const terminal = "Terminal apps";
const more = "More";

const repo = "https://github.com/govijr/TUITron";
const guide = name => `${repo}/blob/main/docs/${name}.md`;
export const brew = "brew install govijr/tap/tuitron";

export const pages = [
[intro, "overview", "What is TUItron?", "Two tools that work together or on their own: one ships terminal programs as desktop apps, the other draws them with real pixels.",
  ["How it works",
    "`tuitron` packages a terminal program with a small native window. Inside it, [libghostty](https://github.com/ghostty-org/ghostty) does the terminal’s work and SDL3 draws it. There’s no browser and no JavaScript engine, so an app is a few megabytes.",
    "Your program doesn’t know the difference. It prints text and reads keys, as it would in any terminal."],
  ["Which part do you need?",
    ["Table", [["You have", "Use"],
      ["A TUI in any language", "[The `tuitron` command](quickstart). No change to your code."],
      ["A TUI that wants menus, dialogs or notifications", "[The native API](native), a few lines on top."],
      ["An idea that needs charts, images or good type", "[The C++ library](library). The same app runs in a terminal and as a desktop app."]]]],
  ["When not to use it",
    "TUItron replaces Electron for apps that could be a TUI: tools, dashboards, file managers, agents, clients. If you need web pages, rich text editing or video, use Electron or a native toolkit."]],

[intro, "installation", "Installation", "One command, and nothing else to install.",
  ["macOS and Linux",
    "With Homebrew:", ["terminal", brew],
    "Or with the install script. It checks the download, needs no `sudo` and puts everything in `~/.tuitron`:",
    ["terminal", "curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh"]],
  ["Windows", `Unzip \`tuitron-windows-x86_64.zip\` from the [latest release](${repo}/releases/latest) and add its \`bin\` folder to your PATH.`,
    ["Note", "Windows is a beta. It’s tested in real windows on every change, but few people have used it by hand yet."]],
  ["The library", "The C++ library is built from source with CMake. Add the repository to your project:",
    ["cmakelists.txt", `set(TUITRON_BUILD_DESKTOP OFF)
set(TUITRON_BUILD_EXAMPLES OFF)
add_subdirectory(TUITron)
add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE tuitron::tuitron)`]]],

[intro, "quickstart", "Quick start", "From a terminal program to an app you can hand out, in four commands.",
  ["Ship a TUI you have", "Go to your program’s folder and give `tuitron init` the command that starts it:",
    ["terminal", `cd path/to/my-tui
tuitron init python3 -m mytui
tuitron run
tuitron package`],
    "`init` writes a `tuitron.toml`, `run` opens the app in a window, and `package` makes a `.dmg`, an AppImage or a Windows installer in `dist/`."],
  ["Put your program inside", "An app made from a command runs what’s installed on the machine. To give it to other people, make your program a single file and use that instead:",
    ["Table", [["Written in", "Make one file with"],
      ["Go, Rust, C++", "The normal build"],
      ["Python", "`pyinstaller --onefile`"],
      ["Node, Bun", "`bun build --compile`"],
      ["Deno", "`deno compile`"]]],
    ["tuitron.toml", `[app]
exec = "dist/mytui"`],
    "`tuitron package` warns you when an app still depends on something outside it."],
  ["Write one with pixels", "This is a whole app made with the library. The function you give `run()` returns what’s on the screen, and runs again after every input.",
    ["main.cpp", `#include "tuitron/tuitron.hpp"
using namespace tuitron;

int main() {
  int count = 0;
  return run([&](Ui& ui) {
    if (ui.pressed('q')) ui.quit();
    return col({text("Hello, pixels", ui.theme.strong, true).scale(2),
                button(ui, "Clicked " + std::to_string(count), [&] { ++count; }, true, "count")})
        .gap(ui.lh).pad(ui.ch * 4, ui.lh * 2);
  });
}`]]],

[desktop, "config", "Configuration", "Each app is described by one `tuitron.toml` next to the program. Only `[app]` is needed.",
  ["The file",
    ["tuitron.toml", `[app]
name = "My TUI"
id = "com.example.mytui"
version = "1.0.0"
exec = "dist/mytui"
icon = "icon.png"

[window]
size = "100x32"
titlebar = "transparent"
font_size = 13
background = "16161a"

[env]
MYTUI_MODE = "desktop"`],
    `\`tuitron check\` shows what it resolves to. Every option is in the [desktop guide](${guide("desktop")}).`],
  ["Title bar", "`window.titlebar` sets how the top of the window looks. All four are for macOS. On Windows and Linux, `none` removes the frame and the others keep the system’s bar.",
    ["Table", [["Style", "What you see"],
      ["`transparent`", "The bar takes your background, so the window is one surface. The default."],
      ["`inline`", "No bar. The window buttons sit in your program’s first row."],
      ["`none`", "No bar and no buttons."],
      ["`native`", "The system’s own bar."]]]],
  ["What the window does", "Text selection by word, line or rectangle, copy and paste, zoom, full screen, input methods for Japanese, Chinese and Korean, dropped files, and pictures through the kitty graphics protocol.",
    "If your program crashes, the window stays open with its last output and the exit code, so people can tell you what went wrong."]],

[desktop, "menubar", "Menu bar and tray", "Any TUI as a dropdown under an icon, a shortcut away from whatever you’re doing.",
  ["Turn it on",
    ["tuitron.toml", `[window]
mode = "menubar"
hotkey = "ctrl+alt+g"`],
    "The app has no Dock icon or taskbar button. Click the icon or press the shortcut to open it, and again to hide it. Your program keeps running.",
    ["Image", { src: "menubar.png", w: 1000, h: 620, alt: "A focus timer in a dropdown window with rounded corners", text: "A focus timer in Python, as a menu bar app." }]],
  ["When the program quits", "The app stays in the menu bar, and opening it starts the program again. So `q` in lazygit does what you’d expect. Right-click the icon to quit the app itself.",
    ["Note", "macOS and Windows. On Linux the app opens an ordinary window. Windows hides new tray icons behind the ^ until you drag them out."]]],

[desktop, "native", "Native API", "Menus, dialogs, settings and notifications for a program that’s still a TUI.",
  ["Use it", "Copy the client for your language into your project. In any other terminal its calls do nothing, so the same program works everywhere.",
    ["python", `import tuitron_native

app = tuitron_native.connect()
app.menu([{"title": "File", "items": [
    {"id": "open", "title": "Open…", "key": "cmd+o"}]}])
app.on("menu", lambda m: print(m["id"]))

app.badge("3")
app.progress(0.4)
app.notify("Done", "Exported 3 files")`],
    `There are clients for [Python](${repo}/tree/main/clients/python), [Node](${repo}/tree/main/clients/node), [Go](${repo}/tree/main/clients/go) and [Rust](${repo}/tree/main/clients/rust). Anything else can speak [the protocol](${guide("native-api")}): one JSON object on each line.`],
  ["What there is",
    ["Table", [["Feature", "macOS", "Windows", "Linux"],
      ["Menus with shortcuts", "Yes", "Yes", "No"],
      ["Open, save and folder dialogs", "Yes", "Yes", "Yes"],
      ["Settings window", "Yes", "Yes", "No"],
      ["Badge and progress", "Dock or menu bar", "Taskbar or tray", "No"],
      ["Notifications", "With buttons", "Without buttons", "No"]]],
    "On Windows, Cmd in a shortcut becomes Ctrl+Shift."]],

[desktop, "agents", "Agents", "Your app can be its own MCP server, so AI agents can use it the way people do.",
  ["Turn it on",
    ["tuitron.toml", `[agent]
enabled = true`],
    "Then connect an agent to the app itself. For Claude Code:",
    ["terminal", `claude mcp add my-app -- "/Applications/My App.app/Contents/MacOS/My-App" --mcp`],
    "The agent can read the screen, press keys, type, click, and run the commands in your menus. It works with any TUI, unchanged."],
  ["Who gets in", "It’s off unless you turn it on, and then your user is asked before each agent gets in. Return and Esc both mean no. The window says when an agent is connected, and a menu command disconnects it.",
    "Only programs of the same user can connect. Nothing listens on the network.",
    ["Note", "An agent that’s let in can do whatever your program can. Think before turning this on for something like a shell."]]],

[desktop, "packaging", "Packaging", "One command makes something people can install, with every library inside.",
  ["What you get",
    ["Table", [["On", "`tuitron package` makes"],
      ["macOS", "A `.dmg`, signed with your Developer ID and notarized by Apple if you set them"],
      ["Windows", "A `Setup.exe` that needs no administrator (with Inno Setup installed), and a zip"],
      ["Linux", "An AppImage (with `appimagetool` installed)"]]]],
  ["Sign for macOS", "Apple has to notarize an app before other Macs open it without a warning. Save your credentials once, then name them:",
    ["tuitron.toml", `[macos]
sign = "Developer ID Application: Your Name (TEAMID)"
notarize = "my-notary-profile"`],
    `The [desktop guide](${guide("desktop")}) covers certificates and signing in CI. Windows files aren’t signed yet, so SmartScreen may warn people.`]],

[desktop, "updates", "Updates", "Apps update themselves from a feed you host on any web server.",
  ["Set it up", "Make a signing key once. It prints a section to add to `tuitron.toml`:",
    ["terminal", "tuitron keygen"],
    ["tuitron.toml", `[update]
feed = "https://example.com/myapp/feed.json"
public_key = "XYbpS3/b5kek24iqJNmjsLswgi2WUJ0t9jfGaWzwzrA="`]],
  ["Release a version", "Raise `app.version`, then build, sign and write the feed:",
    ["terminal", `tuitron release --notes "Faster startup."`],
    "Upload what’s in `dist/update`. Apps find it, download it in the background and ask to restart. They refuse anything not signed with your key.",
    `Works on macOS, Windows and Linux AppImages. More in the [updates guide](${guide("updates")}).`]],

[terminal, "library", "The library", "A small C++20 library for terminal apps drawn with real pixels. No Node, React or Rust.",
  ["How it feels", "You describe the whole screen every frame and keep your state outside. Tab moves the focus, the focused control gets keys first, and long lists only make the rows that show.",
    "Sizes follow the terminal: `ui.ch` is the width of a character and `ui.lh` the height of a line.",
    ["Image", { src: "charts.jpg", w: 1600, h: 1074, alt: "Line, bar, dot and ring charts in a terminal window", text: "Charts from the gallery example." }]],
  ["What you can draw",
    ["Table", [["Kind", "Functions"],
      ["Layout", "`row` `col` `layers` `scroll` `spacer`"],
      ["Text", "`text` `rich` `markdown`"],
      ["Controls", "`button` `toggle` `slider` `tabs` `input` `menu`"],
      ["Data", "`list` `table`"],
      ["Charts", "`line_chart` `bar_chart` `dot_chart` `ring_chart`"],
      ["Images", "`load_image` `image`, and a `Canvas`"],
      ["Motion", "`ui.animate()` `ui.next_frame()`"]]]],
  ["Where it runs", "In Ghostty, kitty and other terminals with the kitty graphics protocol, and in TUItron’s own window. macOS and Linux for now. tmux and screen aren’t supported.",
    `More in the [library guide](${guide("library")}).`]],

[terminal, "drawing", "Drawing mode", "Inside TUItron’s window, programs can skip the terminal and draw straight to the screen.",
  ["What it is", "The program draws into memory it shares with the window and gets input as JSON, with no escape codes in between. The globe example uses about 2.7× less CPU this way.",
    `Apps made with the library switch to it by themselves. Any language can use it through [the protocol](${guide("drawing-mode")}). macOS and Linux.`]],

[more, "examples", "Examples", "Apps made with the library. Each runs in a terminal and as a desktop app.",
  ["mag", "Markdown set as magazine pages: justified columns, a drop cap, pull quotes, and a ball you can drag through the text.",
    ["Image", { src: "mag.jpg", w: 1600, h: 1016, alt: "An essay set in two columns under a large headline", text: "It lays out every page again on every frame." }]],
  ["globe", "The Earth with real day and night, and live earthquakes.",
    ["Image", { src: "globe.jpg", w: 1600, h: 1042, alt: "A dotted globe with earthquakes marked on it", text: "Living Earth, with data from the USGS." }]],
  ["And more", `\`sysmon\` shows CPU, memory, network and processes, and \`gallery\` has every widget. They’re all in [the repository](${repo}/tree/main/examples), with [ready-made configs](${repo}/tree/main/demos) for TUIs you may already use.`]],

[more, "platforms", "Platforms", "macOS is where TUItron is used and tested most.",
  ["Where it works",
    ["Table", [["System", "Desktop apps", "The library"],
      ["macOS 12 and later", "Apple silicon and Intel", "Yes"],
      ["Windows 10 and later", "x86_64, beta", "Not yet"],
      ["Linux, glibc 2.39 and later", "x86_64 and arm64", "Yes"]]],
    "Linux means Ubuntu 24.04, Fedora 40, Debian 13 or newer. TUItron is open source under the MIT license."]],
];
