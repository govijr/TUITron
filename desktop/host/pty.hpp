// A pseudo terminal: the hidden terminal connection the TUI program runs on.
// One implementation per OS: pty_posix.cpp (macOS, Linux) and pty_windows.cpp (ConPTY).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tuihost {

struct PtySize {
  uint16_t cols = 80, rows = 24;
  uint32_t width_px = 0, height_px = 0;  // the whole grid, in pixels
};

struct SpawnOptions {
  std::vector<std::string> argv;                             // argv[0] is the program
  std::vector<std::pair<std::string, std::string>> env;      // set in the child
  std::vector<std::string> unset_env;                        // removed in the child
  std::string title;                                         // Windows: what the console calls itself until the program says
  std::string cwd;                                           // empty: inherit
  PtySize size;
  // POSIX: a descriptor the program gets as fd 3 (drawing mode's socket), or -1. Ignored on Windows.
  int fd3 = -1;
};

class Pty {
 public:
  virtual ~Pty() = default;

  // Starts the program. On failure returns null and fills error.
  static std::unique_ptr<Pty> spawn(const SpawnOptions& options, std::string& error);

  // Sends input to the program. Safe to call from one thread while another reads.
  virtual bool write(const void* data, size_t len) = 0;
  bool write(const std::string& s) { return write(s.data(), s.size()); }

  virtual void resize(PtySize size) = 0;

  // Blocks until the program writes something. Returns the byte count, or 0 once the
  // program has closed the terminal (usually because it exited).
  virtual size_t read(void* buf, size_t len) = 0;

  // Asks the program to end (a hangup), and forces it after a short wait. read() then returns 0.
  virtual void terminate() = 0;

  // Waits for the program to exit and returns its exit code (128 + signal if it was killed).
  virtual int wait() = 0;
};

}  // namespace tuihost
