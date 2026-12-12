// The GX wordmark, as pen strokes. It has no size of its own, so it's sharp at any size.
#pragma once
#include "axtui/canvas.hpp"

namespace logo {

constexpr float kAspect = 432.0f / 258.0f;  // width over height

struct Sample {
  float distance;  // to the edge of the ink, where the mark is 1 high. Negative is inside it
  float written;   // when the pen gets here, from 0 to 1
};
// (0, 0) is the mark's top left corner, and (kAspect, 1) its bottom right.
Sample at(float x, float y);

// Draws it solid, `height` pixels tall.
void draw(axtui::Canvas& c, float x, float y, float height, axtui::Color color);

}  // namespace logo
