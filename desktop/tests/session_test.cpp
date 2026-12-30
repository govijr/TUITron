// What a program can ask of the window through escape sequences: notifications, the clipboard
// and the bell. The terminal is fed directly, with no program running.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <chrono>
#include <thread>

#include "selection.hpp"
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

  // The screen as agents read it: a line for every row, wherever the user has scrolled.
  Session small({8, 4, 8, 16}, {0, 0, 0}, {255, 255, 255}, {});
  const std::string shown = "gone\r\n\r\nabcdefghij\x1b[4;3Hhi \xe6\x97\xa5";
  ghostty_terminal_vt_write(small.terminal(), reinterpret_cast<const uint8_t*>(shown.data()), shown.size());
  CHECK(small.screen_text() == "gone\n\nabcdefgh\nijhi \xe6\x97\xa5\n");

  CHECK(!Session::failed(0));
  CHECK(Session::failed(1));

#if !defined(_WIN32)
  // Programs that end: what the window shows of one that failed.
  CHECK(!Session::failed(128 + 2));  // Ctrl-C
  CHECK(Session::failed(128 + 11));
  auto run = [](const char* script, int want) {
    Session s({80, 10, 8, 16}, {0, 0, 0}, {255, 255, 255}, {});
    SpawnOptions o;
    o.argv = {"/bin/sh", "-c", script};
    std::string error;
    CHECK(s.start(o, error));
    for (int i = 0; i < 1000 && !s.finished(); ++i) {
      s.pump();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(s.finished());
    CHECK(s.exit_code() == want);
    if (!Session::failed(s.exit_code())) return std::string();
    s.show_exit("My TUI");
    bool tracking = true;
    ghostty_terminal_get(s.terminal(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
    CHECK(!tracking);  // or the mouse couldn't select the message
    Selection all;
    all.select_all(s.terminal());
    std::string text = Selection::text(s.terminal());
    all.release_terminal(s.terminal());
    return text;
  };
  auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
  CHECK(run("echo fine", 0).empty());
  std::string text = run("echo 'ImportError: boom' >&2; exit 3", 3);
  CHECK(has(text, "ImportError: boom") && has(text, "My TUI stopped with exit code 3."));
  // On the alternate screen, with the mouse on, a scroll region and the cursor over the error.
  text = run("printf '\\033[?1049h\\033[?1003h\\033[2;4r\\033[9;1Hpanic: oh no\\033[1;1H'; exit 2", 2);
  CHECK(has(text, "panic: oh no") && has(text, "My TUI stopped with exit code 2."));
  text = run("kill -SEGV $$", 128 + 11);
  CHECK(has(text, "My TUI crashed ("));
#endif

  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
