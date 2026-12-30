#include "selection.hpp"

#include <algorithm>
#include <cmath>

namespace tuihost {

namespace {
GhosttySelectionGestureEvent make(GhosttySelectionGestureEventType type) {
  GhosttySelectionGestureEvent e = nullptr;
  ghostty_selection_gesture_event_new(nullptr, &e, type);
  return e;
}
}  // namespace

Selection::Selection() {
  ghostty_selection_gesture_new(nullptr, &gesture_);
  press_ = make(GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS);
  drag_ = make(GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG);
  release_ = make(GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE);
  tick_ = make(GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_AUTOSCROLL_TICK);
  // Double and triple clicks: within half a second, and a few pixels of the first.
  const uint64_t interval = 500'000'000;
  const double distance = 8;
  ghostty_selection_gesture_event_set(press_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_INTERVAL_NS, &interval);
  ghostty_selection_gesture_event_set(press_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_DISTANCE, &distance);
}

Selection::~Selection() {
  ghostty_selection_gesture_event_free(tick_);
  ghostty_selection_gesture_event_free(release_);
  ghostty_selection_gesture_event_free(drag_);
  ghostty_selection_gesture_event_free(press_);
  if (gesture_) ghostty_selection_gesture_free(gesture_, nullptr);
}

void Selection::release_terminal(GhosttyTerminal term) {
  ghostty_selection_gesture_free(gesture_, term);
  gesture_ = nullptr;
}

GhosttyGridRef Selection::ref_at(GhosttyTerminal term, const Layout& layout, float x, float y, bool& ok) const {
  const auto& g = layout.grid;
  const int col = static_cast<int>(std::floor((x - static_cast<float>(layout.left)) / static_cast<float>(g.cell_w)));
  const int row = static_cast<int>(std::floor((y - static_cast<float>(layout.top)) / static_cast<float>(g.cell_h)));
  GhosttyPoint p{};
  p.tag = GHOSTTY_POINT_TAG_VIEWPORT;
  p.value.coordinate.x = static_cast<uint16_t>(std::clamp(col, 0, g.cols - 1));
  p.value.coordinate.y = static_cast<uint32_t>(std::clamp(row, 0, g.rows - 1));
  GhosttyGridRef ref{};
  ok = ghostty_terminal_grid_ref(term, p, &ref) == GHOSTTY_SUCCESS;
  return ref;
}

GhosttySelectionGestureGeometry Selection::geometry(const Layout& layout) const {
  GhosttySelectionGestureGeometry geo{};
  geo.columns = std::max<uint32_t>(1, layout.grid.cols);
  geo.cell_width = std::max<uint32_t>(1, layout.grid.cell_w);
  geo.padding_left = static_cast<uint32_t>(std::max(0, layout.left));
  geo.screen_height = static_cast<uint32_t>(std::max(1, layout.height));
  return geo;
}

bool Selection::install(GhosttyTerminal term, const GhosttySelection* selection) {
  const bool had = active(term);
  ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_SELECTION, selection);
  return had || selection;
}

void Selection::read_autoscroll(GhosttyTerminal term) {
  autoscroll_ = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
  ghostty_selection_gesture_get(gesture_, term, GHOSTTY_SELECTION_GESTURE_DATA_AUTOSCROLL, &autoscroll_);
}

bool Selection::press(GhosttyTerminal term, const Layout& layout, float x, float y, uint64_t time_ns) {
  bool ok = false;
  GhosttyGridRef ref = ref_at(term, layout, x, y, ok);
  if (!ok) return false;
  const GhosttySurfacePosition pos{x, y};
  ghostty_selection_gesture_event_set(press_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
  ghostty_selection_gesture_event_set(press_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
  ghostty_selection_gesture_event_set(press_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &time_ns);
  last_x_ = x, last_y_ = y;
  GhosttySelection selection{};
  // A single click selects nothing yet, and clears what was selected; double and triple clicks select a word or line.
  if (ghostty_selection_gesture_event(gesture_, term, press_, &selection) == GHOSTTY_SUCCESS) return install(term, &selection);
  return install(term, nullptr);
}

bool Selection::drag(GhosttyTerminal term, const Layout& layout, float x, float y, bool rectangle) {
  bool ok = false;
  GhosttyGridRef ref = ref_at(term, layout, x, y, ok);
  if (!ok) return false;
  const GhosttySurfacePosition pos{x, y};
  const GhosttySelectionGestureGeometry geo = geometry(layout);
  ghostty_selection_gesture_event_set(drag_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
  ghostty_selection_gesture_event_set(drag_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
  ghostty_selection_gesture_event_set(drag_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geo);
  ghostty_selection_gesture_event_set(drag_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle);
  last_x_ = x, last_y_ = y, rectangle_ = rectangle;
  GhosttySelection selection{};
  const bool got = ghostty_selection_gesture_event(gesture_, term, drag_, &selection) == GHOSTTY_SUCCESS;
  read_autoscroll(term);
  return got && install(term, &selection);
}

void Selection::release(GhosttyTerminal term, const Layout& layout, float x, float y) {
  bool ok = false;
  GhosttyGridRef ref = ref_at(term, layout, x, y, ok);
  ghostty_selection_gesture_event_set(release_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, ok ? &ref : nullptr);
  ghostty_selection_gesture_event(gesture_, term, release_, nullptr);
  autoscroll_ = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
}

bool Selection::tick(GhosttyTerminal term, const Layout& layout) {
  if (!autoscrolling()) return false;
  const auto& g = layout.grid;
  const int col = static_cast<int>(std::floor((last_x_ - static_cast<float>(layout.left)) / static_cast<float>(g.cell_w)));
  GhosttyPointCoordinate at{};
  at.x = static_cast<uint16_t>(std::clamp(col, 0, g.cols - 1));
  at.y = autoscroll_ == GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_UP ? 0u : static_cast<uint32_t>(g.rows - 1);
  const GhosttySurfacePosition pos{last_x_, last_y_};
  const GhosttySelectionGestureGeometry geo = geometry(layout);
  ghostty_selection_gesture_event_set(tick_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_VIEWPORT, &at);
  ghostty_selection_gesture_event_set(tick_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
  ghostty_selection_gesture_event_set(tick_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geo);
  ghostty_selection_gesture_event_set(tick_, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle_);
  GhosttySelection selection{};
  if (ghostty_selection_gesture_event(gesture_, term, tick_, &selection) != GHOSTTY_SUCCESS) {
    autoscroll_ = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;  // the gesture ended itself
    return false;
  }
  read_autoscroll(term);
  install(term, &selection);
  return true;
}

bool Selection::select_all(GhosttyTerminal term) {
  GhosttySelection selection{};
  if (ghostty_terminal_select_all(term, &selection) != GHOSTTY_SUCCESS) return false;
  return install(term, &selection);
}

bool Selection::clear(GhosttyTerminal term) {
  if (!active(term)) return false;
  ghostty_selection_gesture_reset(gesture_, term);
  autoscroll_ = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
  return install(term, nullptr);
}

bool Selection::active(GhosttyTerminal term) {
  GhosttySelection selection{};
  return ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
}

std::string Selection::text(GhosttyTerminal term) {
  GhosttySelection selection{};
  if (ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) != GHOSTTY_SUCCESS) return {};
  GhosttyFormatter formatter = nullptr;
  if (ghostty_formatter_terminal_new(nullptr, &formatter, term) != GHOSTTY_SUCCESS) return {};
  const GhosttyFormatterFormat emit = GHOSTTY_FORMATTER_FORMAT_PLAIN;
  const bool yes = true;
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EMIT, &emit);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &yes);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &yes);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection);
  uint8_t* buf = nullptr;
  size_t len = 0;
  std::string out;
  if (ghostty_formatter_format_alloc(formatter, nullptr, &buf, &len) == GHOSTTY_SUCCESS && buf) {
    out.assign(reinterpret_cast<const char*>(buf), len);
    ghostty_free(nullptr, buf, len);
  }
  ghostty_formatter_free(formatter);
  return out;
}

}  // namespace tuihost
