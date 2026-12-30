// Selecting with the mouse and copying, without a window: a terminal from libghostty-vt, and
// pointer positions in pixels as the window would report them.
#include <cstdio>
#include <cstring>
#include <string>

#include "selection.hpp"

using namespace tuihost;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))
#define CHECK_EQ(a, b)                                                                                   \
  do {                                                                                                   \
    const std::string got_ = (a), want_ = (b);                                                           \
    if (got_ != want_) ++failures, std::printf("%s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, got_.c_str(), want_.c_str()); \
  } while (0)

namespace {

constexpr uint64_t kMs = 1'000'000;

struct Fixture {
  GhosttyTerminal term = nullptr;
  Layout layout;
  Selection sel;
  uint64_t now = 1'000 * kMs;

  Fixture(const char* text, uint16_t cols = 20, uint16_t rows = 4) {
    ghostty_terminal_new(nullptr, &term, cols, rows);
    layout.grid = {cols, rows, 10, 20};
    layout.left = 5, layout.top = 5;
    layout.width = cols * 10 + 10, layout.height = rows * 20 + 10;
    ghostty_terminal_vt_write(term, reinterpret_cast<const uint8_t*>(text), std::strlen(text));
  }
  ~Fixture() {
    sel.release_terminal(term);
    ghostty_terminal_free(term);
  }
  // The middle of a cell, in pixels.
  float x(int col) const { return static_cast<float>(layout.left + col * 10 + 5); }
  float y(int row) const { return static_cast<float>(layout.top + row * 20 + 10); }

  void click(int col, int row, int times = 1) {
    for (int i = 0; i < times; ++i) {
      sel.press(term, layout, x(col), y(row), now);
      sel.release(term, layout, x(col), y(row));
      now += 50 * kMs;
    }
  }
  // As a person drags: from the near edge of the first cell to the far edge of the last. A cell
  // only counts once the pointer is past its middle, as in Ghostty.
  void drag(int c0, int r0, int c1, int r1, bool rectangle = false) {
    now += 1000 * kMs;  // not a repeat click
    const bool forward = r1 > r0 || (r1 == r0 && c1 >= c0);
    const float x0 = x(c0) + (forward ? -3.0f : 3.0f), x1 = x(c1) + (forward ? 3.0f : -3.0f);
    sel.press(term, layout, x0, y(r0), now);
    sel.drag(term, layout, x1, y(r1), rectangle);
    sel.release(term, layout, x1, y(r1));
  }
  std::string text() const { return Selection::text(term); }
};

}  // namespace

int main() {
  {
    Fixture f("hello world\r\nsecond line");
    CHECK(!Selection::active(f.term));
    f.drag(0, 0, 4, 0);
    CHECK(Selection::active(f.term));
    CHECK_EQ(f.text(), "hello");

    f.drag(4, 0, 0, 0);  // backwards gives the same text
    CHECK_EQ(f.text(), "hello");

    f.drag(6, 0, 5, 1);  // across lines
    CHECK_EQ(f.text(), "world\nsecond");

    f.now += 1000 * kMs;
    f.click(8, 0);  // a single click clears it
    CHECK(!Selection::active(f.term));
  }
  {
    Fixture f("hello world\r\nsecond line");
    f.click(8, 0, 2);
    CHECK_EQ(f.text(), "world");
    f.now += 1000 * kMs;
    f.click(2, 1, 3);
    CHECK_EQ(f.text(), "second line");
  }
  {
    Fixture f("hello world\r\nsecond line");
    CHECK(f.sel.select_all(f.term));
    CHECK_EQ(f.text(), "hello world\nsecond line");
    CHECK(f.sel.clear(f.term));
    CHECK(!Selection::active(f.term));
    CHECK(!f.sel.clear(f.term));  // nothing left to clear
    CHECK_EQ(f.text(), "");
  }
  {
    Fixture f("abcdef\r\nghijkl\r\nmnopqr");
    f.drag(1, 0, 3, 2, true);
    CHECK_EQ(f.text(), "bcd\nhij\nnop");
  }
  {
    // A line wrapped by the terminal is copied as one line.
    Fixture f("abcdefghij0123456789wrapped", 20, 4);
    f.drag(0, 0, 6, 1);
    CHECK_EQ(f.text(), "abcdefghij0123456789wrapped");
  }
  {
    // Dragging below the window scrolls through history, and the selection grows with it.
    std::string lines;
    for (int i = 0; i < 30; ++i) lines += "line " + std::to_string(i) + "\r\n";
    Fixture f(lines.c_str(), 20, 4);
    GhosttyTerminalScrollViewport top{};
    top.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_TOP;
    ghostty_terminal_scroll_viewport(f.term, top);
    f.now += 1000 * kMs;
    f.sel.press(f.term, f.layout, f.x(0), f.y(0), f.now);
    f.sel.drag(f.term, f.layout, f.x(3), static_cast<float>(f.layout.height + 40), false);
    CHECK(f.sel.autoscrolling());
    for (int i = 0; i < 3; ++i) CHECK(f.sel.tick(f.term, f.layout));
    f.sel.release(f.term, f.layout, f.x(3), static_cast<float>(f.layout.height + 40));
    CHECK(!f.sel.autoscrolling());
    const std::string t = f.text();
    CHECK(t.rfind("line 0\n", 0) == 0);
    CHECK(t.find("line 5\nlin") != std::string::npos);  // three rows further down than the window showed
    if (failures) std::printf("selected: %s\n", t.c_str());
  }
  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
