// Drawing mode, both ends at once: the window's side (host/direct.cpp) and the program's side
// (the library's DirectLink), over a real socket and real shared surfaces, with no window.
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "tuitron/canvas.hpp"
#include "tuitron/direct.hpp"
#include "tuitron/wire.hpp"
#include "direct.hpp"

using namespace tuihost;
using tuitron::wire::Value;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static void wire_tests() {
  using namespace tuitron::wire;
  Value v;
  CHECK(parse(R"({"t":"key","mods":["shift","ctrl"],"x":12.5,"ok":true,"n":null,"s":"a\"b\\c\né😀"})", v));
  CHECK(v.type() == "key");
  CHECK(v.has("mods", "ctrl") && !v.has("mods", "alt"));
  CHECK(v.num("x") == 12.5 && v.flag("ok"));
  CHECK(v.str("s") == "a\"b\\c\n\xc3\xa9\xf0\x9f\x98\x80");
  Value back;
  CHECK(parse(dump(v), back) && back.str("s") == v.str("s") && back.num("x") == 12.5);
  CHECK(dump(Value::message("x").set("n", 3).set("c", std::string("\x01"))) == R"({"t":"x","n":3,"c":"\u0001"})");
  for (const char* bad : {"", "{", R"({"t":})", R"({"t":"x"} extra)", "[1,]", R"({"a" 1})", R"("\x")", "tru"}) CHECK(!parse(bad, v));
  std::string deep(100, '[');
  CHECK(!parse(deep + std::string(100, ']'), v));  // too deep to be one of ours

  Lines lines(16);
  std::string line;
  lines.feed("ab\ncd", 5);
  CHECK(lines.next(line) && line == "ab");
  CHECK(!lines.next(line));
  lines.feed("e\n", 2);
  CHECK(lines.next(line) && line == "cde");
  lines.feed("0123456789012345678901234", 25);  // past the limit: dropped, up to its end
  CHECK(!lines.next(line));
  lines.feed("6789\nok\n", 8);
  CHECK(lines.next(line) && line == "ok");
}

// Pumps the window's side until `done`, or a second passes.
template <class F>
static bool pump_until(Direct& d, std::vector<Value>& got, F done) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (std::chrono::steady_clock::now() < until) {
    bool changed = false;
    for (auto& m : d.pump(changed)) got.push_back(std::move(m));
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return false;
}

// A program that keeps its terminal and only uses the native API.
static void native_tests() {
  Direct d([] {});
  d.set_features({"menu", "badge"});
  const int program = dup(d.child_fd());
  d.started();
  std::vector<Value> got;
  auto say = [&](const char* line) { CHECK(::write(program, line, std::strlen(line)) == static_cast<ssize_t>(std::strlen(line))); };
  say("{\"t\":\"badge\",\"text\":\"early\"}\n{\"t\":\"hello\",\"version\":1,\"draw\":false}\n{\"t\":\"badge\",\"text\":\"3\"}\n");
  CHECK(pump_until(d, got, [&] { return !got.empty(); }));
  CHECK(d.connected() && !d.active());
  CHECK(got.size() == 1 && got[0].str("text") == "3");  // nothing counts before hello
  char buf[512];
  const ssize_t n = ::read(program, buf, sizeof buf);
  Value hello;
  CHECK(n > 0 && tuitron::wire::parse(std::string(buf, static_cast<size_t>(n)), hello) && hello.has("features", "menu") && !hello.has("features", "dialog"));
  say("{\"t\":\"end\"}\n");
  CHECK(pump_until(d, got, [&] { return !d.connected(); }));
  say("{\"t\":\"hello\",\"version\":1,\"draw\":false}\n");
  CHECK(pump_until(d, got, [&] { return d.connected(); }));
  ::close(program);
  CHECK(pump_until(d, got, [&] { return !d.connected(); }));
}

static void link_tests() {
  Direct d([] {});
  CHECK(d.channel() == "3" && d.child_fd() >= 0);
  const int program_fd = dup(d.child_fd());
  d.started();

  Direct::Metrics m;
  m.width = 160, m.height = 64, m.cell_w = 8, m.cell_h = 16, m.scale = 2, m.background = "102030";
  d.resize(m);  // before the program says hello: remembered, nothing sent

  std::unique_ptr<tuitron::DirectLink> link;
  std::thread program([&] { link = tuitron::DirectLink::connect_fd(program_fd, 2000); });
  std::vector<Value> got;
  CHECK(pump_until(d, got, [&] { return d.active(); }));
  d.resize(m);
  program.join();
  CHECK(link != nullptr);
  if (!link) return;
  CHECK(link->surface().width == 160 && link->surface().height == 64 && link->surface().cell_h == 16);
  CHECK(link->surface().background && link->surface().background->r == 0x10 && link->surface().background->b == 0x30);
  CHECK(d.surface().generation == link->surface().generation);

  // A whole frame, then one small change: only that part is told.
  tuitron::Canvas c(160, 64);
  c.clear(tuitron::rgb(0x336699));
  CHECK(link->present(c));
  got.clear();
  CHECK(pump_until(d, got, [&] { return !got.empty(); }));
  CHECK(got.size() == 1 && got[0].type() == "present");
  auto rects = d.rects(got[0]);
  CHECK(rects.size() == 1 && rects[0].w == 160 && rects[0].h == 64);
  CHECK(d.surface().pixels[0] == 0x33 && d.surface().pixels[2] == 0x99 && d.surface().pixels[3] == 255);

  c.rect({20, 10, 4, 3}, tuitron::rgb(0xff0000));
  CHECK(link->present(c));  // the window hasn't taken the first yet: this one waits
  CHECK(link->frames() == 1);
  d.presented(got[0]);
  std::vector<tuitron::Event> events;
  for (int i = 0; i < 100 && link->frames() == 1; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(link->read(events, false));
    CHECK(link->flush(c));
  }
  CHECK(link->frames() == 2);
  got.clear();
  CHECK(pump_until(d, got, [&] { return !got.empty(); }));
  rects = got.empty() ? std::vector<Direct::Rect>{} : d.rects(got[0]);
  CHECK(rects.size() == 1 && rects[0].x == 20 && rects[0].y == 10 && rects[0].w == 4 && rects[0].h == 3);
  const size_t at = 11 * static_cast<size_t>(d.surface().stride) + 21 * 4;
  CHECK(d.surface().pixels[at] == 0xff && d.surface().pixels[at + 1] == 0);
  d.presented(got[0]);
  for (int i = 0; i < 50; ++i) link->read(events, false), std::this_thread::sleep_for(std::chrono::milliseconds(1));
  CHECK(link->present(c) && link->unchanged() == 1);  // nothing new: nothing sent

  // Input becomes the library's events.
  events.clear();
  d.send(Value::message("key").set("action", "press").set("key", "Char").set("char", "a").set("text", "A").set("mods", Value::array({"shift"})));
  d.send(Value::message("key").set("action", "press").set("key", "Char").set("char", "c").set("text", "").set("mods", Value::array({"ctrl"})));
  d.send(Value::message("key").set("action", "release").set("key", "Char").set("char", "a").set("text", "").set("mods", Value::array()));
  d.send(Value::message("key").set("action", "press").set("key", "Char").set("char", "q").set("text", "q").set("mods", Value::array({"super"})));
  d.send(Value::message("key").set("action", "repeat").set("key", "Left").set("text", "").set("mods", Value::array()));
  d.send(Value::message("text").set("text", "日本"));
  d.send(Value::message("paste").set("text", "two\nlines"));
  d.send(Value::message("mouse").set("action", "move").set("button", 0).set("x", 5.5).set("y", 7).set("mods", Value::array()));
  d.send(Value::message("wheel").set("dx", 0).set("dy", -1).set("x", 1).set("y", 2).set("mods", Value::array()));
  d.send(Value::message("unknown-later-type").set("x", 1));
  for (int i = 0; i < 100 && events.size() < 8; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(link->read(events, false));
  }
  using tuitron::Event;
  using tuitron::Key;
  CHECK(events.size() == 8);
  if (events.size() == 8) {
    CHECK(events[0].key == Key::Char && events[0].text == "A" && events[0].shift && events[0].code == U'a');
    CHECK(events[1].is_ctrl('c'));  // the key, not what it typed, as a terminal sends it
    CHECK(events[2].key == Key::Left && !events[2].release);  // the release went: no held keys asked for, and Cmd-Q is the window's
    CHECK(events[3].text == "日" && events[4].text == "本");
    CHECK(events[5].type == Event::Type::Paste && events[5].text == "two\nlines");
    CHECK(events[6].type == Event::Type::Mouse && events[6].mouse == Event::Mouse::Drag && events[6].x == 5.5f && events[6].y == 7);
    CHECK(events[7].mouse == Event::Mouse::WheelDown);
  }

  // A zoom: a new surface, a Resize, and presents for the old one are ignored, but answered.
  const Value old_present = Value::message("present").set("generation", d.surface().generation).set("rects", Value::array({Value::array({0, 0, 10, 10})}));
  m.cell_w = 10, m.cell_h = 20, m.width = 200, m.height = 80;
  d.resize(m);
  CHECK(d.rects(old_present).empty());
  events.clear();
  for (int i = 0; i < 100 && events.empty(); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(link->read(events, false));
  }
  CHECK(events.size() == 1 && events[0].type == Event::Type::Resize);
  CHECK(link->surface().width == 200 && link->surface().cell_w == 10 && link->surface().generation == d.surface().generation);
  // Rectangles outside the surface are clipped.
  const Value wild = Value::message("present").set("generation", d.surface().generation).set("rects", Value::array({Value::array({190, -5, 50, 10}), Value::array({300, 0, 5, 5})}));
  rects = d.rects(wild);
  CHECK(rects.size() == 1 && rects[0].x == 190 && rects[0].y == 0 && rects[0].w == 10 && rects[0].h == 5);

  // Asking the window.
  link->copy("copied");
  link->title("My app");
  link->caret(40, 20);
  link->caret(40, 20);  // unchanged: not sent again
  got.clear();
  CHECK(pump_until(d, got, [&] { return got.size() >= 3; }));
  CHECK(got.size() == 3 && got[0].type() == "copy" && got[0].str("text") == "copied" && got[1].str("text") == "My app" && got[2].num("h") == 20);

  // A shell that started the program keeps its own copy of the socket: the program says end, the
  // terminal comes back, and the next program on the same socket starts over with a new surface.
  const int shell_fd = dup(program_fd);
  const uint64_t before = d.surface().generation;
  link.reset();
  bool ended = false;
  CHECK(pump_until(d, got, [&] { return !d.active(); }));
  std::thread second([&] { link = tuitron::DirectLink::connect_fd(dup(shell_fd), 2000); });
  CHECK(pump_until(d, got, [&] { return d.active(); }));
  d.resize(m);
  second.join();
  CHECK(link != nullptr && d.surface().generation > before);
  if (link) CHECK(link->surface().generation == d.surface().generation && link->surface().width == 200);
  ::close(shell_fd);

  // The program going away ends drawing mode.
  link.reset();
  ended = false;
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (!ended && std::chrono::steady_clock::now() < until) {
    bool changed = false;
    d.pump(changed);
    ended = changed && !d.active();
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(ended);
}

// A program that never says hello changes nothing, and a window that never answers lets the
// program fall back to its terminal.
static void silent_tests() {
  Direct d([] {});
  const int program_fd = dup(d.child_fd());
  d.started();
  ::close(program_fd);
  std::vector<Value> got;
  bool changed = false;
  CHECK(!pump_until(d, got, [&] { return d.active(); }) && !changed);

  int fds[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(tuitron::DirectLink::connect_fd(fds[0], 100) == nullptr);
  CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500));
  ::close(fds[1]);
}

int main() {
  wire_tests();
  native_tests();
  link_tests();
  silent_tests();
  if (failures) std::printf("%d failed\n", failures);
  else std::printf("ok\n");
  return failures ? 1 : 0;
}
