#include "agent.hpp"

#include <cstdlib>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace axhost {

using axtui::wire::Value;

#if defined(_WIN32)

struct Agents::Shared {};
std::string agent_socket(const std::string&) { return {}; }
Agents::Agents(App app, std::function<void()>) : app_(std::move(app)) {}
Agents::~Agents() = default;
bool Agents::available() { return false; }
bool Agents::listen(const std::string&, std::string& error) {
  error = "agents can't use apps on Windows yet";
  return false;
}
void Agents::pump() {}
bool Agents::connected() const { return false; }
void Agents::disconnect() {}

#else

namespace {
constexpr size_t kMaxClients = 8, kMaxPending = 4u << 20;

bool address(const std::string& path, sockaddr_un& a) {
  a = {};
  a.sun_family = AF_UNIX;
  if (path.empty() || path.size() >= sizeof a.sun_path) return false;
  std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
  return true;
}

void quiet(int fd) {
  fcntl(fd, F_SETFD, FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
  const int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#else
  (void)fd;
#endif
}

// Only this user's programs. The folder's permissions say so already; this is in case they've been changed.
bool same_user(int fd) {
#if defined(__APPLE__)
  uid_t uid = 0;
  gid_t gid = 0;
  return getpeereid(fd, &uid, &gid) == 0 && uid == getuid();
#else
  ucred c{};
  socklen_t len = sizeof c;
  return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &c, &len) == 0 && c.uid == getuid();
#endif
}
}  // namespace

std::string agent_socket(const std::string& app_id) {
  const char* home = std::getenv("HOME");
  return home && *home ? std::string(home) + "/.axtui/run/" + app_id + ".sock" : std::string();
}

struct Agents::Shared {
  struct Client {
    int fd = -1;
    axtui::wire::Lines lines{1 << 20};
    std::string out;
    std::string name = "An agent";
    bool approved = false, closing = false;
  };
  std::mutex mu;  // guards clients and inbox
  std::map<int, Client> clients;
  std::vector<std::pair<int, std::string>> inbox;
  int next_id = 1;
  int listener = -1, wake_pipe[2] = {-1, -1};
  std::string path;
  std::function<void()> wake;
  std::thread thread;
  bool stop = false;
  bool refused = false;  // main thread: the user said no, so nobody asks again until the app restarts

  void nudge() {
    const char c = 1;
    [[maybe_unused]] ssize_t n = ::write(wake_pipe[1], &c, 1);
  }

  void run() {
    for (;;) {
      std::vector<pollfd> fds{{wake_pipe[0], POLLIN, 0}, {listener, POLLIN, 0}};
      std::vector<int> ids;
      {
        std::lock_guard lock(mu);
        if (stop) return;
        for (auto it = clients.begin(); it != clients.end();) {
          if (it->second.closing && it->second.out.empty()) {
            ::close(it->second.fd);
            it = clients.erase(it);
            continue;
          }
          fds.push_back({it->second.fd, static_cast<short>(POLLIN | (it->second.out.empty() ? 0 : POLLOUT)), 0});
          ids.push_back(it->first);
          ++it;
        }
      }
      if (::poll(fds.data(), static_cast<nfds_t>(fds.size()), -1) < 0 && errno != EINTR) return;
      if (fds[0].revents) {
        char drain[64];
        while (::read(wake_pipe[0], drain, sizeof drain) == static_cast<ssize_t>(sizeof drain)) {
        }
      }
      if (fds[1].revents & POLLIN) accept_one();
      bool arrived = false;
      for (size_t i = 0; i < ids.size(); ++i)
        if (fds[i + 2].revents) arrived |= serve(ids[i], fds[i + 2].revents);
      if (arrived && wake) wake();
    }
  }

  void accept_one() {
    const int fd = ::accept(listener, nullptr, nullptr);
    if (fd < 0) return;
    quiet(fd);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    std::lock_guard lock(mu);
    if (clients.size() >= kMaxClients || !same_user(fd)) {
      ::close(fd);
      return;
    }
    clients[next_id++].fd = fd;
  }

  // True if there's something for the main thread.
  bool serve(int id, short events) {
    std::lock_guard lock(mu);
    const auto it = clients.find(id);
    if (it == clients.end()) return false;
    Client& c = it->second;
    if (events & POLLOUT) {
      const ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_DONTWAIT
#if defined(MSG_NOSIGNAL)
                                                                     | MSG_NOSIGNAL
#endif
      );
      if (n > 0) c.out.erase(0, static_cast<size_t>(n));
    }
    if (!(events & (POLLIN | POLLHUP | POLLERR))) return false;
    char buf[16 * 1024];
    const ssize_t n = ::recv(c.fd, buf, sizeof buf, 0);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return false;
    if (n <= 0) {
      ::close(c.fd);
      clients.erase(it);
      return true;  // the main thread shows who's connected
    }
    c.lines.feed(buf, static_cast<size_t>(n));
    bool any = false;
    for (std::string line; c.lines.next(line);) inbox.emplace_back(id, std::move(line)), any = true;
    return any;
  }
};

Agents::Agents(App app, std::function<void()> wake) : s_(std::make_unique<Shared>()), app_(std::move(app)) { s_->wake = std::move(wake); }

Agents::~Agents() {
  if (s_->thread.joinable()) {
    {
      std::lock_guard lock(s_->mu);
      s_->stop = true;
    }
    s_->nudge();
    s_->thread.join();
    ::unlink(s_->path.c_str());
  }
  for (auto& [id, c] : s_->clients) ::close(c.fd);
  for (int fd : {s_->listener, s_->wake_pipe[0], s_->wake_pipe[1]})
    if (fd >= 0) ::close(fd);
}

bool Agents::available() { return true; }

bool Agents::listen(const std::string& path, std::string& error) {
  sockaddr_un a;
  if (!address(path, a)) {
    error = "the socket's path is too long: " + path;
    return false;
  }
  // The folder is this user's alone, so no other user can reach the socket.
  const std::string dir = path.substr(0, path.rfind('/')), parent = dir.substr(0, dir.rfind('/'));
  ::mkdir(parent.c_str(), 0700);
  ::mkdir(dir.c_str(), 0700);
  struct stat st{};
  if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || ::chmod(dir.c_str(), 0700) != 0) {
    error = "can't make a private folder at " + dir;
    return false;
  }
  if (const int probe = ::socket(AF_UNIX, SOCK_STREAM, 0); probe >= 0) {
    const bool taken = ::connect(probe, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    ::close(probe);
    if (taken) {
      error = "another copy of the app is open, and agents use that one";
      return false;
    }
  }
  ::unlink(path.c_str());  // left by a copy that crashed
  const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::chmod(path.c_str(), 0600) != 0 || ::listen(fd, 4) != 0 ||
      ::pipe(s_->wake_pipe) != 0) {
    error = std::string("can't listen for agents: ") + std::strerror(errno);
    if (fd >= 0) ::close(fd);
    return false;
  }
  quiet(fd);
  for (int p : s_->wake_pipe) fcntl(p, F_SETFD, FD_CLOEXEC), fcntl(p, F_SETFL, O_NONBLOCK);
  s_->listener = fd;
  s_->path = path;
  s_->thread = std::thread([s = s_.get()] { s->run(); });
  return true;
}

void Agents::pump() {
  std::vector<std::pair<int, std::string>> inbox;
  {
    std::lock_guard lock(s_->mu);
    inbox.swap(s_->inbox);
  }
  for (const auto& [id, line] : inbox) {
    Value m;
    if (!axtui::wire::parse(line, m)) continue;
    std::string name;
    bool approved = false;
    {
      std::lock_guard lock(s_->mu);
      const auto it = s_->clients.find(id);
      if (it == s_->clients.end() || it->second.closing) continue;
      if (m.type() == "hello") {
        // Shown to the user in a dialog: keep it short, and on one line.
        std::string shown;
        for (char c : m.str("name"))
          if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f && shown.size() < 60) shown += c;
        if (!shown.empty() && !it->second.approved) it->second.name = shown;
        continue;
      }
      name = it->second.name, approved = it->second.approved;
    }
    if (m.type() != "call") continue;
    Value result;
    if (!approved && !s_->refused) {
      approved = app_.approve(name);
      s_->refused = !approved;
      std::lock_guard lock(s_->mu);
      if (const auto it = s_->clients.find(id); it != s_->clients.end()) it->second.approved = approved;
    }
    if (!approved) {
      result = Value::object().set("error", "The user doesn't allow agents to use this app. Don't try again unless they ask you to.");
    } else {
      const Value* args = m.get("args");
      result = app_.call(m.str("tool"), args ? *args : Value::object());
    }
    std::lock_guard lock(s_->mu);
    if (const auto it = s_->clients.find(id); it != s_->clients.end()) {
      it->second.out += axtui::wire::dump(Value::message("result").set("id", m.num("id")).set("result", std::move(result))) + "\n";
      if (it->second.out.size() > kMaxPending) it->second.out.clear(), it->second.closing = true;
    }
  }
  if (!inbox.empty()) s_->nudge();
}

bool Agents::connected() const {
  std::lock_guard lock(s_->mu);
  for (const auto& [id, c] : s_->clients)
    if (c.approved && !c.closing) return true;
  return false;
}

void Agents::disconnect() {
  {
    std::lock_guard lock(s_->mu);
    s_->inbox.clear();
    for (auto& [id, c] : s_->clients) c.out.clear(), c.closing = true, c.approved = false;
  }
  s_->nudge();
}

#endif

}  // namespace axhost
