// mag's line breaking, Markdown and page layout. Nothing here needs a terminal.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>

#include "article.hpp"
#include "tuitron/face.hpp"
#include "tuitron/flow.hpp"
#include "tuitron/test.hpp"
#include "magazine.hpp"

using namespace tuitron;
using namespace mag;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static const char* kText =
    "In olden times when wishing still helped one, there lived a king whose daughters were all beautiful, "
    "but the youngest was so beautiful that the sun itself, which has seen so much, was astonished whenever it "
    "shone in her face. Close by the king's castle lay a great dark forest, and under an old lime-tree in the "
    "forest was a well, and when the day was very warm, the king's child went out into the forest and sat down "
    "by the side of the cool fountain; and when she was bored she took a golden ball, and threw it up on high "
    "and caught it; and this ball was her favorite plaything.";

static std::string words_of(const Prepared& p, const std::vector<LaidLine>& lines, Justify how) {
  std::string out;
  for (const LaidLine& l : lines)
    place(p, l, how, [&](float, const Item& it) { out += it.text + "|"; });
  return out;
}

static void lines_keep_every_word_in_order() {
  Face f({"Iowan Old Style", "Georgia"}, 20);
  const Prepared p = prepare({{kText, &f, {}}});
  std::string all;
  for (const Item& it : p.items)
    if (it.type == Item::Type::Box) all += it.text + "|";
  for (Justify how : {Justify::Optimal, Justify::Greedy, Justify::Ragged}) {
    const auto lines = break_lines(p, [](int) { return 360.f; }, how);
    CHECK(lines.size() > 4);
    CHECK(words_of(p, lines, how) == all);
    CHECK(lines.back().last);
  }
}

static void justified_lines_fill_their_width() {
  Face f({"Iowan Old Style", "Georgia"}, 20);
  const Prepared p = prepare({{kText, &f, {}}});
  // Different widths for different lines, as beside a drop cap.
  auto width = [](int line) { return line < 3 ? 300.f : 380.f; };
  for (Justify how : {Justify::Optimal, Justify::Greedy}) {
    const auto lines = break_lines(p, width, how);
    for (size_t i = 0; i + 1 < lines.size(); ++i) {
      float end = 0;
      place(p, lines[i], how, [&](float x, const Item& it) { end = x + it.width; });
      CHECK(std::fabs(lines[i].width - width(static_cast<int>(i))) < 0.01f);
      CHECK(std::fabs(end - lines[i].width) < 0.5f);
      CHECK(lines[i].ratio >= -1.001f);
    }
  }
  // Ragged lines never go past their width.
  for (const LaidLine& l : break_lines(p, width, Justify::Ragged)) CHECK(l.natural <= l.width + 0.01f);
}

static void optimal_spacing_is_more_even_than_greedy() {
  Face f({"Iowan Old Style", "Georgia"}, 20);
  std::string text;
  for (int i = 0; i < 4; ++i) text += std::string(kText) + " ";
  const Prepared p = prepare({{text, &f, {}}});
  for (float w : {260.f, 340.f, 420.f}) {
    const auto opt = break_lines(p, [w](int) { return w; }, Justify::Optimal);
    const auto greedy = break_lines(p, [w](int) { return w; }, Justify::Greedy);
    // Knuth and Plass minimise the sum of cubes; the average of |ratio| follows closely.
    double a = 0, b = 0;
    for (const auto& l : opt) if (!l.last) a += std::pow(std::fabs(l.ratio), 3);
    for (const auto& l : greedy) if (!l.last) b += std::pow(std::fabs(l.ratio), 3);
    CHECK(a <= b + 1e-6);
    CHECK(looseness(opt) < looseness(greedy) + 0.05f);
  }
}

static void breaks_after_hyphens_and_dashes() {
  Face f({"Iowan Old Style", "Georgia"}, 20);
  const Prepared p = prepare({{"well-known — and—yes", &f, {}}});
  int pieces = 0, penalties = 0;
  for (const Item& it : p.items) {
    if (it.type == Item::Type::Box) ++pieces;
    if (it.type == Item::Type::Penalty && it.flagged) ++penalties;
  }
  CHECK(pieces == 5);  // well- | known | — | and— | yes
  CHECK(penalties == 2);
  // Too narrow for the whole word: it breaks after the hyphen.
  const Prepared q = prepare({{"well-known", &f, {}}});
  const auto lines = break_lines(q, [&](int) { return f.measure("well-") + 2; }, Justify::Ragged);
  CHECK(lines.size() == 2);
}

static void runs_join_into_words() {
  Face plain({"Iowan Old Style", "Georgia"}, 20), italic({"Iowan Old Style", "Georgia"}, 20, {false, true});
  const Prepared p = prepare({{"an ", &plain, {}}, {"italic", &italic, {}}, {", then", &plain, {}}});
  // "italic" and "," are one word in two styles: no space between them.
  std::vector<std::string> seq;
  for (const Item& it : p.items)
    seq.push_back(it.type == Item::Type::Box ? it.text : it.type == Item::Type::Glue ? "_" : "!");
  const std::vector<std::string> want{"an", "_", "italic", ",", "_", "then", "_", "!"};
  CHECK(seq == want);
}

static void balanced_headlines() {
  Face f({"Didot", "Georgia"}, 60, {true, false});
  const Prepared p = prepare({{"The Grid Was Never the Point of It", &f, {}}});
  const float w = balanced_width(p, 700);
  const auto full = break_lines(p, [](int) { return 700.f; }, Justify::Ragged);
  const auto even = break_lines(p, [w](int) { return w; }, Justify::Ragged);
  CHECK(w <= 700);
  CHECK(full.size() == even.size());
  if (even.size() == 2) CHECK(std::fabs(even[0].natural - even[1].natural) < std::fabs(full[0].natural - full[1].natural) + 1);
}

static void parses_markdown() {
  const Article a = parse(
      "A KICKER\n# Title here\n## The deck\nBy Someone\n\nFirst \"quoted\" para -- with *italic* and **bold**.\n"
      "It's still the same para with snake_case.\n\n## A heading\n> Pull\n> quote\n\n![Cap](x.png)\n\n---\n\nLast.\n");
  CHECK(a.kicker == "A KICKER");
  CHECK(a.title == "Title here");
  CHECK(a.deck == "The deck");
  CHECK(a.byline == "By Someone");
  CHECK(a.blocks.size() == 6);
  if (a.blocks.size() == 6) {
    CHECK(a.blocks[0].kind == Block::Kind::Paragraph);
    const std::string p = plain(a.blocks[0].text);
    CHECK(p.find("“quoted”") != std::string::npos);
    CHECK(p.find("—") != std::string::npos);
    CHECK(p.find("It’s") != std::string::npos);
    CHECK(p.find("snake_case") != std::string::npos);
    bool italic = false, bold = false;
    for (const Inline& in : a.blocks[0].text) italic |= in.italic && in.text == "italic", bold |= in.bold && in.text == "bold";
    CHECK(italic && bold);
    CHECK(a.blocks[1].kind == Block::Kind::Heading);
    CHECK(a.blocks[2].kind == Block::Kind::Quote && plain(a.blocks[2].text) == "Pull quote");
    CHECK(a.blocks[3].kind == Block::Kind::Image && a.blocks[3].path == "x.png");
    CHECK(a.blocks[4].kind == Block::Kind::Break);
    CHECK(a.blocks[5].kind == Block::Kind::Paragraph);
  }
  // No title: the first line is a paragraph, not a kicker.
  CHECK(parse("Just text.\n").kicker.empty());
}

static bool overlaps(const Word& w, Rect r) {
  const float width = w.face->measure(w.text);
  return w.x < r.right() && w.x + width > r.x && w.baseline - w.face->ascent() * 0.7f < r.bottom() && w.baseline > r.y;
}

static void pages_keep_text_clear_of_the_orb_and_quotes() {
  const Article a = parse(kSample);
  std::map<std::string, int> want;  // every word of the body, counted
  for (const Block& b : a.blocks)
    if (b.kind == Block::Kind::Paragraph) {
      std::istringstream in(plain(b.text));
      for (std::string w; in >> w;) ++want[w];
    }
  for (int cols : {0, 1, 3}) {
    Magazine m(a, ".");
    Settings s;
    s.columns = cols;
    s.orb = true;
    s.orb_x = 0.5f, s.orb_y = 0.6f;
    const Theme theme = Theme::for_background(rgb(0x111111));
    const Layout& l = m.compose(160 * 17, 48 * 36, 17, theme, s, 0);
    CHECK(!l.pages.empty());
    CHECK(l.columns == (cols ? cols : l.columns));
    CHECK(l.ms < 200);
    const float r = l.orb_r;
    int body_words = 0;
    for (size_t p = 0; p < l.pages.size(); ++p)
      for (const Word& w : l.pages[p].words) {
        CHECK(w.x >= 0 && w.x + w.face->measure(w.text) <= 160 * 17 + 1);
        CHECK(w.baseline <= 48 * 36);
        // A word in two styles, such as *m*, is two pieces: count those with letters in.
        if (w.face->px() == m.body_px() &&
            std::any_of(w.text.begin(), w.text.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)); }))
          ++body_words;
        // Nothing is set under the circle.
        if (static_cast<int>(p) == l.orb_page && w.face->px() == m.body_px()) {
          const float width = w.face->measure(w.text);
          const float cx = std::clamp(l.orb_x, w.x, w.x + width), cy = std::clamp(l.orb_y, w.baseline - w.face->ascent(), w.baseline);
          CHECK(std::hypot(cx - l.orb_x, cy - l.orb_y) >= r * 0.98f);
        }
      }
    // Every word of the body is set once; a word with a hyphen or dash inside is set as two.
    int total = 0;
    for (const auto& [w, n] : want) {
      int pieces = 1;
      for (size_t i = 1; i + 1 < w.size(); ++i)
        if (w[i] == '-' || (w.compare(i, 2, "\xE2\x80") == 0 && (w[i + 2] == '\x93' || w[i + 2] == '\x94') && i + 3 < w.size()))
          ++pieces;
      total += n * pieces;
    }
    CHECK(body_words == total);
    if (body_words != total) std::printf("  %d words set, %d in the text\n", body_words, total);
  }
  // Quotes: no body word overlaps the area between a quote's rules.
  Magazine m(a, ".");
  Settings s;
  const Layout& l = m.compose(160 * 17, 48 * 36, 17, Theme::for_background(rgb(0x111111)), s, 0);
  int quotes = 0, quote_words = 0;
  for (const Page& pg : l.pages) {
    quotes += static_cast<int>(pg.quotes.size());
    for (const Word& w : pg.words) {
      const bool in_quote = w.face->style().italic && w.face->px() > m.body_px() * 1.4f;
      quote_words += in_quote;
      if (!in_quote && w.face->px() == m.body_px())
        for (const Rect& q : pg.quotes) CHECK(!overlaps(w, q));
    }
  }
  CHECK(quotes == 2);
  CHECK(quote_words > 10);
}

// In a wide column, text runs down both sides of the circle and of a pull quote: a line is
// set on the left, then goes on to the right of the same line.
static void text_flows_down_both_sides() {
  const Article a = parse(kSample);
  Magazine m(a, ".");
  Settings s;
  s.columns = 1;
  s.orb = true;
  s.orb_x = 0.5f, s.orb_y = 0.62f;
  const Layout& l = m.compose(160 * 17, 48 * 36, 17, Theme::for_background(rgb(0x111111)), s, 0);
  const Page& pg = l.pages[0];
  int both = 0;
  std::map<float, std::vector<const Word*>> by_line;
  for (const Word& w : pg.words)
    if (w.face->px() == m.body_px()) by_line[w.baseline].push_back(&w);
  for (const auto& [base, words] : by_line) {
    if (std::fabs(base - l.orb_y) > l.orb_r * 0.7f) continue;
    bool left = false, right = false, in_order = true;
    for (const Word* w : words) {
      if (w->x + w->face->measure(w->text) < l.orb_x - l.orb_r) left = true;
      if (w->x > l.orb_x + l.orb_r) right = true;
      if (left && right && w->x < l.orb_x) in_order = false;  // left side comes first
      if (!left && w->x > l.orb_x) right = true;
    }
    if (left && right) ++both;
    CHECK(in_order);
  }
  CHECK(both >= 3);
  // A pull quote in one wide column sits in the middle, with text either side.
  int sides = 0;
  for (const Page& page : l.pages)
    for (const Rect& q : page.quotes) {
      CHECK(q.w < 160 * 17 * 0.6f);
      bool left = false, right = false;
      for (const Word& w : page.words)
        if (w.face->px() == m.body_px() && w.baseline > q.y + q.h * 0.3f && w.baseline < q.bottom() - q.h * 0.3f) {
          left |= w.x + w.face->measure(w.text) <= q.x;
          right |= w.x >= q.right();
        }
      sides += left && right;
    }
  CHECK(sides >= 1);
  // Pull quotes keep out of the circle's way.
  for (const Rect& q : l.pages[static_cast<size_t>(l.orb_page)].quotes) {
    const float cx = std::clamp(l.orb_x, q.x, q.right()), cy = std::clamp(l.orb_y, q.y, q.bottom());
    CHECK(std::hypot(cx - l.orb_x, cy - l.orb_y) >= l.orb_r);
  }
}

static void draws_a_page() {
  Magazine m(parse(kSample), ".");
  Settings s;
  s.orb = true;
  Tester t([&](Ui& ui) {
    const Layout& l = m.compose(ui.width, ui.height, ui.ch, ui.theme, s, 0);
    (void)l;
    const Theme theme = ui.theme;
    return custom(-1, -1, [&m, &s, theme](Paint& p, Rect r) { m.paint(p.canvas, theme, s, 0, r.x, r.y); });
  }, TermSize{120, 40, 9, 18});
  // Something was drawn: many pixels differ from the background.
  const Canvas& c = t.canvas();
  int inked = 0;
  for (int y = 0; y < c.height(); y += 3)
    for (int x = 0; x < c.width(); x += 3) {
      const uint8_t* px = c.row(y) + x * 4;
      if (px[0] > 0x40 || px[1] > 0x40 || px[2] > 0x40) ++inked;
    }
  CHECK(inked > 1000);
}

int main() {
  lines_keep_every_word_in_order();
  justified_lines_fill_their_width();
  optimal_spacing_is_more_even_than_greedy();
  breaks_after_hyphens_and_dashes();
  runs_join_into_words();
  balanced_headlines();
  parses_markdown();
  pages_keep_text_clear_of_the_orb_and_quotes();
  text_flows_down_both_sides();
  draws_a_page();
  if (failures) std::printf("%d failed\n", failures);
  else std::printf("mag: all passed\n");
  return failures ? 1 : 0;
}
