// Key combinations written as text: "cmd+shift+g", "ctrl+c", "f5", "enter". Used for the global shortcut in
// tuitron.toml, the menus programs add, and the keys agents press.
#pragma once

#include <optional>
#include <string>

namespace tuihost {

struct KeyCombo {
  bool cmd = false, ctrl = false, alt = false, shift = false;
  // One character, in lower case, or a name: enter, tab, space, escape, backspace, delete, up, down, left, right,
  // home, end, pageup, pagedown, f1 to f12.
  std::string key;
  bool modified() const { return cmd || ctrl || alt; }
  bool operator==(const KeyCombo&) const = default;
};

// Nothing if it isn't one. A capital letter alone means Shift with it; the + key is written "plus".
std::optional<KeyCombo> parse_keys(const std::string& text);

// The same keys as they're pressed on this system. Off the Mac there's no Cmd, and Ctrl with a letter belongs to the
// program, so Cmd is Ctrl+Shift, as for the window's own shortcuts; Cmd+Shift is Ctrl+Alt+Shift.
KeyCombo local_keys(KeyCombo keys);

}  // namespace tuihost
