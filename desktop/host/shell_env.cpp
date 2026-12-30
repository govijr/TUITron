#include "shell_env.hpp"

#if defined(_WIN32)

namespace tuihost {
std::vector<std::pair<std::string, std::string>> login_shell_env(std::string&) { return {}; }
}  // namespace tuihost

#else

#include <chrono>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <set>
#include <sys/wait.h>
#include <unistd.h>

namespace tuihost {

std::vector<std::pair<std::string, std::string>> login_shell_env(std::string& error) {
  std::string shell;
  if (const char* s = std::getenv("SHELL"); s && *s) shell = s;
  else if (const passwd* pw = getpwuid(getuid()); pw && pw->pw_shell) shell = pw->pw_shell;
  if (shell.empty()) shell = "/bin/sh";

  // Startup files may print things; everything before the marker is ignored.
  static const char kMarker[] = "__TUITRON_ENV_7f3a__";
  const std::string script = std::string("printf '%s\\n' ") + kMarker + "; env -0";

  int out[2];
  if (pipe(out) != 0) {
    error = "couldn't read the login shell's environment: pipe failed";
    return {};
  }
  const pid_t pid = fork();
  if (pid < 0) {
    error = "couldn't read the login shell's environment: fork failed";
    ::close(out[0]);
    ::close(out[1]);
    return {};
  }
  if (pid == 0) {
    setsid();  // no terminal: interactive shells mustn't wait on one
    const int null = open("/dev/null", O_RDWR);
    dup2(null, STDIN_FILENO);
    dup2(out[1], STDOUT_FILENO);
    dup2(null, STDERR_FILENO);
    ::close(out[0]);
    execl(shell.c_str(), shell.c_str(), "-i", "-l", "-c", script.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }
  ::close(out[1]);

  std::string data;
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  bool timed_out = false;
  for (;;) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
    if (left <= 0) {
      timed_out = true;
      break;
    }
    pollfd p{out[0], POLLIN, 0};
    const int r = poll(&p, 1, static_cast<int>(left));
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) continue;
    char buf[16384];
    const ssize_t n = read(out[0], buf, sizeof buf);
    if (n > 0) data.append(buf, static_cast<size_t>(n));
    else if (n == 0 || errno != EINTR) break;
  }
  ::close(out[0]);
  if (timed_out) kill(-pid, SIGKILL), kill(pid, SIGKILL);
  int status = 0;
  waitpid(pid, &status, 0);
  if (timed_out) {
    error = "the login shell (" + shell + ") took more than 3 seconds; using the app's own environment";
    return {};
  }

  const auto at = data.find(std::string(kMarker) + "\n");
  if (at == std::string::npos) {
    error = "couldn't read the login shell's environment from " + shell;
    return {};
  }
  // Describe the shell or a terminal, not the user's setup.
  static const std::set<std::string> skip = {"PWD", "OLDPWD", "SHLVL", "_", "TERM", "TERM_PROGRAM", "TERM_PROGRAM_VERSION", "COLORTERM",
                                             "TERM_SESSION_ID", "TMUX", "STY", "PS1", "PS2", "ZDOTDIR_SAVED"};
  std::vector<std::pair<std::string, std::string>> env;
  size_t pos = at + std::strlen(kMarker) + 1;
  while (pos < data.size()) {
    size_t end = data.find('\0', pos);
    if (end == std::string::npos) end = data.size();
    const std::string entry = data.substr(pos, end - pos);
    pos = end + 1;
    const auto eq = entry.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    std::string key = entry.substr(0, eq);
    if (skip.count(key)) continue;
    env.emplace_back(std::move(key), entry.substr(eq + 1));
  }
  return env;
}

}  // namespace tuihost

#endif
