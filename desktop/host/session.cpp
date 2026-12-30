#include "session.hpp"

#include <csignal>
#include <cstdio>
#include <cstring>

namespace tuihost {

namespace {
// How long a program may hold the screen (mode 2026) before it's drawn anyway.
constexpr auto kMaxHold = std::chrono::milliseconds(200);
}  // namespace

Session::Session(Grid grid, Rgb background, Rgb foreground, Hooks hooks) : grid_(grid), hooks_(std::move(hooks)) {
  if (ghostty_terminal_new(nullptr, &term_, grid_.cols, grid_.rows) != GHOSTTY_SUCCESS) {
    std::fprintf(stderr, "tuitron-host: couldn't create the terminal\n");
    std::abort();
  }
  ghostty_terminal_resize(term_, grid_.cols, grid_.rows, grid_.cell_w, grid_.cell_h);
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_USERDATA, this);
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(&on_write_pty));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(&on_size));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, reinterpret_cast<const void*>(&on_title));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(&on_bell));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, reinterpret_cast<const void*>(&on_hold));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, reinterpret_cast<const void*>(&on_notification));
  ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, reinterpret_cast<const void*>(&on_clipboard_write));
  // Reads (OSC 52 "?") have no callback, so they're always refused.
  // libghostty-vt keeps 10 MB of kitty images by default; one frame of a full-screen Retina
  // window drawn by TUItron is more than that, so older tiles would vanish. Ghostty's own app uses 320 MB.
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
  if (!exit_code_ && pty_) {
    // If the window closed first, the program is still running: end it, or the reader never stops.
    const bool ours = !eof_;
    if (ours) pty_->terminate();
    if (reader_.joinable()) reader_.join();
    exit_code_ = pty_->wait();
    if (ours) exit_code_ = 0;  // closing the window is a normal way to quit
  }
  return exit_code_.value_or(0);
}

bool Session::failed(int code) {
#if defined(_WIN32)
  return code != 0 && static_cast<uint32_t>(code) != 0xC000013Au;  // STATUS_CONTROL_C_EXIT
#else
  return code != 0 && code != 128 + SIGHUP && code != 128 + SIGINT && code != 128 + SIGTERM;
#endif
}

void Session::show_exit(const std::string& name) {
  const int code = exit_code();
  std::string how = "stopped with exit code " + std::to_string(code);
#if defined(_WIN32)
  if (code < 0) {
    char hex[16];
    std::snprintf(hex, sizeof hex, "0x%08X", static_cast<unsigned>(code));
    how = std::string("crashed (") + hex + ")";
  }
#else
  if (code > 128 && code < 128 + NSIG) how = std::string("crashed (") + strsignal(code - 128) + ")";
#endif
  // Reset the scroll region (which moves the cursor, so save it), mouse reporting, held drawing and the text style.
  std::string out = "\x1b" "7\x1b[r\x1b" "8\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?2026l\x1b[0m\x1b[?25l";
  // A program that died on the alternate screen may have left the cursor anywhere on it: write below everything.
  GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
  ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
  if (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE) out += "\x1b[" + std::to_string(grid_.rows) + ";1H";
  out += "\r\n\r\n\x1b[1m" + name + " " + how + ".\x1b[0m\r\nPress Return or Esc to close.";
  ghostty_terminal_vt_write(term_, reinterpret_cast<const uint8_t*>(out.data()), out.size());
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

std::string Session::screen_text() const {
  uint16_t cols = 0, rows = 0;
  ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_COLS, &cols);
  ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_ROWS, &rows);
  GhosttyFormatter formatter = nullptr;
  if (!cols || !rows || ghostty_formatter_terminal_new(nullptr, &formatter, term_) != GHOSTTY_SUCCESS) return {};
  const GhosttyFormatterFormat plain = GHOSTTY_FORMATTER_FORMAT_PLAIN;
  const bool yes = true, no = false;
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EMIT, &plain);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &no);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &yes);
  // Row by row, so that empty ones count: a line's number is its row.
  std::string out;
  for (uint16_t y = 0; y < rows; ++y) {
    GhosttyPoint a{}, b{};
    a.tag = b.tag = GHOSTTY_POINT_TAG_ACTIVE;
    a.value.coordinate.y = b.value.coordinate.y = y;
    b.value.coordinate.x = static_cast<uint16_t>(cols - 1);
    GhosttySelection row{};
    if (ghostty_terminal_grid_ref(term_, a, &row.start) == GHOSTTY_SUCCESS && ghostty_terminal_grid_ref(term_, b, &row.end) == GHOSTTY_SUCCESS) {
      ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &row);
      uint8_t* buf = nullptr;
      size_t len = 0;
      if (ghostty_formatter_format_alloc(formatter, nullptr, &buf, &len) == GHOSTTY_SUCCESS && buf) {
        for (size_t i = 0; i < len; ++i)
          if (buf[i] != '\n' && buf[i] != '\r') out += static_cast<char>(buf[i]);
        ghostty_free(nullptr, buf, len);
      }
    }
    out += '\n';
  }
  ghostty_formatter_free(formatter);
  return out;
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

void Session::on_notification(GhosttyTerminal, void* self, const GhosttyTerminalDesktopNotification* n) {
  auto s = static_cast<Session*>(self);
  if (!s->hooks_.notify || !n) return;
  auto str = [](GhosttyString g) { return g.ptr ? std::string(reinterpret_cast<const char*>(g.ptr), g.len) : std::string(); };
  s->hooks_.notify(str(n->title), str(n->body));
}

void Session::on_clipboard_write(GhosttyTerminal, void* self, const GhosttyClipboardWrite* write) {
  auto s = static_cast<Session*>(self);
  GhosttyClipboardWriteReply reply = GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply);
  reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
  // Only the system clipboard, and only text. Clearing it isn't allowed either.
  const GhosttyClipboardContent* text = nullptr;
  if (write->location == GHOSTTY_CLIPBOARD_LOCATION_STANDARD)
    for (size_t i = 0; i < write->contents_len; ++i) {
      const std::string mime(reinterpret_cast<const char*>(write->contents[i].mime.ptr), write->contents[i].mime.len);
      if (mime == "text/plain" || mime.rfind("text/plain;", 0) == 0) text = &write->contents[i];
    }
  if (text && s->hooks_.copy) {
    const std::string data(reinterpret_cast<const char*>(text->data.ptr), text->data.len);
    reply.result = s->hooks_.copy(data) ? GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS : GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;
  }
  write->reply(write, &reply);
}

void Session::on_hold(GhosttyTerminal, void* self, bool held) {
  auto s = static_cast<Session*>(self);
  s->held_ = held;
  if (held) s->held_since_ = std::chrono::steady_clock::now();
}

}  // namespace tuihost
