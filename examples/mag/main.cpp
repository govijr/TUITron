// mag: read Markdown set as magazine pages, in the terminal.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

#include "article.hpp"
#include "tuitron/tuitron.hpp"
#include "tuitron/test.hpp"
#include "magazine.hpp"

using namespace tuitron;
using namespace mag;

namespace {

const char* kHelp =
    "mag: read Markdown set as magazine pages, in the terminal.\n\n"
    "  mag [file.md]              read a file, or - for standard input. Without one, an essay about this\n"
    "  mag --shot <file.png>      draw one page to a picture, without a terminal\n"
    "  --size <cols>x<rows>       the size of that picture, in characters (default 160x48)\n"
    "  --page <n>                 start on this page\n\n"
    "  --columns <n>              1 to 6; the width picks if not given\n"
    "  --justify <how>            optimal (Knuth and Plass, the default), greedy or ragged\n"
    "  --orb                      start with a circle the text flows around; drag it with the mouse\n"
    "  --spacing                  tint each space by how far it stretches\n"
    "  --scale <k>                text this many times the usual size, 0.6 to 2\n"
    "  --serif, --sans, --display <family>   the typefaces\n"
    "  --light, --dark            paper or ink, instead of the terminal's own background\n"
    "  -h, --help                 this\n\n"
    "Keys: ← →, space, Page Up and Down or the wheel turn pages. j changes how lines are justified,\n"
    "c the columns, o shows the circle, g the spacing, + and - the size. q quits.\n"
    "It needs a terminal with the kitty graphics protocol, such as Ghostty, kitty or WezTerm.\n";

struct Options {
  std::string file, shot;
  int cols = 160, rows = 48, page = 0;
  Settings settings;
  Families families;
  std::optional<Color> background;
};

bool read_all(const std::string& path, std::string& out) {
  if (path == "-") {
    out.assign(std::istreambuf_iterator<char>(std::cin), {});
    return true;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream s;
  s << in.rdbuf();
  out = s.str();
  return true;
}

std::string dir_of(const std::string& path) {
  const size_t slash = path.rfind('/');
  return path == "-" || slash == std::string::npos ? "." : path.substr(0, slash);
}

struct Reader {
  Reader(Article a, std::string dir, Families f, Settings settings, int first)
      : mag(std::move(a), std::move(dir), std::move(f)), s(settings), page(first) {}
  Magazine mag;
  Settings s;
  int page = 0;
  bool dragging = false;
  float drag_dx = 0, drag_dy = 0;

  Node view(Ui& ui) {
    const Layout& l0 = mag.layout();
    const int last = std::max(0, static_cast<int>(l0.pages.size()) - 1);
    if (ui.pressed('q') || ui.pressed(Key::Escape)) ui.quit();
    if (ui.pressed(Key::Right) || ui.pressed(Key::PageDown) || ui.pressed(' ') || ui.pressed('l') || ui.pressed('n')) ++page;
    if (ui.pressed(Key::Left) || ui.pressed(Key::PageUp) || ui.pressed(Key::Backspace) || ui.pressed('h') || ui.pressed('p')) --page;
    if (ui.pressed(Key::Home)) page = 0;
    if (ui.pressed(Key::End)) page = last;
    if (const Event* e = ui.event(); e && e->type == Event::Type::Mouse) {
      if (e->mouse == Event::Mouse::WheelDown) ++page;
      if (e->mouse == Event::Mouse::WheelUp) --page;
    }
    if (ui.pressed('j'))
      s.justify = s.justify == Justify::Optimal ? Justify::Greedy : s.justify == Justify::Greedy ? Justify::Ragged : Justify::Optimal;
    if (ui.pressed('c')) s.columns = (s.columns + 1) % 5;
    if (ui.pressed('o')) s.orb = !s.orb;
    if (ui.pressed('g')) s.spacing = !s.spacing;
    if (ui.pressed('+') || ui.pressed('=')) s.scale = std::min(2.f, s.scale * 1.1f);
    if (ui.pressed('-') || ui.pressed('_')) s.scale = std::max(0.6f, s.scale / 1.1f);
    page = std::max(0, page);  // the layout below sets the last page

    const Layout& l = mag.compose(ui.width, ui.height, ui.ch, ui.theme, s, page);
    page = std::clamp(page, 0, static_cast<int>(l.pages.size()) - 1);
    const Theme theme = ui.theme;
    return custom(-1, -1, [this, theme](Paint& p, Rect r) { mag.paint(p.canvas, theme, s, page, r.x, r.y); })
        .on_mouse("page", [this](const Mouse& m) {
          const Layout& l = mag.layout();
          if (m.type == Mouse::Type::Press) {
            const float dx = m.x - l.orb_x, dy = m.y - l.orb_y;
            dragging = s.orb && l.orb_page == page && dx * dx + dy * dy <= l.orb_r * l.orb_r;
            drag_dx = dx, drag_dy = dy;
            if (!dragging) page = std::clamp(page + (m.x > m.w / 2 ? 1 : -1), 0, static_cast<int>(l.pages.size()) - 1);
          } else if (dragging) {
            s.orb_x = std::clamp((m.x - drag_dx) / m.w, 0.f, 1.f);
            s.orb_y = std::clamp((m.y - drag_dy) / m.h, 0.f, 1.f);
            if (m.type == Mouse::Type::Release) dragging = false;
          }
        });
  }
};

}  // namespace

int main(int argc, char** argv) {
  Options o;
  auto family = [](const char* name) { return std::vector<std::string>{name}; };
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool has = i + 1 < argc;
    if (a == "-h" || a == "--help") {
      std::fputs(kHelp, stdout);
      return 0;
    } else if (a == "--shot" && has) {
      o.shot = argv[++i];
    } else if (a == "--size" && has) {
      if (std::sscanf(argv[++i], "%dx%d", &o.cols, &o.rows) != 2 || o.cols < 40 || o.rows < 16 || o.cols > 400 || o.rows > 200) {
        std::fprintf(stderr, "mag: --size takes COLSxROWS, such as 160x48\n");
        return 2;
      }
    } else if (a == "--page" && has) {
      o.page = std::max(1, std::atoi(argv[++i])) - 1;
    } else if (a == "--columns" && has) {
      o.settings.columns = std::clamp(std::atoi(argv[++i]), 1, 6);
    } else if (a == "--justify" && has) {
      const std::string v = argv[++i];
      if (v == "optimal") o.settings.justify = Justify::Optimal;
      else if (v == "greedy") o.settings.justify = Justify::Greedy;
      else if (v == "ragged") o.settings.justify = Justify::Ragged;
      else {
        std::fprintf(stderr, "mag: --justify takes optimal, greedy or ragged\n");
        return 2;
      }
    } else if (a == "--orb") {
      o.settings.orb = true;
    } else if (a == "--spacing") {
      o.settings.spacing = true;
    } else if (a == "--scale" && has) {
      o.settings.scale = std::clamp(static_cast<float>(std::atof(argv[++i])), 0.6f, 2.f);
    } else if (a == "--serif" && has) {
      o.families.serif = family(argv[++i]);
    } else if (a == "--sans" && has) {
      o.families.sans = family(argv[++i]);
    } else if (a == "--display" && has) {
      o.families.display = family(argv[++i]);
    } else if (a == "--light") {
      o.background = rgb(0xf6f1e7);
    } else if (a == "--dark") {
      o.background = rgb(0x121212);
    } else if (!a.empty() && (a[0] != '-' || a == "-") && o.file.empty()) {
      o.file = a;
    } else {
      std::fprintf(stderr, "mag: don't know %s. Try mag --help\n", a.c_str());
      return 2;
    }
  }

  std::string source = kSample;
  if (!o.file.empty() && !read_all(o.file, source)) {
    std::fprintf(stderr, "mag: can't read %s\n", o.file.c_str());
    return 1;
  }
  Reader r(parse(source), dir_of(o.file.empty() ? "." : o.file), o.families, o.settings, o.page);
  RunOptions options;
  options.background = o.background;
  options.loop.fps = 120;

  if (!o.shot.empty()) {
    Tester t([&](Ui& ui) { return r.view(ui); }, TermSize{o.cols, o.rows, 17, 36}, options);
    t.idle();  // the first frame measures; this one has the page clamped to what exists
    if (!t.save(o.shot)) {
      std::fprintf(stderr, "mag: couldn't write %s\n", o.shot.c_str());
      return 1;
    }
    std::printf("%s: page %d of %zu, %d columns, %d lines set in %.2f ms\n", o.shot.c_str(), r.page + 1,
                r.mag.layout().pages.size(), r.mag.layout().columns, r.mag.layout().lines, r.mag.layout().ms);
    return 0;
  }
  return run([&](Ui& ui) { return r.view(ui); }, options);
}
