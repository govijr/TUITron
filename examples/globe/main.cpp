// Living Earth: a globe with real day and night, and earthquakes as they're reported.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "tuitron/tuitron.hpp"
#include "tuitron/test.hpp"
#include "earth.hpp"
#include "quakes.hpp"

using namespace tuitron;
using globe::Camera;
using globe::Place;
using globe::Quake;
using globe::Vec;

namespace {
constexpr float kTurn = 6.2831853f;
constexpr double kSpin = 5;            // degrees a second
constexpr double kRecent = 3600;       // these have rings
constexpr double kNew = 30;            // seconds that a new report is marked for
constexpr double kNotable = 4.5;       // new ones at least this strong are shown, if it's spinning
constexpr float kSpike = 0.34f;        // the tallest, as a part of the globe's radius

struct Period {
  const char *label, *feed, *title, *each;
  int bars;
  double seconds;  // in each bar
};
constexpr Period kPeriods[] = {
    {"24 hours", "all_day", "earthquakes in 24 hours", "each hour", 24, 3600},
    {"7 days", "2.5_week", "earthquakes of 2.5 or more in 7 days", "every 6 hours", 28, 6 * 3600},
    {"30 days", "4.5_month", "earthquakes of 4.5 or more in 30 days", "each day", 30, 24 * 3600},
};

// For a file: the shortest period that covers it.
size_t period_for(const std::vector<Quake>& quakes) {
  if (quakes.empty()) return 0;
  const double span = quakes.front().time - quakes.back().time;  // newest first
  for (size_t i = 0; i < std::size(kPeriods); ++i)
    if (span <= kPeriods[i].bars * kPeriods[i].seconds * 1.05) return i;
  return std::size(kPeriods) - 1;
}

struct Marker {  // where an earthquake was drawn
  size_t index;
  float x0, y0, x1, y1;
};

struct State {
  globe::Feed* feed = nullptr;  // null when the data is from a file
  globe::Feed::State data;
  std::string file;
  double fixed_time = 0;  // for screenshots
  size_t period = 0;

  size_t row = 0, last_row = 0;
  std::string selected;  // an id. Positions in the list change when new ones arrive
  bool picked = false;   // by someone, so show it on the globe
  std::unordered_set<std::string> known;
  std::string known_feed;
  std::unordered_map<std::string, double> arrived;  // when, by ui.now

  double latitude = 14, longitude = 0, stepped = -1, rest_until = 0;
  double push_x = 0, push_y = 0;  // from letting go of a drag, in degrees a second
  bool spinning = true, flying = false, dragging = false, moved = false, placed = false;
  Place target;
  float zoom = 1, drag_x = 0, drag_y = 0, start_x = 0, start_y = 0;
  double drag_time = 0;

  double spacing = 0;  // of the dots, in degrees
  std::vector<globe::Spot> spots;
  std::vector<Marker> markers;
  Rect area;
  float radius = 1;

  double time() const { return fixed_time > 0 ? fixed_time : globe::now(); }
};

std::string magnitude(double m) {
  if (!std::isfinite(m)) return "–";
  char b[16];
  std::snprintf(b, sizeof b, "%.1f", m);
  return b;
}

Color color_of(const Theme& t, double m) {
  if (!std::isfinite(m)) return t.muted;
  if (m >= 6) return mix(t.red, t.pink, static_cast<float>(std::min(1.0, m - 6)));
  return mix(t.amber, t.red, static_cast<float>(std::clamp((m - 2.5) / 2.5, 0.0, 1.0)));
}

// How strong one looks, from 0 to 1.
float strength(double m) { return std::isfinite(m) ? static_cast<float>(std::clamp((m + 0.5) / 8, 0.04, 1.0)) : 0.04f; }

std::string ago(double seconds) {
  const long s = static_cast<long>(std::clamp(seconds, 0.0, 1e9));
  if (s < 60) return "now";
  if (s < 3600) return std::to_string(s / 60) + "m";
  if (s < 86400) return std::to_string(s / 3600) + "h";
  return std::to_string(s / 86400) + "d";
}

void fly_to(State& s, const Quake& q) {
  s.target = {std::clamp(q.latitude, -70.0, 70.0), q.longitude};
  s.flying = true;
  s.push_x = s.push_y = 0;
}

void pick(State& s, size_t index) {
  if (index >= s.data.quakes.size()) return;
  s.row = s.last_row = index;
  s.selected = s.data.quakes[index].id;
  s.picked = true;
  s.spinning = false;
  fly_to(s, s.data.quakes[index]);
}

// Takes in new data, and keeps the same earthquake selected.
void arrive(Ui& ui, State& s) {
  if (s.known_feed != s.data.name) {
    s.known_feed = s.data.name;
    s.known.clear();
    s.arrived.clear();
    s.selected.clear();
    s.picked = false;
  }
  const auto& quakes = s.data.quakes;
  const bool first = s.known.empty();
  const Quake* notable = nullptr;
  for (const Quake& q : quakes) {
    if (!s.known.insert(q.id).second || first) continue;
    // USGS also adds and renames older ones. Those aren't news.
    if (s.time() - q.time > 2 * kRecent) continue;
    s.arrived[q.id] = ui.now;
    if (q.magnitude >= kNotable && (!notable || q.magnitude > notable->magnitude)) notable = &q;
  }
  auto find = [&](const std::string& id) {
    return static_cast<size_t>(std::find_if(quakes.begin(), quakes.end(), [&](const Quake& q) { return q.id == id; }) - quakes.begin());
  };
  size_t at = s.picked ? find(s.selected) : quakes.size();
  if (at == quakes.size()) at = 0, s.picked = false;
  if (notable && s.spinning && !s.dragging) {
    at = static_cast<size_t>(notable - quakes.data());
    s.picked = true;
    s.rest_until = ui.now + 12;
    fly_to(s, *notable);
  }
  s.row = s.last_row = at;
  s.selected = at < quakes.size() ? quakes[at].id : "";
}

void collect(Ui& ui, State& s) {
  if (s.row != s.last_row) pick(s, s.row);  // from the list
  if (s.feed && s.feed->poll(s.data)) arrive(ui, s);
}

void move(Ui& ui, State& s) {
  if (!s.placed) {  // start with the edge of night in view
    s.longitude = globe::sun_overhead(s.time()).longitude + 50;
    s.placed = true;
  }
  if (s.stepped == ui.now) return;  // the view can run more than once for a frame
  s.stepped = ui.now;
  const double dt = ui.dt;
  if (s.flying) {
    const double k = ui.motion ? 1 - std::exp(-dt * 4.5) : 1, left = globe::turn(s.longitude, s.target.longitude);
    s.longitude += left * k;
    s.latitude += (s.target.latitude - s.latitude) * k;
    if (std::fabs(left) + std::fabs(s.target.latitude - s.latitude) < 0.05) s.flying = false;
    ui.next_frame();
  } else if (!s.dragging) {
    const double slow = std::exp(-dt * 2.2);
    s.longitude += s.push_x * dt;
    s.latitude += s.push_y * dt;
    s.push_x *= slow;
    s.push_y *= slow;
    if (std::hypot(s.push_x, s.push_y) < 0.4) s.push_x = s.push_y = 0;
    else ui.next_frame();
    if (s.spinning && ui.motion) {
      // A slow turn looks just as smooth at 30 frames a second, and costs half as much.
      if (ui.now >= s.rest_until) s.longitude += kSpin * dt, ui.next_frame(1 / 30.0);
      else ui.next_frame(s.rest_until - ui.now);
    }
  }
  s.latitude = std::clamp(s.latitude, -85.0, 85.0);
  s.longitude = globe::turn(0, s.longitude);
}

// ---- drawing ----

void draw_air(Canvas& c, Rect area, float cx, float cy, float r, Vec sun, const Theme& t) {
  const float outer = r * 1.13f, inner = r * 0.965f;
  const int y0 = static_cast<int>(std::max(area.y, cy - outer)), y1 = static_cast<int>(std::min(area.bottom(), cy + outer));
  for (int y = y0; y < y1; ++y) {
    const float dy = y + 0.5f - cy;
    const float wide = std::sqrt(std::max(0.f, outer * outer - dy * dy)), hole = std::sqrt(std::max(0.f, inner * inner - dy * dy));
    auto run = [&](float from, float to) {
      const int x0 = static_cast<int>(std::max(area.x, from)), x1 = static_cast<int>(std::min(area.right(), to));
      for (int x = x0; x < x1; ++x) {
        const float dx = x + 0.5f - cx, d = std::sqrt(dx * dx + dy * dy);
        if (d < 1) continue;
        const float day = std::clamp(0.5f + 0.8f * (dx * sun.x - dy * sun.y) / d, 0.f, 1.f);
        const float k = d > r ? 1 - (d - r) / (outer - r) : 1 - (r - d) / (r - inner);
        if (k > 0) c.pixel(x, y, mix(t.blue, t.cyan, day * 0.6f).alpha(k * k * k * (0.10f + 0.50f * day)));
      }
    };
    run(cx - wide, cx - hole);
    run(std::max(cx + hole, cx - hole), cx + wide);
  }
}

void draw_globe(Paint& p, Rect area, State& s, const Theme& t, double now, float zoom, bool motion) {
  Canvas& c = p.canvas;
  const float ch = p.font.advance();
  const float base = std::max(4.f, std::min(area.w, area.h) / 2 / (1 + kSpike * 0.5f)), r = base * zoom;
  const float cx = area.x + area.w / 2, cy = area.y + area.h / 2;
  s.area = area;
  s.radius = r;
  s.markers.clear();
  c.push_clip(area);

  const Camera camera(s.latitude, s.longitude);
  const double time = s.time();
  const Place overhead = globe::sun_overhead(time);
  const Vec sun = camera.see(globe::direction(overhead.latitude, overhead.longitude));

  const int stars = static_cast<int>(area.w * area.h / 9000);
  for (int i = 0; t.dark && i < stars; ++i) {
    const float x = area.x + noise(i, 1) * area.w, y = area.y + noise(i, 2) * area.h;
    if (std::hypot(x - cx, y - cy) > r * 1.1f) c.dot(x, y, 0.7f + noise(i, 3) * 0.9f, t.strong.alpha(0.12f + 0.4f * noise(i, 4) * noise(i, 4)));
  }
  draw_air(c, area, cx, cy, r, sun, t);

  // Use the size it's zooming to, so the dots only change once.
  const float gap = std::max(5.f, ch * 0.6f);
  const double spacing = std::clamp(gap / (base * s.zoom) * 57.2958, 0.45, 12.0);
  if (std::fabs(spacing - s.spacing) > 1e-6) s.spots = globe::spots(spacing), s.spacing = spacing;
  const float dot_size = static_cast<float>(s.spacing / 57.2958) * r;
  const Color land_day = mix(t.blue, t.strong, 0.62f), land_night = mix(t.bg, t.blue, 0.50f);
  const Color sea_day = mix(t.bg, t.blue, 0.75f), sea_night = mix(t.bg, t.blue, 0.20f);
  for (const globe::Spot& spot : s.spots) {
    const Vec v = camera.see(spot.at);
    if (v.z < 0.03f) continue;
    const float x = cx + v.x * r, y = cy - v.y * r;
    if (x < area.x - dot_size || x > area.right() + dot_size || y < area.y - dot_size || y > area.bottom() + dot_size) continue;
    // The sky darkens gradually: the sun is this high, where 0 is the horizon.
    float day = std::clamp(dot(v, sun) / 0.24f + 0.5f, 0.f, 1.f);
    day = day * day * (3 - 2 * day);
    const float edge = std::sqrt(v.z);
    const Color color = spot.land ? mix(land_night, land_day, day) : mix(sea_night, sea_day, day);
    c.dot(x, y, dot_size * (spot.land ? 0.36f : 0.17f) * (0.45f + 0.55f * edge), mix(t.bg, color, 0.30f + 0.70f * edge));
  }

  // Earthquakes, from back to front. Each stands up from the ground, and a stronger one is taller.
  struct Spike { size_t index; Vec at; };
  std::vector<Spike> spikes;
  for (size_t i = 0; i < s.data.quakes.size(); ++i) {
    const Quake& q = s.data.quakes[i];
    spikes.push_back({i, camera.see(globe::direction(q.latitude, q.longitude))});
  }
  std::stable_sort(spikes.begin(), spikes.end(), [](const Spike& a, const Spike& b) { return a.at.z < b.at.z; });
  const double length = kPeriods[s.period].bars * kPeriods[s.period].seconds;
  auto ring = [&](Vec at, float size, Color color, float thick) {  // lies flat on the ground
    if (color.a < 0.01f) return;
    const float flat = std::max(1e-3f, std::hypot(at.x, at.z));
    const Vec u{at.z / flat, 0, -at.x / flat}, v{at.y * u.z, at.z * u.x - at.x * u.z, -at.y * u.x};
    const float a = std::cos(size), b = std::sin(size);
    constexpr int kSides = 40;
    Vec last;
    for (int i = 0; i <= kSides; ++i) {
      const float turn = kTurn * static_cast<float>(i) / kSides, m = b * std::cos(turn), n = b * std::sin(turn);
      const Vec w{at.x * a + u.x * m + v.x * n, at.y * a + v.y * n, at.z * a + u.z * m + v.z * n};
      if (i && w.z > 0 && last.z > 0) c.line(cx + last.x * r, cy - last.y * r, cx + w.x * r, cy - w.y * r, thick, color);
      last = w;
    }
  };
  for (const Spike& spike : spikes) {
    const Quake& q = s.data.quakes[spike.index];
    const Vec v = spike.at;
    const float k = strength(q.magnitude), tall = 1 + kSpike * k * k, side = std::hypot(v.x, v.y);
    float from = 1;
    if (v.z < 0) {  // behind: only what rises past the edge can be seen
      if (side * tall <= 1) continue;
      from = 1 / side;
    }
    const bool chosen = s.picked && q.id == s.selected;
    const double age = std::max(0.0, time - q.time);
    const auto arrived = s.arrived.find(q.id);
    const bool fresh = arrived != s.arrived.end() && now - arrived->second < kNew;
    const float fade = chosen || fresh ? 1.f : 1 - 0.6f * static_cast<float>(std::clamp(age / length, 0.0, 1.0));
    const Color color = chosen ? t.strong : color_of(t, q.magnitude);
    const float x0 = cx + v.x * r * from, y0 = cy - v.y * r * from, x1 = cx + v.x * r * tall, y1 = cy - v.y * r * tall;
    const float thin = std::max(1.f, ch * 0.09f), tip = ch * (0.10f + 0.24f * k) * std::sqrt(std::min(zoom, 2.f));
    if (v.z > 0) {
      c.dot(x0, y0, tip * 0.55f, color.alpha(0.55f * fade), 0.4f);
      if (age < kRecent || fresh) {
        const float size = fresh ? 0.13f : 0.03f + 0.07f * k;
        for (int i = 0; i < 2; ++i) {
          const double beat = motion ? now * (fresh ? 0.9 : 0.45) + i * 0.5 + spike.index * 0.37 : 0.5 + i * 0.3;
          const float grow = static_cast<float>(beat - std::floor(beat));
          ring(v, size * grow, (fresh ? t.strong : color).alpha((1 - grow) * 0.8f), thin);
        }
      }
      if (chosen) ring(v, 0.03f + 0.05f * k, t.strong, thin * 1.4f);
    }
    c.line(x0, y0, x1, y1, thin * (1 + k), color.alpha(0.75f * fade));
    c.dot(x1, y1, tip, mix(color, t.strong, 0.35f).alpha(fade), 0.55f);
    s.markers.push_back({spike.index, x0, y0, x1, y1});
    if (chosen) {
      const std::string label = "M " + magnitude(q.magnitude);
      const float w = static_cast<float>(text_cols(label) + 2) * ch, h = p.font.line_height();
      const float lx = std::round(std::clamp(x1 + ch, area.x, std::max(area.x, area.right() - w)));
      const float ly = std::round(std::clamp(y1 - h - ch * 0.3f, area.y, std::max(area.y, area.bottom() - h)));
      c.rect({lx, ly, w, h}, mix(t.bg, t.fg, 0.14f).alpha(0.92f), h / 2);
      p.font.draw(c, label, lx + ch, ly, t.strong, true);
    }
  }
  c.pop_clip();
}

void on_globe(Ui& ui, State& s, const Mouse& m) {
  const float px = 57.2958f / std::max(1.f, s.radius);  // degrees for each pixel, in the middle
  if (m.type == Mouse::Type::Press) {
    s.dragging = true;
    s.moved = s.flying = false;
    s.push_x = s.push_y = 0;
    s.start_x = s.drag_x = m.x;
    s.start_y = s.drag_y = m.y;
    s.drag_time = ui.now;
    return;
  }
  if (!s.dragging) return;
  const float dx = m.x - s.drag_x, dy = m.y - s.drag_y;
  s.moved = s.moved || std::hypot(m.x - s.start_x, m.y - s.start_y) > ui.ch * 0.4f;
  if (s.moved && (dx != 0 || dy != 0)) {
    // Nearer the poles, the same distance is more degrees of longitude.
    const double x = -dx * px / std::max(0.3, std::cos(s.latitude / 57.2958)), y = dy * px;
    s.longitude = globe::turn(0, s.longitude + x);
    s.latitude = std::clamp(s.latitude + y, -85.0, 85.0);
    const double dt = std::max(1 / 120.0, ui.now - s.drag_time), k = std::min(1.0, dt * 20);
    s.push_x += (std::clamp(x / dt, -240.0, 240.0) - s.push_x) * k;
    s.push_y += (std::clamp(y / dt, -240.0, 240.0) - s.push_y) * k;
    s.drag_x = m.x;
    s.drag_y = m.y;
    s.drag_time = ui.now;
  }
  if (m.type != Mouse::Type::Release) return;
  s.dragging = false;
  if (!s.moved || ui.now - s.drag_time > 0.08) s.push_x = s.push_y = 0;  // it had stopped
  if (s.moved) return;
  // A click: the nearest earthquake, with the ones in front first.
  const float x = s.area.x + m.x, y = s.area.y + m.y;
  float best = ui.ch * 1.1f;
  size_t found = s.data.quakes.size();
  for (auto k = s.markers.rbegin(); k != s.markers.rend(); ++k) {
    const float vx = k->x1 - k->x0, vy = k->y1 - k->y0, len = vx * vx + vy * vy;
    const float at = len > 0 ? std::clamp(((x - k->x0) * vx + (y - k->y0) * vy) / len, 0.f, 1.f) : 0;
    const float d = std::hypot(x - k->x0 - vx * at, y - k->y0 - vy * at);
    if (d < best) best = d, found = k->index;
  }
  if (found < s.data.quakes.size()) {
    pick(s, found);
    ui.scroll("list:quakes").show(static_cast<double>(found) * ui.lh, static_cast<double>(found + 1) * ui.lh);
  }
}

// ---- the panel ----

Node status(Ui& ui, const State& s) {
  const Theme& t = ui.theme;
  if (!s.feed) return text("From a file: " + visible(s.file), t.muted).clip();
  const auto& d = s.data;
  if (!d.error.empty()) {
    const std::string last = d.updated > 0 ? "last updated " + ago(s.time() - d.updated) + " ago" : "trying again soon";
    return rich({{"● ", t.amber, false}, {"USGS: " + d.error + " · " + last, t.muted, false}}).clip();
  }
  if (d.updated <= 0) return rich({{"● ", t.faint, false}, {"Getting data from USGS…", t.muted, false}}).clip();
  const double age = s.time() - d.updated;
  // After sleep, for example, the data is old until the next update arrives.
  if (age > 180) return rich({{"● ", t.amber, false}, {"USGS · last updated " + ago(age) + " ago", t.muted, false}}).clip();
  return rich({{"● ", t.green, false}, {"Live from USGS · checked " + (age < 60 ? std::string("just now") : ago(age) + " ago"), t.muted, false}}).clip();
}

// The chart, and what it shows.
std::pair<Node, std::string> chart(Ui& ui, const State& s, float width) {
  const Period& p = kPeriods[s.period];
  std::vector<float> counts(static_cast<size_t>(p.bars), 0);
  const double time = s.time();
  for (const Quake& q : s.data.quakes) {
    const double back = std::max(0.0, time - q.time) / p.seconds;
    if (back < p.bars) counts[static_cast<size_t>(p.bars - 1) - static_cast<size_t>(back)] += 1;
  }
  const int most = static_cast<int>(*std::max_element(counts.begin(), counts.end()));
  constexpr int kDots = 5;
  const float step = std::max(3.f, std::floor(width / static_cast<float>(p.bars)));
  ChartOptions o;
  o.color = ui.theme.amber;
  o.min = 0;
  o.height = step * kDots;
  // As wide as its columns, so that all of them show and nothing else does.
  return {dot_chart(ui, std::move(counts), kDots, o).width(step * static_cast<float>(p.bars)),
          std::string("How many, ") + p.each + " · the most is " + std::to_string(most)};
}

Node details(Ui& ui, const State& s) {
  const Theme& t = ui.theme;
  if (s.row >= s.data.quakes.size()) return col({});
  const Quake& q = s.data.quakes[s.row];
  const std::string when = ago(s.time() - q.time);
  std::string more = std::isfinite(q.depth) ? std::to_string(std::lround(q.depth)) + " km deep" : "unknown depth";
  more += " · " + (when == "now" ? std::string("just now") : when + " ago") + " · " + (q.reviewed ? "reviewed" : "automatic");
  char where[48];
  std::snprintf(where, sizeof where, "%.2f° %c  %.2f° %c", std::fabs(q.latitude), q.latitude < 0 ? 'S' : 'N', std::fabs(q.longitude),
                q.longitude < 0 ? 'W' : 'E');
  return panel(ui, "", row({text(magnitude(q.magnitude), color_of(t, q.magnitude), true).scale(2.2f),
                            col({text(q.place, t.strong, true).clip(), text(more, t.muted).clip(), text(where, t.faint).clip()}).grow()})
                           .gap(ui.ch * 2).center());
}

Node quake_list(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  const auto& quakes = s.data.quakes;
  if (quakes.empty()) {
    const bool waiting = s.feed && s.data.updated <= 0;
    return col({text(waiting ? "Waiting for data…" : "No earthquakes to show", t.faint)}).pad(ui.ch, 0).grow();
  }
  const double time = s.time();
  return list(ui, "quakes", quakes.size(), s.row, [&](size_t i, bool on) {
    const Quake& q = quakes[i];
    const auto arrived = s.arrived.find(q.id);
    const bool fresh = arrived != s.arrived.end() && ui.now - arrived->second < kNew;
    return row({text(magnitude(q.magnitude), color_of(t, q.magnitude), true).width(ui.ch * 4).align(Align::End),
                text(q.place, on ? t.strong : t.fg).clip().grow(),
                text(fresh ? "new" : ago(time - q.time), fresh ? t.green : t.faint, fresh).width(ui.ch * 4).align(Align::End)})
        .gap(ui.ch * 1.5f);
  }, {0, [&s](size_t i) { pick(s, i); }});
}

Node view(Ui& ui, State& s) {
  const Theme& t = ui.theme;
  // Choose the feed first, so that the panel never shows one feed's data as another's.
  const size_t before = s.period;
  for (size_t i = 0; i < std::size(kPeriods); ++i)
    if (s.feed && ui.pressed(static_cast<char>('1' + i))) s.period = i;
  if (s.feed) s.feed->choose(kPeriods[s.period].feed);
  collect(ui, s);
  if (before != s.period) ui.scroll("list:quakes").to(0);

  if (ui.pressed('q') || ui.pressed(Key::Escape)) ui.quit();
  if (ui.pressed(' ')) {
    s.spinning = !s.spinning;
    s.rest_until = 0;
    if (s.spinning) s.flying = false;
  }
  if (s.feed && ui.pressed('r')) s.feed->refresh();
  if (ui.pressed(Key::Left) || ui.pressed(Key::Right)) {
    s.flying = false;
    s.push_x = ui.pressed(Key::Left) ? -60 : 60;
  }
  const Event* e = ui.event();
  const bool wheel = e && e->type == Event::Type::Mouse && s.area.contains(ui.mouse_x, ui.mouse_y);
  const bool closer = ui.pressed('+') || ui.pressed('=') || (wheel && e->mouse == Event::Mouse::WheelUp);
  const bool further = ui.pressed('-') || (wheel && e->mouse == Event::Mouse::WheelDown);
  if (closer != further) s.zoom = std::clamp(s.zoom * (closer ? 1.12f : 1 / 1.12f), 0.8f, 3.5f);
  const float zoom = ui.animate("zoom", s.zoom, 10);
  move(ui, s);

  // Rings move, and times have to stay right.
  bool rings = false;
  for (const Quake& q : s.data.quakes) rings = rings || s.time() - q.time < kRecent;
  for (const auto& [id, at] : s.arrived) rings = rings || ui.now - at < kNew;
  if (s.fixed_time <= 0 || rings) ui.next_frame(rings && ui.motion ? 1 / 30.0 : 1);

  Node world = custom(-1, -1, [&s, t, now = ui.now, zoom, motion = ui.motion](Paint& p, Rect r) {
                 draw_globe(p, r, s, t, now, zoom, motion);
               }).on_mouse("globe", [&ui, &s](const Mouse& m) { on_globe(ui, s, m); });
  const Period& period = kPeriods[s.period];
  std::vector<Span> total = {{std::to_string(s.data.quakes.size()), t.strong, true}};
  const Quake* largest = nullptr;
  for (const Quake& q : s.data.quakes)
    if (std::isfinite(q.magnitude) && (!largest || q.magnitude > largest->magnitude)) largest = &q;
  const bool known = !s.feed || s.data.updated > 0;
  if (!known) total[0].text = "–";
  const std::string title = s.feed ? period.title : "earthquakes in this file";
  std::vector<std::string> labels;
  for (const Period& p : kPeriods) labels.push_back(p.label);
  Node header = row({text("Living Earth", t.strong, true), spacer(), status(ui, s)}).gap(ui.ch * 2);
  Node keys = key_hints(ui, ui.width > ui.ch * 100
                                ? std::vector<std::pair<std::string, std::string>>{{"drag", "turn"}, {"wheel", "zoom"}, {"click", "pick"},
                                                                                  {"space", s.spinning ? "stop" : "spin"}, {"q", "quit"}}
                                : std::vector<std::pair<std::string, std::string>>{{"space", s.spinning ? "stop" : "spin"}, {"q", "quit"}});
  if (ui.focused("")) ui.focus("list:quakes");  // so ↑ and ↓ work straight away

  if (ui.width < ui.ch * 96) {
    return col({std::move(header), std::move(world).grow(1.4f),
                rich({total[0], {" " + title, t.muted, false}}).clip(), quake_list(ui, s), std::move(keys)})
        .gap(ui.lh * 0.4f).pad(ui.ch * 2, ui.lh * 0.5f);
  }
  const float side = std::floor(std::min(ui.ch * 52, ui.width * 0.42f));
  std::vector<Node> panel_parts;
  if (s.feed) panel_parts.push_back(tabs(ui, "period", labels, s.period));
  panel_parts.push_back(col({rich(total).scale(2.6f), text(title, t.muted).clip(),
                             largest ? rich({{"Largest ", t.faint, false}, {magnitude(largest->magnitude), color_of(t, largest->magnitude), true},
                                             {"  " + largest->place, t.fg, false}}).clip()
                                     : text("", t.faint)}));
  if (ui.height > ui.lh * 24) {
    auto [dots, caption] = chart(ui, s, side);
    panel_parts.push_back(std::move(dots));
    panel_parts.push_back(text(caption, t.faint).clip());
  }
  panel_parts.push_back(quake_list(ui, s));
  if (ui.height > ui.lh * 18) panel_parts.push_back(details(ui, s));
  Node legend = text("Taller and redder is stronger. Rings mark the last hour.", t.faint).clip();
  return col({std::move(header),
              row({std::move(world).grow(), col(std::move(panel_parts)).gap(ui.lh * 0.45f).width(side)}).gap(ui.ch * 3).grow(),
              row({std::move(keys), spacer(), std::move(legend)}).gap(ui.ch * 2)})
      .gap(ui.lh * 0.5f).pad(ui.ch * 3, ui.lh * 0.7f);
}

const char* kHelp =
    "Living Earth: a globe with real day and night, and earthquakes as they're reported by the\n"
    "US Geological Survey. While it runs, it asks USGS for new data once a minute.\n\n"
    "  --file <feed.csv>     show a saved USGS feed, and don't use the network\n"
    "  --no-motion           no animation\n"
    "  --light, --dark       use this instead of the terminal's background\n"
    "  --shot <file.png>     save a picture of --file, without a terminal. It can have:\n"
    "    --time <seconds>    the time it's shown at, since 1970 (the newest earthquake's, if not set)\n"
    "    --size <cols>x<rows>, --pick <number>\n";
}  // namespace

int main(int argc, char** argv) {
  State s;
  RunOptions o;
  std::string shot, file;
  TermSize size{130, 40, 17, 36};
  int picked = 0;
  double time = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--file" && more) file = argv[++i];
    else if (a == "--shot" && more) shot = argv[++i];
    else if (a == "--time" && more) time = std::atof(argv[++i]);
    else if (a == "--pick" && more) picked = std::atoi(argv[++i]);
    else if (a == "--size" && more && std::sscanf(argv[i + 1], "%dx%d", &size.cols, &size.rows) == 2 && size.cols > 0 && size.rows > 0 &&
             size.cols <= 1000 && size.rows <= 500) ++i;
    else if (a == "--no-motion") o.motion = false;
    else if (a == "--light") o.background = rgb(0xfafafa);
    else if (a == "--dark") o.background = rgb(0x0b0b0b);
    else {
      const bool help = a == "--help" || a == "-h";
      std::fputs(kHelp, help ? stdout : stderr);
      return help ? 0 : 2;
    }
  }
  if (!shot.empty() && file.empty()) return std::fputs("globe: --shot needs --file\n", stderr), 2;
  if (!file.empty()) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream all;
    all << in.rdbuf();
    const std::string error = in ? globe::read_csv(all.str(), s.data.quakes) : "it can't be opened";
    if (!error.empty()) return std::fprintf(stderr, "globe: can't read %s: %s\n", file.c_str(), error.c_str()), 1;
    s.file = file.substr(file.rfind('/') + 1);
    s.period = period_for(s.data.quakes);
    if (!shot.empty()) s.fixed_time = time > 0 ? time : s.data.quakes.empty() ? 1 : s.data.quakes[0].time;
  }
  auto app = [&s](Ui& ui) { return view(ui, s); };
  if (!shot.empty()) {
    Tester t(app, size, o);
    if (picked > 0) pick(s, static_cast<size_t>(picked - 1));
    t.play(3);
    if (!t.save(shot)) return std::fprintf(stderr, "globe: can't save %s\n", shot.c_str()), 1;
    return 0;
  }
  std::unique_ptr<globe::Feed> feed;
  if (file.empty()) {
    feed = std::make_unique<globe::Feed>(globe::Feed::Options{});
    s.feed = feed.get();
  }
  return run(app, o);
}
