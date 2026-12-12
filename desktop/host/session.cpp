#include "session.hpp"

#include <cstdio>

namespace axhost {

namespace {
// How long a program may hold the screen (mode 2026) before it's drawn anyway.
constexpr auto kMaxHold = std::chrono::milliseconds(200);
}  // namespace

Session::Session(Grid grid, Rgb background, Rgb foreground, Hooks hooks) : grid_(grid), hooks_(std::move(hooks)) {
  if (ghostty_terminal_new(nullptr, &term_, grid_.cols, grid_.rows) != GHOSTTY_SUCCESS) {
    std::fprintf(stderr, "axtui-host: couldn't create the terminal\n");
    std::abort();
  }
  ghostty_terminal_resize(term_, grid_.cols, grid_.rows, grid_.cell_w, grid_.cell_h);
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_USERDATA, this);
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(&on_write_pty));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(&on_size));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, reinterpret_cast<const void*>(&on_title));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(&on_bell));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, reinterpret_cast<const void*>(&on_hold));
  // libghostty-vt keeps 10 MB of kitty images by default; one frame of a full-screen Retina
  // window drawn by AXTUI is more than that, so older tiles would vanish. Ghostty's own app uses 320 MB.
  const uint64_t image_limit = 320ull * 1000 * 1000;
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &image_limit);
  const GhosttyColorRgb bg{background.r, background.g, background.b}, fg{foreground.r, foreground.g, foreground.b};
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
}

Session::~Session() {
  if (pty_) {
    pty_->terminate();
    if (reader_.joinable()) reader_.join();
    pty_.reset();
  }
  ghostty_terminal_free(term_);
}

bool Session::start(SpawnOptions options, std::string& error) {
  options.size = {grid_.cols, grid_.rows, grid_.cols * grid_.cell_w, grid_.rows * grid_.cell_h};
  pty_ = Pty::spawn(options, error);
  if (!pty_) return false;
  reader_ = std::thread([this] { read_loop(); });
  return true;
}

void Session::read_loop() {
  char buf[64 * 1024];
  for (;;) {
    const size_t n = pty_->read(buf, sizeof buf);
    if (n == 0) break;
    bool was_empty;
    {
      std::lock_guard lock(mu_);
      was_empty = inbox_.empty();
      inbox_.append(buf, n);
    }
    if (was_empty && hooks_.wake) hooks_.wake();
  }
  eof_ = true;
  if (hooks_.wake) hooks_.wake();
}

bool Session::inbox_empty() const {
  std::lock_guard lock(mu_);
  return inbox_.empty();
}

bool Session::pump() {
  std::string chunk;
  {
    std::lock_guard lock(mu_);
    chunk.swap(inbox_);
  }
  if (chunk.empty()) return false;
  ghostty_terminal_vt_write(term_, reinterpret_cast<const uint8_t*>(chunk.data()), chunk.size());
  return true;
}

int Session::exit_code() {
  if (exit_code_ < 0 && pty_) {
    // If the window closed first, the program is still running: end it, or the reader never stops.
    const bool ours = !eof_;
    if (ours) pty_->terminate();
    if (reader_.joinable()) reader_.join();
    exit_code_ = pty_->wait();
    if (ours) exit_code_ = 0;  // closing the window is a normal way to quit
  }
  return exit_code_ < 0 ? 0 : exit_code_;
}

void Session::resize(Grid grid) {
  const bool same = grid.cols == grid_.cols && grid.rows == grid_.rows && grid.cell_w == grid_.cell_w && grid.cell_h == grid_.cell_h;
  grid_ = grid;
  if (same) return;
  ghostty_terminal_resize(term_, grid_.cols, grid_.rows, grid_.cell_w, grid_.cell_h);
  if (pty_) pty_->resize({grid_.cols, grid_.rows, grid_.cols * grid_.cell_w, grid_.rows * grid_.cell_h});
}

void Session::send(const void* data, size_t len) {
  if (pty_ && len > 0 && !eof_) pty_->write(data, len);
}

bool Session::held() const { return held_ && std::chrono::steady_clock::now() - held_since_ < kMaxHold; }

std::string Session::title() const {
  GhosttyString s{};
  if (ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_TITLE, &s) != GHOSTTY_SUCCESS || !s.ptr) return {};
  return {reinterpret_cast<const char*>(s.ptr), s.len};
}

// The terminal's answers to the program's questions (device status, kitty graphics replies...).
void Session::on_write_pty(GhosttyTerminal, void* self, const uint8_t* data, size_t len) { static_cast<Session*>(self)->send(data, len); }

bool Session::on_size(GhosttyTerminal, void* self, GhosttySizeReportSize* out) {
  const Grid& g = static_cast<Session*>(self)->grid_;
  out->rows = g.rows;
  out->columns = g.cols;
  out->cell_width = g.cell_w;
  out->cell_height = g.cell_h;
  return true;
}

void Session::on_title(GhosttyTerminal, void* self) {
  auto s = static_cast<Session*>(self);
  if (s->hooks_.title_changed) s->hooks_.title_changed();
}

void Session::on_bell(GhosttyTerminal, void* self) {
  auto s = static_cast<Session*>(self);
  if (s->hooks_.bell) s->hooks_.bell();
}

void Session::on_hold(GhosttyTerminal, void* self, bool held) {
  auto s = static_cast<Session*>(self);
  s->held_ = held;
  if (held) s->held_since_ = std::chrono::steady_clock::now();
}

}  // namespace axhost
