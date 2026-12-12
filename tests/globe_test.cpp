// Tests for Living Earth. `globe_test feed ...` is for globe_feed_test.py.
#include <chrono>
#include <cstdio>
#include <iostream>

#define main globe_main
#include "../examples/globe/main.cpp"
#undef main

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static bool near(double a, double b, double by) { return std::fabs(a - b) <= by; }

static void earth_tests() {
  struct { const char* name; double latitude, longitude; bool land; } places[] = {
      {"Paris", 48.85, 2.35, true}, {"Delhi", 28.6, 77.2, true}, {"Denver", 39.7, -105, true}, {"Manaus", -3.1, -60, true},
      {"Alice Springs", -23.7, 133.9, true}, {"Hawaii", 19.6, -155.5, true}, {"Iceland", 64.9, -18.5, true},
      {"New Zealand", -43.9, 170.6, true}, {"South Pole", -90, 0, true}, {"Chukotka", 66.5, -178, true},
      {"the map's left edge, on land", 67.2, -179.9, true}, {"the same place, the long way round", 67.2, 180.1, true},
      {"the first degree of Antarctica's row", -85, -179.9, true},
      {"Atlantic", 30, -40, false}, {"Pacific", 0, -140, false}, {"Caspian Sea", 41.5, 50.7, false},
      {"Mediterranean", 35, 18, false}, {"North Pole", 90, 0, false}, {"Null Island", 0, 0, false}, {"not a place", NAN, 5, false}};
  for (auto& p : places)
    if (globe::is_land(p.latitude, p.longitude) != p.land) ++failures, std::printf("wrong: %s\n", p.name);
  size_t land = 0;
  const auto spots = globe::spots(1.5);
  for (auto& s : spots) land += s.land;
  CHECK(near(static_cast<double>(land) / static_cast<double>(spots.size()), 0.29, 0.01));
  CHECK(near(static_cast<double>(spots.size()), 41253 / 2.25, 300));  // evenly spaced

  // Known positions of the sun: equinox, solstices, and the equation of time.
  struct { double time, latitude, longitude; } suns[] = {
      {1742461260, 0, 0},       // 2025-03-20 09:01 UTC, the equinox. Only its latitude is checked
      {1750473720, 23.44, 0},   // 2025-06-21 02:42
      {1766329380, -23.44, 0},  // 2025-12-21 15:03
      {946728000, -23.03, 0.8}, // 2000-01-01 12:00, when the sun is about 3 minutes late
      {1730635200, -15.2, -4.1}};  // 2024-11-03 12:00, when it's at its earliest, by 16 minutes
  for (int i = 0; i < 5; ++i) {
    const Place p = globe::sun_overhead(suns[i].time);
    CHECK(near(p.latitude, suns[i].latitude, 0.15));
    if (i >= 3) CHECK(near(p.longitude, suns[i].longitude, 0.2));
  }
  const double noon = 1764590400;  // 2025-12-01 12:00: each hour, it moves 15 degrees to the west
  CHECK(near(globe::turn(globe::sun_overhead(noon).longitude, globe::sun_overhead(noon + 3600).longitude), -15, 0.05));

  const Camera camera(40, -100);
  const Vec here = camera.see(globe::direction(40, -100));
  CHECK(near(here.x, 0, 1e-5) && near(here.y, 0, 1e-5) && near(here.z, 1, 1e-5));
  CHECK(camera.see(globe::direction(40, -80)).x > 0.1f);  // east is to the right
  CHECK(camera.see(globe::direction(60, -100)).y > 0.1f);  // north is up
  CHECK(camera.see(globe::direction(-40, 80)).z < -0.99f);
  for (double latitude : {-60.0, 0.0, 35.0, 70.0})
    for (double longitude : {-150.0, -100.0, -60.0}) {
      const Vec v = camera.see(globe::direction(latitude, longitude));
      Place back;
      if (v.z > 0.1f) CHECK(camera.locate(v.x, v.y, back) && near(back.latitude, latitude, 0.1) && near(back.longitude, longitude, 0.1));
    }
  Place off;
  CHECK(!camera.locate(0.9f, 0.9f, off) && !camera.locate(NAN, 0, off));
  CHECK(globe::turn(170, -170) == 20 && globe::turn(-170, 170) == -20 && globe::turn(0, 180) == 180 && globe::turn(0, 720) == 0);
}

static std::vector<Quake> read(const std::string& csv, const std::string& want = "") {
  std::vector<Quake> out;
  const std::string error = globe::read_csv(csv, out);
  if (error != want) ++failures, std::printf("got \"%s\", not \"%s\"\n", error.c_str(), want.c_str());
  return out;
}

// These earthquakes are made up.
static const char* const kHead = "time,latitude,longitude,depth,mag,id,place,type,status\n";

static void csv_tests() {
  auto q = read(std::string(kHead) + "2025-12-01T12:00:00.000Z,10.5,-20.25,7.5,4.6,a,\"1 km N of Test, \"\"Town\"\"\",earthquake,reviewed\r\n"
                                     "2025-12-01T13:00:00.500Z,-1,2,,,b,,earthquake,automatic\n");
  CHECK(q.size() == 2);
  if (q.size() == 2) {
    CHECK(q[0].id == "b" && q[0].time == 1764594000.5 && std::isnan(q[0].depth) && std::isnan(q[0].magnitude) && q[0].place == "Unknown place");
    CHECK(q[1].place == "1 km N of Test, \"Town\"" && q[1].latitude == 10.5 && q[1].longitude == -20.25 && q[1].magnitude == 4.6 &&
          q[1].depth == 7.5 && q[1].reviewed && !q[0].reviewed);
  }
  // Any order of columns, and other ones in between.
  q = read("\xEF\xBB\xBFid,extra,status,type,mag,depth,place,longitude,latitude,time\nx,?,automatic,earthquake,-0.4,-1.2,P,5,6,2025-01-01T00:00:00.000Z");
  CHECK(q.size() == 1 && q[0].latitude == 6 && q[0].longitude == 5 && q[0].magnitude == -0.4 && q[0].time == 1735689600);
  // Other kinds of event, deleted ones, repeats, and rows that make no sense.
  q = read(std::string(kHead) + "2025-12-01T12:00:00.000Z,1,1,1,1,a,P,quarry blast,reviewed\n2025-12-01T12:00:00.000Z,1,1,1,1,b,P,earthquake,deleted\n"
                                "2025-12-01T12:00:00.000Z,1,1,1,1,c,P,earthquake,reviewed\n2025-12-01T12:00:00.000Z,1,1,1,1,c,P,earthquake,reviewed\n"
                                "2025-12-01T12:00:00.000Z,91,1,1,1,d,P,earthquake,reviewed\n2025-12-01T12:00:00.000Z,1,nan,1,1,e,P,earthquake,reviewed\n"
                                "yesterday,1,1,1,1,f,P,earthquake,reviewed\n2025-13-01T12:00:00.000Z,1,1,1,1,g,P,earthquake,reviewed\n"
                                "2025-12-01T12:00:00.000Z,1x,1,1,1,h,P,earthquake,reviewed\n2025-12-01T12:00:00.000Z,1,1,1,1,,P,earthquake,reviewed\n\nshort,row\n"
                                "2025-12-01T12:00:00.000Z,1,1,1,1e300,i,P,earthquake,reviewed\n");
  CHECK(q.size() == 2 && q[0].id == "c" && q[1].id == "i" && std::isnan(q[1].magnitude));
  // Names can't hide anything or add lines.
  q = read(std::string(kHead) + "2025-12-01T12:00:00.000Z,1,1,1,1,a,\"A\x1b[31m\nB‮\",earthquake,reviewed\n");
  CHECK(q.size() == 1 && q[0].place == "A<U+001B>[31m B<U+202E>");
  CHECK(read(kHead).empty());  // a quiet day isn't an error
  CHECK(read(std::string(kHead) + "2025-12-01T12:00:00.000Z,1,1,1,1,a,P,explosion,reviewed\n").empty());
  read("", "it isn't in the expected format (no \"time\" column)");
  read("<html>Sorry</html>", "it isn't in the expected format (no \"time\" column)");
  read(std::string(kHead) + "a,b,c\n", "none of its rows could be read");
  std::vector<Quake> kept(3);  // a bad answer doesn't replace what's there
  CHECK(!globe::read_csv("nope", kept).empty() && kept.size() == 3);
  // It copes with anything, including a row that's cut off anywhere.
  const std::string whole = std::string(kHead) + "2025-12-01T12:00:00.000Z,1,1,1,1,a,\"P, \"\"Q\"\"\",earthquake,reviewed\n";
  std::vector<Quake> any;
  for (size_t i = 0; i <= whole.size(); ++i) globe::read_csv(std::string_view(whole).substr(0, i), any);
  uint32_t r = 1;
  for (int n = 0; n < 2000; ++n) {
    std::string s = whole;
    for (int k = 0; k < 6; ++k) r = r * 1664525 + 1013904223, s[(r >> 8) % s.size()] = static_cast<char>(r >> 24);
    globe::read_csv(s, any);
  }
}

static Quake made_up(const std::string& id, double time, double magnitude, double latitude = 10, double longitude = 20) {
  Quake q;
  q.id = id, q.place = "Place " + id, q.time = time, q.magnitude = magnitude, q.latitude = latitude, q.longitude = longitude, q.depth = 5;
  return q;
}

static void app_tests() {
  const double time = 1764590400;
  CHECK(period_for({}) == 0);
  CHECK(period_for({made_up("a", time, 1), made_up("b", time - 80000, 1)}) == 0);
  CHECK(period_for({made_up("a", time, 1), made_up("b", time - 5 * 86400, 1)}) == 1);
  CHECK(period_for({made_up("a", time, 1), made_up("b", time - 40 * 86400, 1)}) == 2);
  auto setup = [&](State& s) {
    s.fixed_time = time;
    s.file = "test";
    s.data.name = "test";
    s.data.quakes = {made_up("a", time - 60, 2), made_up("b", time - 7200, 5, -40, -70), made_up("c", time - 9000, NAN, 60, 170)};
  };
  {
    State s;
    setup(s);
    Tester t([&](Ui& ui) { return view(ui, s); }, {130, 40, 10, 20});
    arrive(t.ui(), s);
    CHECK(t.shows("Living Earth") && t.shows("Place b") && t.shows("Largest") && t.shows("From a file: test") && t.shows("the most is 2"));
    CHECK(s.arrived.empty() && s.spinning && !s.picked);
    const double before = s.longitude;
    t.play(2);
    CHECK(near(globe::turn(before, s.longitude), 10, 0.5));  // it turns by itself
    t.type(" ");
    const double still = s.longitude;
    t.play(1);
    CHECK(!s.spinning && s.longitude == still);

    t.press(Key::Down);  // choosing one flies to it
    t.play(3);
    CHECK(s.selected == "b" && s.picked && near(s.latitude, -40, 0.1) && near(s.longitude, -70, 0.1) && t.shows("40.00° S  70.00° W"));
    // A new one at the top doesn't change which one is selected.
    s.data.quakes.insert(s.data.quakes.begin(), made_up("new", time - 5, 6));
    arrive(t.ui(), s);
    t.play(1);
    CHECK(s.selected == "b" && s.row == 2 && s.picked && near(s.latitude, -40, 0.1) && s.arrived.count("new") && t.shows("new"));
    // It isn't there any more.
    s.data.quakes.erase(s.data.quakes.begin() + 2);
    arrive(t.ui(), s);
    t.play(0.5);
    CHECK(!s.picked && s.row == 0);
    // An old one that was only just added isn't news.
    s.data.quakes.push_back(made_up("old", time - 80000, 7));
    arrive(t.ui(), s);
    CHECK(!s.arrived.count("old"));
    t.play(40);
    CHECK(!t.shows("\nnew"));

    // While it's spinning, a strong new one is shown, and then it spins again.
    t.type(" ");
    s.data.quakes.insert(s.data.quakes.begin(), {made_up("weak", time - 3, 3, 0, 0), made_up("strong", time - 4, 6.1, 30, 140)});
    arrive(t.ui(), s);
    t.play(4);
    CHECK(s.selected == "strong" && s.picked && near(s.latitude, 30, 0.1) && near(s.longitude, 140, 0.1));
    t.play(12);
    CHECK(std::fabs(globe::turn(140, s.longitude)) > 5);
    s.data.quakes.clear();
    arrive(t.ui(), s);
    t.play(0.5);
    for (Key k : {Key::Down, Key::Enter, Key::End}) t.press(k);
    CHECK(t.shows("No earthquakes to show"));
  }
  {  // the mouse
    State s;
    setup(s);
    s.spinning = false;
    s.placed = true;
    s.latitude = 0;
    s.longitude = 0;
    Tester t([&](Ui& ui) { return view(ui, s); }, {130, 40, 10, 20});
    t.play(0.1);
    const float cx = s.area.x + s.area.w / 2, cy = s.area.y + s.area.h / 2;
    t.mouse(Event::Mouse::Press, cx, cy);
    t.mouse(Event::Mouse::Drag, cx + s.radius / 10, cy);
    CHECK(near(s.longitude, -5.73, 0.1) && s.latitude == 0);  // the ground stays under the pointer
    t.mouse(Event::Mouse::Drag, cx + s.radius / 10, cy + s.radius * 50);
    CHECK(s.latitude == 85);  // but it can't turn over
    t.play(1);
    t.mouse(Event::Mouse::Release, cx, cy + s.radius * 50);
    t.play(3);
    CHECK(s.push_x == 0 && !s.dragging && !s.picked);
    s.latitude = 0;
    s.longitude = 10;
    t.play(0.1);
    bool clicked = false;
    for (const Marker& m : std::vector<Marker>(s.markers))
      if (s.data.quakes[m.index].id == "a") {
        t.mouse(Event::Mouse::Press, m.x1, m.y1);
        t.mouse(Event::Mouse::Release, m.x1, m.y1);
        clicked = true;
      }
    CHECK(clicked && s.selected == "a" && s.picked);
    t.mouse(Event::Mouse::WheelUp, cx, cy);
    CHECK(s.zoom > 1);
    for (int i = 0; i < 40; ++i) t.mouse(Event::Mouse::WheelUp, cx, cy);
    t.play(1);
    CHECK(s.zoom == 3.5f);
    for (int i = 0; i < 60; ++i) t.type("-");
    CHECK(s.zoom == 0.8f);
    t.play(1);
    t.type("q");
    CHECK(t.finished());
  }
  for (TermSize size : {TermSize{1, 1, 4, 8}, TermSize{20, 4, 8, 16}, TermSize{60, 20, 8, 16}, TermSize{97, 10, 8, 16}, TermSize{300, 20, 8, 16}}) {
    State s;
    setup(s);
    for (double latitude : {90.0, -90.0}) s.data.quakes.push_back(made_up("pole" + std::to_string(latitude), time, 9, latitude, 0));
    Tester t([&](Ui& ui) { return view(ui, s); }, size);
    pick(s, 3);
    t.play(1.5);
  }
  {  // without animation, it's still once nothing is changing
    State s;
    setup(s);
    RunOptions o;
    o.motion = false;
    Tester t([&](Ui& ui) { return view(ui, s); }, {}, o);
    const double before = s.longitude;
    t.play(1);
    CHECK(s.longitude == before);
    t.press(Key::Down);
    t.play(0.1);
    CHECK(near(s.latitude, -40, 0.01));
    s.data.quakes.clear();
    arrive(t.ui(), s);
    t.play(1);
    CHECK(t.idle());
  }
}

// Reads commands, and prints the feed's state whenever it changes.
static int feed_probe(const char* base, double every, bool insecure) {
  globe::Feed::Options o;
  o.base = base;
  o.every = every;
  o.insecure = insecure;
  auto feed = std::make_unique<globe::Feed>(o);
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  std::thread printer;
  std::mutex mu;
  bool stop = false;
  printer = std::thread([&] {
    globe::Feed::State s;
    for (;;) {
      {
        std::lock_guard<std::mutex> g(mu);
        if (stop) return;
        if (feed->poll(s))
          std::printf("%s|%s|%zu|%s|%s|%s\n", s.name.c_str(), s.loading ? "loading" : "ready", s.quakes.size(),
                      s.quakes.empty() ? "" : s.quakes[0].id.c_str(), s.updated > 0 ? "updated" : "never", s.error.c_str());
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  });
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line == "refresh") feed->refresh();
    else feed->choose(line);
  }
  {
    std::lock_guard<std::mutex> g(mu);
    stop = true;
  }
  printer.join();
  const auto start = std::chrono::steady_clock::now();
  feed.reset();
  std::printf("stopped in %.2f\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return 0;
}

int main(int argc, char** argv) {
  if (argc == 5 && std::string(argv[1]) == "feed") return feed_probe(argv[2], std::atof(argv[3]), std::string(argv[4]) == "insecure");
  earth_tests();
  csv_tests();
  app_tests();
  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
