#include "article.hpp"

#include <cctype>
#include <sstream>

namespace mag {

namespace {

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

bool is_break(const std::string& s) {
  if (s.size() < 3) return false;
  for (char c : s)
    if (c != s[0] && c != ' ') return false;
  return s[0] == '-' || s[0] == '*' || s[0] == '_';
}

}  // namespace

std::string typeset(const std::string& s, char before) {
  std::string out;
  char prev = before;  // the last character that isn't markup
  bool code = false;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (c == '`') code = !code;
    if (code || c == '`') {
      out += c;
      continue;
    }
    if (c == '*' || c == '_') {
      out += c;
      continue;
    }
    const bool opening = prev == 0 || std::isspace(static_cast<unsigned char>(prev)) || prev == '(' || prev == '[' ||
                         prev == '\x94' /* after a dash */ || prev == '"' || prev == '\'';
    if (c == '"') {
      out += opening ? "“" : "”";
    } else if (c == '\'') {
      out += opening ? "‘" : "’";
    } else if (c == '-' && i + 1 < s.size() && s[i + 1] == '-') {
      out += "—";
      while (i + 1 < s.size() && s[i + 1] == '-') ++i;
      prev = '\x94';
      continue;
    } else if (c == '.' && s.compare(i, 3, "...") == 0) {
      out += "…";
      i += 2;
    } else {
      out += c;
    }
    prev = c;
  }
  return out;
}

std::vector<Inline> parse_inline(const std::string& s) {
  std::vector<Inline> out;
  Inline cur;
  auto flush = [&] {
    if (!cur.text.empty()) out.push_back(cur);
    cur.text.clear();
  };
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (c == '`') {
      flush();
      cur.code = !cur.code;
      continue;
    }
    if (!cur.code && c == '*' && i + 1 < s.size() && s[i + 1] == '*') {
      flush();
      cur.bold = !cur.bold;
      ++i;
      continue;
    }
    // An underscore inside a word, as in snake_case, is just an underscore.
    const bool word_before = i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]));
    const bool word_after = i + 1 < s.size() && std::isalnum(static_cast<unsigned char>(s[i + 1]));
    if (!cur.code && (c == '*' || (c == '_' && !(word_before && word_after)))) {
      flush();
      cur.italic = !cur.italic;
      continue;
    }
    cur.text += c;
  }
  flush();
  return out;
}

std::string plain(const std::vector<Inline>& text) {
  std::string s;
  for (const Inline& i : text) s += i.text;
  return s;
}

Article parse(const std::string& markdown) {
  Article a;
  std::vector<std::string> lines;
  {
    std::istringstream in(markdown);
    for (std::string l; std::getline(in, l);) lines.push_back(l);
  }
  std::string para, quote;
  bool body = false;  // past the title, deck and byline
  auto text = [](const std::string& s) { return parse_inline(typeset(trim(s))); };
  auto end_para = [&] {
    if (!trim(para).empty()) {
      if (!body && a.byline.empty() && !a.title.empty() && starts(trim(para), "By ")) {
        a.byline = typeset(trim(para));
      } else {
        a.blocks.push_back({Block::Kind::Paragraph, text(para), ""});
        body = true;
      }
    }
    para.clear();
  };
  auto end_quote = [&] {
    if (!trim(quote).empty()) {
      a.blocks.push_back({Block::Kind::Quote, text(quote), ""});
      body = true;
    }
    quote.clear();
  };
  for (size_t at = 0; at < lines.size(); ++at) {
    const std::string l = trim(lines[at]);
    const bool title_next = at + 1 < lines.size() && starts(trim(lines[at + 1]), "# ");
    if (!starts(l, ">")) end_quote();
    if (l.empty()) {
      end_para();
      continue;
    }
    if (starts(l, "# ")) {
      end_para();
      a.title = typeset(trim(l.substr(2)));
    } else if (starts(l, "##")) {
      end_para();
      const std::string h = trim(l.substr(l.find_first_not_of('#')));
      if (!body && a.deck.empty() && !a.title.empty()) a.deck = typeset(h);
      else a.blocks.push_back({Block::Kind::Heading, text(h), ""}), body = true;
    } else if (starts(l, ">")) {
      end_para();
      quote += " " + trim(l.substr(1));
    } else if (starts(l, "![") && l.find("](") != std::string::npos && l.back() == ')') {
      end_para();
      const size_t mid = l.find("](");
      a.blocks.push_back({Block::Kind::Image, text(l.substr(2, mid - 2)), l.substr(mid + 2, l.size() - mid - 3)});
      body = true;
    } else if (is_break(l)) {
      end_para();
      a.blocks.push_back({Block::Kind::Break, {}, ""});
    } else if (a.title.empty() && a.kicker.empty() && para.empty() && title_next) {
      a.kicker = typeset(l);  // a short line before the title
    } else {
      para += " " + l;
    }
  }
  end_para();
  end_quote();
  return a;
}

}  // namespace mag
