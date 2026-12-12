// Shows whether W is held, for terminal_test.py.
#include "axtui/axtui.hpp"

int main() {
  axtui::RunOptions o;
  o.loop.held_keys = true;
  return axtui::run([](axtui::Ui& ui) {
    if (ui.down('w')) ui.next_frame(0.05);
    return axtui::text(ui.down('w') ? "held" : "not held", ui.theme.fg);
  }, o);
}
