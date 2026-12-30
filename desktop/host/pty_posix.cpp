// macOS and Linux: forkpty.
#include "pty.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <thread>
#include <climits>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif

namespace tuihost {
namespace {

winsize to_winsize(PtySize s) {
  winsize w{};
  w.ws_col = s.cols;
  w.ws_row = s.rows;
  w.ws_xpixel = static_cast<unsigned short>(s.width_px);
  w.ws_ypixel = static_cast<unsigned short>(s.height_px);
  return w;
}

class PosixPty final : public Pty {
 public:
  PosixPty(int fd, pid_t pid) : fd_(fd), pid_(pid) {}
  ~PosixPty() override {
    terminate();
    wait();
    if (fd_ >= 0) ::close(fd_);
  }

  bool write(const void* data, size_t len) override {
    auto p = static_cast<const char*>(data);
    while (len > 0) {
      const ssize_t n = ::write(fd_, p, len);
      if (n > 0) p += n, len -= static_cast<size_t>(n);
      else if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      else return false;
    }
    return true;
  }

  void resize(PtySize size) override {
    winsize w = to_winsize(size);
    ioctl(fd_, TIOCSWINSZ, &w);  // the kernel sends SIGWINCH to the program
  }

  size_t read(void* buf, size_t len) override {
    for (;;) {
      const ssize_t n = ::read(fd_, buf, len);
      if (n > 0) return static_cast<size_t>(n);
      if (n < 0 && errno == EINTR) continue;
      return 0;  // EOF, or EIO on Linux once the program has exited
    }
  }

  void terminate() override {
    if (exited_ || pid_ <= 0) return;
    // The program leads its own session, so this reaches anything it started too.
    ::kill(-pid_, SIGHUP);
    ::kill(pid_, SIGHUP);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (std::chrono::steady_clock::now() < until) {
      if (reap(WNOHANG)) return;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ::kill(-pid_, SIGKILL);
    ::kill(pid_, SIGKILL);
  }

  int wait() override {
    if (!exited_) reap(0);
    return status_;
  }

 private:
  bool reap(int flags) {
    int st = 0;
    const pid_t r = ::waitpid(pid_, &st, flags);
    if (r == pid_) {
      exited_ = true;
      status_ = WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : 1;
      return true;
    }
    if (r < 0 && errno == ECHILD) exited_ = true;
    return exited_;
  }

  int fd_;
  pid_t pid_;
  bool exited_ = false;
  int status_ = 0;
};

}  // namespace

std::unique_ptr<Pty> Pty::spawn(const SpawnOptions& o, std::string& error) {
  if (o.argv.empty()) {
    error = "no program to run";
    return nullptr;
  }
  // Built before forking: only async-signal-safe calls are allowed in the child.
  std::vector<char*> argv;
  for (const auto& a : o.argv) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);

  // A pipe that closes on exec tells the parent whether exec worked.
  int report[2];
  if (pipe(report) != 0) {
    error = std::strerror(errno);
    return nullptr;
  }
  fcntl(report[1], F_SETFD, FD_CLOEXEC);

  winsize w = to_winsize(o.size);
  int fd = -1;
  const pid_t pid = forkpty(&fd, nullptr, nullptr, &w);
  if (pid < 0) {
    error = std::string("forkpty failed: ") + std::strerror(errno);
    ::close(report[0]);
    ::close(report[1]);
    return nullptr;
  }
  if (pid == 0) {
    ::close(report[0]);
    // fd 3 is the program's: move the report pipe out of its way first.
    if (o.fd3 >= 0) {
      const int moved = fcntl(report[1], F_DUPFD_CLOEXEC, 10);
      if (moved >= 0) ::close(report[1]), report[1] = moved;
      if (o.fd3 == 3) fcntl(3, F_SETFD, 0);  // keep it across exec
      else dup2(o.fd3, 3);                    // the copy doesn't close on exec
    }
    for (int sig : {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGPIPE, SIGCHLD, SIGWINCH, SIGTSTP, SIGTTIN, SIGTTOU}) signal(sig, SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    for (const auto& name : o.unset_env) unsetenv(name.c_str());
    for (const auto& [k, v] : o.env) setenv(k.c_str(), v.c_str(), 1);
    if (!o.cwd.empty() && chdir(o.cwd.c_str()) != 0) {
      const int e = errno;
      (void)!::write(report[1], &e, sizeof e);
      _exit(127);
    }
    // Shells and many programs (yazi among them) trust PWD over getcwd(), so it has to say where the program is,
    // not where whatever opened the app was.
    char here[PATH_MAX];
    if (getcwd(here, sizeof here)) setenv("PWD", here, 1);
    unsetenv("OLDPWD");
    execvp(argv[0], argv.data());
    const int e = errno;
    (void)!::write(report[1], &e, sizeof e);
    _exit(127);
  }

  ::close(report[1]);
  int child_errno = 0;
  ssize_t n;
  do n = ::read(report[0], &child_errno, sizeof child_errno);
  while (n < 0 && errno == EINTR);
  ::close(report[0]);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  auto pty = std::make_unique<PosixPty>(fd, pid);
  if (n == sizeof child_errno) {
    error = "couldn't start " + o.argv[0] + ": " + std::strerror(child_errno);
    pty->wait();
    return nullptr;
  }
  return pty;
}

}  // namespace tuihost
