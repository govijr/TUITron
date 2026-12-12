#include <cmath>
#include <cstdio>
#include <thread>

#include "axtui/axtui.hpp"
#include "axtui/png.hpp"
#include "axtui/test.hpp"
#include "axtui/text.hpp"
#include "demo.hpp"
#include "logo.hpp"
#include "view.hpp"

using namespace axtui;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static Event key(Key k) { Event e; e.key = k; return e; }
static Event chr(const std::string& s, bool ctrl = false) { Event e = key(Key::Char); e.text = s; e.ctrl = ctrl; return e; }

static void text_tests() {
  CHECK(text_cols("héllo") == 5);
  CHECK(text_cols("日本") == 4);
  CHECK(text_cols("é") == 1);
  CHECK(text_cols("👩‍💻") == 2);
  CHECK(text_cols("🇮🇳🇯🇵") == 4);
  for (std::string bad : {"\xff", "\xe2\x82", "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf0\x9f"}) {
    size_t i = 0;
    CHECK(decode(bad, i) == 0xFFFD);
    CHECK(i == 1);
  }
  size_t i = 0;
  CHECK(decode("€", i) == 0x20AC);
  CHECK(i == 3);
  CHECK(visible("a\x1b[31mb") == "a<U+001B>[31mb");
  CHECK(visible("a‮b​c") == "a<U+202E>b<U+200B>c");
  CHECK(visible("r‍m") == "r<U+200D>m");
  CHECK(visible("👩‍💻\n\t.") == "👩‍💻\n    .");
  CHECK(base64("a") == "YQ==" && base64("ab") == "YWI=" && base64("abc") == "YWJj");
}

static std::string lines(const std::string& s, int cols) {
  std::string out;
  for (const Line& l : wrap({{s, {}, false}}, cols)) out += l.text() + "|";
  return out;
}

static void layout_tests() {
  CHECK(lines("one two three", 7) == "one two|three|");
  CHECK(lines("abcdefghij", 4) == "abcd|efgh|ij|");
  CHECK(lines("a\n\nb", 9) == "a||b|");
  CHECK(lines("abcd   e", 4) == "abcd|  e|");
  CHECK(lines("日本語", 4) == "日本|語|");
  CHECK(elide({{"abcdef", {}, false}}, 4).text() == "abc…");
  CHECK(elide({{"abcd", {}, false}}, 4).text() == "abcd");

  Font f("", 10);
  CHECK(f.advance() == 10);
  Node n = row({text("ab", {}), spacer(), text("cd", {}).id("x")});
  CHECK(layout(n, f, 200) == f.line_height());
  CHECK(n.children[2].rect.x == 180);
  const std::string* id = hit(n, 185, 5);
  CHECK(id && *id == "x");
  CHECK(!hit(n, 100, 5));

  Node t = text("hello brave world", {});
  layout(t, f, 110);
  const float lh = f.line_height();
  std::vector<Piece> p;
  Selection s{20, 5, 30, lh + 5, true};
  selected(t, f, 0, 0, s, p);
  CHECK(join(p) == "llo brave wor");
  p.clear();
  selected(t, f, 0, 0, {30, lh + 5, 20, 5, true}, p);  // the same, dragged upwards
  CHECK(join(p) == "llo brave wor");
  p.clear();
  selected(t, f, 0, 0, {40, 5, 10, 5, true}, p);
  CHECK(join(p) == "ell");
}

static void canvas_tests() {
  Canvas c(20, 20);
  c.clear(rgb(0));
  c.push_clip({5, 5, 5, 5});
  c.rect({-100, -100, 500, 500}, rgb(0xffffff));
  c.dot(0, 0, 50, rgb(0xffffff), 1);
  c.pop_clip();
  CHECK(c.row(4)[4 * 4] == 0 && c.row(5)[5 * 4] == 255 && c.row(9)[9 * 4] == 255 && c.row(10)[10 * 4] == 0);
  c.clear(rgb(0));
  c.border({2, 2, 16, 16}, rgb(0xffffff), 2, 1);
  CHECK(c.row(2)[10 * 4] == 255 && c.row(10)[10 * 4] == 0 && c.row(10)[2 * 4] == 255 && c.row(10)[17 * 4] == 255);
}

static bool lit(const Canvas& c, int x, int y) { return c.row(y)[x * 4] > 127; }

static void drawing_tests() {
  Canvas c(100, 100);
  auto clear = [&] { c.clear(rgb(0)); };
  clear();
  c.line(10, 10, 90, 50, 4, rgb(0xffffff));
  CHECK(lit(c, 50, 30) && lit(c, 11, 10) && !lit(c, 50, 40) && !lit(c, 5, 8));
  clear();
  c.line(50, 90, 50, 10, 3, rgb(0xffffff));
  CHECK(lit(c, 50, 50) && lit(c, 49, 11) && !lit(c, 54, 50) && !lit(c, 50, 95));
  clear();
  c.ring(50, 50, 30, 6, 0, 0.25f, rgb(0xffffff));  // from the top to the right
  CHECK(lit(c, 71, 29) && !lit(c, 29, 29) && !lit(c, 71, 71) && !lit(c, 50, 50));
  clear();
  c.ring(50, 50, 30, 6, 0.75f, 1.25f, rgb(0xffffff));  // across the top
  CHECK(lit(c, 71, 29) && lit(c, 29, 29) && !lit(c, 50, 80));
  clear();
  c.area({{0, 50}, {100, 50}}, 80, rgb(0xffffff), rgb(0xffffff));
  CHECK(!lit(c, 50, 48) && lit(c, 50, 52) && lit(c, 50, 78) && !lit(c, 50, 82));
  clear();
  c.gradient({0, 0, 100, 100}, rgb(0), rgb(0xffffff));
  CHECK(!lit(c, 50, 10) && lit(c, 50, 90));

  Bitmap b{2, 1, {255, 0, 0, 255, 0, 0, 255, 0}};  // red, then invisible blue
  clear();
  c.image(b, {0, 0, 100, 100});
  CHECK(c.row(50)[2 * 4] > 240 && c.row(50)[98 * 4 + 2] < 10);
  CHECK(c.row(50)[50 * 4 + 2] < 10);  // invisible colours don't leak
  Bitmap one = resized(b, 1, 1);
  CHECK(one.rgba[0] == 255 && one.rgba[2] == 0 && one.rgba[3] == 128);
  Bitmap flat{7, 5, std::vector<uint8_t>(7 * 5 * 4, 200)};
  for (auto [w, h] : {std::pair{3, 2}, {7, 5}, {20, 11}, {1, 30}}) {
    Bitmap r = resized(flat, w, h);
    CHECK(r.w == w && r.h == h && !r.empty());
    for (uint8_t v : r.rgba) CHECK(std::abs(v - 200) <= 1);
  }

  // Nothing strange gets through, whatever the numbers are.
  for (float v : {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 0.f, -5.f}) {
    c.line(v, 5, 50, v, 3, rgb(0xffffff));
    c.line(5, 5, 50, 50, v < 1e6f ? v : 4, rgb(0xffffff));
    c.ring(50, 50, v, 3, 0, 0.5f, rgb(0xffffff));
    c.ring(v, 50, 10, 3, v, 1, rgb(0xffffff));
    c.area({{0, v}, {100, 50}}, v, rgb(0xffffff), rgb(0));
    c.image(b, {v, v, 10, v});
  }

  for (float v : {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 0.f, -5.f}) {
    c.push_clip({v, 10, 20, v});
    c.rect({v, v, 50, 50}, rgb(0xffffff), 5);
    c.rect({5, 5, v, 60}, rgb(0xffffff), v);
    c.border({5, v, 60, 60}, rgb(0xffffff), 5, 2);
    c.gradient({v, v, 10, v}, rgb(0xffffff), rgb(0), 3);
    c.dot(v, 50, 5, rgb(0xffffff), 0.5f);
    c.dot(50, 50, v, rgb(0xffffff), v);
    c.pop_clip();
  }
  clear();  // clips that don't overlap show nothing
  c.push_clip({0, 0, 20, 20});
  c.push_clip({50, 50, 20, 20});
  c.rect({-10, -10, 200, 200}, rgb(0xffffff), 4);
  c.dot(50.5f, 50.5f, 30, rgb(0xffffff), 1);
  c.pop_clip();
  c.pop_clip();
  CHECK(!lit(c, 10, 10) && !lit(c, 55, 55) && !lit(c, 20, 20));
  // A rectangle is solid in the middle, and only its edges are partly covered.
  clear();
  c.rect({10.5f, 10, 60, 60}, rgb(0xffffff), 8);
  CHECK(c.row(40)[40 * 4] == 255 && std::abs(c.row(40)[10 * 4] - 128) < 3 && std::abs(c.row(40)[70 * 4] - 128) < 3);
  CHECK(c.row(40)[11 * 4] == 255 && c.row(40)[69 * 4] == 255 && c.row(40)[9 * 4] == 0 && c.row(40)[71 * 4] == 0);
  // A dot kept from before is the same as a new one, wherever it is and however it's cut off.
  Canvas fresh(100, 100);
  for (auto [x, y] : {std::pair{30.5f, 30.5f}, {70.f, 40.25f}, {2.5f, 98.5f}, {30.5f, 30.5f}}) {
    clear();
    fresh = Canvas(100, 100);
    fresh.clear(rgb(0));
    c.dot(50.5f, 50.5f, 8, rgb(0x00ff00), 0.4f);
    clear();
    c.dot(x, y, 8, rgb(0xffffff), 0.4f);
    fresh.dot(x, y, 8, rgb(0xffffff), 0.4f);
    CHECK(std::equal(c.data(), c.data() + 40000, fresh.data()));
  }

  const char* path = "/tmp/axtui-unit-test.png";
  clear();
  c.rect({0, 0, 50, 100}, rgb(0x00ff00));
  CHECK(write_png(c, path));
  Bitmap read = load_image(path);
  CHECK(read.w == 100 && read.h == 100 && read.rgba[(50 * 100 + 10) * 4 + 1] > 240 && read.rgba[(50 * 100 + 90) * 4 + 1] < 10);
  CHECK(load_image(path, 20).w == 20);
  std::remove(path);
  CHECK(load_image(path).empty() && load_image("").empty() && load_image("/dev/null").empty());
}

static void node_tests() {
  Font f("", 10);
  const float lh = f.line_height();
  Node n = text("kept", {});
  n = std::move(n).pad(1, 1);  // moving a node into itself keeps what's in it
  n = std::move(std::move(n).gap(2)).on_click([] {});
  CHECK(n.spans.size() == 1 && n.spans[0].text == "kept" && n.on_click_);

  Node page = col({text("top", {}), col({}).grow(2).id("a"), col({}).grow().id("b"), text("end", {})}).gap(10);
  layout(page, f, 200, 300);
  const float share = std::floor((300 - 2 * lh - 30) / 3);
  CHECK(page.rect.h == 300 && page.children[1].rect.h >= share * 2 && page.children[2].rect.h == share);
  CHECK(std::fabs(page.children[3].rect.bottom() - 300) <= 2);
  layout(page, f, 200);  // without a height, nothing grows
  CHECK(page.children[1].rect.h == 0);

  Node r = row({custom(20, -1, nullptr), col({spacer(), text("low", {})}).grow()});
  layout(r, f, 200, 100);  // what's in a row is as tall as it is
  CHECK(r.children[0].rect.h == 100 && r.children[1].children[1].rect.bottom() == 100);

  Node big = text("ab", {}).scale(3).align(Align::End);
  layout(big, f, 200);
  CHECK(big.rect.w == 200 && big.rect.h > lh);
  std::vector<Piece> p;
  selected(big, f, 0, 0, {-1, -1, 500, 500, true}, p);
  CHECK(p.size() == 1 && p[0].x == 140);
  Node mid = col({custom(40, 10, nullptr)}).align(Align::Center);
  layout(mid, f, 200);
  CHECK(mid.children[0].rect.x == 80);

  Scroll s;
  Node sc = scroll(s, col({space(1000), text("last", {}).id("last")})).height(100);
  layout(sc, f, 200);
  CHECK(s.view == 100 && s.limit() == 1000 + lh - 100);
  CHECK(!hit(sc, 5, 50));
  s.to(1e9);
  CHECK(s.target == s.limit() && s.step(0.01) && !s.step(0, false));
  layout(sc, f, 200);
  const std::string* id = hit(sc, 5, 95);
  CHECK(id && *id == "last");
  s.show(0, 10);
  CHECK(s.target == 0);
  s.sticky = s.follow = true;
  s.fit(100, 5000);
  CHECK(s.target == 4900);
  s.by(-10);
  s.fit(100, 6000);
  CHECK(s.target == 4890);

  // In layers, what can't be used doesn't get in the way, unless it blocks.
  auto stack = [](bool block) {
    Node cover = col({text("cover", {})}).height(100).width(100);
    if (block) cover = std::move(cover).block();
    return layers({col({}).height(100).width(100).id("below"), std::move(cover)});
  };
  Node open = stack(false), blocked = stack(true);
  layout(open, f, 100);
  layout(blocked, f, 100);
  CHECK(path(open, 50, 50).back()->id_ == "below" && path(blocked, 50, 50).back()->id_ != "below");
}

static void held_key_tests() {
  InputParser p;
  std::vector<Event> e;
  p.feed("\x1b[119;1:1;119u\x1b[119;1:3u\x1b[119;2;87u\x1b[97;;97u\x1b[1;1:3A\x1b[5;1:3~\x1b[57441;2u\x1b[0;;26085:26412u\x1b[O\x1b[I\x1b[122;5:3u", e);
  CHECK(e.size() == 10);
  if (e.size() != 10) return;
  CHECK(e[0].is('w') && e[0].code == 'w');
  CHECK(e[1].release && e[1].code == 'w' && !e[1].is('w'));
  CHECK(e[2].text == "W" && e[2].code == 'w' && e[3].is('a'));
  CHECK(e[4].release && e[4].key == Key::Up && e[5].release && e[5].key == Key::PageUp);
  CHECK(e[6].text == "日本");
  CHECK(e[7].type == Event::Type::Focus && !e[7].focused && e[8].focused);
  CHECK(e[9].release && !e[9].is_ctrl('z'));
  Editor ed;
  ed.set("x");
  Event up = key(Key::Backspace);
  up.release = true;
  CHECK(!ed.handle(up) && ed.text() == "x");
}

static void ui_tests() {
  {
    int count = 0, seen = 0;
    Tester t([&](Ui& ui) {
      if (ui.pressed('x')) ++seen;
      return col({text("count " + std::to_string(count), ui.theme.fg), button(ui, "Add", [&] { ++count; })});
    });
    CHECK(t.idle() && t.shows("count 0"));
    CHECK(t.click("Add") && t.shows("count 1"));
    t.press(Key::Enter);  // it has the focus
    CHECK(count == 2);
    t.type("xyx");
    CHECK(seen == 2);  // each press once, however many times the view runs
    CHECK(!t.click("Nope"));
    Event c = chr("c", true);
    t.send(c);
    CHECK(t.finished() && t.app().code() == 130);
  }
  {  // a text field gets its keys first
    std::string value, sent;
    int q = 0;
    Tester t([&](Ui& ui) {
      if (ui.pressed('q')) ++q;
      return col({input(ui, "a", value, {"", [&](const std::string& s) { sent = s, value.clear(); }}), button(ui, "Other", [] {})});
    });
    t.type("qé日");
    CHECK(value == "qé日" && q == 0);
    t.press(Key::Left);
    t.press(Key::Backspace);
    CHECK(value == "q日");
    Event paste;
    paste.type = Event::Type::Paste;
    paste.text = "1\r2";
    t.send(paste);
    t.type("!");
    CHECK(value == "q1 2!日");
    t.press(Key::Enter);
    CHECK(sent == "q1 2!日" && value.empty());
    t.press(Key::Up);
    CHECK(value == sent);
    t.press(Key::Tab);
    t.type("q");
    CHECK(q == 1 && value == sent);
  }
  {  // a dialog takes the focus and blocks what's behind it, and gives them back
    bool open = false;
    int behind = 0;
    Tester t([&](Ui& ui) {
      Node page = col({button(ui, "Behind", [&] { ++behind; }), button(ui, "Open", [&] { open = true; })});
      if (!open) return page;
      return layers({std::move(page), modal(ui, button(ui, "Close", [&] { open = false; }))});
    });
    t.click("Open");
    CHECK(open && t.ui().focused("button:Close"));
    t.click("Behind");
    t.press(Key::Tab);
    CHECK(behind == 0);
    t.press(Key::Enter);
    CHECK(!open);
    t.click("Behind");
    CHECK(behind == 1);
  }
  {  // a million rows, of which only a few are made
    size_t at = 0, made = 0, opened = 0;
    const size_t count = 1000000;
    Tester t([&](Ui& ui) {
      return list(ui, "l", count, at, [&](size_t i, bool) { ++made; return text("row " + std::to_string(i), ui.theme.fg); },
                  {0, [&](size_t i) { opened = i; }});
    });
    made = 0;
    t.idle();
    CHECK(made > 5 && made < 60);
    t.press(Key::End);
    t.play(2);
    CHECK(at == count - 1 && t.shows("row 999999") && !t.shows("row 5\n"));
    t.press(Key::Enter);
    CHECK(opened == count - 1);
    CHECK(t.click("row 999990") && at == 999990);
    t.click("row 999990");
    CHECK(opened == 999990);
    t.press(Key::Home);
    t.play(2);
    CHECK(at == 0 && t.shows("row 0"));
    t.mouse(Event::Mouse::WheelDown, 50, 50);
    t.play(1);
    CHECK(t.ui().scroll("list:l").y > 0 && at == 0 && t.idle());
  }
  {  // the list gets shorter before a click on a row that was there
    std::vector<int> items(50, 1);
    size_t at = 49;
    Tester t([&](Ui& ui) { return list(ui, "l", items.size(), at, [&](size_t i, bool) { return text(std::to_string(items[i]), ui.theme.fg); }); });
    t.press(Key::End);
    t.play(1);
    items.resize(2);
    t.press(Key::Down);
    CHECK(at < 2);
    items.clear();
    for (Key k : {Key::Down, Key::End, Key::PageUp, Key::Enter}) t.press(k);
    CHECK(t.idle());
  }
  {
    size_t at = 0;
    int sorted = -1;
    Tester t([&](Ui& ui) {
      return table(ui, "t", {{"Name"}, {"Size", 8, true}}, 3, at, [](size_t r, size_t c) -> Cell { return c ? Cell(std::to_string(r * 10)) : Cell("n"); },
                   {1, true, [&](size_t c) { sorted = static_cast<int>(c); }, {}});
    });
    CHECK(t.shows("Name") && t.shows("Size ↓") && t.shows("20"));
    t.click("Size");
    CHECK(sorted == 1);
  }
  {
    bool on = false;
    float v = 0;
    size_t tab = 0;
    Tester t([&](Ui& ui) { return col({toggle(ui, "Switch", on), slider(ui, "s", v, 0, 10), tabs(ui, "t", {"One", "Two"}, tab)}); });
    t.click("Switch");
    CHECK(on && !t.idle());  // the switch is moving
    t.play(1);
    CHECK(t.idle());
    t.press(Key::Tab);
    t.press(Key::Right);
    CHECK(v == 0.5f);
    const Rect r = t.app().tree().children[1].rect;
    t.mouse(Event::Mouse::Press, r.x + r.w / 2, r.y + 2);
    CHECK(std::fabs(v - 5) < 0.2f);
    t.mouse(Event::Mouse::Drag, 1e5f, -500);  // it keeps the drag outside
    CHECK(v == 10);
    t.mouse(Event::Mouse::Release, 1e5f, -500);
    t.mouse(Event::Mouse::Drag, 0, r.y);
    CHECK(v == 10);
    t.click("Two");
    CHECK(tab == 1);
  }
  {  // animation ends where it should, however many times the view runs
    float to = 0, got = 0;
    Tester t([&](Ui& ui) {
      got = ui.animate("a", to);
      ui.animate("a", to);
      return text("", ui.theme.fg);
    });
    CHECK(got == 0 && t.idle());
    to = 100;
    t.idle();
    t.play(0.1);
    CHECK(got > 10 && got < 95);
    t.play(2);
    CHECK(got == 100 && t.idle());
    to = NAN;
    t.idle();
    to = 5;
    t.idle();
    t.play(1);
    CHECK(got == 5 && t.idle());
  }
  {  // held keys
    bool w = false;
    Tester t([&](Ui& ui) { w = ui.down('w'); return text("", ui.theme.fg); });
    t.ui().held_keys = true;
    t.type("w");
    t.play(1);
    CHECK(w);
    Event up = chr("w");
    up.code = 'w';
    up.release = true;
    t.send(up);
    CHECK(!w);
    t.type("w");
    Event away;
    away.type = Event::Type::Focus;
    away.focused = false;
    t.send(away);
    CHECK(!w);
    t.ui().held_keys = false;  // without releases, it ends by itself
    t.type("w");
    CHECK(w);
    t.play(0.3);
    CHECK(!w);
  }
  {  // charts with nothing, one value, gaps, and too many values
    std::vector<std::vector<float>> all = {{}, {1}, {NAN}, {1, NAN, 2, INFINITY, 3}, {5, 5, 5}, {-1e30f, 1e30f}, std::vector<float>(100000, 2)};
    for (auto& v : all)
      for (TermSize size : {TermSize{1, 1, 4, 8}, TermSize{40, 12, 8, 16}}) {
        Tester t([&](Ui& ui) {
          return col({line_chart(ui, v).grow(), bar_chart(ui, v).grow(), dot_chart(ui, v).grow(), ring_chart(ui, v.empty() ? NAN : v[0], "x", 40),
                      dot_meter(ui, v.empty() ? NAN : v[0]), dot_matrix(3, 3, [](int, int) { return rgb(0xffffff); }).grow()});
        }, size);
        CHECK(t.idle());
      }
  }
  {  // things posted from other threads
    int got = 0;
    Tester t([&](Ui& ui) { return text(std::to_string(got), ui.theme.fg); });
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back([&] { for (int k = 0; k < 100; ++k) t.ui().post([&] { ++got; }); });
    for (auto& th : threads) th.join();
    t.idle();
    CHECK(got == 400 && t.shows("400"));
  }
}

static void logo_tests() {
  auto at = [](float x, float y) { return logo::at((x - 43) / 258, (y - 136) / 258); };  // in the original's pixels
  struct { float x, y; } ink[] = {{245, 195}, {60, 290}, {160, 305}, {170, 264}, {190, 370}, {425, 335}, {460, 150}, {280, 345}};
  float before = -1;
  for (auto p : ink) {  // in the order they're written
    CHECK(at(p.x, p.y).distance < 0);
    CHECK(at(p.x, p.y).written > before);
    before = at(p.x, p.y).written;
  }
  for (auto p : {std::pair{180.f, 235.f}, {120.f, 285.f}, {290.f, 190.f}, {420.f, 260.f}, {100.f, 160.f}, {340.f, 330.f}})
    CHECK(at(p.first, p.second).distance > 0);
  CHECK(at(360, 250).written < at(400, 310).written);  // the crossing appears with the X's first stroke
  // It fills its box, and stays inside it.
  Canvas c(200, 120);
  c.clear(rgb(0));
  logo::draw(c, 10, 10, 100, rgb(0xffffff));
  int x0 = 999, x1 = -1, y0 = 999, y1 = -1;
  for (int y = 0; y < 120; ++y)
    for (int x = 0; x < 200; ++x)
      if (c.row(y)[x * 4] > 40) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
  CHECK(std::abs(x0 - 10) <= 1 && std::abs(x1 - 177) <= 1 && std::abs(y0 - 10) <= 1 && std::abs(y1 - 109) <= 1);
}

static void input_tests() {
  const std::string all =
      "a€\x1b[A\x1b[1;5C\x1bOH\x1b[<0;12;34M\x1b[<64;1;2M\x1b[200~x\x1b[31m\ry\x1b[201~\x1b[99;5u\x1b[13;2u\x1b"
      "b\x1b_Gi=31;OK\x1b\\\x1b]11;rgb:00/00/00\x07\x1b[?62;4c\r";
  for (size_t step : {size_t{1}, size_t{2}, size_t{3}, size_t{7}, all.size()}) {  // however the bytes are split
    InputParser p;
    std::vector<Event> e;
    for (size_t i = 0; i < all.size(); i += step) p.feed(std::string_view(all).substr(i, step), e);
    CHECK(e.size() == 15);
    if (e.size() != 15) continue;
    CHECK(e[0].is('a') && e[1].text == "€" && e[2].key == Key::Up);
    CHECK(e[3].key == Key::Right && e[3].ctrl && e[4].key == Key::Home);
    CHECK(e[5].mouse == Event::Mouse::Press && e[5].x == 12 && e[5].y == 34);
    CHECK(e[6].mouse == Event::Mouse::WheelUp);
    CHECK(e[7].type == Event::Type::Paste && e[7].text == "x\x1b[31m\ry");
    CHECK(e[8].is_ctrl('c') && e[9].key == Key::Enter && e[9].shift && e[10].is('b') && e[10].alt);
    CHECK(e[11].text == "_Gi=31;OK" && e[12].type == Event::Type::Reply && e[13].text == "[?62;4c");
    CHECK(e[14].key == Key::Enter && !e[14].shift);
  }
  InputParser p;
  std::vector<Event> e;
  p.feed("\x1b", e);
  CHECK(e.empty() && p.waiting());
  p.flush(e);
  CHECK(e.size() == 1 && e[0].key == Key::Escape && !p.waiting());
  // Garbage never gets it stuck.
  uint32_t r = 1;
  for (int i = 0; i < 200000; ++i) {
    r = r * 1664525 + 1013904223;
    p.feed(std::string(1, static_cast<char>((r >> 24) % 3 ? r >> 16 : 0x1B)), e);
    if (i % 50 == 0) p.flush(e), e.clear();
  }
}

static void editor_tests() {
  Editor e;
  for (const char* s : {"h", "é", "👩‍💻"}) e.handle(chr(s));
  e.handle(key(Key::Backspace));
  CHECK(e.text() == "hé");
  e.handle(key(Key::Left));
  e.handle(key(Key::Delete));
  CHECK(e.text() == "h");
  CHECK(!e.handle(key(Key::Enter)));
  Event paste;
  paste.type = Event::Type::Paste;
  paste.text = " one\r\ntwo\rthree\x1b[0m";
  e.set("");
  e.handle(paste);
  CHECK(e.text() == " one\ntwo\nthree<U+001B>[0m");
  e.set("ab\ncd");
  e.handle(key(Key::Up));
  CHECK(e.cursor() == 2);
  e.handle(chr("a", true));
  CHECK(e.cursor() == 0);
  e.set("first");
  e.take();
  e.set("second");
  e.take();
  e.set("draft");
  e.handle(key(Key::Up));
  e.handle(key(Key::Up));
  CHECK(e.text() == "first");
  CHECK(!e.history(-1));
  e.handle(key(Key::Down));
  e.handle(key(Key::Down));
  CHECK(e.text() == "draft");
  CHECK(!e.history(1));
  Editor::Place at;
  e.set("abcd");
  CHECK(e.lines(4, &at).size() == 2 && at.line == 1 && at.col == 0);
  e.set("ab\n\nc");
  CHECK(e.lines(9, &at).size() == 3 && at.line == 2 && at.col == 1);
}

// Plays the interface with a clock of its own.
struct Player {
  DemoAgent agent;
  View view;
  Canvas c;
  double now = 0;
  Player() : view(agent, {"~", "", "demo", true, std::nullopt}) {
    TermSize s{90, 30, 8, 16};
    view.resize(s, std::nullopt);
    c.resize(s.width(), s.height());
    play(3);
  }
  void play(double s) { for (double end = now + s; now < end;) view.frame(c, now += 1 / 60.0); }
  void type(const std::string& s) {
    for (size_t i = 0; i < s.size();) view.event(chr(std::string(next_cluster(s, i).bytes)), now);
  }
  void press(Key k) { view.event(key(k), now); }
  void say(const std::string& s) { type(s); press(Key::Enter); }
  bool until_approval() {
    for (int i = 0; i < 2000 && !view.approving(); ++i) play(1 / 60.0);
    return view.approving();
  }
  bool until_done() {
    for (int i = 0; i < 4000 && view.running(); ++i) play(1 / 60.0);
    return !view.running();
  }
  bool shows(const std::string& s) { return view.transcript().find(s) != std::string::npos; }
};

static void view_tests() {
  {
    Player p;
    CHECK(p.view.frame(p.c, p.now + 1) < 0);  // nothing to draw while idle
    p.say("hello");
    CHECK(p.until_approval());
    CHECK(p.shows("read src/acp_client.cpp, src/acp.hpp"));
    p.say("y");  // typed before anyone could have read the question
    CHECK(p.view.approving() && p.view.input().empty());
    p.play(1);
    CHECK(p.view.frame(p.c, p.now + 1) < 0);  // or while waiting for an answer
    p.press(Key::Enter);
    p.say("  ");
    CHECK(p.view.approving());
    Event paste;
    paste.type = Event::Type::Paste;
    paste.text = "y\r";
    for (int i = 0; i < 5; ++i) p.press(Key::Backspace);
    p.view.event(paste, p.now);
    CHECK(p.view.approving());  // pasting doesn't press Enter
    p.press(Key::Backspace);
    p.press(Key::Enter);
    CHECK(!p.view.approving());
    CHECK(p.until_done());
    CHECK(p.shows("no file was changed"));
    CHECK(p.view.frame(p.c, p.now + 5) < 0);
  }
  {
    Player p;  // a draft isn't an answer, isn't sent, and comes back
    p.say("hello");
    p.play(1);
    p.type("yes, and then");
    CHECK(p.until_approval());
    CHECK(p.view.input().empty());
    p.play(1);
    p.say("use a switch instead");
    CHECK(p.view.input() == "yes, and then");
    CHECK(p.until_done());
    CHECK(p.shows("› use a switch instead") || p.shows("use a switch instead"));
    CHECK(p.shows("I won't make that edit"));
    CHECK(!p.shows("yes, and then"));
  }
  {
    Player p;  // a follow-up waits its turn, or comes back after a stop
    p.say("first");
    p.play(1);
    p.say("second");
    CHECK(!p.shows("second"));
    p.press(Key::Escape);
    CHECK(!p.view.running() && p.view.input() == "second\n" && p.shows("stopped"));
  }
  {
    Player p;
    p.say("hello");
    CHECK(p.until_approval());
    p.press(Key::Escape);  // always works straight away
    CHECK(!p.view.approving() && !p.view.running());
  }
  {
    Player p;  // commands
    p.say("/mode x");
    CHECK(p.shows("Grok has no modes to choose from"));
    p.type("/mod");
    p.press(Key::Enter);
    CHECK(p.view.input() == "/model ");
    p.press(Key::Down);
    p.press(Key::Enter);
    CHECK(p.agent.model() == "grok-4.7-build-fast" && p.view.input().empty());
    p.say("/nope");
    CHECK(p.shows("there's no command called /nope") && !p.view.running());
    p.view.event(chr("c", true), p.now);
    CHECK(!p.view.finished());
    p.view.event(chr("c", true), p.now);
    CHECK(p.view.finished());
  }
  {
    Player p;  // the menu closes, but the text stays
    p.type("/usr/bin/env is missing");
    p.press(Key::Escape);
    CHECK(p.view.input() == "/usr/bin/env is missing");
    p.press(Key::Enter);
    CHECK(p.view.running());
  }
  {
    Player p;  // what is approved is shown in full, with nothing hidden
    const std::string command = "echo " + std::string(300, 'x') + " ‮; rm end";
    p.view.tool_start({"t", "run", command, {}});
    p.view.approve("t", "");
    CHECK(p.shows("<U+202E>; rm end"));
    p.play(1);
    p.say("a");  // not offered, so it isn't an approval
    CHECK(!p.view.approving() && p.agent.model() == "grok-4.7");
  }
  {
    Player p;  // drag to copy
    p.say("copy me");
    p.play(0.2);
    Event m;
    m.type = Event::Type::Mouse;
    m.mouse = Event::Mouse::Press;
    m.x = 0;
    bool found = false;
    for (int y = 20; y < 120 && !found; y += 4) {
      m.mouse = Event::Mouse::Press, m.x = 30, m.y = static_cast<float>(y);
      p.view.event(m, p.now);
      m.mouse = Event::Mouse::Drag, m.x = 600;
      p.view.event(m, p.now);
      m.mouse = Event::Mouse::Release;
      p.view.event(m, p.now);
      found = p.view.copied().find("copy me") != std::string::npos;
    }
    CHECK(found);
  }
}

static void text_area_tests() {
  std::string s;
  int sent = 0;
  auto app = [&](Ui& ui) {
    if (ui.pressed(Key::Enter) && ui.event()->ctrl) ++sent;
    return col({text_area(ui, "a", s, "hint")});
  };
  Tester t(app, {22, 12, 10, 20});  // 22 columns, less 2 for its edges and 1 for the cursor
  t.type("one");
  t.press(Key::Enter);
  t.type("two");
  CHECK(s == "one\ntwo");
  Event send = key(Key::Enter);
  send.ctrl = true;
  t.send(send);
  CHECK(sent == 1 && s == "one\ntwo");
  t.press(Key::Up);
  t.type("X");
  CHECK(s == "oneX\ntwo");

  s = "aaaa bbbb cccc dddd eeee";  // wraps before "eeee", and the new text puts the cursor at the end
  t.idle();
  t.press(Key::Up);  // moves by the lines on the screen, not by newlines
  t.type("|");
  CHECK(s == "aaaa| bbbb cccc dddd eeee");
  s = "aaaa bbbb cccc dddd eeee";
  t.idle();
  t.mouse(Event::Mouse::Press, 10, 10);
  t.type("^");
  CHECK(s == "^aaaa bbbb cccc dddd eeee");
  t.mouse(Event::Mouse::Press, 200, 235);  // below the end
  t.type("$");
  CHECK(s.ends_with("eeee$"));

  // Very long words, wide characters, spaces and tiny sizes.
  for (TermSize size : {TermSize{22, 12, 10, 20}, TermSize{4, 2, 10, 20}, TermSize{1, 1, 10, 20}}) {
    s = std::string(90, 'w') + " 日本語日本語日本語日本語" + std::string(60, ' ') + "\n\n👩‍💻";
    Tester small(app, size);
    for (int i = 0; i < 40; ++i) small.press(i < 20 ? Key::Up : Key::Down);
    small.mouse(Event::Mouse::Press, 5, 5);
    small.type("é");
    size_t i = 0;
    while (i < s.size()) CHECK(decode(s, i) != 0xFFFD);  // the cursor is never inside a character
  }
}

int main() {
  text_tests();
  text_area_tests();
  layout_tests();
  canvas_tests();
  drawing_tests();
  node_tests();
  held_key_tests();
  ui_tests();
  logo_tests();
  input_tests();
  editor_tests();
  view_tests();
  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
