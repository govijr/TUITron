// Selecting text with the mouse, and copying it: libghostty-vt's selection gestures (click for
// cells, double-click for words, triple-click for lines, dragging past an edge to scroll).
// The selection is installed as the terminal's own, so the renderer reads it from the render state.
#pragma once

#include <ghostty/vt.h>

#include <cstdint>
#include <string>

#include "renderer.hpp"

namespace tuihost {

class Selection {
 public:
  Selection();
  ~Selection();
  Selection(const Selection&) = delete;
  Selection& operator=(const Selection&) = delete;

  // Positions are in pixels of the drawable area; time is a monotonic clock in nanoseconds.
  // Each returns true if what's selected changed.
  bool press(GhosttyTerminal term, const Layout& layout, float x, float y, uint64_t time_ns);
  bool drag(GhosttyTerminal term, const Layout& layout, float x, float y, bool rectangle);
  void release(GhosttyTerminal term, const Layout& layout, float x, float y);

  // While a drag is past the top or bottom edge, call this every few milliseconds to scroll.
  bool autoscrolling() const { return autoscroll_ != GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE; }
  bool tick(GhosttyTerminal term, const Layout& layout);

  bool select_all(GhosttyTerminal term);
  bool clear(GhosttyTerminal term);
  static bool active(GhosttyTerminal term);

  // The selected text as Ghostty would copy it: wrapped lines joined, trailing spaces trimmed.
  static std::string text(GhosttyTerminal term);

  // Must be called before the terminal is freed.
  void release_terminal(GhosttyTerminal term);

 private:
  GhosttyGridRef ref_at(GhosttyTerminal term, const Layout& layout, float x, float y, bool& ok) const;
  GhosttySelectionGestureGeometry geometry(const Layout& layout) const;
  bool install(GhosttyTerminal term, const GhosttySelection* selection);
  void read_autoscroll(GhosttyTerminal term);

  GhosttySelectionGesture gesture_ = nullptr;
  GhosttySelectionGestureEvent press_ = nullptr, drag_ = nullptr, release_ = nullptr, tick_ = nullptr;
  GhosttySelectionGestureAutoscroll autoscroll_ = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
  float last_x_ = 0, last_y_ = 0;
  bool rectangle_ = false;
};

}  // namespace tuihost
