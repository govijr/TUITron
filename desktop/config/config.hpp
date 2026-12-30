// tuitron.toml: how a TUI program becomes a desktop app. Read by both tuitron-host and the tuitron CLI.
//
//   [app]
//   name = "Gallery"                 # required: the app's name, shown in the Dock and title bar
//   id = "dev.tuitron.gallery"       # required: reverse-DNS identifier
//   version = "1.0.0"
//   exec = "build/gallery"           # the program to bundle, relative to this file
//   args = ["--fast"]
//   # command = ["python3", "-m", "myapp"]   # instead of exec: run an installed command, not bundled
//   include = ["assets"]             # more files or folders bundled next to the program
//   icon = "icon.png"                # .png (1024x1024 is best) or .icns
//   cwd = "home"                     # home, app (the bundled program's folder), or a path
//   shell_env = false                # take PATH and the rest from the login shell
//
//   [window]
//   title = "Gallery"                # default: name; the program can change it unless lock_title
//   size = "100x32"                  # starting size in cells
//   font = "fonts/Mono.ttf"          # default: the platform's monospace font
//   font_size = 13
//   padding = 4
//   background = "16161a"
//   foreground = "e6e6e6"
//   mode = "window"                  # or menubar: a dropdown under an icon in the menu bar (macOS)
//   hotkey = "cmd+shift+g"           # shows and hides the app from anywhere (macOS)
//   menubar_icon = "menubar.png"     # black on clear, about 36x36; default: a terminal symbol
//
//   [agent]                          # AI agents that speak MCP (docs/agents.md)
//   enabled = true                   # default false. The user is still asked before one gets in
//
//   [env]
//   MY_APP_MODE = "desktop"
//
//   [macos]                          # used by tuitron build and tuitron package
//   sign = "Developer ID Application: Your Name (TEAMID)"   # default "-": ad hoc, runs only on this Mac
//   entitlements = "entitlements.plist"
//   notarize = "my-notary-profile"   # a keychain profile from `xcrun notarytool store-credentials`, or true
//                                    # to take credentials only from TUITRON_NOTARY_* environment variables (CI)
//   minimum_system_version = "12.0"
//   category = "public.app-category.developer-tools"
//
//   [update]                         # built-in updates (docs/updates.md)
//   feed = "https://example.com/myapp/feed.json"   # what tuitron release writes, wherever you host it
//   public_key = "base64…"           # from tuitron keygen; updates signed with any other key are refused
//   check_on_start = true            # look for one a few seconds after starting; false: only from the menu
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace tuihost {

namespace fs = std::filesystem;

struct WindowConfig {
  std::string title;  // empty: the app's name
  bool lock_title = false;
  uint16_t cols = 100, rows = 32;
  fs::path font;      // empty: the platform default
  float font_size = 13;
  float padding = 4;
  std::string background = "16161a", foreground = "e6e6e6";
  // native: the system's title bar. transparent: the bar in the app's background colour, title still shown.
  // inline: no bar; the window buttons sit in the program's first row. none: no bar and no buttons.
  std::string titlebar = "transparent";
  bool menubar = false;    // mode = "menubar"
  std::string hotkey;      // empty: none
  fs::path menubar_icon;   // absolute once loaded, or empty
};

struct MacConfig {
  std::string sign = "-";           // a codesigning identity, or "-" for ad hoc
  fs::path entitlements;            // absolute once loaded, or empty
  bool notarize = false;            // tuitron package notarizes the disk image
  std::string notary_profile;       // keychain profile; TUITRON_NOTARY_* environment variables take precedence
  std::string minimum_system_version = "12.0";
  std::string category;             // LSApplicationCategoryType
};

struct UpdateConfig {
  std::string feed;        // empty: no updates
  std::string public_key;  // base64, 32 bytes
  bool check_on_start = true;
  bool enabled() const { return !feed.empty(); }
};

struct AppConfig {
  fs::path file;  // where it was read from; relative paths below are resolved against its folder
  std::string name, id, version = "0.1.0";
  fs::path exec;                     // absolute once loaded; empty when command is used
  std::vector<std::string> command;  // an installed command, run as is
  std::vector<std::string> args;
  std::vector<fs::path> include;     // absolute once loaded
  fs::path icon;                     // absolute once loaded, or empty
  std::string cwd = "home";          // "home", "app" or a path
  bool shell_env = false;
  std::map<std::string, std::string> env;
  WindowConfig window;
  MacConfig macos;
  UpdateConfig update;
  bool agent = false;  // [agent] enabled: AI agents may ask to read and use the app

  // The program and its arguments, ready to start.
  std::vector<std::string> argv() const;
};

// Reads and checks a config. Returns nothing and explains why in error.
std::optional<AppConfig> load_config(const fs::path& file, std::string& error);

// Writes a config as TOML, with paths relative to `relative_to` where they're inside it.
std::string to_toml(const AppConfig& config, const fs::path& relative_to);

// A filesystem-safe form of the app's name, such as "TUItron-Gallery".
std::string safe_name(const std::string& name);

}  // namespace tuihost
