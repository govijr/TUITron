#include "magazine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "tuitron/text.hpp"

namespace mag {

using tuitron::Item;
using tuitron::LaidLine;
using tuitron::Run;

struct Magazine::Shape {  // something text flows around
  bool circle = false;
  Rect r;
  float cx = 0, cy = 0, radius = 0;
};

struct Magazine::Anchor {  // where a pull quote came in the text
  int page, col;
  float y;
  size_t block;
};

struct Magazine::Type {
  // What the words were measured for.
  float px = 0, title_px = 0;
  Color bg;

  std::unique_ptr<Face> body, italic, bold, bold_italic, code, kicker, title, deck, byline, head, quote, drop, caption, folio;
  float lh = 20, title_lh = 40, deck_lh = 26, quote_lh = 30, caption_lh = 16;
  Prepared kicker_p, title_p, deck_p, byline_p;
  std::vector<Prepared> blocks;  // one for each block of the article; for a picture, its caption
  long drop_block = -1;
  std::string drop_letter, ornament = "⁂";
  Color ink, strong, accent, muted, line;

  // The page, set by compose().
  float W = 0, H = 0, mx = 0, top = 0, bottom = 0, footer = 0, gutter = 0, cw = 0, header_bottom = 0;
  int ncols = 1;
  float base_off = 0;  // from the top of a line to its baseline
  std::vector<std::vector<Shape>> shapes;  // on each page

  struct QuotePlace {
    int page;
    Rect r;
    size_t block;
  };
  std::vector<QuotePlace> quotes;

  float col_x(int col) const { return mx + static_cast<float>(col) * (cw + gutter); }
  float col_top(int page) const { return page == 0 ? header_bottom : top; }
};

namespace {

// Letter-spaced capitals, for the kicker. The spacing is empty boxes between the letters,
// rather than thin-space characters, which many fonts don't have.
Prepared tracked(const std::string& s, Face* f, Color c, float tracking) {
  std::string caps;
  for (size_t i = 0; i < s.size();) {
    char32_t ch = tuitron::decode(s, i);
    if (ch < 128) ch = static_cast<char32_t>(std::toupper(static_cast<int>(ch)));
    tuitron::append_utf8(caps, ch);
  }
  const Prepared words = tuitron::prepare({{caps, f, c}});
  Prepared out;
  for (const Item& it : words.items) {
    if (it.type != Item::Type::Box || it.text.empty()) {
      Item g = it;
      if (g.type == Item::Type::Glue && g.stretch < 1e5f) g.width += tracking * 2, g.stretch = g.shrink = 0;
      out.items.push_back(g);
      continue;
    }
    for (size_t i = 0; i < it.text.size();) {
      if (i > 0) {
        Item gap;
        gap.width = tracking;  // an empty box: drawn as nothing, and no place to break
        out.items.push_back(gap);
      }
      Item letter = it;
      letter.text = std::string(tuitron::next_cluster(it.text, i).bytes);
      letter.width = f->measure(letter.text);
      out.items.push_back(letter);
    }
  }
  for (const Item& it : out.items)
    if (it.type != Item::Type::Penalty && it.stretch < 1e5f) out.natural += it.width;
  return out;
}

}  // namespace

Magazine::Magazine(Article a, std::string dir, Families f)
    : article_(std::move(a)), dir_(std::move(dir)), families_(std::move(f)), type_(new Type) {}
Magazine::~Magazine() = default;

float Magazine::body_px() const { return type_->px; }

void Magazine::measure(float width, float ch, const Theme& theme, const Settings& s) {
  Type& t = *type_;
  const float px = std::round(std::clamp(ch / 0.6f * 1.08f * s.scale, 9.f, 96.f));
  const float title_px = std::round(std::clamp(width * 0.055f, px * 2.4f, px * 4.6f) / 4) * 4;
  if (px == t.px && title_px == t.title_px && t.bg.r == theme.bg.r && t.bg.g == theme.bg.g && t.bg.b == theme.bg.b) return;
  t.px = px;
  t.title_px = title_px;
  t.bg = theme.bg;
  using FS = tuitron::FaceStyle;
  const auto& serif = families_.serif;
  const auto& sans = families_.sans;
  const auto& display = families_.display;
  t.body = std::make_unique<Face>(serif, px);
  t.italic = std::make_unique<Face>(serif, px, FS{false, true});
  t.bold = std::make_unique<Face>(serif, px, FS{true, false});
  t.bold_italic = std::make_unique<Face>(serif, px, FS{true, true});
  t.code = std::make_unique<Face>(std::vector<std::string>{"SF Mono", "Menlo"}, std::round(px * 0.86f));
  t.kicker = std::make_unique<Face>(sans, std::round(px * 0.74f), FS{true, false});
  t.title = std::make_unique<Face>(display, title_px, FS{true, false});
  t.deck = std::make_unique<Face>(serif, std::round(px * 1.3f), FS{false, true});
  t.byline = std::make_unique<Face>(sans, std::round(px * 0.76f));
  t.head = std::make_unique<Face>(sans, std::round(px * 0.98f), FS{true, false});
  t.quote = std::make_unique<Face>(display, std::round(px * 1.55f), FS{false, true});
  t.caption = std::make_unique<Face>(sans, std::round(px * 0.74f), FS{false, true});
  t.folio = std::make_unique<Face>(sans, std::round(px * 0.7f));
  t.lh = std::round(px * 1.42f);
  t.title_lh = std::round(title_px * 1.02f);
  t.deck_lh = std::round(t.deck->px() * 1.3f);
  t.quote_lh = std::round(t.quote->px() * 1.22f);
  t.caption_lh = std::round(t.caption->px() * 1.4f);
  t.base_off = std::round((t.lh - (t.body->ascent() + t.body->descent())) / 2 + t.body->ascent());
  {
    // The drop cap's capitals reach from the first line's top to the third line's baseline.
    Face probe(display, 100, FS{true, false});
    const float want = 2 * t.lh + t.body->cap_height();
    t.drop = std::make_unique<Face>(display, std::round(want / std::max(1.f, probe.cap_height()) * 100), FS{true, false});
  }

  t.ink = theme.fg;
  t.strong = theme.strong;
  t.accent = theme.red;
  t.muted = theme.muted;
  t.line = theme.line;

  auto runs = [&](const std::vector<Inline>& text, Face* plain, Face* it, Face* b, Face* bi, Color c) {
    std::vector<Run> out;
    for (const Inline& in : text) {
      Face* f = in.code ? t.code.get() : in.bold && in.italic ? bi : in.bold ? b : in.italic ? it : plain;
      out.push_back({in.text, f, c});
    }
    return out;
  };
  t.kicker_p = tracked(article_.kicker, t.kicker.get(), t.accent, std::round(t.kicker->px() * 0.16f));
  t.title_p = tuitron::prepare({{article_.title, t.title.get(), t.strong}});
  t.deck_p = tuitron::prepare({{article_.deck, t.deck.get(), t.ink}});
  t.byline_p = tuitron::prepare({{article_.byline, t.byline.get(), t.muted}});

  t.blocks.clear();
  t.drop_block = -1;
  t.drop_letter.clear();
  Block::Kind before = Block::Kind::Heading;  // the last block that takes room in the text
  for (size_t i = 0; i < article_.blocks.size(); ++i) {
    const Block& b = article_.blocks[i];
    std::vector<Run> r;
    float indent = 0;
    switch (b.kind) {
      case Block::Kind::Paragraph: {
        std::vector<Inline> text = b.text;
        if (t.drop_block < 0 && !text.empty() && !text[0].code) {
          // The drop cap: the first letter, with an opening quote before it if there is one.
          std::string& s = text[0].text;
          size_t at = 0;
          t.drop_letter = std::string(tuitron::next_cluster(s, at).bytes);
          if (at < s.size() && (t.drop_letter == "“" || t.drop_letter == "‘"))
            t.drop_letter += std::string(tuitron::next_cluster(s, at).bytes);
          s.erase(0, at);
          t.drop_block = static_cast<long>(i);
        } else if (before == Block::Kind::Paragraph) {
          indent = std::round(px * 1.3f);
        }
        r = runs(text, t.body.get(), t.italic.get(), t.bold.get(), t.bold_italic.get(), t.ink);
        break;
      }
      case Block::Kind::Heading:
        r = runs(b.text, t.head.get(), t.head.get(), t.head.get(), t.head.get(), t.strong);
        break;
      case Block::Kind::Quote:
        r = runs(b.text, t.quote.get(), t.quote.get(), t.quote.get(), t.quote.get(), t.strong);
        break;
      case Block::Kind::Image:
        r = runs(b.text, t.caption.get(), t.caption.get(), t.caption.get(), t.caption.get(), t.muted);
        break;
      case Block::Kind::Break:
        break;
    }
    t.blocks.push_back(tuitron::prepare(r, indent));
    if (b.kind != Block::Kind::Quote) before = b.kind;
  }
}

void Magazine::flow(const Settings& s, std::vector<Anchor>* anchors) {
  Type& t = *type_;
  std::vector<Page>& pages = layout_.pages;
  pages.clear();
  t.shapes.clear();
  const float lh = t.lh, pad = t.px * 0.7f, min_w = std::min(t.cw, t.px * 7);
  auto page_at = [&](int p) -> Page& {
    while (static_cast<int>(pages.size()) <= p) pages.emplace_back(), t.shapes.emplace_back();
    return pages[static_cast<size_t>(p)];
  };
  auto shapes_at = [&](int p) -> std::vector<Shape>& {
    page_at(p);
    return t.shapes[static_cast<size_t>(p)];
  };

  // The stretches of a column, along one line, that nothing covers and that are wide enough
  // for text: on both sides of something in the middle, left to right.
  auto free_runs = [&](int page, int col, float y) {
    std::vector<std::pair<float, float>> open{{t.col_x(col), t.col_x(col) + t.cw}};
    if (static_cast<size_t>(page) < t.shapes.size())
      for (const Shape& sh : t.shapes[static_cast<size_t>(page)]) {
        float a, b;
        if (sh.circle) {
          const float near_y = std::clamp(sh.cy, y, y + lh);
          const float d = std::fabs(sh.cy - near_y);
          if (d >= sh.radius) continue;
          const float half = std::sqrt(sh.radius * sh.radius - d * d);
          a = sh.cx - half - pad, b = sh.cx + half + pad;
        } else {
          if (!(sh.r.y < y + lh && sh.r.bottom() > y)) continue;
          a = sh.r.x - pad, b = sh.r.right() + pad;
        }
        std::vector<std::pair<float, float>> next;
        for (auto [l, r] : open) {
          if (b <= l || a >= r) {
            next.push_back({l, r});
            continue;
          }
          if (a > l) next.push_back({l, a});
          if (b < r) next.push_back({b, r});
        }
        open.swap(next);
      }
    std::vector<std::pair<float, float>> wide;  // start and width
    for (auto [l, r] : open)
      if (r - l >= min_w) wide.push_back({l, r - l});
    return wide;
  };

  struct Cursor {
    int page = 0, col = 0;
    float y = 0;
    int seg = 0;  // the stretches of this line already used
  };
  struct Slot {
    int page, col;
    float x, y, w;
    Cursor after;
  };
  auto advance = [&](Cursor& c) {
    if (++c.col >= t.ncols) c.col = 0, ++c.page;
    c.y = t.col_top(c.page);
    c.seg = 0;
  };
  // Leaves a line that text has only used part of, such as the left side of the circle.
  auto newline = [&](Cursor& c) {
    if (c.seg > 0) c.y += lh, c.seg = 0;
  };
  auto at_top = [&](const Cursor& c) { return c.seg == 0 && c.y <= t.col_top(c.page) + 0.5f; };
  auto ensure = [&](Cursor& c, int lines) {
    newline(c);
    if (c.y + static_cast<float>(lines) * lh > t.bottom + 0.5f) advance(c);
  };
  // The next stretch to set a line in: the rest of this line, then the lines below it, then
  // the next column.
  auto next_slot = [&](Cursor& c) -> Slot {
    for (int guard = 0; guard < 200000 && c.page < 2000; ++guard) {
      if (c.y + lh > t.bottom + 0.5f) {
        advance(c);
        continue;
      }
      const auto runs = free_runs(c.page, c.col, c.y);
      if (c.seg < static_cast<int>(runs.size())) {
        const auto [x, w] = runs[static_cast<size_t>(c.seg)];
        Slot sl{c.page, c.col, x, c.y, w, c};
        if (++sl.after.seg >= static_cast<int>(runs.size())) sl.after.y += lh, sl.after.seg = 0;
        c = sl.after;
        return sl;
      }
      c.y += lh;  // this line is used up, or has no room
      c.seg = 0;
    }
    return {c.page, c.col, t.col_x(c.col), c.y, t.cw, c};
  };

  double ratio_sum = 0;
  int ratio_n = 0;
  layout_.lines = 0;
  // Sets a paragraph from the cursor on, line by line through whatever room the columns have.
  auto set = [&](const Prepared& p, Cursor& c, Justify how, bool body) {
    std::vector<Slot> slots;
    Cursor gen = c;
    const tuitron::Widths widths = [&](int i) {
      while (static_cast<int>(slots.size()) <= i) slots.push_back(next_slot(gen));
      return slots[static_cast<size_t>(i)].w;
    };
    const std::vector<LaidLine> lines = tuitron::break_lines(p, widths, how);
    for (size_t i = 0; i < lines.size(); ++i) {
      const Slot& sl = slots[i];
      Page& pg = page_at(sl.page);
      const float base = sl.y + t.base_off;
      const float ratio = how == Justify::Ragged || lines[i].last ? 0 : lines[i].ratio;
      float prev_end = -1;
      tuitron::place(p, lines[i], how, [&](float x, const Item& it) {
        const float at = sl.x + x;
        if (s.spacing && prev_end >= 0 && at - prev_end > 0.5f)
          pg.gaps.push_back({{prev_end, sl.y + lh * 0.2f, at - prev_end, lh * 0.62f}, ratio});
        pg.words.push_back({it.face, it.text, at, base, it.color});
        prev_end = at + it.width;
      });
      if (body && !lines[i].last) ratio_sum += std::fabs(lines[i].ratio), ++ratio_n;
    }
    if (body) layout_.lines += static_cast<int>(lines.size());
    if (!lines.empty()) {
      const Slot& last = slots[lines.size() - 1];
      c = last.after;
    }
  };

  // Lines of display type, set one under another from `y`; returns where they end.
  auto set_block = [&](const Prepared& p, Face& f, float width, float y, float line_h, bool balance) {
    if (p.items.size() <= 2) return y;
    const float w = balance ? tuitron::balanced_width(p, width) : width;
    const auto lines = tuitron::break_lines(p, [w](int) { return w; }, Justify::Ragged);
    Page& pg = page_at(0);
    float base = y + f.cap_height();
    for (const LaidLine& l : lines) {
      tuitron::place(p, l, Justify::Ragged, [&](float x, const Item& it) {
        pg.words.push_back({it.face, it.text, t.mx + x, std::round(base), it.color});
      });
      base += line_h;
    }
    return base - line_h + f.descent();
  };

  // The head of the first page.
  {
    page_at(0);
    const float full = t.W - 2 * t.mx;
    float y = t.top;
    if (!article_.kicker.empty()) y = set_block(t.kicker_p, *t.kicker, full, y, lh, false) + lh * 0.55f;
    if (!article_.title.empty()) y = set_block(t.title_p, *t.title, full * 0.94f, y, t.title_lh, true) + lh * 0.6f;
    if (!article_.deck.empty())
      y = set_block(t.deck_p, *t.deck, std::min(full, t.px * 40), y, t.deck_lh, true) + lh * 0.55f;
    if (!article_.byline.empty()) y = set_block(t.byline_p, *t.byline, full, y, lh, false) + lh * 0.5f;
    if (y > t.top) {
      page_at(0).rules.push_back({{t.mx, std::round(y), full, std::max(1.f, std::round(t.px / 14))}, t.line});
      y += lh * 0.9f;
    }
    t.header_bottom = std::round(y);
  }

  if (s.orb && layout_.orb_page >= 0) {
    Shape o;
    o.circle = true;
    o.cx = layout_.orb_x, o.cy = layout_.orb_y, o.radius = layout_.orb_r;
    shapes_at(layout_.orb_page).push_back(o);
  }
  if (!anchors)
    for (const auto& q : t.quotes) {
      Shape sh;
      sh.r = q.r;
      shapes_at(q.page).push_back(sh);
      // Rules above and below, and the lines centred between them.
      Page& pg = page_at(q.page);
      pg.quotes.push_back(q.r);
      const float rule = std::max(1.5f, std::round(t.px / 9));
      pg.rules.push_back({{std::round(q.r.x + q.r.w * 0.32f), std::round(q.r.y + lh * 0.2f), std::round(q.r.w * 0.36f), rule}, t.accent});
      pg.rules.push_back({{std::round(q.r.x + q.r.w * 0.32f), std::round(q.r.bottom() - lh * 0.2f), std::round(q.r.w * 0.36f), rule}, t.accent});
      const Prepared& p = t.blocks[q.block];
      const float inner = q.r.w - t.px * 1.2f;
      const float w = tuitron::balanced_width(p, inner);
      const auto lines = tuitron::break_lines(p, [w](int) { return w; }, Justify::Ragged);
      const float text_h = static_cast<float>(lines.size()) * t.quote_lh;
      float base = q.r.y + (q.r.h - text_h) / 2 + (t.quote_lh - t.quote->ascent() - t.quote->descent()) / 2 + t.quote->ascent();
      for (const LaidLine& l : lines) {
        const float x0 = q.r.x + (q.r.w - l.natural) / 2;
        tuitron::place(p, l, Justify::Ragged, [&](float x, const Item& it) {
          pg.words.push_back({it.face, it.text, x0 + x, std::round(base), it.color});
        });
        base += t.quote_lh;
      }
    }

  Cursor c{0, 0, t.col_top(0)};
  for (size_t i = 0; i < article_.blocks.size(); ++i) {
    const Block& b = article_.blocks[i];
    const Prepared& p = t.blocks[i];
    switch (b.kind) {
      case Block::Kind::Paragraph:
        if (static_cast<long>(i) == t.drop_block && !t.drop_letter.empty()) {
          ensure(c, 3);
          Cursor probe = c;
          const Slot first = next_slot(probe);
          c = {first.page, first.col, first.y, 0};
          const float w = t.drop->measure(t.drop_letter);
          Shape sh;
          sh.r = {first.x, first.y, w - pad * 0.5f, 3 * lh - lh * 0.3f};
          shapes_at(first.page).push_back(sh);
          page_at(first.page).words.push_back(
              {t.drop.get(), t.drop_letter, first.x - t.px * 0.05f, first.y + 2 * lh + t.base_off, t.accent});
        }
        set(p, c, s.justify, true);
        break;
      case Block::Kind::Heading:
        // After a break the ornament's own space is enough.
        newline(c);
        if (!at_top(c) && !(i > 0 && article_.blocks[i - 1].kind == Block::Kind::Break)) c.y += lh;
        ensure(c, 3);
        set(p, c, Justify::Ragged, false);
        break;
      case Block::Kind::Quote:
        if (anchors) anchors->push_back({c.page, c.col, c.y, i});
        break;
      case Block::Kind::Image: {
        auto& pic = pictures_[b.path];
        if (!pic) {
          const std::string path = !b.path.empty() && b.path[0] != '/' ? dir_ + "/" + b.path : b.path;
          pic = std::make_shared<tuitron::Picture>(tuitron::load_image(path));
        }
        const auto caption = tuitron::break_lines(p, [&](int) { return t.cw; }, Justify::Ragged);
        float ih = 0;
        if (!pic->full().empty())
          ih = std::min(t.cw * static_cast<float>(pic->full().h) / static_cast<float>(pic->full().w), (t.bottom - t.top) * 0.6f);
        const float total = ih + (caption.empty() ? 0 : lh * 0.3f + static_cast<float>(caption.size()) * t.caption_lh);
        const int rows = std::max(1, static_cast<int>(std::ceil(total / lh)));
        newline(c);
        if (!at_top(c)) c.y += lh;
        ensure(c, rows);
        Page& pg = page_at(c.page);
        const float x = t.col_x(c.col);
        const float iw = ih > 0 ? ih * static_cast<float>(pic->full().w) / static_cast<float>(pic->full().h) : 0;
        if (ih > 0) pg.pics.push_back({pic, {std::round(x), std::round(c.y), std::round(iw), std::round(ih)}});
        float base = c.y + ih + lh * 0.3f + t.caption->ascent();
        for (const LaidLine& l : caption) {
          tuitron::place(p, l, Justify::Ragged, [&](float dx, const Item& it) {
            pg.words.push_back({it.face, it.text, x + dx, std::round(base), it.color});
          });
          base += t.caption_lh;
        }
        c.y += static_cast<float>(rows) * lh + lh;
        break;
      }
      case Block::Kind::Break: {
        newline(c);
        if (!at_top(c)) c.y += lh;
        ensure(c, 2);
        const float w = t.body->measure(t.ornament);
        page_at(c.page).words.push_back({t.body.get(), t.ornament, t.col_x(c.col) + (t.cw - w) / 2, c.y + t.base_off, t.muted});
        c.y += 2 * lh;
        break;
      }
    }
  }
  layout_.spacing = ratio_n ? static_cast<float>(ratio_sum / ratio_n) : 0;
}

const Layout& Magazine::compose(float width, float height, float ch, const Theme& theme, const Settings& s, int orb_page) {
  const auto start = std::chrono::steady_clock::now();
  measure(width, ch, theme, s);
  Type& t = *type_;
  t.W = width;
  t.H = height;
  t.mx = std::round(std::max(t.px * 1.6f, width * 0.05f));
  t.top = std::round(t.lh * 1.3f);
  t.footer = std::round(t.lh * 1.9f);
  t.gutter = std::round(t.px * 1.7f);
  const float avail = width - 2 * t.mx;
  t.ncols = s.columns > 0 ? s.columns
                          : std::clamp(static_cast<int>(std::lround((avail + t.gutter) / (t.px * 24 + t.gutter))), 1, 5);
  t.cw = std::max(t.px * 6, std::floor((avail - t.gutter * static_cast<float>(t.ncols - 1)) / static_cast<float>(t.ncols)));
  // Whole lines from the top, so every column shares one baseline grid.
  t.bottom = t.top + std::floor((height - t.footer - t.top) / t.lh) * t.lh;
  layout_.columns = t.ncols;
  layout_.orb_page = s.orb ? orb_page : -1;
  layout_.orb_x = s.orb_x * width;
  layout_.orb_y = s.orb_y * height;
  layout_.orb_r = t.px * 4.4f;

  // Once to see where the pull quotes come, then again with them in place.
  std::vector<Anchor> anchors;
  flow(s, &anchors);
  t.quotes.clear();
  for (const Anchor& a : anchors) {
    const Prepared& p = t.blocks[a.block];
    float x, w;
    if (t.ncols >= 2) {
      const int g = a.col < t.ncols - 1 ? a.col : a.col - 1;  // the gutter it sits across
      w = std::round(t.cw * 0.9f);
      x = std::round(t.col_x(g) + t.cw + t.gutter / 2 - w / 2);
    } else {
      // One column: narrower, in the middle, with text down both sides if there's room.
      w = t.cw >= t.px * 34 ? std::round(t.cw * 0.46f) : t.cw;
      x = std::round(t.col_x(0) + (t.cw - w) / 2);
    }
    const float inner = w - t.px * 1.2f;
    const float bw = tuitron::balanced_width(p, inner);
    const size_t n = tuitron::break_lines(p, [bw](int) { return bw; }, Justify::Ragged).size();
    const int rows = static_cast<int>(std::ceil((static_cast<float>(n) * t.quote_lh + t.lh * 1.3f) / t.lh));
    const float h = static_cast<float>(rows) * t.lh;
    const float top = t.col_top(a.page);
    float y = a.y + 2 * t.lh;
    y = std::min(y, t.bottom - h);
    y = std::max(y, top);
    y = top + std::floor((y - top) / t.lh) * t.lh;
    // Out of the circle's way: below it if there's room, otherwise above it.
    if (layout_.orb_page == a.page) {
      const float ox = std::clamp(layout_.orb_x, x, x + w), r = layout_.orb_r + t.px * 0.7f;
      const float oy = std::clamp(layout_.orb_y, y, y + h);
      if (std::hypot(ox - layout_.orb_x, oy - layout_.orb_y) < r) {
        const float below = top + std::ceil((layout_.orb_y + r - top) / t.lh) * t.lh;
        const float above = top + std::floor((layout_.orb_y - r - h - top) / t.lh) * t.lh;
        if (below + h <= t.bottom) y = below;
        else if (above >= top) y = above;
      }
    }
    t.quotes.push_back({a.page, {x, y, w, h - t.lh * 0.4f}, a.block});
  }
  flow(s, nullptr);
  if (layout_.pages.empty()) layout_.pages.emplace_back();
  layout_.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  return layout_;
}

void Magazine::paint(Canvas& c, const Theme& theme, const Settings& s, int page, float x, float y) {
  Type& t = *type_;
  if (layout_.pages.empty()) return;
  page = std::clamp(page, 0, static_cast<int>(layout_.pages.size()) - 1);
  const Page& pg = layout_.pages[static_cast<size_t>(page)];
  for (const auto& [r, col] : pg.rules) c.rect({x + r.x, y + r.y, r.w, r.h}, col);
  for (const Pic& p : pg.pics)
    c.image(p.picture->at(static_cast<int>(p.r.w), static_cast<int>(p.r.h)), {x + p.r.x, y + p.r.y, p.r.w, p.r.h}, t.px * 0.2f);
  if (s.spacing)
    for (const Gap& g : pg.gaps) {
      // Stretched spaces in the accent colour, squeezed ones in blue; the more, the stronger.
      const Color col = g.ratio >= 0 ? theme.red : theme.blue;
      const float k = std::min(0.9f, 0.12f + std::fabs(g.ratio) * 0.45f);
      c.rect({x + g.r.x, y + g.r.y, g.r.w, g.r.h}, col.alpha(k), 2);
    }
  for (const Word& w : pg.words) w.face->draw(c, w.text, x + w.x, y + w.baseline, w.color);

  if (s.orb && page == layout_.orb_page) {
    const float r = layout_.orb_r;
    c.dot(x + layout_.orb_x, y + layout_.orb_y, r * 0.62f, theme.red.alpha(0.85f), 0.5f);
    c.dot(x + layout_.orb_x - r * 0.18f, y + layout_.orb_y - r * 0.2f, r * 0.2f, Color{255, 255, 255, 0.35f});
  }

  // The footer: what this is, where you are, and what the keys do.
  Face& f = *t.folio;
  const float fy = y + t.H - t.footer;
  c.rect({x + t.mx, std::round(fy), t.W - 2 * t.mx, 1}, t.line);
  const float base = std::round(fy + (t.footer + f.cap_height()) / 2);
  const char* how = s.justify == Justify::Optimal ? "Knuth–Plass" : s.justify == Justify::Greedy ? "greedy, justified" : "ragged right";
  char stats[160];
  std::snprintf(stats, sizeof stats, "%s  ·  spacing %.2f  ·  %d lines set in %.1f ms", how, layout_.spacing,
                layout_.lines, layout_.ms);
  f.draw(c, stats, x + t.mx, base, theme.muted);
  const std::string folio = std::to_string(page + 1) + " / " + std::to_string(layout_.pages.size());
  const float fw = f.measure(folio);
  f.draw(c, folio, x + (t.W - fw) / 2, base, theme.fg);
  const std::string keys = "← → pages   j justify   c columns   o orb   g spacing   ± size   q quit";
  const float kw = f.measure(keys);
  if (kw < (t.W - fw) / 2 - t.mx - t.px * 2 && f.measure(stats) < (t.W - fw) / 2 - t.mx - t.px)
    f.draw(c, keys, x + t.W - t.mx - kw, base, theme.faint);
}

}  // namespace mag
