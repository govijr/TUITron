#include "keys.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace tuihost {

std::optional<KeyCombo> parse_keys(const std::string& text) {
  static const std::map<std::string, std::string> names = {
      {"enter", "enter"}, {"return", "enter"}, {"tab", "tab"}, {"space", "space"}, {"escape", "escape"}, {"esc", "escape"},
      {"backspace", "backspace"}, {"delete", "delete"}, {"up", "up"}, {"down", "down"}, {"left", "left"}, {"right", "right"},
      {"home", "home"}, {"end", "end"}, {"pageup", "pageup"}, {"pagedown", "pagedown"}, {"plus", "+"}};
  KeyCombo c;
  size_t at = 0;
  for (;;) {
    const size_t plus = text.find('+', at);
    const bool last = plus == std::string::npos;
    const std::string part = text.substr(at, last ? plus : plus - at);
    if (part.empty()) return std::nullopt;
    std::string lower = part;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (!last) {
      if (lower == "cmd" || lower == "command" || lower == "super") c.cmd = true;
      else if (lower == "ctrl" || lower == "control") c.ctrl = true;
      else if (lower == "alt" || lower == "option") c.alt = true;
      else if (lower == "shift") c.shift = true;
      else return std::nullopt;
      at = plus + 1;
      continue;
    }
    if (part.size() == 1 && static_cast<unsigned char>(part[0]) > 0x20 && static_cast<unsigned char>(part[0]) < 0x7f) {
      if (std::isupper(static_cast<unsigned char>(part[0])) && !c.modified()) c.shift = true;
      c.key = lower;
      return c;
    }
    if (part == " ") c.key = "space";
    else if (const auto it = names.find(lower); it != names.end()) c.key = it->second;
    else if (lower.size() >= 2 && lower.size() <= 3 && lower[0] == 'f' && lower.find_first_not_of("0123456789", 1) == std::string::npos &&
             std::stoi(lower.substr(1)) >= 1 && std::stoi(lower.substr(1)) <= 12 && lower[1] != '0')
      c.key = lower;
    else return std::nullopt;
    return c;
  }
}

KeyCombo local_keys(KeyCombo k) {
#if !defined(__APPLE__)
  if (k.cmd) {
    k.cmd = false;
    if (k.shift) k.alt = true;
    k.ctrl = k.shift = true;
  }
#endif
  return k;
}

}  // namespace tuihost
