#include "input.hpp"

#include <vector>

namespace tuihost {
namespace {

GhosttyKey to_key(SDL_Scancode sc) {
  if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return static_cast<GhosttyKey>(GHOSTTY_KEY_A + (sc - SDL_SCANCODE_A));
  if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return static_cast<GhosttyKey>(GHOSTTY_KEY_DIGIT_1 + (sc - SDL_SCANCODE_1));
  if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return static_cast<GhosttyKey>(GHOSTTY_KEY_F1 + (sc - SDL_SCANCODE_F1));
  if (sc >= SDL_SCANCODE_F13 && sc <= SDL_SCANCODE_F24) return static_cast<GhosttyKey>(GHOSTTY_KEY_F13 + (sc - SDL_SCANCODE_F13));
  if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return static_cast<GhosttyKey>(GHOSTTY_KEY_NUMPAD_1 + (sc - SDL_SCANCODE_KP_1));
  switch (sc) {
    case SDL_SCANCODE_0: return GHOSTTY_KEY_DIGIT_0;
    case SDL_SCANCODE_RETURN: return GHOSTTY_KEY_ENTER;
    case SDL_SCANCODE_ESCAPE: return GHOSTTY_KEY_ESCAPE;
    case SDL_SCANCODE_BACKSPACE: return GHOSTTY_KEY_BACKSPACE;
    case SDL_SCANCODE_TAB: return GHOSTTY_KEY_TAB;
    case SDL_SCANCODE_SPACE: return GHOSTTY_KEY_SPACE;
    case SDL_SCANCODE_MINUS: return GHOSTTY_KEY_MINUS;
    case SDL_SCANCODE_EQUALS: return GHOSTTY_KEY_EQUAL;
    case SDL_SCANCODE_LEFTBRACKET: return GHOSTTY_KEY_BRACKET_LEFT;
    case SDL_SCANCODE_RIGHTBRACKET: return GHOSTTY_KEY_BRACKET_RIGHT;
    case SDL_SCANCODE_BACKSLASH: return GHOSTTY_KEY_BACKSLASH;
    case SDL_SCANCODE_NONUSHASH: return GHOSTTY_KEY_BACKSLASH;
    case SDL_SCANCODE_SEMICOLON: return GHOSTTY_KEY_SEMICOLON;
    case SDL_SCANCODE_APOSTROPHE: return GHOSTTY_KEY_QUOTE;
    case SDL_SCANCODE_GRAVE: return GHOSTTY_KEY_BACKQUOTE;
    case SDL_SCANCODE_COMMA: return GHOSTTY_KEY_COMMA;
    case SDL_SCANCODE_PERIOD: return GHOSTTY_KEY_PERIOD;
    case SDL_SCANCODE_SLASH: return GHOSTTY_KEY_SLASH;
    case SDL_SCANCODE_NONUSBACKSLASH: return GHOSTTY_KEY_INTL_BACKSLASH;
    case SDL_SCANCODE_INTERNATIONAL1: return GHOSTTY_KEY_INTL_RO;
    case SDL_SCANCODE_INTERNATIONAL3: return GHOSTTY_KEY_INTL_YEN;
    case SDL_SCANCODE_CAPSLOCK: return GHOSTTY_KEY_CAPS_LOCK;
    case SDL_SCANCODE_PRINTSCREEN: return GHOSTTY_KEY_PRINT_SCREEN;
    case SDL_SCANCODE_SCROLLLOCK: return GHOSTTY_KEY_SCROLL_LOCK;
    case SDL_SCANCODE_PAUSE: return GHOSTTY_KEY_PAUSE;
    case SDL_SCANCODE_INSERT: return GHOSTTY_KEY_INSERT;
    case SDL_SCANCODE_HOME: return GHOSTTY_KEY_HOME;
    case SDL_SCANCODE_PAGEUP: return GHOSTTY_KEY_PAGE_UP;
    case SDL_SCANCODE_DELETE: return GHOSTTY_KEY_DELETE;
    case SDL_SCANCODE_END: return GHOSTTY_KEY_END;
    case SDL_SCANCODE_PAGEDOWN: return GHOSTTY_KEY_PAGE_DOWN;
    case SDL_SCANCODE_RIGHT: return GHOSTTY_KEY_ARROW_RIGHT;
    case SDL_SCANCODE_LEFT: return GHOSTTY_KEY_ARROW_LEFT;
    case SDL_SCANCODE_DOWN: return GHOSTTY_KEY_ARROW_DOWN;
    case SDL_SCANCODE_UP: return GHOSTTY_KEY_ARROW_UP;
    case SDL_SCANCODE_NUMLOCKCLEAR: return GHOSTTY_KEY_NUM_LOCK;
    case SDL_SCANCODE_KP_DIVIDE: return GHOSTTY_KEY_NUMPAD_DIVIDE;
    case SDL_SCANCODE_KP_MULTIPLY: return GHOSTTY_KEY_NUMPAD_MULTIPLY;
    case SDL_SCANCODE_KP_MINUS: return GHOSTTY_KEY_NUMPAD_SUBTRACT;
    case SDL_SCANCODE_KP_PLUS: return GHOSTTY_KEY_NUMPAD_ADD;
    case SDL_SCANCODE_KP_ENTER: return GHOSTTY_KEY_NUMPAD_ENTER;
    case SDL_SCANCODE_KP_0: return GHOSTTY_KEY_NUMPAD_0;
    case SDL_SCANCODE_KP_PERIOD: return GHOSTTY_KEY_NUMPAD_DECIMAL;
    case SDL_SCANCODE_KP_EQUALS: return GHOSTTY_KEY_NUMPAD_EQUAL;
    case SDL_SCANCODE_KP_COMMA: return GHOSTTY_KEY_NUMPAD_COMMA;
    case SDL_SCANCODE_APPLICATION: return GHOSTTY_KEY_CONTEXT_MENU;
    case SDL_SCANCODE_HELP: return GHOSTTY_KEY_HELP;
    case SDL_SCANCODE_LCTRL: return GHOSTTY_KEY_CONTROL_LEFT;
    case SDL_SCANCODE_LSHIFT: return GHOSTTY_KEY_SHIFT_LEFT;
    case SDL_SCANCODE_LALT: return GHOSTTY_KEY_ALT_LEFT;
    case SDL_SCANCODE_LGUI: return GHOSTTY_KEY_META_LEFT;
    case SDL_SCANCODE_RCTRL: return GHOSTTY_KEY_CONTROL_RIGHT;
    case SDL_SCANCODE_RSHIFT: return GHOSTTY_KEY_SHIFT_RIGHT;
    case SDL_SCANCODE_RALT: return GHOSTTY_KEY_ALT_RIGHT;
    case SDL_SCANCODE_RGUI: return GHOSTTY_KEY_META_RIGHT;
    default: return GHOSTTY_KEY_UNIDENTIFIED;
  }
}

GhosttyMods to_mods(SDL_Keymod m) {
  GhosttyMods g = 0;
  if (m & SDL_KMOD_SHIFT) g |= GHOSTTY_MODS_SHIFT;
  if (m & SDL_KMOD_CTRL) g |= GHOSTTY_MODS_CTRL;
  if (m & SDL_KMOD_ALT) g |= GHOSTTY_MODS_ALT;
  if (m & SDL_KMOD_GUI) g |= GHOSTTY_MODS_SUPER;
  if (m & SDL_KMOD_CAPS) g |= GHOSTTY_MODS_CAPS_LOCK;
  if (m & SDL_KMOD_NUM) g |= GHOSTTY_MODS_NUM_LOCK;
  if ((m & SDL_KMOD_RSHIFT) && !(m & SDL_KMOD_LSHIFT)) g |= GHOSTTY_MODS_SHIFT_SIDE;
  if ((m & SDL_KMOD_RCTRL) && !(m & SDL_KMOD_LCTRL)) g |= GHOSTTY_MODS_CTRL_SIDE;
  if ((m & SDL_KMOD_RALT) && !(m & SDL_KMOD_LALT)) g |= GHOSTTY_MODS_ALT_SIDE;
  if ((m & SDL_KMOD_RGUI) && !(m & SDL_KMOD_LGUI)) g |= GHOSTTY_MODS_SUPER_SIDE;
  return g;
}

bool printable(SDL_Keycode k) { return k >= 0x20 && k != 0x7f && !(k & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)); }

// Runs an encoder that writes into a buffer, growing it if needed.
template <typename F>
std::string encode(F&& f) {
  std::vector<uint8_t> buf(128);
  size_t written = 0;
  GhosttyResult r = f(buf.data(), buf.size(), &written);
  if (r == GHOSTTY_OUT_OF_SPACE) {
    buf.resize(written);
    r = f(buf.data(), buf.size(), &written);
  }
  if (r != GHOSTTY_SUCCESS) return {};
  return {reinterpret_cast<const char*>(buf.data()), written};
}

GhosttyMouseEncoderSize mouse_size(const Layout& l) {
  GhosttyMouseEncoderSize s = GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
  s.screen_width = static_cast<uint32_t>(l.width);
  s.screen_height = static_cast<uint32_t>(l.height);
  s.cell_width = l.grid.cell_w;
  s.cell_height = l.grid.cell_h;
  s.padding_left = static_cast<uint32_t>(l.left);
  s.padding_top = static_cast<uint32_t>(l.top);
  const int right = l.width - l.left - static_cast<int>(l.grid.cols * l.grid.cell_w);
  const int bottom = l.height - l.top - static_cast<int>(l.grid.rows * l.grid.cell_h);
  s.padding_right = static_cast<uint32_t>(right > 0 ? right : 0);
  s.padding_bottom = static_cast<uint32_t>(bottom > 0 ? bottom : 0);
  return s;
}

}  // namespace

Input::Input() {
  ghostty_key_encoder_new(nullptr, &keys_);
  ghostty_key_event_new(nullptr, &key_event_);
  ghostty_mouse_encoder_new(nullptr, &mouse_);
  ghostty_mouse_event_new(nullptr, &mouse_event_);
  bool on = true;
  ghostty_mouse_encoder_set(mouse_, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &on);
}

Input::~Input() {
  ghostty_mouse_event_free(mouse_event_);
  ghostty_mouse_encoder_free(mouse_);
  ghostty_key_event_free(key_event_);
  ghostty_key_encoder_free(keys_);
}

bool Input::is_modifier(const SDL_KeyboardEvent& e) {
  switch (e.scancode) {
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL:
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: case SDL_SCANCODE_LGUI: case SDL_SCANCODE_RGUI:
    case SDL_SCANCODE_CAPSLOCK: case SDL_SCANCODE_MODE:
      return true;
    default:
      return false;
  }
}

bool Input::types_text(const SDL_KeyboardEvent& e) {
  if (!e.down) return false;
  const bool ctrl = e.mod & SDL_KMOD_CTRL, alt = e.mod & SDL_KMOD_ALT;
  if (e.mod & SDL_KMOD_GUI) return false;
  if (ctrl && !alt) return false;  // Ctrl+Alt is AltGr on Windows, which types text
  return printable(SDL_GetKeyFromScancode(e.scancode, e.mod, false));
}

std::string Input::key(GhosttyTerminal term, const SDL_KeyboardEvent& e, const std::string& text) {
  ghostty_key_encoder_set_from_terminal(keys_, term);
  ghostty_key_event_set_action(key_event_, !e.down ? GHOSTTY_KEY_ACTION_RELEASE : e.repeat ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
  ghostty_key_event_set_key(key_event_, to_key(e.scancode));
  const GhosttyMods mods = to_mods(e.mod);
  ghostty_key_event_set_mods(key_event_, mods);
  const SDL_Keycode base = SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_NONE, false);
  ghostty_key_event_set_unshifted_codepoint(key_event_, printable(base) ? static_cast<uint32_t>(base) : 0);
  // Modifiers that went into making the text aren't reported as modifiers.
  GhosttyMods consumed = 0;
  if (!text.empty()) consumed = mods & (GHOSTTY_MODS_SHIFT | GHOSTTY_MODS_ALT);
  ghostty_key_event_set_consumed_mods(key_event_, consumed);
  ghostty_key_event_set_composing(key_event_, false);
  ghostty_key_event_set_utf8(key_event_, GhosttyString{reinterpret_cast<const uint8_t*>(text.data()), text.size()});
  return encode([&](uint8_t* b, size_t n, size_t* w) { return ghostty_key_encoder_encode(keys_, key_event_, b, n, w); });
}

std::string Input::text(GhosttyTerminal term, const std::string& text) {
  ghostty_key_encoder_set_from_terminal(keys_, term);
  ghostty_key_event_set_action(key_event_, GHOSTTY_KEY_ACTION_PRESS);
  ghostty_key_event_set_key(key_event_, GHOSTTY_KEY_UNIDENTIFIED);
  ghostty_key_event_set_mods(key_event_, 0);
  ghostty_key_event_set_consumed_mods(key_event_, 0);
  ghostty_key_event_set_unshifted_codepoint(key_event_, 0);
  ghostty_key_event_set_composing(key_event_, false);
  ghostty_key_event_set_utf8(key_event_, GhosttyString{reinterpret_cast<const uint8_t*>(text.data()), text.size()});
  std::string out = encode([&](uint8_t* b, size_t n, size_t* w) { return ghostty_key_encoder_encode(keys_, key_event_, b, n, w); });
  return out.empty() ? text : out;
}

std::string Input::encode_mouse(GhosttyTerminal term, const Layout& layout, float x, float y, GhosttyMouseAction action, int button, SDL_Keymod mods) {
  ghostty_mouse_encoder_set_from_terminal(mouse_, term);
  const GhosttyMouseEncoderSize size = mouse_size(layout);
  ghostty_mouse_encoder_set(mouse_, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
  const bool any = buttons_down_ > 0;
  ghostty_mouse_encoder_set(mouse_, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &any);
  ghostty_mouse_event_set_action(mouse_event_, action);
  if (button) ghostty_mouse_event_set_button(mouse_event_, static_cast<GhosttyMouseButton>(button));
  else ghostty_mouse_event_clear_button(mouse_event_);
  ghostty_mouse_event_set_mods(mouse_event_, to_mods(mods));
  ghostty_mouse_event_set_position(mouse_event_, GhosttyMousePosition{x, y});
  return encode([&](uint8_t* b, size_t n, size_t* w) { return ghostty_mouse_encoder_encode(mouse_, mouse_event_, b, n, w); });
}

std::string Input::mouse_button(GhosttyTerminal term, const Layout& layout, float x, float y, Uint8 button, bool down, SDL_Keymod mods) {
  int b = 0;
  switch (button) {
    case SDL_BUTTON_LEFT: b = GHOSTTY_MOUSE_BUTTON_LEFT; break;
    case SDL_BUTTON_MIDDLE: b = GHOSTTY_MOUSE_BUTTON_MIDDLE; break;
    case SDL_BUTTON_RIGHT: b = GHOSTTY_MOUSE_BUTTON_RIGHT; break;
    case SDL_BUTTON_X1: b = GHOSTTY_MOUSE_BUTTON_EIGHT; break;  // back
    case SDL_BUTTON_X2: b = GHOSTTY_MOUSE_BUTTON_NINE; break;   // forward
    default: return {};
  }
  if (down) ++buttons_down_, last_button_ = b;
  else if (buttons_down_ > 0) --buttons_down_;
  return encode_mouse(term, layout, x, y, down ? GHOSTTY_MOUSE_ACTION_PRESS : GHOSTTY_MOUSE_ACTION_RELEASE, b, mods);
}

std::string Input::mouse_motion(GhosttyTerminal term, const Layout& layout, float x, float y, SDL_Keymod mods) {
  return encode_mouse(term, layout, x, y, GHOSTTY_MOUSE_ACTION_MOTION, buttons_down_ > 0 ? last_button_ : 0, mods);
}

std::string Input::wheel(GhosttyTerminal term, const Layout& layout, float x, float y, int dx, int dy, SDL_Keymod mods) {
  int b = dy > 0 ? GHOSTTY_MOUSE_BUTTON_FOUR : dy < 0 ? GHOSTTY_MOUSE_BUTTON_FIVE : dx < 0 ? GHOSTTY_MOUSE_BUTTON_SIX : GHOSTTY_MOUSE_BUTTON_SEVEN;
  return encode_mouse(term, layout, x, y, GHOSTTY_MOUSE_ACTION_PRESS, b, mods);
}

std::string Input::paste(GhosttyTerminal term, std::string text) {
  GhosttyTerminalModeConfig mode{GHOSTTY_MODE_BRACKETED_PASTE, false};
  ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_MODE, &mode);
  // ghostty_paste_encode cleans the text in place (it strips control characters that could end the paste).
  return encode([&](uint8_t* b, size_t n, size_t* w) { return ghostty_paste_encode(text.data(), text.size(), mode.value, b, n, w); });
}

std::string Input::focus(GhosttyTerminal term, bool gained) {
  GhosttyTerminalModeConfig mode{GHOSTTY_MODE_FOCUS_EVENT, false};
  ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_MODE, &mode);
  if (!mode.value) return {};
  return encode([&](uint8_t* b, size_t n, size_t* w) { return ghostty_focus_encode(gained ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST, b, n, w); });
}

}  // namespace tuihost
