// Sets an article as magazine pages: a headline, columns on a shared baseline grid, a drop
// cap, pull quotes across the gutter, pictures, and a circle that text flows around.
//
// Words are measured once (when the size or colours change). Everything else is laid out
// again on every call, which takes about a millisecond, so the pages can follow the window,
// the settings and the circle as they change.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "article.hpp"
#include "tuitron/tuitron.hpp"
#include "tuitron/face.hpp"
#include "tuitron/flow.hpp"

namespace mag {

using tuitron::Canvas;
using tuitron::Color;
using tuitron::Face;
using tuitron::Justify;
using tuitron::Prepared;
using tuitron::Rect;
using tuitron::Theme;

struct Families {
  std::vector<std::string> serif{"Iowan Old Style", "Charter", "Georgia"};
  std::vector<std::string> sans{"Avenir Next", "Helvetica Neue", "Helvetica"};
  std::vector<std::string> display{"Didot", "Bodoni 72", "Iowan Old Style", "Georgia"};
};

struct Settings {
  int columns = 0;  // 0 picks from the width
  Justify justify = Justify::Optimal;
  float scale = 1;
  bool orb = false;
  float orb_x = 0.62f, orb_y = 0.58f;  // its centre, as a part of the page's width and height
  bool spacing = false;                // tints each space by how far it stretches
};

struct Word {
  Face* face;
  std::string_view text;  // kept by the Magazine until it measures again
  float x, baseline;
  Color color;
};
struct Gap {
  Rect r;
  float ratio;
};
struct Pic {
  std::shared_ptr<tuitron::Picture> picture;
  Rect r;
};
struct Page {
  std::vector<Word> words;
  std::vector<Gap> gaps;
  std::vector<Pic> pics;
  std::vector<std::pair<Rect, Color>> rules;
  std::vector<Rect> quotes;  // where pull quotes are
};

struct Layout {
  std::vector<Page> pages;
  int columns = 1;
  float spacing = 0;  // how uneven the body's spaces are: the average |stretch| of its lines
  int lines = 0;
  double ms = 0;      // how long laying it out took
  float orb_x = 0, orb_y = 0, orb_r = 0;
  int orb_page = -1;
};

class Magazine {
 public:
  // Pictures are found relative to `dir`.
  Magazine(Article a, std::string dir, Families f = {});
  ~Magazine();

  // `ch` is the width of the terminal's own characters, which sets the size of the text.
  // The circle, if it's on, is on `orb_page`.
  const Layout& compose(float width, float height, float ch, const Theme& theme, const Settings& s, int orb_page);
  // Draws a page of the last layout, with its footer.
  void paint(Canvas& c, const Theme& theme, const Settings& s, int page, float x, float y);

  const Article& article() const { return article_; }
  const Layout& layout() const { return layout_; }
  float body_px() const;

 private:
  struct Type;
  struct Shape;
  struct Anchor;
  void measure(float width, float ch, const Theme& theme, const Settings& s);
  void flow(const Settings& s, std::vector<Anchor>* anchors);

  Article article_;
  std::string dir_;
  Families families_;
  std::unique_ptr<Type> type_;
  Layout layout_;
  std::map<std::string, std::shared_ptr<tuitron::Picture>> pictures_;
};

}  // namespace mag
