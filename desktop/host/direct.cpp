#include "direct.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>

#if defined(_WIN32)
#include "win.hpp"
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tuihost {

using tuitron::wire::Value;

namespace {
constexpr int kVersion = 1;
}

#if defined(_WIN32)

Direct::Direct(std::function<void()> wake) : wake_(std::move(wake)) {
  // A name nobody can guess, though only this user could open it anyway.
  unsigned char random[16];
  if (BCryptGenRandom(nullptr, random, sizeof random, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return;
  std::string name = "\\\\.\\pipe\\tuitron-";
  for (unsigned char c : random) name += "0123456789abcdef"[c >> 4], name += "0123456789abcdef"[c & 15];
  from_ = std::make_unique<Endpoint>(wake_), to_ = std::make_unique<Endpoint>(wake_);
  std::string error;
  if (from_->listen(name + "-in", 1, error) && to_->listen(name + "-out", 1, error)) pipe_ = name;
}
Direct::~Direct() = default;
std::string Direct::channel() const { return pipe_; }
void Direct::started() {}
void Direct::read_loop() {}
void Direct::drop_surface() {}
void Direct::resize(const Metrics& m) { metrics_ = m; }

std::vector<Value> Direct::pump(bool& changed) {
  changed = false;
  if (pipe_.empty()) return {};
  for (const auto& c : to_->take()) {
    if (c.closed && c.client == to_client_) to_client_ = 0;
    else if (!c.closed && c.data.empty()) to_client_ = c.client;
  }
  std::vector<Value> out;
  for (const auto& c : from_->take()) {
    if (c.closed) {
      native_ = false;
      outbox_.clear();
    } else if (c.data.empty()) {
      lines_ = tuitron::wire::Lines();
    } else {
      lines_.feed(c.data.data(), c.data.size());
      read_lines(out, changed);
    }
  }
  flush();
  return out;
}

// What's sent before the program has opened its reading end waits for it.
void Direct::flush() {
  if (!to_client_ || outbox_.empty()) return;
  to_->send(to_client_, outbox_);
  outbox_.clear();
}

void Direct::send(const Value& message) {
  if (pipe_.empty()) return;
  outbox_ += tuitron::wire::dump(message) + "\n";
  flush();
  if (outbox_.size() > (1u << 20)) outbox_.clear();
}

#else

std::string Direct::channel() const { return child_ >= 0 ? "3" : ""; }

Direct::Direct(std::function<void()> wake) : wake_(std::move(wake)) {
  int fds[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) return;
  fd_ = fds[0], child_ = fds[1];
  fcntl(fd_, F_SETFD, FD_CLOEXEC);
  fcntl(child_, F_SETFD, FD_CLOEXEC);  // the spawn gives the program its own copy as fd 3
#if defined(SO_NOSIGPIPE)
  const int one = 1;
  setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  // A private folder for the surfaces: only this user can open them.
  std::error_code ec;
  std::string tmpl = (std::filesystem::temp_directory_path(ec) / "tuitron-XXXXXX").string();
  if (mkdtemp(tmpl.data())) dir_ = tmpl;
}

Direct::~Direct() {
  if (fd_ >= 0) shutdown(fd_, SHUT_RDWR);
  if (reader_.joinable()) reader_.join();
  if (fd_ >= 0) ::close(fd_);
  if (child_ >= 0) ::close(child_);
  drop_surface();
  if (!dir_.empty()) {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
}

void Direct::started() {
  if (child_ >= 0) ::close(child_), child_ = -1;
  if (fd_ < 0) return;
  reader_ = std::thread([this] { read_loop(); });
}

void Direct::read_loop() {
  char buf[64 * 1024];
  for (;;) {
    const ssize_t n = ::recv(fd_, buf, sizeof buf, 0);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    bool was_empty;
    {
      std::lock_guard lock(mu_);
      was_empty = inbox_.empty();
      inbox_.append(buf, static_cast<size_t>(n));
    }
    if (was_empty && wake_) wake_();
  }
  closed_ = true;
  if (wake_) wake_();
}

std::vector<Value> Direct::pump(bool& changed) {
  changed = false;
  std::string chunk;
  {
    std::lock_guard lock(mu_);
    chunk.swap(inbox_);
  }
  lines_.feed(chunk.data(), chunk.size());
  std::vector<Value> out;
  read_lines(out, changed);
  if (closed_) native_ = false;
  if (closed_ && active_) {
    active_ = false, changed = true;
    drop_surface();
  }
  flush();
  return out;
}

void Direct::drop_surface() {
  if (surface_.pixels && mapped_) munmap(const_cast<uint8_t*>(surface_.pixels), mapped_);
  surface_.pixels = nullptr;
  mapped_ = 0;
}

void Direct::resize(const Metrics& m) {
  const bool same = m.width == metrics_.width && m.height == metrics_.height && m.cell_w == metrics_.cell_w &&
                    m.cell_h == metrics_.cell_h && m.scale == metrics_.scale && m.background == metrics_.background &&
                    m.foreground == metrics_.foreground;
  if (same && surface_.pixels) return;
  metrics_ = m;
  if (!active_ || dir_.empty() || m.width <= 0 || m.height <= 0) return;

  const uint64_t generation = surface_.generation + 1;
  const int stride = m.width * 4;
  const size_t size = static_cast<size_t>(stride) * static_cast<size_t>(m.height);
  const std::string path = dir_ + "/surface-" + std::to_string(generation);
  const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) return;
  void* p = MAP_FAILED;
  if (ftruncate(fd, static_cast<off_t>(size)) == 0) p = mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0);
  ::close(fd);
  if (p == MAP_FAILED) {
    ::unlink(path.c_str());
    return;
  }
  // The old file goes now; the program keeps its own mapping of it until it moves on.
  if (surface_.generation) ::unlink((dir_ + "/surface-" + std::to_string(surface_.generation)).c_str());
  drop_surface();
  surface_ = {generation, m.width, m.height, stride, static_cast<const uint8_t*>(p)};
  mapped_ = size;
  send(Value::message("surface")
           .set("generation", generation)
           .set("path", path)
           .set("width", m.width)
           .set("height", m.height)
           .set("stride", stride)
           .set("cell_w", m.cell_w)
           .set("cell_h", m.cell_h)
           .set("scale", m.scale)
           .set("background", m.background)
           .set("foreground", m.foreground));
}

void Direct::send(const Value& message) {
  if (fd_ < 0 || closed_) return;
  outbox_ += tuitron::wire::dump(message);
  outbox_ += '\n';
  flush();
}

// Never blocks: what the program hasn't read yet waits here, and goes with the next message or pump.
void Direct::flush() {
  while (!outbox_.empty() && fd_ >= 0 && !closed_) {
    const ssize_t n = ::send(fd_, outbox_.data(), outbox_.size(), MSG_DONTWAIT
#if defined(MSG_NOSIGNAL)
                                                                       | MSG_NOSIGNAL
#endif
    );
    if (n > 0) outbox_.erase(0, static_cast<size_t>(n));
    else if (n < 0 && errno == EINTR) continue;
    else break;
  }
  // A program that stops reading isn't allowed to make the window use unbounded memory.
  if (outbox_.size() > (64u << 20)) outbox_.clear();
}

#endif

// The lines that have arrived: hello and end are handled here, and the rest is for the window.
void Direct::read_lines(std::vector<Value>& out, bool& changed) {
  std::string line;
  while (lines_.next(line)) {
    Value m;
    if (!tuitron::wire::parse(line, m) || m.kind != Value::Kind::Object) continue;  // not ours to fix: skip it
    const std::string t = m.type();
    if (t == "hello") {
      if (m.num("version") < 1) continue;
      auto welcome = Value::message("hello").set("version", kVersion);
      auto features = Value::array();
      for (const auto& f : features_) features.items.emplace_back(f);
      welcome.set("features", std::move(features));
#if defined(_WIN32)
      if (m.flag("draw", true)) continue;  // it gives up waiting, and draws in its terminal
#endif
      if (!m.flag("draw", true)) {
        native_ = true;
        send(welcome);
      } else if (!active_) {
        active_ = changed = true;
        send(welcome);
        // A fresh surface for the program, even if the window hasn't changed.
        const Metrics m2 = metrics_;
        metrics_ = {};
        if (m2.width > 0) resize(m2);
      }
    } else if (t == "end") {
      // The program is done drawing, but the socket stays open (a shell started it, say): the
      // terminal shows again, and a later hello, from it or another program, starts over.
      native_ = false;
      if (active_) {
        active_ = false, changed = true;
        drop_surface();
        metrics_.width = 0;  // the next hello gets a fresh surface
      }
    } else if (connected()) {
      out.push_back(std::move(m));
    }
  }
}

std::vector<Direct::Rect> Direct::rects(const Value& present) const {
  std::vector<Rect> out;
  if (!surface_.pixels || static_cast<uint64_t>(present.num("generation")) != surface_.generation) return out;
  const Value* list = present.get("rects");
  if (!list || list->kind != Value::Kind::Array) return out;
  for (const Value& r : list->items) {
    if (r.kind != Value::Kind::Array || r.items.size() != 4) continue;
    int v[4];
    for (int k = 0; k < 4; ++k) v[k] = static_cast<int>(r.items[k].n);
    const int x0 = std::clamp(v[0], 0, surface_.width), y0 = std::clamp(v[1], 0, surface_.height);
    const int x1 = std::clamp(v[0] + std::max(0, v[2]), 0, surface_.width), y1 = std::clamp(v[1] + std::max(0, v[3]), 0, surface_.height);
    if (x1 > x0 && y1 > y0) out.push_back({x0, y0, x1 - x0, y1 - y0});
  }
  return out;
}

void Direct::presented(const Value& present) {
  send(Value::message("presented").set("generation", present.num("generation")));
}

}  // namespace tuihost
