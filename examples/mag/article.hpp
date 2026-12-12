// An article, read from a little Markdown:
//
//   A KICKER            a short line before the title
//   # The title
//   ## A deck, the line that sells the story
//   By Someone          right after the title or deck
//
//   Paragraphs, with *italic*, **bold** and `code`.
//   ## A section heading
//   > A pull quote, set large across the columns
//   ![A caption](picture.jpg)
//   ---                 a break between sections
//
// Straight quotes become curly, -- and --- become dashes, and ... an ellipsis.
#pragma once
#include <string>
#include <vector>

namespace mag {

struct Inline {
  std::string text;
  bool italic = false, bold = false, code = false;
};

struct Block {
  enum class Kind { Paragraph, Heading, Quote, Image, Break };
  Kind kind = Kind::Paragraph;
  std::vector<Inline> text;
  std::string path;  // for Image; its caption is `text`
};

struct Article {
  std::string kicker, title, deck, byline;
  std::vector<Block> blocks;
};

Article parse(const std::string& markdown);
std::vector<Inline> parse_inline(const std::string& s);
// Curly quotes, dashes and ellipses. `before` is the character before `s`, or 0.
std::string typeset(const std::string& s, char before = 0);
std::string plain(const std::vector<Inline>& text);

// An essay about setting type in a terminal, shown when no file is given.
extern const char* kSample;

}  // namespace mag
