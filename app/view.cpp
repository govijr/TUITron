#include "view.hpp"

#include <algorithm>
#include <cmath>

#include "axtui/markdown.hpp"
#include "axtui/text.hpp"
#include "axtui/widgets.hpp"
#include "logo.hpp"

using namespace axtui;

namespace {
constexpr double kAnswerDelay = 0.5;  // seconds
constexpr int kMaxCols = 112, kMenuRows = 8, kPreviewLines = 12, kPromptLines = 8;

std::string seconds(double s) {
  char b[32];
  if (s >= 60) std::snprintf(b, sizeof b, "%dm %02ds", static_cast<int>(s) / 60, static_cast<int>(s) % 60);
  else std::snprintf(b, sizeof b, "%.1fs", s);
  return b;
}

std::string tokens(long n) {
  char b[32];
  if (n >= 1000000) std::snprintf(b, sizeof b, "%.1fM", n / 1e6);
  else if (n >= 1000) std::snprintf(b, sizeof b, "%.0fk", n / 1e3);
  else std::snprintf(b, sizeof b, "%ld", n);
  return b;
}

bool blank(const std::string& s) { return s.find_first_not_of(" \n\t") == std::string::npos; }

Rect find(const Node& n, const std::string& id) {
  if (n.id_ == id) return n.rect;
  for (const Node& c : n.children)
    if (Rect r = find(c, id); r.w > 0) return r;
  return {};
}
}  // namespace

View::View(Agent& agent, Options options) : agent_(agent), opt_(std::move(options)) {
  scroll_.sticky = true;
  resize(size_, std::nullopt);
}

void View::resized(const TermSize& size, Terminal& term) {
  term_ = &term;
  resize(size, term.background());
}

void View::resize(const TermSize& size, std::optional<Color> background) {
  if (!font_ || size.cell_w != size_.cell_w) font_ = std::make_unique<Font>(opt_.font, static_cast<float>(size.cell_w));
  size_ = size;
  t_ = Theme::for_background(opt_.background ? *opt_.background : background.value_or(rgb(0x0b0b0b)));
  select_ = {};
  for (Entry& e : entries_) e.stale = true;
}

void View::post(std::function<void(Screen&)> f) {
  {
    std::lock_guard<std::mutex> g(mu_);
    posted_.push_back(std::move(f));
  }
  wake();
}

// ---- what the agent reports ----

View::Entry& View::add(Entry::Kind kind) {
  Entry e;
  e.kind = kind;
  entries_.push_back(std::move(e));
  return entries_.back();
}

View::Entry* View::tool(const std::string& id) {
  for (auto e = entries_.rbegin(); e != entries_.rend(); ++e)
    if (std::find(e->ids.begin(), e->ids.end(), id) != e->ids.end()) return &*e;
  return nullptr;
}

void View::note(const std::string& s, bool warn) {
  Entry& e = add(Entry::Kind::Note);
  e.text = s;
  e.warn = warn;
  scroll_.follow = true;
}

void View::text(const std::string& delta) {
  if (entries_.empty() || entries_.back().kind != Entry::Kind::Reply) add(Entry::Kind::Reply);
  entries_.back().text += delta;
  entries_.back().stale = true;
}

void View::tool_start(const ToolCall& call) {
  if (!entries_.empty() && call.verb == "read") {
    Entry& last = entries_.back();
    if (last.kind == Entry::Kind::Tool && last.call.verb == "read" && !last.result.failed) {
      last.call.target += ", " + call.target;
      last.ids.push_back(call.id);
      ++last.open;
      last.stale = true;
      return;
    }
  }
  Entry& e = add(Entry::Kind::Tool);
  e.call = call;
  e.ids = {call.id};
  e.open = 1;
}

void View::approve(const std::string& id, const std::string& always) {
  Entry* e = tool(id);
  if (!e) return;
  e->pending = e->stale = true;
  approval_ = id;
  always_ = always;
  // What was being typed is a message, not an answer. It comes back afterwards.
  draft_ = editor_.text();
  approval_seen_ = -1;
  editor_.set("");
  show_approval_ = true;
}

void View::tool_end(const std::string& id, const ToolResult& r) {
  Entry* e = tool(id);
  if (!e || e->open == 0) return;
  --e->open;
  e->result.failed = e->result.failed || r.failed;
  e->result.seconds += r.seconds;
  if (!r.output.empty()) e->result.output += (e->result.output.empty() ? "" : "\n") + r.output;
  e->stale = true;
}

void View::context(long used, long size) { used_ = used, window_ = size; }

void View::turn_end(const std::string& why) {
  running_ = false;
  if (!approval_.empty()) {
    approval_.clear();
    editor_.set(draft_);
    draft_.clear();
  }
  for (Entry& e : entries_) {
    if (e.kind != Entry::Kind::Tool || (!e.open && !e.pending)) continue;
    if (e.open) e.result.failed = true, e.result.output = why.empty() ? "no result" : why;
    e.open = 0;
    e.pending = false;
    e.stale = true;
  }
  if (!why.empty()) {
    note(why, true);
    std::string back;
    for (const std::string& q : queued_) back += q + "\n";
    if (!back.empty()) editor_.set(back + editor_.text()), queued_.clear();
  }
}

std::string View::transcript() {
  relayout();
  Selection all{0, 0, 1e6f, content_h_ + 1, true};
  std::vector<Piece> out;
  for (const Entry& e : entries_) selected(e.node, *font_, 0, e.y, all, out);
  return join(std::move(out));
}

// ---- the conversation ----

Node View::build(const Entry& e, size_t index) {
  const float ch = font_->advance(), lh = font_->line_height();
  if (e.kind == Entry::Kind::User)
    return row({axtui::text("›", t_.blue, true).width(ch * 2), axtui::text(visible(e.text), t_.strong, true).grow()});
  if (e.kind == Entry::Kind::Reply) return col({markdown(e.text, {t_, ch, lh})}).indent(ch * 2);
  if (e.kind == Entry::Kind::Note)
    return col({axtui::text(visible(e.text), e.warn ? t_.amber : t_.muted)}).indent(ch * 2);

  const bool done = e.open == 0 && !e.pending;
  const Color mark = e.pending ? t_.amber : !done ? t_.blue : e.result.failed ? t_.red : t_.faint;
  // Someone approving a tool call has to see all of it, so only finished ones are cut short.
  Node what = axtui::text(visible(e.call.target), e.pending ? t_.strong : t_.fg, e.pending);
  if (!e.pending && !e.expanded) what.one_line = true;
  const bool more = !e.result.output.empty() || !e.call.diff.empty();
  const bool open = e.pending || e.expanded || (done && e.result.failed && more);
  std::vector<Node> head;
  head.push_back(axtui::text(open ? "▾" : "▸", mark).width(ch * 2));
  head.push_back(axtui::text(e.call.verb + " ", e.pending ? t_.amber : t_.muted));
  head.push_back(std::move(what).grow());
  long plus = 0, minus = 0;
  for (const DiffLine& d : e.call.diff) plus += d.kind == '+', minus += d.kind == '-';
  if (plus) head.push_back(axtui::text("  +" + std::to_string(plus), t_.green));
  if (minus) head.push_back(axtui::text("  -" + std::to_string(minus), t_.red));
  if (done && e.result.failed) head.push_back(axtui::text("  failed", t_.red));
  if (done && e.result.seconds > 0) head.push_back(axtui::text("  " + seconds(e.result.seconds), t_.faint));

  std::vector<Node> parts;
  parts.push_back(row(std::move(head)).id(more && done ? "tool:" + std::to_string(index) : ""));
  if (open && !e.call.diff.empty()) {
    std::vector<Node> lines;
    for (const DiffLine& d : e.call.diff) {
      const Color c = d.kind == '+' ? t_.green : d.kind == '-' ? t_.red : t_.muted;
      Node l = row({axtui::text(std::string(1, d.kind), c).width(ch * 2),
                    axtui::text(visible(d.text), d.kind == ' ' ? t_.muted : mix(t_.fg, c, 0.35f)).grow()});
      Node box = col({std::move(l)}).pad(ch, 0);
      lines.push_back(d.kind == ' ' ? std::move(box) : std::move(box).fill(c.alpha(t_.dark ? 0.10f : 0.12f), ch * 0.3f));
    }
    parts.push_back(space(lh * 0.35f));
    parts.push_back(col(std::move(lines)).indent(ch));
  }
  if (open && done && !e.result.output.empty()) {
    std::string out = visible(e.result.output);
    if (!e.expanded) {
      size_t end = 0;
      int n = 0;
      while (n < kPreviewLines && (end = out.find('\n', end)) != std::string::npos) ++n, ++end;
      if (end != std::string::npos) out = out.substr(0, end) + "…";
    }
    parts.push_back(row({axtui::text("└", t_.faint).width(ch * 2), axtui::text(out, t_.muted).grow()}).indent(ch * 2));
  }
  return col(std::move(parts)).indent(ch * 2);
}

void View::relayout() {
  const float ch = font_->advance(), lh = font_->line_height();
  // All text shares these edges. Panels reach one character past them.
  const float room = std::max(ch, static_cast<float>(size_.width()) - ch * 6);
  view_.w = std::floor(std::min(room, kMaxCols * ch));
  view_.x = std::floor((size_.width() - view_.w) / 2);
  float y = 0;
  for (size_t i = 0; i < entries_.size(); ++i) {
    Entry& e = entries_[i];
    if (e.stale) {
      e.node = build(e, i);
      e.h = layout(e.node, *font_, view_.w);
      e.stale = false;
    }
    if (i) {
      // Tool calls in a row sit together. Everything else gets some air.
      const bool together = e.kind == Entry::Kind::Tool && entries_[i - 1].kind == Entry::Kind::Tool;
      y += e.kind == Entry::Kind::User ? lh * 1.5f : together ? (e.pending ? lh * 0.6f : lh * 0.1f) : lh * 0.7f;
    }
    e.y = y = std::round(y);
    y += e.h;
  }
  content_h_ = y;
}

void View::toggle(size_t i) {
  if (i >= entries_.size()) return;
  entries_[i].expanded = !entries_[i].expanded;
  entries_[i].stale = true;
  scroll_.follow = false;
  select_ = {};
}

// ---- input ----

std::optional<View::Menu> View::menu() const {
  const std::string& s = editor_.text();
  if (menu_closed_ || !approval_.empty() || s.empty() || s[0] != '/' || s.find('\n') != std::string::npos) return {};
  Menu m;
  auto matches = [&](const std::string& id, const std::string& detail) {
    std::string q = s.substr(m.prefix.size()), hay = id + " " + detail;
    auto lower = [](std::string& x) { for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    lower(q), lower(hay);
    return m.prefix == "/" ? hay.rfind(q, 0) == 0 : hay.find(q) != std::string::npos;
  };
  auto options = [&](const char* prefix, const std::vector<Agent::Option>& all, const std::string& current, const char* what) {
    m.prefix = prefix;
    for (const auto& o : all)
      if (matches(o.id, o.name)) m.items.push_back({o.id, o.name, o.id == current});
    m.empty = all.empty() ? agent_.name() + " has no " + what + " to choose from" : std::string("no matching ") + what;
  };
  if (s.rfind("/model ", 0) == 0) {
    options("/model ", agent_.models(), agent_.model(), "models");
  } else if (s.rfind("/mode ", 0) == 0) {
    options("/mode ", agent_.modes(), agent_.mode(), "modes");
  } else {
    m.prefix = "/";
    for (const Item& i : {Item{"model", "choose a model"}, Item{"mode", "choose a mode"}, Item{"clear", "clear the screen"},
                          Item{"help", "show the keys"}, Item{"exit", "quit"}})
      if (matches(i.id, "")) m.items.push_back(i);
    m.empty = "no such command";
  }
  return m;
}

bool View::command(const std::string& s) {
  if (s == "/exit" || s == "/quit") {
    quit_ = true;
  } else if (s == "/clear") {
    if (running_) note("stop the turn before clearing the screen", true);
    else entries_.clear(), select_ = {};
  } else if (s == "/help") {
    note("enter  send            shift-enter or ctrl-j  new line\n"
         "↑ ↓    earlier prompts  page up, page down     scroll\n"
         "drag   copy text       click a tool call      show or hide its output\n"
         "ctrl-o the latest output   esc or ctrl-c  stop   ctrl-d  quit");
  } else if (s == "/mode") {
    note(agent_.modes().empty() ? agent_.name() + " has no modes to choose from" : "mode: " + agent_.mode());
  } else if (s == "/model") {
    note(agent_.models().empty() ? agent_.name() + " has no models to choose from" : "model: " + agent_.model());
  } else {
    for (bool model : {true, false}) {
      const std::string prefix = model ? "/model " : "/mode ";
      if (s.rfind(prefix, 0) != 0) continue;
      const std::string id = s.substr(prefix.size());
      for (const auto& o : model ? agent_.models() : agent_.modes()) {
        if (o.id != id) continue;
        model ? agent_.set_model(id) : agent_.set_mode(id);
        note((model ? "model: " : "mode: ") + id);
        return true;
      }
      note((model ? agent_.models() : agent_.modes()).empty()
               ? agent_.name() + " has no " + (model ? "models" : "modes") + " to choose from"
               : "there's no " + std::string(model ? "model" : "mode") + " called " + id, true);
      return true;
    }
    return false;
  }
  return true;
}

void View::send(const std::string& s, double now) {
  add(Entry::Kind::User).text = s;
  scroll_.follow = true;
  running_ = true;
  started_ = now;
  agent_.submit(s, now);
}

void View::stop() { agent_.cancel(*this); }

void View::answer(const std::string& s, double now) {
  if (blank(s)) return;  // Enter alone never approves
  Answer a = Answer::Deny;
  std::string feedback;
  if (s == "y" || s == "Y" || s == "yes") a = Answer::Allow;
  else if (!always_.empty() && (s == "a" || s == "A" || s == "always")) a = Answer::Always;
  else if (s != "n" && s != "N" && s != "no") feedback = s;
  if (Entry* e = tool(approval_)) e->pending = false, e->stale = true;
  approval_.clear();
  editor_.set(draft_);
  draft_.clear();
  scroll_.follow = true;
  if (!feedback.empty()) add(Entry::Kind::User).text = feedback;
  agent_.answer(a, feedback, now);
}

void View::enter(double now) {
  if (!approval_.empty()) return answer(editor_.text(), now);
  if (auto m = menu(); m && !m->items.empty()) {
    const std::string id = m->items[std::min(picked_, m->items.size() - 1)].id;
    picked_ = 0;
    if (m->prefix == "/" && (id == "model" || id == "mode")) return editor_.set("/" + id + " ");
    editor_.set(m->prefix + id);
  }
  if (blank(editor_.text())) return;
  std::string s = editor_.take();
  menu_closed_ = false;
  if (s[0] == '/') {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (command(s)) return;
    if (s.find_first_of(" \n/", 1) == std::string::npos) return note("there's no command called " + s, true);
  }
  if (running_) queued_.push_back(s);
  else send(s, now);
}

void View::key(const Event& e, double now) {
  const bool ctrl_c = e.is_ctrl('c');
  if (!ctrl_c) quit_until_ = -1;
  auto m = menu();
  if (ctrl_c) {
    if (running_) stop();
    else if (!editor_.empty()) editor_.set("");
    else if (now < quit_until_) quit_ = true;
    else quit_until_ = now + 2;
  } else if (e.is_ctrl('d') && editor_.empty()) {
    quit_ = true;
  } else if (e.is_ctrl('o')) {
    for (size_t i = entries_.size(); i-- > 0;)
      if (Entry& x = entries_[i]; x.kind == Entry::Kind::Tool && !x.open && !x.pending &&
                                  (!x.result.output.empty() || !x.call.diff.empty()))
        return toggle(i);
  } else if (e.key == Key::Escape) {
    if (m) menu_closed_ = true;
    else if (running_) stop();
  } else if (e.key == Key::PageUp || e.key == Key::PageDown) {
    scroll_.by((e.key == Key::PageUp ? -1 : 1) * view_.h * 0.8f);
  } else if (m && (e.key == Key::Up || e.key == Key::Down)) {
    const size_t n = std::max<size_t>(1, m->items.size());
    picked_ = (std::min(picked_, n - 1) + (e.key == Key::Up ? n - 1 : 1)) % n;
  } else if (m && e.key == Key::Tab) {
    if (!m->items.empty()) {
      const std::string id = m->items[std::min(picked_, m->items.size() - 1)].id;
      editor_.set(m->prefix + id + (m->prefix == "/" && id.rfind("mode", 0) == 0 ? " " : ""));
      picked_ = 0;
    }
  } else if (e.key == Key::Enter && !e.shift && !e.alt) {
    enter(now);
  } else if (!approval_.empty() && (e.key == Key::Up || e.key == Key::Down)) {
    scroll_.by((e.key == Key::Up ? -1 : 1) * font_->line_height());  // an earlier prompt isn't an answer
  } else {
    const std::string before = editor_.text();
    editor_.handle(e);
    if (editor_.text() != before) menu_closed_ = false, picked_ = 0;
  }
}

void View::mouse(const Event& e, double now) {
  mouse_x_ = e.x;
  mouse_y_ = e.y;
  const float lh = font_->line_height();
  const float cx = e.x - view_.x, cy = e.y - view_.y + static_cast<float>(scroll_.y);
  if (e.mouse == Event::Mouse::WheelUp || e.mouse == Event::Mouse::WheelDown) {
    scroll_.by((e.mouse == Event::Mouse::WheelUp ? -1 : 1) * lh * 1.5f);
  } else if (e.mouse == Event::Mouse::Press && e.button == 0) {
    select_ = {};
    if (jump_at_.contains(e.x, e.y)) {
      scroll_.follow = true;
    } else if (e.y >= view_.y && e.y < view_.bottom()) {  // or beside it, in the margins
      select_ = {cx, cy, cx, cy, true};
      dragging_ = true;
    } else if (const std::string* id = hit(bottom_, cx + font_->advance(), e.y - bottom_y_); id && id->rfind("item:", 0) == 0) {
      picked_ = static_cast<size_t>(std::stoul(id->substr(5)));
      enter(now);
    }
  } else if (e.mouse == Event::Mouse::Drag && dragging_) {
    if (e.y < view_.y) scroll_.by(-lh), scroll_.follow = false;
    else if (e.y > view_.bottom()) scroll_.by(lh);
    select_.x1 = cx;
    select_.y1 = cy;
  } else if (e.mouse == Event::Mouse::Release && dragging_) {
    dragging_ = false;
    if (std::hypot(select_.x1 - select_.x0, select_.y1 - select_.y0) < font_->advance() / 2) {
      select_ = {};
      for (size_t i = 0; i < entries_.size(); ++i)
        if (const std::string* id = hit(entries_[i].node, cx, cy - entries_[i].y); id && id->rfind("tool:", 0) == 0)
          return toggle(i);
      return;
    }
    std::vector<Piece> out;
    for (const Entry& x : entries_) selected(x.node, *font_, 0, x.y, select_, out);
    copied_ = join(std::move(out));
    if (blank(copied_)) return;
    if (term_) term_->copy(copied_);
    message_ = "copied";
    message_until_ = now + 1.5;
  }
}

void View::event(const Event& e, double now) {
  // Keys already on their way when a question appears aren't an answer to it.
  const bool stopping = e.is_ctrl('c') || (e.type == Event::Type::Key && e.key == Key::Escape);
  if (!approval_.empty() && e.type != Event::Type::Mouse && !stopping &&
      (approval_seen_ < 0 || now < approval_seen_ + kAnswerDelay))
    return;
  if (e.type == Event::Type::Mouse) mouse(e, now);
  else if (e.type == Event::Type::Key) key(e, now);
  else if (e.type == Event::Type::Paste) editor_.handle(e), menu_closed_ = true;
}

// ---- drawing ----

void View::paint_hero(Paint& p, Rect r, double now) const {
  // Enough rows for the pen to be two or three dots wide, plus space around the mark.
  constexpr int kMarkRows = 36, kRows = kMarkRows + 8;
  constexpr float kWriting = 1.3f, kMinStep = 5;
  // Whole pixels, so every dot of the same size looks the same.
  const float step = std::floor(std::min(r.h / kRows, r.w / (kMarkRows * logo::kAspect + 2)));
  const float mark_h = kMarkRows * step, mark_w = mark_h * logo::kAspect;
  const float mark_x = r.x + (r.w - mark_w) / 2, mark_y = r.y + (r.h - mark_h) / 2;
  if (step < kMinStep) {  // too small for dots
    const float h = std::min(r.h * 0.8f, r.w * 0.8f / logo::kAspect);
    return logo::draw(p.canvas, r.x + (r.w - h * logo::kAspect) / 2, r.y + (r.h - h) / 2, h, t_.strong);
  }
  const int cols = static_cast<int>(r.w / step), rows = std::min(kRows, static_cast<int>(r.h / step));
  const float left = std::floor(r.x + (r.w - cols * step) / 2), top = std::floor(r.y + (r.h - rows * step) / 2);
  const float age = opt_.motion ? static_cast<float>(now - first_frame_) : 100;
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < cols; ++x) {
      const float cx = left + (x + 0.5f) * step, cy = top + (y + 0.5f) * step;
      const logo::Sample s = logo::at((cx - mark_x) / mark_h, (cy - mark_y) / mark_h);
      // How much of this dot's square is ink. Dots on an edge are smaller, which keeps the curves smooth.
      const float ink = std::clamp(0.5f - s.distance * mark_h / step, 0.f, 1.f);
      const float since = age - 0.25f - s.written * kWriting;
      const float shown = std::clamp(since * 12, 0.f, 1.f);
      const float n = noise(x, y);
      const float near = std::max(0.f, 1 - std::hypot(cx - mouse_x_, cy - mouse_y_) / (step * 9));

      // The field fades out towards every side, and gives way to the mark as it's written.
      const float fx = std::fabs(cx - r.x - r.w / 2) / (r.w / 2), fy = std::fabs(cy - r.y - r.h / 2) / (r.h / 2);
      const float fade = std::max(0.f, 1 - fx * fx) * std::max(0.f, 1 - fy * fy * fy * fy);
      const float field = std::clamp(age * 1.4f - fx, 0.f, 1.f) * fade * (1 - ink * shown);
      if (field > 0.01f) {
        Color c = mix(t_.bg, t_.blue, 0.16f + 0.46f * n * n);
        if (n > 0.985f) c = mix(t_.bg, t_.strong, 0.6f);
        p.canvas.dot(cx, cy, step * 0.18f, mix(c, t_.blue, near * 0.8f).alpha(std::min(1.f, field)), near * 0.3f);
      }
      if (ink < 0.08f || since <= 0) continue;
      const float flash = std::max(0.f, 1 - since / 0.35f);  // the pen's trail
      const Color c = mix(mix(t_.blue, t_.strong, ink * ink * (3 - 2 * ink)), t_.blue, flash * 0.75f);
      p.canvas.dot(cx, cy, step * (0.20f + 0.20f * ink) * (1 + 0.25f * flash), c.alpha(shown),
                   0.12f + 0.5f * flash + 0.25f * near);
    }
  }
}

std::string View::doing() const {
  for (auto e = entries_.rbegin(); e != entries_.rend(); ++e)
    if (e->kind == Entry::Kind::Tool && e->open) {
      const std::string& v = e->call.verb;
      return (v == "read" ? "reading" : v == "edit" ? "editing" : v == "run" ? "running" : v == "search" ? "searching" : v) + std::string(" ");
    }
  return !entries_.empty() && entries_.back().kind == Entry::Kind::Reply ? "writing" : "thinking";
}

std::string View::hint(double now) const {
  if (now < quit_until_) return "ctrl-c again to quit";
  if (now < message_until_) return message_;
  if (!approval_.empty()) return "esc stop";
  if (menu()) return "↑↓ move   enter select   esc close";
  if (running_) return "esc stop";
  return "/ commands";
}

Node View::bottom(double now) {
  const float ch = font_->advance(), lh = font_->line_height();
  const bool asking = !approval_.empty();
  std::vector<Node> out;
  if (auto m = menu()) {
    std::vector<MenuItem> items;
    for (const Item& i : m->items)
      items.push_back({(m->prefix == "/" ? "/" : "") + visible(i.id), visible(i.detail), i.current ? "current" : ""});
    out.push_back(axtui::menu({t_, ch, lh}, items, picked_, kMenuRows, std::min(24 * ch, view_.w * 0.5f), m->empty));
    out.push_back(space(lh * 0.5f));
  }
  if (running_ && !asking) {
    const std::string time = std::to_string(static_cast<int>(now - started_)) + "s";
    out.push_back(row({custom(ch * 8, std::round(ch * 1.9f), [this, now](Paint& p, Rect r) {
                         draw_dot_wave(p.canvas, r, 3, opt_.motion ? static_cast<float>(now) : 0.6f, t_.bg, t_.blue, t_.strong);
                       }),
                       axtui::text(doing(), t_.muted), axtui::text(time, t_.faint)})
                      .gap(ch * 1.5f).pad(ch, 0).center());
    out.push_back(space(lh * 0.5f));
  }
  for (const std::string& q : queued_)
    out.push_back(row({axtui::text("next", t_.faint).width(ch * 6), axtui::text(visible(q), t_.muted).clip().grow()}).pad(ch, 0));
  if (asking) {
    const Entry* e = tool(approval_);
    std::vector<Span> keys{{"y", t_.strong, true}, {" yes   ", t_.muted}};
    if (!always_.empty()) keys.insert(keys.end(), {{"a", t_.strong, true}, {" always for " + visible(always_) + "   ", t_.muted}});
    keys.insert(keys.end(), {{"n", t_.strong, true}, {" no   ", t_.muted}, {"then enter", t_.faint}});
    out.push_back(axtui::text("allow this " + (e ? visible(e->call.verb) : "action") + "?", t_.amber, true));
    out.back().pad_x = ch;
    out.push_back(rich(std::move(keys)).pad(ch, 0));
    out.push_back(space(lh * 0.35f));
  }

  // The prompt.
  const Color accent = asking ? t_.amber : t_.blue;
  const float inner = view_.w - ch * 2;
  Editor::Place at;
  std::vector<std::string> lines = editor_.lines(static_cast<int>(inner / ch), &at);
  const int top = std::max(0, at.line - kPromptLines + 1);
  std::string shown;
  for (int i = top; i < std::min(static_cast<int>(lines.size()), top + kPromptLines); ++i)
    shown += (i > top ? "\n" : "") + lines[i];
  const bool empty = editor_.empty();
  const char* ask = asking ? "y, a, n or what to do instead" : running_ ? "add a follow-up" : "ask anything";
  if (asking && always_.empty()) ask = "y, n or what to do instead";
  const int line = at.line - top, column = at.col;
  Node field = custom(0, 0, [this, line, column, accent](Paint& p, Rect r) {
    const float a = p.font.advance(), h = p.font.line_height();
    caret_x_ = r.x + column * a;
    caret_y_ = r.y + (line + 0.5f) * h;
    p.canvas.rect({caret_x_, r.y + line * h + h * 0.16f, std::max(2.f, std::round(a * 0.16f)), h * 0.68f}, accent, a * 0.08f);
  });
  out.push_back(col({row({axtui::text("›", accent, true).width(ch * 2), std::move(field),
                          (empty ? axtui::text(std::string(" ") + ask, t_.faint).clip() : axtui::text(shown, t_.fg)).grow()})})
                    .pad(ch, std::round(lh * 0.45f)).fill(t_.panel, ch));
  out.push_back(space(lh * 0.35f));

  // The footer. Shorter on narrow windows, so it stays on one line.
  std::vector<Node> foot;
  foot.push_back(axtui::text(visible(agent_.model()), t_.muted).clip());
  if (!agent_.mode().empty()) foot.push_back(axtui::text(visible(agent_.mode()), t_.faint).clip());
  foot.push_back(spacer());
  const bool wide = view_.w > ch * 76;
  foot.push_back(axtui::text(hint(now), now < quit_until_ ? t_.amber : t_.faint).clip());
  if (window_ > 0 && view_.w > ch * 48) {
    const float full = static_cast<float>(used_) / window_;
    foot.push_back(dot_meter({t_, ch, lh}, full, 16, full > 0.85f ? t_.amber : t_.blue));
    if (wide) foot.push_back(axtui::text(tokens(used_) + " of " + tokens(window_), t_.faint));
  }
  out.push_back(row(std::move(foot)).gap(ch * 2).pad(ch, 0));
  return col(std::move(out));
}

double View::frame(Canvas& c, double now) {
  if (first_frame_ < 0) first_frame_ = now;
  const double dt = std::min(0.1, now - last_frame_);
  last_frame_ = now;
  std::vector<std::function<void(Screen&)>> posted;
  {
    std::lock_guard<std::mutex> g(mu_);
    posted.swap(posted_);
  }
  for (auto& f : posted) f(*this);
  double next = agent_.tick(*this, now);
  if (!running_ && !queued_.empty()) {
    const std::string s = queued_.front();
    queued_.erase(queued_.begin());
    send(s, now);
    next = agent_.tick(*this, now);
  }
  auto soon = [&](double s) { next = next < 0 ? s : std::min(next, s); };

  Paint p{c, *font_};
  const float ch = font_->advance(), lh = font_->line_height();
  const float W = static_cast<float>(size_.width()), H = static_cast<float>(size_.height());
  c.clear(t_.bg);
  relayout();

  // Header.
  const float head_y = std::round(lh * 0.6f);
  const float mark_h = std::round(lh * 0.72f);
  Node mark = custom(std::ceil(mark_h * logo::kAspect), lh, [&](Paint& q, Rect r) {
    logo::draw(q.canvas, r.x, r.y + std::round((r.h - mark_h) / 2), mark_h, t_.strong);
  });
  Node head = row({std::move(mark), axtui::text(visible(agent_.name()), t_.muted),
                   axtui::text(opt_.label, t_.faint), spacer(), axtui::text(visible(opt_.cwd), t_.faint).clip()});
  if (opt_.label.empty()) head.children.erase(head.children.begin() + 2);
  head.gap_ = ch * 2;
  layout(head, *font_, view_.w);
  paint(head, p, view_.x, head_y);

  // The prompt and everything attached to it.
  bottom_ = bottom(now);
  const float bottom_h = layout(bottom_, *font_, view_.w + ch * 2);
  bottom_y_ = std::round(H - bottom_h - lh * 0.5f);
  view_.y = head_y + lh * 1.7f;
  view_.h = std::max(0.f, bottom_y_ - lh * 0.6f - view_.y);

  // The conversation.
  if (show_approval_) {
    show_approval_ = false;
    scroll_.follow = true;
    // Start a long one at its first line, not its last.
    if (const Entry* e = tool(approval_); e && e->h > view_.h) {
      scroll_.follow = false;
      scroll_.y = scroll_.target = e->y;
    }
  }
  scroll_.fit(view_.h, content_h_);
  if (scroll_.step(dt, opt_.motion)) soon(0);
  const float scrolled = static_cast<float>(scroll_.y), limit = static_cast<float>(scroll_.limit());

  if (entries_.empty()) {
    const float hero = std::min(std::round(lh * 12), view_.h);
    if (hero > lh * 3) {
      const float y = view_.y + std::round((view_.h - hero) * 0.45f);
      paint_hero(p, {view_.x, y, view_.w, hero}, now);
      if (opt_.motion && now - first_frame_ < 2.5) soon(0);
    }
  }
  const float top = std::round(view_.y - scrolled);
  c.push_clip({0, view_.y, W, view_.h});
  for (const Entry& e : entries_) {
    const float y = top + e.y;
    if (y + e.h < view_.y || y > view_.bottom()) continue;
    if (!dragging_ && view_.contains(mouse_x_, mouse_y_))
      if (const std::string* id = hit(e.node, mouse_x_ - view_.x, mouse_y_ - y)) {
        Rect r = find(e.node, *id);
        c.rect({view_.x + r.x - ch, y + r.y, r.w + ch * 2, r.h}, t_.panel, ch * 0.5f);
      }
    Selection s = select_;
    s.y0 -= e.y;
    s.y1 -= e.y;
    paint_selection(e.node, p, view_.x, y, s, t_.blue.alpha(0.35f));
    paint(e.node, p, view_.x, y);
  }
  // Text fades out at the edges where there is more.
  const int edge = static_cast<int>(lh * 1.2f);
  for (int i = 0; i < edge; ++i) {
    const float a = 1 - static_cast<float>(i) / edge;
    if (scrolled > 1) c.rect({0, view_.y + i, W, 1}, t_.bg.alpha(a));
    if (scrolled < limit - 1) c.rect({0, view_.bottom() - 1 - i, W, 1}, t_.bg.alpha(a));
  }
  c.pop_clip();

  jump_at_ = {};
  if (!scroll_.follow && limit - scrolled > lh && view_.h > lh * 2) {
    const std::string s = approval_.empty() ? "↓ latest" : "↓ more to review";
    jump_ = col({axtui::text(s, approval_.empty() ? t_.fg : t_.amber)}).pad(ch * 1.2f, lh * 0.1f).fill(mix(t_.bg, t_.fg, 0.12f), lh);
    const float w = (text_cols(s) + 2.4f) * ch;
    const float h = layout(jump_, *font_, w);
    jump_at_ = {std::round((W - w) / 2), view_.bottom() - h, w, h};
    paint(jump_, p, jump_at_.x, jump_at_.y);
  }
  paint(bottom_, p, view_.x - ch, bottom_y_);

  if (!approval_.empty() && approval_seen_ < 0) approval_seen_ = now;
  if (running_ && approval_.empty()) soon(opt_.motion ? 1 / 30.0 : 1);
  if (now < message_until_) soon(message_until_ - now + 0.01);
  if (now < quit_until_) soon(quit_until_ - now + 0.01);
  return next < 0 ? -1 : std::max(0.0, next);
}
