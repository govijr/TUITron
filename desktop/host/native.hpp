// What the window does through the operating system itself: the menu bar and the app's commands,
// and desktop notifications. On macOS that's AppKit. Elsewhere the commands have keyboard
// shortcuts only (Ctrl+Shift with a letter), and notifications aren't shown yet.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "tuitron/wire.hpp"
#include "keys.hpp"

namespace tuihost {

enum class Command : int {
  Quit = 1,
  CloseWindow,
  Copy,
  Paste,
  SelectAll,
  ZoomIn,
  ZoomOut,
  ZoomReset,
  ToggleFullscreen,
  Minimize,
  CheckForUpdates,
  Settings,          // opens the settings window a program described
  DisconnectAgents,
  ClickedAway,       // a click outside the dropdown
  SessionEnding,     // Windows is signing the user out, or an installer wants the app closed
  Toggle,            // shows or hides the app: the menu bar icon and the global shortcut
};

struct MenuHooks {
  // Pushed as an SDL event of this type, with the Command in user.code.
  Uint32 event = 0;
  // Whether a command can be used right now (Copy needs a selection). Called on the main thread.
  std::function<bool(Command)> enabled;
  bool updates = false;  // the app menu offers Check for Updates…
  bool agents = false;   // and Disconnect Agents
};

// Replaces SDL's default menu bar. Call after SDL_Init. Does nothing where there's no menu bar.
void install_menu(const std::string& app_name, MenuHooks hooks);

// ---- What programs ask for (docs/native-api.md) ----
//
// Each takes the program's own message. What the user does comes back through `reply`, on the main thread.

using Reply = std::function<void(tuitron::wire::Value)>;
void set_reply(Reply reply);

// Asks whether to let an agent in, and waits. Only a click on Allow is a yes: Return and Esc both mean no.
bool ask_permission(SDL_Window* window, const std::string& title, const std::string& text);

// The names of the messages that do something on this OS.
std::vector<std::string> native_features();
// The program's menus, put between View and Window. Replaces the ones before.
void set_menus(const tuitron::wire::Value& message);
void set_badge(const std::string& text);
void set_progress(double value);  // 0 to 1; less than 0 for none
void set_settings(const tuitron::wire::Value& message);
void open_settings();
// A notification that may have an id and buttons, whose clicks are replied.
bool notify(const tuitron::wire::Value& message);
// The program has gone: takes away everything it added.
void clear_native();

// ---- Showing and hiding ----

// Turns the window into a dropdown under an icon in the menu bar. False where that can't be done.
bool start_menubar(SDL_Window* window, const std::string& app_name, const std::string& icon_file);
// Calls Command::Toggle when pressed, whichever app is in front. False if the shortcut can't be had.
bool register_hotkey(const KeyCombo& keys);
// Shows the window in front (under its icon, in the menu bar), or hides it and goes back to the app before.
void show_app(SDL_Window* window);
void hide_app(SDL_Window* window);
// Whether a window of the app's other than the main one is in use: a settings window, a dialog, an alert.
bool other_window_open(SDL_Window* window);

// Shows a desktop notification from the app, which the OS only shows while the app isn't in front.
// The first time, macOS asks the user whether this app may notify. Needs a bundled app (tuitron build);
// returns false when it can't be shown.
bool notify(const std::string& title, const std::string& body);

enum class Titlebar { Native, Transparent, Inline, None };

struct TitlebarArea {
  float height = 0;    // points at the top of the window under the title bar, where the program's content now goes
  float controls = 0;  // points from the left taken by the window buttons (inline)
};

// Styles the title bar. `band` is, for inline, the height in points of the program's first row with the space above
// it: the window buttons are centred in it. `draggable(x, y)` (points from the top left) says where a press drags the
// window, or double-clicks zoom it, as on a title bar. Only macOS does more than native so far; elsewhere `none`
// removes the window's frame.
TitlebarArea style_titlebar(SDL_Window* window, Titlebar style, float band, std::function<bool(float, float)> draggable);

// Tells the system whether the window is dark, so the title and buttons on it can be seen: the app's background has
// nothing to do with whether the user's system is light or dark.
void set_window_dark(SDL_Window* window, bool dark);

// The file of an installed font that has a glyph for `c`, for characters the terminal's fonts don't have (symbols,
// scripts, Nerd Font icons). Empty if none is found, or where the OS can't say (Windows isn't asked yet).
std::string font_file_for(char32_t c);

#if !defined(__APPLE__) && !defined(_WIN32)
// Linux: the files of the system's monospace fonts, the user's choice first.
std::vector<std::string> monospace_fonts();
#endif

}  // namespace tuihost
