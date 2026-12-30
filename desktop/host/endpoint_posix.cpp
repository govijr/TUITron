#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <utility>

#include "endpoint.hpp"

namespace tuihost {

namespace {
constexpr size_t kMaxPending = 4u << 20;  // a client that stops reading is dropped, not kept for

void quiet(int fd) {
  fcntl(fd, F_SETFD, FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
  const int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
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

struct Endpoint::Impl {
  struct Client {
    int fd = -1;
    std::string out;
    bool closing = false;
  };
  std::mutex mu;  // guards the rest, but for the listener
  std::map<int, Client> clients;
  std::vector<Chunk> inbox;
  int next_id = 1, listener = -1, wake_pipe[2] = {-1, -1};
  size_t most = 1;
  std::string path;
  std::function<void()> wake;
  std::thread thread;
  bool stop = false;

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
      bool any = false;
      if (fds[1].revents & POLLIN) any |= accept_one();
      for (size_t i = 0; i < ids.size(); ++i)
        if (fds[i + 2].revents) any |= serve(ids[i], fds[i + 2].revents);
      if (any && wake) wake();
    }
  }

  bool accept_one() {
    const int fd = ::accept(listener, nullptr, nullptr);
    if (fd < 0) return false;
    quiet(fd);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    std::lock_guard lock(mu);
    if (clients.size() >= most || !same_user(fd)) {
      ::close(fd);
      return false;
    }
    clients[next_id].fd = fd;
    inbox.push_back({next_id++, "", false});
    return true;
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
      const bool told = c.closing;
      clients.erase(it);
      if (!told) inbox.push_back({id, "", true});
      return !told;
    }
    if (c.closing) return false;
    inbox.push_back({id, std::string(buf, static_cast<size_t>(n)), false});
    return true;
  }
};

Endpoint::Endpoint(std::function<void()> wake) : p_(std::make_unique<Impl>()) { p_->wake = std::move(wake); }

Endpoint::~Endpoint() {
  if (p_->thread.joinable()) {
    {
      std::lock_guard lock(p_->mu);
      p_->stop = true;
    }
    p_->nudge();
    p_->thread.join();
    ::unlink(p_->path.c_str());
  }
  for (auto& [id, c] : p_->clients) ::close(c.fd);
  for (int fd : {p_->listener, p_->wake_pipe[0], p_->wake_pipe[1]})
    if (fd >= 0) ::close(fd);
}

bool Endpoint::listen(const std::string& path, int most, std::string& error) {
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  if (path.empty() || path.size() >= sizeof a.sun_path) {
    error = "the socket's path is too long: " + path;
    return false;
  }
  std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
  // The folder is this user's alone, so no other user can reach the socket.
  const std::string dir = path.substr(0, path.rfind('/')), parent = dir.substr(0, dir.rfind('/'));
  ::mkdir(parent.c_str(), 0700);
  ::mkdir(dir.c_str(), 0700);
  struct stat st {};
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
      ::pipe(p_->wake_pipe) != 0) {
    error = std::string("can't listen: ") + std::strerror(errno);
    if (fd >= 0) ::close(fd);
    return false;
  }
  quiet(fd);
  for (int p : p_->wake_pipe) fcntl(p, F_SETFD, FD_CLOEXEC), fcntl(p, F_SETFL, O_NONBLOCK);
  p_->listener = fd;
  p_->path = path;
  p_->most = static_cast<size_t>(most);
  p_->thread = std::thread([p = p_.get()] { p->run(); });
  return true;
}

std::vector<Endpoint::Chunk> Endpoint::take() {
  std::lock_guard lock(p_->mu);
  return std::exchange(p_->inbox, {});
}

void Endpoint::send(int client, const std::string& data) {
  {
    std::lock_guard lock(p_->mu);
    const auto it = p_->clients.find(client);
    if (it == p_->clients.end() || it->second.closing) return;
    it->second.out += data;
    if (it->second.out.size() > kMaxPending) it->second.out.clear(), it->second.closing = true;
  }
  p_->nudge();
}

void Endpoint::close(int client) {
  {
    std::lock_guard lock(p_->mu);
    const auto it = p_->clients.find(client);
    if (it == p_->clients.end()) return;
    it->second.closing = true;
    it->second.out.clear();
  }
  p_->nudge();
}

}  // namespace tuihost
