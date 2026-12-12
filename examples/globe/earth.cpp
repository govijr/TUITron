#include "earth.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <memory>

namespace globe {

namespace {
constexpr double kDegree = 3.14159265358979323846 / 180;
constexpr int kColumns = 720, kRows = 360;

constexpr uint16_t kRuns[] = {
#include "land.inc"
};

using Map = std::bitset<static_cast<size_t>(kColumns) * kRows>;

std::unique_ptr<Map> read_map() {
  auto map = std::make_unique<Map>();
  size_t at = 0;
  bool land = false;
  for (uint16_t run : kRuns) {
    for (int i = 0; i < run && at < map->size(); ++i, ++at) (*map)[at] = land;
    // Every row starts with sea, though there may be none of it.
    land = run > 0 && at % kColumns == 0 ? false : !land;
  }
  return map;
}
}  // namespace

Vec direction(double latitude, double longitude) {
  const double a = latitude * kDegree, b = longitude * kDegree;
  return {static_cast<float>(std::cos(a) * std::sin(b)), static_cast<float>(std::sin(a)), static_cast<float>(std::cos(a) * std::cos(b))};
}

bool is_land(double latitude, double longitude) {
  static const std::unique_ptr<Map> map = read_map();
  if (!std::isfinite(latitude) || !std::isfinite(longitude)) return false;
  longitude = turn(0, longitude);
  const int row = std::clamp(static_cast<int>((90 - std::clamp(latitude, -90.0, 90.0)) * 2), 0, kRows - 1);
  const int column = std::clamp(static_cast<int>((longitude + 180) * 2), 0, kColumns - 1);
  return (*map)[static_cast<size_t>(row) * kColumns + column];
}

Place sun_overhead(double time) {
  // The approximate solar position from the Astronomical Almanac.
  const double days = time / 86400 - 10957.5;  // since noon on 1 January 2000
  const double anomaly = (357.528 + 0.9856003 * days) * kDegree;
  const double mean = 280.460 + 0.9856474 * days;
  const double ecliptic = (mean + 1.915 * std::sin(anomaly) + 0.020 * std::sin(2 * anomaly)) * kDegree;
  const double tilt = (23.439 - 0.0000004 * days) * kDegree;
  const double declination = std::asin(std::sin(tilt) * std::sin(ecliptic)) / kDegree;
  const double ascension = std::atan2(std::cos(tilt) * std::sin(ecliptic), std::cos(ecliptic)) / kDegree;
  const double sidereal = 280.46062 + 360.98564737 * days;  // at Greenwich
  return {declination, turn(0, ascension - sidereal)};
}

Camera::Camera(double latitude, double longitude)
    : lat_sin_(static_cast<float>(std::sin(latitude * kDegree))),
      lat_cos_(static_cast<float>(std::cos(latitude * kDegree))),
      lon_sin_(static_cast<float>(std::sin(longitude * kDegree))),
      lon_cos_(static_cast<float>(std::cos(longitude * kDegree))) {}

Vec Camera::see(Vec v) const {
  const float x = v.x * lon_cos_ - v.z * lon_sin_;
  const float z = v.x * lon_sin_ + v.z * lon_cos_;
  return {x, v.y * lat_cos_ - z * lat_sin_, v.y * lat_sin_ + z * lat_cos_};
}

bool Camera::locate(float x, float y, Place& out) const {
  const float rest = 1 - x * x - y * y;
  if (!(rest >= 0)) return false;
  const float z = std::sqrt(rest);
  const float up = y * lat_cos_ + z * lat_sin_, near = z * lat_cos_ - y * lat_sin_;
  out.latitude = std::asin(std::clamp(up, -1.f, 1.f)) / kDegree;
  out.longitude = std::atan2(x * lon_cos_ + near * lon_sin_, near * lon_cos_ - x * lon_sin_) / kDegree;
  return true;
}

std::vector<Spot> spots(double degrees) {
  degrees = std::clamp(degrees, 0.4, 30.0);
  std::vector<Spot> out;
  const int rows = static_cast<int>(std::lround(180 / degrees));
  for (int r = 0; r < rows; ++r) {
    const double latitude = 90 - (r + 0.5) * 180 / rows;
    // Fewer towards the poles, so they're always the same distance apart.
    const int n = std::max(1, static_cast<int>(std::lround(360 / degrees * std::cos(latitude * kDegree))));
    for (int i = 0; i < n; ++i) {
      const double longitude = -180 + (i + (r % 2 ? 0.5 : 0.0)) * 360 / n;
      out.push_back({direction(latitude, longitude), is_land(latitude, longitude)});
    }
  }
  return out;
}

double turn(double from, double to) {
  const double d = std::fmod(to - from, 360);
  return d > 180 ? d - 360 : d <= -180 ? d + 360 : d;
}

}  // namespace globe
