// Everything the library can draw. Run it, or save a page with: gallery --shot <page> <file.png>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "tuitron/tuitron.hpp"
#include "tuitron/test.hpp"

using namespace tuitron;

namespace {
struct State {
  size_t page = 0;
  // Controls
  std::string name, greeting = "Type a name and press Enter";
  bool glow = true, modal = false;
  float level = 0.62f;
  int clicks = 0;
  // Data
  size_t row = 0;
  int sorted = 0;
  bool descending = false;
  // Draw
  float x = 0.5f, y = 0.5f;
  std::shared_ptr<Picture> picture;
};

constexpr size_t kRows = 1000000;

Bitmap sunset() {  // a picture made here, so that the gallery needs no files
  Bitmap b{480, 300, {}};
  for (int y = 0; y < b.h; ++y)
    for (int x = 0; x < b.w; ++x) {
      const float v = static_cast<float>(y) / b.h;
      Color c = mix(mix(rgb(0x1e1b4b), rgb(0xdb2777), v * 1.5f), rgb(0xfbbf24), v * 1.6f - 0.6f);
      if (std::hypot(x - 240.f, y - 190.f) < 62) c = mix(rgb(0xfff7d6), rgb(0xfb923c), (y - 128) / 124.f);
      if (y > 215 + 14 * std::sin(x * 0.021f)) c = mix(c, rgb(0x170b2e), 0.75f);
      if (y > 250 + 10 * std::sin(x * 0.034f + 2)) c = rgb(0x0c0618);
      b.rgba.insert(b.rgba.end(), {c.r, c.g, c.b, 255});
    }
  return b;
}

Node controls(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  return row({panel(ui, "Controls",
                    col({input(ui, "name", s.name, {"your name", [&s](const std::string& v) {
                                                      s.greeting = v.empty() ? "That's an empty name" : "Hello, " + v;
                                                      s.name.clear();
                                                    }}),
                         text(s.greeting, t.muted),
                         row({button(ui, "Click me", [&s] { ++s.clicks; }, true), button(ui, "Open a dialog", [&s] { s.modal = true; }),
                              text(std::to_string(s.clicks) + " clicks", t.faint)}).gap(ui.ch).center(),
                         toggle(ui, "Glow", s.glow), slider(ui, "level", s.level),
                         row({dot_meter(ui, s.level, 24), text(std::to_string(static_cast<int>(s.level * 100)) + "%", t.muted)}).gap(ui.ch * 2).center()})
                        .gap(ui.lh * 0.7f)).grow(),
              panel(ui, "Text", scroll_view(ui, "text", col({
                  text("Any size", t.strong, true).scale(2.4f),
                  text("From headings to small print.", t.muted),
                  space(ui.lh * 0.6f),
                  markdown("**Markdown** has `code`, lists and blocks:\n\n- it wraps to fit\n- accents, 日本語 and emoji work 🎉\n\n```\nint main() {}\n```\n\n"
                           "This panel scrolls when the window is short.", ui.raised())}))).grow()})
      .gap(ui.ch * 2).grow();
}

Node charts(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  ui.next_frame(1 / 30.0);
  const float now = static_cast<float>(ui.now);
  std::vector<float> wave, bars, dots;
  for (int i = 0; i < 160; ++i) {
    const float x = now * 1.5f + static_cast<float>(i) * 0.08f;
    wave.push_back(std::sin(x) + 0.5f * std::sin(x * 2.7f));
  }
  for (int i = 0; i < 24; ++i) bars.push_back(0.25f + 0.75f * std::fabs(std::sin(now * 0.9f + static_cast<float>(i) * 0.45f)));
  for (int i = 0; i < 200; ++i) {
    const float x = std::floor(now * 12) + static_cast<float>(i);
    dots.push_back(0.5f + 0.35f * std::sin(x * 0.11f) + 0.15f * noise(static_cast<int>(x), 7));
  }
  const float ring = std::min(ui.ch * 13, ui.height * 0.2f);
  auto percent = [](float v) { return std::to_string(static_cast<int>(v * 100)) + "%"; };
  return col({row({panel(ui, "Line", line_chart(ui, wave)).grow(2), panel(ui, "Bars", bar_chart(ui, bars, {t.violet, 0.f, 1.f})).grow()})
                  .gap(ui.ch * 2).grow(),
              row({panel(ui, "Dots", dot_chart(ui, dots, 12, {t.cyan, 0.f, 1.f})).grow(2),
                   panel(ui, "Rings", col({spacer(), row({ring_chart(ui, s.level, percent(s.level), ring), ring_chart(ui, 0.34f, "34%", ring, t.green)})
                                                         .gap(ui.ch * 2).align(Align::Center), spacer()})).grow()})
                  .gap(ui.ch * 2).grow()})
      .gap(ui.lh * 0.7f).grow();
}

Node data(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  auto score = [](size_t i) { return static_cast<int>(noise(static_cast<int>(i), 3) * 1000); };
  auto cell = [&, score](size_t r, size_t c) -> Cell {
    const size_t i = s.descending ? kRows - 1 - r : r;
    if (c == 0) return Cell(std::to_string(i + 1), t.faint);
    if (c == 1) return Cell("Item " + std::to_string(i + 1));
    const int v = score(i);
    return Cell(std::to_string(v), v > 900 ? t.green : v < 100 ? t.red : t.muted);
  };
  return col({text("One million rows. Only the ones on screen exist.", t.muted),
              table(ui, "rows", {{"#", 9, true}, {"Name"}, {"Score", 8, true}}, kRows, s.row, cell,
                    {s.sorted, s.descending, [&s](size_t c) { if (c == 0) s.descending = !s.descending; }, {}})})
      .gap(ui.lh * 0.5f).grow();
}

Node draw(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  if (!s.picture) s.picture = std::make_shared<Picture>(sunset());
  ui.next_frame();
  const float now = static_cast<float>(ui.now);
  const float x = ui.animate("x", s.x, 9), y = ui.animate("y", s.y, 9);
  constexpr int kCols = 46, kDotRows = 30;
  Node field = dot_matrix(kCols, kDotRows, [&](int cx, int cy) {
    const float d = std::hypot((static_cast<float>(cx) + 0.5f) / kCols - x, ((static_cast<float>(cy) + 0.5f) / kDotRows - y) * 0.65f);
    const float ripple = 0.5f + 0.5f * std::sin(d * 46 - now * 4);
    const float v = std::max(0.f, 1 - d * 1.7f) * (0.25f + 0.75f * ripple);
    return mix(mix(t.line, t.blue, v * 1.6f), mix(t.pink, t.strong, 0.4f), v * 2 - 1);
  }, s.glow ? 0.35f : 0);
  field = std::move(field).on_mouse("field", [&s](const Mouse& m) { s.x = m.x / std::max(1.f, m.w), s.y = m.y / std::max(1.f, m.h); });
  Node shapes = custom(-1, -1, [t, now](Paint& p, Rect r) {
    const float u = std::min(r.w / 4, r.h) * 0.42f, cy = r.y + r.h / 2;
    auto cx = [&](int i) { return r.x + r.w * (static_cast<float>(i) + 0.5f) / 4; };
    p.canvas.gradient({cx(0) - u, cy - u, u * 2, u * 2}, t.violet, t.pink, u * 0.35f);
    p.canvas.ring(cx(1), cy, u * 0.8f, u * 0.28f, now * 0.4f, now * 0.4f + 0.7f, t.cyan);
    for (int i = 0; i < 12; ++i) {
      const float a = static_cast<float>(i) * 0.5236f + now * 0.5f;
      p.canvas.line(cx(2) + std::cos(a) * u * 0.35f, cy + std::sin(a) * u * 0.35f, cx(2) + std::cos(a) * u * 0.9f, cy + std::sin(a) * u * 0.9f,
                    u * 0.09f, mix(t.amber, t.red, static_cast<float>(i) / 12));
    }
    p.canvas.dot(cx(3), cy, u * 0.3f, t.green, 0.8f);
  });
  return row({panel(ui, "Dots (drag)", std::move(field)).grow(1.3f),
              col({panel(ui, "Image", image(s.picture, -1, -1, true)).grow(1.4f), panel(ui, "Shapes", std::move(shapes)).grow()})
                  .gap(ui.lh * 0.7f).grow()})
      .gap(ui.ch * 2).grow();
}

Node view(Ui& ui, State& s) {
  if (s.modal && ui.pressed(Key::Escape)) s.modal = false;
  else if (ui.pressed('q') || ui.pressed(Key::Escape)) ui.quit();
  const std::vector<std::string> pages = {"Controls", "Charts", "Data", "Draw"};
  for (size_t i = 0; i < pages.size(); ++i)
    if (!s.modal && ui.pressed(static_cast<char>('1' + i))) s.page = i;
  Node body = s.page == 0 ? controls(ui, s) : s.page == 1 ? charts(ui, s) : s.page == 2 ? data(ui, s) : draw(ui, s);
  Node page = col({row({tabs(ui, "pages", pages, s.page), spacer(), dot_spinner(ui)}).center(), std::move(body),
                   key_hints(ui, {{"tab", "next control"}, {"← →", "change"}, {"ctrl-c", "quit"}})})
                  .gap(ui.lh * 0.7f).pad(ui.ch * 3, ui.lh * 0.8f);
  if (!s.modal) return page;
  return layers({std::move(page), modal(ui, col({text("A dialog", ui.theme.strong, true), text("Nothing behind it can be used.", ui.theme.muted),
                                                 button(ui, "Close", [&s] { s.modal = false; }, true)}).gap(ui.lh * 0.7f))});
}
}  // namespace

int main(int argc, char** argv) {
  State s;
  auto app = [&](Ui& ui) { return view(ui, s); };
  if (argc == 4 && std::strcmp(argv[1], "--shot") == 0) {
    Tester t(app, {120, 38, 17, 36});
    const std::string page = argv[2];
    t.press(Key::Tab, true);  // to a control that doesn't use numbers
    if (page == "modal") t.click("Open a dialog");
    else if (!t.click(page)) return std::fprintf(stderr, "there's no page called %s\n", argv[2]), 2;
    t.play(1.5);
    return t.save(argv[3]) ? 0 : 1;
  }
  return run(app);
}
