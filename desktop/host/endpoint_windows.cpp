#include "win.hpp"

#include <sddl.h>

#include <array>
#include <mutex>
#include <thread>
#include <utility>

#include "endpoint.hpp"

namespace tuihost {

std::string user_of(HANDLE process) {
  HANDLE token = nullptr;
  if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return {};
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &size);
  std::string buf(size, '\0'), out;
  if (size && GetTokenInformation(token, TokenUser, buf.data(), size, &size)) {
    LPSTR text = nullptr;
    if (ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &text)) {
      out = text;
      LocalFree(text);
    }
  }
  CloseHandle(token);
  return out;
}

namespace {
constexpr size_t kMaxPending = 4u << 20;  // a client that stops reading is dropped, not kept for
}

// One instance of the pipe for each client there may be, each waiting for a client or for its data.
struct Endpoint::Impl {
  struct Instance {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    OVERLAPPED read{}, write{};  // connecting uses read's
    bool connected = false, writing = false, closing = false;
    int id = 0;
    std::string out, going;  // to send, and being sent
    std::array<char, 16 * 1024> buf;
  };
  std::mutex mu;
  std::vector<std::unique_ptr<Instance>> all;
  std::vector<Chunk> inbox;
  int next_id = 1;
  HANDLE nudged = nullptr;
  std::function<void()> wake;
  std::thread thread;
  bool stop = false;

  // Forgets an operation that failed at once: its status may still say pending, though nothing is.
  static void settle(OVERLAPPED& o) { o.Internal = o.InternalHigh = 0; }

  // Waits for a client. If one is there already, the event is set as if it had just come.
  void connect(Instance& i) {
    for (;;) {
      ResetEvent(i.read.hEvent);
      settle(i.read);
      ConnectNamedPipe(i.pipe, &i.read);  // never succeeds at once on an overlapped pipe
      const DWORD e = GetLastError();
      if (e == ERROR_IO_PENDING) return;
      settle(i.read);
      if (e == ERROR_PIPE_CONNECTED) SetEvent(i.read.hEvent);
      if (e != ERROR_NO_DATA) return;
      DisconnectNamedPipe(i.pipe);  // a client that came and went
    }
  }

  void reset(Instance& i, bool tell) {
    CancelIoEx(i.pipe, nullptr);
    DWORD n = 0;
    GetOverlappedResult(i.pipe, &i.read, &n, TRUE);
    if (i.writing) GetOverlappedResult(i.pipe, &i.write, &n, TRUE);
    if (tell && !i.closing) inbox.push_back({i.id, "", true});
    DisconnectNamedPipe(i.pipe);
    i.connected = i.writing = i.closing = false;
    i.out.clear(), i.going.clear();
    connect(i);
  }

  bool start_read(Instance& i) {
    ResetEvent(i.read.hEvent);
    if (ReadFile(i.pipe, i.buf.data(), static_cast<DWORD>(i.buf.size()), nullptr, &i.read) || GetLastError() == ERROR_IO_PENDING) return true;
    settle(i.read);
    return false;
  }

  // Something is ready to read, or a client has come. True if there's something for the main thread.
  bool readable(Instance& i) {
    DWORD n = 0;
    const bool ok = GetOverlappedResult(i.pipe, &i.read, &n, FALSE);
    if (!ok && GetLastError() == ERROR_IO_INCOMPLETE) return false;
    if (!i.connected) {
      if (!ok) return reset(i, false), false;
      i.connected = true;
      i.id = next_id++;
      inbox.push_back({i.id, "", false});
      if (!start_read(i)) reset(i, true);
      return true;
    }
    if (!ok) return reset(i, true), true;
    if (n && !i.closing) inbox.push_back({i.id, std::string(i.buf.data(), n), false});
    if (!start_read(i)) reset(i, true);
    return true;
  }

  void pump_writes(Instance& i) {
    if (!i.connected) return;
    if (i.writing) {
      DWORD n = 0;
      if (!GetOverlappedResult(i.pipe, &i.write, &n, FALSE)) {
        if (GetLastError() != ERROR_IO_INCOMPLETE) i.writing = false, i.going.clear(), i.out.clear();  // the read sees it's gone
        return;
      }
      i.writing = false;
      i.going.erase(0, n);
    }
    if (i.going.empty()) i.going.swap(i.out);
    if (!i.going.empty()) {
      ResetEvent(i.write.hEvent);
      if (WriteFile(i.pipe, i.going.data(), static_cast<DWORD>(i.going.size()), nullptr, &i.write) || GetLastError() == ERROR_IO_PENDING) i.writing = true;
      else settle(i.write), i.going.clear();
    }
  }

  void run() {
    for (;;) {
      std::vector<HANDLE> events{nudged};
      {
        std::lock_guard lock(mu);
        if (stop) return;
        for (auto& i : all) {
          if (i->connected && i->closing) reset(*i, false);
          pump_writes(*i);
          events.push_back(i->read.hEvent);
          if (i->writing) events.push_back(i->write.hEvent);
        }
      }
      WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE);
      ResetEvent(nudged);
      bool any = false;
      {
        std::lock_guard lock(mu);
        if (stop) return;
        for (auto& i : all)
          if (WaitForSingleObject(i->read.hEvent, 0) == WAIT_OBJECT_0) any |= readable(*i);
      }
      if (any && wake) wake();
    }
  }
};

Endpoint::Endpoint(std::function<void()> wake) : p_(std::make_unique<Impl>()) { p_->wake = std::move(wake); }

Endpoint::~Endpoint() {
  if (p_->thread.joinable()) {
    {
      std::lock_guard lock(p_->mu);
      p_->stop = true;
    }
    SetEvent(p_->nudged);
    p_->thread.join();
  }
  for (auto& i : p_->all) {
    CancelIoEx(i->pipe, nullptr);
    DWORD n = 0;
    GetOverlappedResult(i->pipe, &i->read, &n, TRUE);
    if (i->writing) GetOverlappedResult(i->pipe, &i->write, &n, TRUE);
    CloseHandle(i->pipe);
    CloseHandle(i->read.hEvent);
    CloseHandle(i->write.hEvent);
  }
  if (p_->nudged) CloseHandle(p_->nudged);
}

bool Endpoint::listen(const std::string& path, int most, std::string& error) {
  const std::string user = user_of(GetCurrentProcess());
  // Everything for this user, nothing for anyone else.
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
  if (user.empty() || !ConvertStringSecurityDescriptorToSecurityDescriptorA(("D:P(A;;GA;;;" + user + ")").c_str(), SDDL_REVISION_1,
                                                                            &sa.lpSecurityDescriptor, nullptr)) {
    error = "can't make a private pipe (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  for (int k = 0; k < most; ++k) {
    // The first must be new: a pipe of this name that's there already belongs to another copy, or to an impostor.
    const HANDLE h = CreateNamedPipeW(widen(path).c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (k ? 0 : FILE_FLAG_FIRST_PIPE_INSTANCE),
                                      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, static_cast<DWORD>(most),
                                      64 * 1024, 64 * 1024, 0, &sa);
    if (h == INVALID_HANDLE_VALUE) {
      const DWORD e = GetLastError();
      if (k) break;  // fewer clients at once, then
      error = e == ERROR_ACCESS_DENIED || e == ERROR_PIPE_BUSY ? "another copy of the app is open, and agents use that one"
                                                               : "can't make the pipe " + path + " (error " + std::to_string(e) + ")";
      LocalFree(sa.lpSecurityDescriptor);
      return false;
    }
    auto i = std::make_unique<Impl::Instance>();
    i->pipe = h;
    i->read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    i->write.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    p_->connect(*i);
    p_->all.push_back(std::move(i));
  }
  LocalFree(sa.lpSecurityDescriptor);
  p_->nudged = CreateEventW(nullptr, TRUE, FALSE, nullptr);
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
    for (auto& i : p_->all)
      if (i->connected && i->id == client && !i->closing) {
        i->out += data;
        if (i->out.size() > kMaxPending) i->out.clear(), i->closing = true;
      }
  }
  SetEvent(p_->nudged);
}

void Endpoint::close(int client) {
  {
    std::lock_guard lock(p_->mu);
    for (auto& i : p_->all)
      if (i->connected && i->id == client) {
        i->closing = true;
        i->out.clear();
      }
  }
  SetEvent(p_->nudged);
}

}  // namespace tuihost
