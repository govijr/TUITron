// The Earth: where its land is, where the sun is, and how it looks from space.
#pragma once
#include <vector>

namespace globe {

struct Vec {
  float x = 0, y = 0, z = 0;
};
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// A direction from the centre. Degrees, with north and east positive.
Vec direction(double latitude, double longitude);
bool is_land(double latitude, double longitude);

struct Place {
  double latitude = 0, longitude = 0;
};
// Where the sun is overhead, to about a degree. `time` is in seconds since 1970, UTC.
Place sun_overhead(double time);

// Looks straight down at `latitude` and `longitude`. In what it returns, x is to the
// right, y is up, and z is towards the viewer. Points with z above 0 face the viewer.
class Camera {
 public:
  Camera(double latitude, double longitude);
  Vec see(Vec v) const;
  // What's at a point on a globe with a radius of 1. False if it's off the globe.
  bool locate(float x, float y, Place& out) const;

 private:
  float lat_sin_, lat_cos_, lon_sin_, lon_cos_;
};

struct Spot {
  Vec at;
  bool land;
};
// Evenly spaced points over the whole Earth, this many degrees apart.
std::vector<Spot> spots(double degrees);

// The shortest way to turn from one longitude to another, from -180 to 180.
double turn(double from, double to);

}  // namespace globe
