// A chip: a rounded tile with a short label, the unit of the video's look.
#pragma once
#include <string>

#include "tuitron/canvas.hpp"
#include "tuitron/node.hpp"

namespace sysmon {

struct Chip {
  std::string label;
  tuitron::Color fill, ink;
};

// Draws the chip into `r`, with its label in the middle, cut to fit.
void draw_chip(tuitron::Paint& p, tuitron::Rect r, const Chip& c, float radius);

// `s` cut to at most `cols` columns, keeping whole characters.
std::string fit_label(const std::string& s, int cols);

}  // namespace sysmon
