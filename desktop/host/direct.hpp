// Drawing mode (docs/drawing-mode.md): the program draws its own pixels into memory it shares with
// the window, and talks to it in JSON lines over a socket on its fd 3. Knows nothing about SDL.
// On Windows there's no drawing yet, only the native API, over a pair of named pipes.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "tuitron/wire.hpp"
#include "endpoint.hpp"

namespace tuihost {

class Direct {
 public:
  struct Rect {
    int x, y, w, h;
  };
  // What the window needs to know about one surface.
  struct Surface {
    uint64_t generation = 0;
    int width = 0, height = 0, stride = 0;
    const uint8_t* pixels = nullptr;  // shared with the program; read only between present and presented
  };
  struct Metrics {
    int width = 0, height = 0;  // pixels, whole cells
    int cell_w = 8, cell_h = 16;
    float scale = 1;
    std::string background = "000000", foreground = "ffffff";
  };

  // wake is called from the reader thread when messages arrive or the program goes away.
  explicit Direct(std::function<void()> wake);
  ~Direct();
  Direct(const Direct&) = delete;
  Direct& operator=(const Direct&) = delete;

  // Before starting the program: what to put in TUITRON_DIRECT, or empty if there's no channel, and the descriptor it
  // should get as fd 3 (-1 on Windows).
  std::string channel() const;
  int child_fd() const { return child_; }
  // After starting it: closes our copy of its end, and starts reading.
  void started();

  // True once the program has said hello and is still connected.
  bool active() const { return active_; }
  // Also true for a program that said hello only to use the native API (docs/native-api.md), and keeps its terminal.
  bool connected() const { return active_ || native_; }
  // The messages this window acts on, told to the program in its hello.
  void set_features(std::vector<std::string> names) { features_ = std::move(names); }

  // Main thread. Handles what arrived; returns the messages the window acts on (present, title,
  // caret, copy, notify). Sets `changed` if drawing mode started or ended.
  std::vector<tuitron::wire::Value> pump(bool& changed);

  // Makes a new surface for these metrics if they differ from the current one, and tells the program.
  void resize(const Metrics& m);
  const Surface& surface() const { return surface_; }

  // Checks a present against the current surface: the rectangles to copy, clipped. Empty if it's
  // for an old surface. Either way, answer it with presented().
  std::vector<Rect> rects(const tuitron::wire::Value& present) const;
  void presented(const tuitron::wire::Value& present);

  void send(const tuitron::wire::Value& message);

 private:
#if defined(_WIN32)
  // The program writes to one pipe and reads the other, so that plain blocking files are enough for it: a single pipe
  // would make its writes wait for its reads.
  std::unique_ptr<Endpoint> from_, to_;
  std::string pipe_;
  int to_client_ = 0;
#endif
  void read_loop();
  void flush();
  void drop_surface();
  void read_lines(std::vector<tuitron::wire::Value>& out, bool& changed);

  std::function<void()> wake_;
  [[maybe_unused]] int fd_ = -1;  // unused on Windows, which has no drawing mode yet
  int child_ = -1;
  std::thread reader_;
  std::mutex mu_;
  std::string inbox_;
  std::atomic<bool> closed_{false};
  bool active_ = false, native_ = false;
  std::vector<std::string> features_;
  tuitron::wire::Lines lines_;
  std::string outbox_;
  std::string dir_;
  Surface surface_;
  Metrics metrics_;
  [[maybe_unused]] size_t mapped_ = 0;
};

}  // namespace tuihost
