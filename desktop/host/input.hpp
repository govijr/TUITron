// Turns SDL keyboard and mouse events into the bytes a TUI program expects, using
// libghostty-vt's encoders (legacy, xterm and kitty keyboard; X10, SGR and SGR-pixel mouse).
#pragma once

#include <SDL3/SDL.h>
#include <ghostty/vt.h>

#include <string>

#include "renderer.hpp"

namespace tuihost {

class Input {
 public:
  Input();
  ~Input();
  Input(const Input&) = delete;
  Input& operator=(const Input&) = delete;

  // A key press, repeat or release, with the text it typed if any (from SDL_EVENT_TEXT_INPUT).
  std::string key(GhosttyTerminal term, const SDL_KeyboardEvent& e, const std::string& text);
  // Text with no key behind it, such as a finished IME composition.
  std::string text(GhosttyTerminal term, const std::string& text);

  // Positions are in pixels of the drawable area.
  std::string mouse_button(GhosttyTerminal term, const Layout& layout, float x, float y, Uint8 button, bool down, SDL_Keymod mods);
  std::string mouse_motion(GhosttyTerminal term, const Layout& layout, float x, float y, SDL_Keymod mods);
  // One notch per call; dy > 0 is up.
  std::string wheel(GhosttyTerminal term, const Layout& layout, float x, float y, int dx, int dy, SDL_Keymod mods);

  std::string paste(GhosttyTerminal term, std::string text);
  std::string focus(GhosttyTerminal term, bool gained);

  // Whether a key press will be followed by an SDL_EVENT_TEXT_INPUT carrying its text.
  static bool types_text(const SDL_KeyboardEvent& e);
  // Shift, Ctrl, Alt, Cmd and Caps Lock on their own.
  static bool is_modifier(const SDL_KeyboardEvent& e);

 private:
  std::string encode_mouse(GhosttyTerminal term, const Layout& layout, float x, float y, GhosttyMouseAction action, int button, SDL_Keymod mods);

  GhosttyKeyEncoder keys_ = nullptr;
  GhosttyKeyEvent key_event_ = nullptr;
  GhosttyMouseEncoder mouse_ = nullptr;
  GhosttyMouseEvent mouse_event_ = nullptr;
  int buttons_down_ = 0;
  int last_button_ = 0;
};

}  // namespace tuihost
