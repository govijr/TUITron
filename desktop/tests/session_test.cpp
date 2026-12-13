// What a program can ask of the window through escape sequences: notifications, the clipboard
// and the bell. The terminal is fed directly, with no program running.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "session.hpp"

using namespace axhost;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

int main() {
  std::vector<std::pair<std::string, std::string>> notes;
  std::vector<std::string> copies;
  int bells = 0;
  bool allow = true;
  Session::Hooks hooks;
  hooks.notify = [&](const std::string& t, const std::string& b) { notes.emplace_back(t, b); };
  hooks.copy = [&](const std::string& text) {
    copies.push_back(text);
    return allow;
  };
  hooks.bell = [&] { ++bells; };
  Session session({80, 24, 8, 16}, {0, 0, 0}, {255, 255, 255}, hooks);
  auto feed = [&](const std::string& s) {
    ghostty_terminal_vt_write(session.terminal(), reinterpret_cast<const uint8_t*>(s.data()), s.size());
  };

  feed("\x1b]9;Build finished\x07");  // OSC 9, as iTerm2 and Ghostty take it
  CHECK(notes.size() == 1 && notes[0].first.empty() && notes[0].second == "Build finished");
  feed("\x1b]777;notify;Tests;All 42 passed\x1b\\");  // OSC 777, as urxvt and others
  CHECK(notes.size() == 2 && notes[1].first == "Tests" && notes[1].second == "All 42 passed");

  feed("\x1b]52;c;aGVsbG8gY2xpcGJvYXJk\x07");  // "hello clipboard", base64
  CHECK(copies.size() == 1 && copies[0] == "hello clipboard");
  feed("\x1b]52;p;aGk=\x07");  // the primary selection isn't the system clipboard: not written
  CHECK(copies.size() == 1);
  feed("\x1b]52;c;?\x07");  // asking to read it never reaches the window
  CHECK(copies.size() == 1);
  allow = false;
  feed("\x1b]52;c;bm8=\x07");
  CHECK(copies.size() == 2 && copies[1] == "no");

  feed("\x07");
  CHECK(bells == 1);

  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
