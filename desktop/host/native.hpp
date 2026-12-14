// What the window does through the operating system itself: the menu bar and the app's commands,
// and desktop notifications. On macOS that's AppKit. Elsewhere the commands have keyboard
// shortcuts only (Ctrl+Shift with a letter), and notifications aren't shown yet.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>

namespace axhost {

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
};

struct MenuHooks {
  // Pushed as an SDL event of this type, with the Command in user.code.
  Uint32 event = 0;
  // Whether a command can be used right now (Copy needs a selection). Called on the main thread.
  std::function<bool(Command)> enabled;
  bool updates = false;  // the app menu offers Check for Updates…
};

// Replaces SDL's default menu bar. Call after SDL_Init. Does nothing where there's no menu bar.
void install_menu(const std::string& app_name, MenuHooks hooks);

// Shows a desktop notification from the app, which the OS only shows while the app isn't in front.
// The first time, macOS asks the user whether this app may notify. Needs a bundled app (axtui build);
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

// The file of an installed font that has a glyph for `c`, for characters the terminal's fonts don't have (symbols,
// scripts, Nerd Font icons). Empty if none is found, or where the OS can't say (only macOS asks it so far).
std::string font_file_for(char32_t c);

}  // namespace axhost
