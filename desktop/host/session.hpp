// A running TUI program: its pseudo terminal, plus a libghostty-vt terminal that reads what it
// prints. Knows nothing about windows or drawing.
#pragma once

#include <ghostty/vt.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "pty.hpp"

namespace tuihost {

struct Grid {
  uint16_t cols = 80, rows = 24;
  uint32_t cell_w = 8, cell_h = 16;  // pixels
};

struct Rgb {
  uint8_t r, g, b;
};

class Session {
 public:
  struct Hooks {
    // Called from the reader thread when output arrives or the program ends: wake the main loop.
    std::function<void()> wake;
    // The rest are called on the main thread, from pump().
    std::function<void()> title_changed;
    std::function<void()> bell;
    // OSC 9 and OSC 777: a desktop notification. The title may be empty.
    std::function<void(const std::string& title, const std::string& body)> notify;
    // OSC 52 and friends: the program writes text to the system clipboard. Return false to deny.
    // Programs can never read the clipboard.
    std::function<bool(const std::string& text)> copy;
  };

  Session(Grid grid, Rgb background, Rgb foreground, Hooks hooks);
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  bool start(SpawnOptions options, std::string& error);

  // Main thread. Feeds output that arrived since the last call into the terminal.
  // Returns true if there was any.
  bool pump();

  // True once the program has closed its terminal and all its output has been pumped.
  bool finished() const { return eof_ && inbox_empty(); }
  int exit_code();

  // True if an exit code means the program failed, rather than quit or was told to (Ctrl-C, a hangup).
  static bool failed(int code);
  // Once finished: writes under the program's last output how it ended, and turns off what it left on
  // (mouse reporting, a scroll region...), so the output can be read, scrolled and copied.
  void show_exit(const std::string& name);

  void resize(Grid grid);
  const Grid& grid() const { return grid_; }

  // Sends bytes to the program's input.
  void send(const void* data, size_t len);
  void send(const std::string& s) { send(s.data(), s.size()); }

  // True while the program has asked for output to be shown all at once (mode 2026) and
  // hasn't finished, for at most a short while.
  bool held() const;

  GhosttyTerminal terminal() const { return term_; }
  std::string title() const;
  // What the program shows, one line per row (rows that wrap aren't joined), without what has scrolled off.
  std::string screen_text() const;

 private:
  bool inbox_empty() const;
  void read_loop();

  static void on_write_pty(GhosttyTerminal, void* self, const uint8_t* data, size_t len);
  static bool on_size(GhosttyTerminal, void* self, GhosttySizeReportSize* out);
  static void on_title(GhosttyTerminal, void* self);
  static void on_bell(GhosttyTerminal, void* self);
  static void on_hold(GhosttyTerminal, void* self, bool held);
  static void on_notification(GhosttyTerminal, void* self, const GhosttyTerminalDesktopNotification* n);
  static void on_clipboard_write(GhosttyTerminal, void* self, const GhosttyClipboardWrite* write);

  Grid grid_;
  Hooks hooks_;
  GhosttyTerminal term_ = nullptr;
  std::unique_ptr<Pty> pty_;
  std::thread reader_;
  mutable std::mutex mu_;
  std::string inbox_;
  std::atomic<bool> eof_{false};
  bool held_ = false;
  std::chrono::steady_clock::time_point held_since_;
  std::optional<int> exit_code_;  // Windows crash codes are negative, so no value of it can mean "not yet"
};

}  // namespace tuihost
