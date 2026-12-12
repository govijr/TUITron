// The prototype of GX's interface, with a scripted agent.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "axtui/png.hpp"
#include "demo.hpp"
#include "view.hpp"

using namespace axtui;

namespace {
const char* kHelp =
    "gx-ui: a prototype of GX's interface. The agent is scripted and changes nothing.\n\n"
    "  --font <name>        use this monospaced font\n"
    "  --no-motion          no animation\n"
    "  --light, --dark      use this instead of the terminal's background\n"
    "  --shot <scene> <file.png> [--size <cols>x<rows>] [--cell <w>x<h>]\n"
    "                       draw a scene without a terminal: start, writing, working, approval, menu, done\n";

Event key(Key k) {
  Event e;
  e.key = k;
  return e;
}

void type(View& v, const char* s, double now) {
  for (; *s; ++s) {
    Event e = key(Key::Char);
    e.text = *s;
    v.event(e, now);
  }
}

// Plays the interface with a clock of its own, so a scene always looks the same.
int shot(View& v, const std::string& scene, const char* path, TermSize size) {
  v.resize(size, std::nullopt);
  Canvas c(size.width(), size.height());
  double now = 0;
  auto until = [&](auto&& done) {
    for (int i = 0; i < 3600; ++i) {
      v.frame(c, now += 1 / 60.0);
      if (done()) return true;
    }
    return false;
  };
  auto play = [&](double s) { until([&, end = now + s] { return now >= end; }); };
  if (scene == "writing") {
    play(1.05);
    return write_png(c, path) ? 0 : 1;
  }
  play(3);
  bool ok = true;
  if (scene == "menu") {
    type(v, "/model ", now);
  } else if (scene != "start") {
    type(v, "make /mode say something when the agent has no modes", now);
    v.event(key(Key::Enter), now);
    if (scene == "working") {
      play(5.1);
    } else if (scene == "approval" || scene == "done") {
      ok = until([&] { return v.approving(); });
      if (scene == "done") {
        play(1);
        type(v, "y", now);
        v.event(key(Key::Enter), now);
        ok = ok && until([&] { return !v.running(); });
      }
    } else {
      std::fprintf(stderr, "gx-ui: there's no scene called %s\n", scene.c_str());
      return 2;
    }
  }
  play(1);
  if (!ok || !write_png(c, path)) {
    std::fprintf(stderr, "gx-ui: couldn't draw %s\n", path);
    return 1;
  }
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  View::Options opt;
  opt.label = "demo";
  opt.motion = !std::getenv("NO_MOTION");
  if (const char* f = std::getenv("AXTUI_FONT")) opt.font = f;
  std::string scene;
  const char* path = nullptr;
  TermSize size{110, 36, 17, 36};
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--no-motion") opt.motion = false;
    else if (a == "--light") opt.background = rgb(0xfafafa);
    else if (a == "--dark") opt.background = rgb(0x0b0b0b);
    else if (a == "--font" && i + 1 < argc) opt.font = argv[++i];
    else if (a == "--shot" && i + 2 < argc) scene = argv[i + 1], path = argv[i + 2], i += 2;
    else if (a == "--size" && i + 1 < argc && std::sscanf(argv[i + 1], "%dx%d", &size.cols, &size.rows) == 2 &&
             size.cols >= 1 && size.rows >= 1 && size.cols <= 1000 && size.rows <= 500) ++i;
    else if (a == "--cell" && i + 1 < argc && std::sscanf(argv[i + 1], "%dx%d", &size.cell_w, &size.cell_h) == 2 &&
             size.cell_w >= 4 && size.cell_h >= 8 && size.cell_w <= 200 && size.cell_h <= 400) ++i;
    else {
      const bool help = a == "--help" || a == "-h";
      std::fputs(kHelp, help ? stdout : stderr);
      return help ? 0 : 2;
    }
  }
  if (path) {
    opt.cwd = "~/Desktop/x/ax";
  } else if (char* cwd = getcwd(nullptr, 0)) {
    opt.cwd = cwd;
    std::free(cwd);
    const char* home = std::getenv("HOME");
    const size_t n = home ? std::strlen(home) : 0;
    if (n && opt.cwd.compare(0, n, home) == 0 && (opt.cwd.size() == n || opt.cwd[n] == '/')) opt.cwd = "~" + opt.cwd.substr(n);
  }
  DemoAgent agent;
  View view(agent, opt);
  if (path) return shot(view, scene, path, size);
  if (std::string e = run(view); !e.empty()) {
    std::fprintf(stderr, "gx-ui: can't start: %s.\nIt works in terminals such as Rex, Ghostty, kitty and WezTerm.\n", e.c_str());
    return 1;
  }
  return 0;
}
