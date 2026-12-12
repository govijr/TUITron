#include "logo.hpp"

#include <cmath>
#include <vector>

namespace logo {

namespace {
struct Point { float x, y, r; };  // r is half the pen's width there

// Traced from the 512-pixel original, in the order they're written. The overlap with it
// (shared area / combined area) is 99%. Each stroke is a smooth curve through its points.
const std::vector<std::vector<Point>> kStrokes = {
    // G: the hook at the top, the long sweep to the left, then back along the bottom.
    {{239.6f, 204.1f, 7.0f}, {249.7f, 187.4f, 8.3f}, {271.9f, 156.0f, 9.5f}},
    {{271.9f, 156.0f, 9.5f}, {245.6f, 163.4f, 9.2f}, {199.3f, 184.0f, 9.2f}, {149.5f, 213.3f, 9.4f},
     {103.9f, 247.1f, 9.8f}, {69.7f, 280.4f, 10.3f}, {52.8f, 305.7f, 10.1f}},
    {{52.8f, 305.7f, 10.1f}, {59.5f, 316.6f, 10.5f}, {95.9f, 317.5f, 10.0f}, {155.1f, 305.8f, 9.5f},
     {218.5f, 288.7f, 9.1f}, {255.8f, 278.0f, 8.0f}},
    // Its bar, which folds back into the tail.
    {{153.3f, 267.6f, 8.9f}, {194.1f, 257.4f, 9.2f}, {254.3f, 241.0f, 9.1f}, {298.7f, 229.8f, 9.8f}},
    {{298.7f, 229.8f, 9.8f}, {267.3f, 266.2f, 10.1f}, {240.6f, 299.8f, 9.7f}, {209.6f, 340.9f, 9.8f}, {180.1f, 386.5f, 8.4f}},
    // X.
    {{316.8f, 185.2f, 9.5f}, {338.5f, 219.4f, 9.7f}, {377.4f, 276.8f, 9.5f}, {403.7f, 312.4f, 9.3f}, {430.1f, 343.8f, 8.0f}},
    {{465.9f, 144.5f, 9.9f}, {405.4f, 203.4f, 10.4f}, {367.2f, 243.9f, 10.3f}, {313.7f, 302.1f, 10.5f}, {271.7f, 353.6f, 10.2f}},
};
constexpr float kLeft = 43, kTop = 136, kHeight = 258;

struct Segment {
  Point a, b;
  float from, to;  // when it's written
};

float catmull_rom(float a, float b, float c, float d, float t) {
  return 0.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
}

std::vector<Segment> build() {
  constexpr int kSteps = 6;
  std::vector<Segment> out;
  float total = 0;
  for (const auto& s : kStrokes) {
    const int n = static_cast<int>(s.size());
    auto point = [&](int i, float t) {
      const Point &a = s[std::max(0, i - 1)], &b = s[i], &c = s[i + 1], &d = s[std::min(n - 1, i + 2)];
      return Point{(catmull_rom(a.x, b.x, c.x, d.x, t) - kLeft) / kHeight, (catmull_rom(a.y, b.y, c.y, d.y, t) - kTop) / kHeight,
                   catmull_rom(a.r, b.r, c.r, d.r, t) / kHeight};
    };
    for (int i = 0; i + 1 < n; ++i)
      for (int k = 0; k < kSteps; ++k) {
        Segment g{point(i, static_cast<float>(k) / kSteps), point(i, static_cast<float>(k + 1) / kSteps), total, 0};
        total += std::hypot(g.b.x - g.a.x, g.b.y - g.a.y);
        g.to = total;
        out.push_back(g);
      }
  }
  for (Segment& g : out) g.from /= total, g.to /= total;
  return out;
}
}  // namespace

Sample at(float x, float y) {
  static const std::vector<Segment> segments = build();
  Sample best{1e6f, 0};
  for (const Segment& g : segments) {
    const float dx = g.b.x - g.a.x, dy = g.b.y - g.a.y, len = dx * dx + dy * dy;
    const float t = len > 0 ? std::clamp(((x - g.a.x) * dx + (y - g.a.y) * dy) / len, 0.f, 1.f) : 0;
    const float d = std::hypot(x - g.a.x - dx * t, y - g.a.y - dy * t) - (g.a.r + (g.b.r - g.a.r) * t);
    // Where strokes cross, the ink is there once the first one has been written.
    const float when = g.from + (g.to - g.from) * t;
    if (best.distance < 0 && d < 0) best = {std::min(best.distance, d), std::min(best.written, when)};
    else if (d < best.distance) best = {d, when};
  }
  return best;
}

void draw(axtui::Canvas& c, float x, float y, float height, axtui::Color color) {
  const int x0 = static_cast<int>(std::floor(x)) - 1, x1 = static_cast<int>(std::ceil(x + height * kAspect)) + 1;
  const int y0 = static_cast<int>(std::floor(y)) - 1, y1 = static_cast<int>(std::ceil(y + height)) + 1;
  for (int py = y0; py < y1; ++py)
    for (int px = x0; px < x1; ++px) {
      const float d = at((px + 0.5f - x) / height, (py + 0.5f - y) / height).distance * height;
      c.pixel(px, py, color.alpha(std::clamp(0.5f - d, 0.f, 1.f)));
    }
}

}  // namespace logo
