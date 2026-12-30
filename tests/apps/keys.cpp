// Shows whether W is held, for terminal_test.py.
#include "tuitron/tuitron.hpp"

int main() {
  tuitron::RunOptions o;
  o.loop.held_keys = true;
  return tuitron::run([](tuitron::Ui& ui) {
    if (ui.down('w')) ui.next_frame(0.05);
    return tuitron::text(ui.down('w') ? "held" : "not held", ui.theme.fg);
  }, o);
}
