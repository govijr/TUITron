// Windows: ConPTY (Windows 10 1809 or later).
#include "pty.hpp"
#include "win.hpp"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

namespace tuihost {
namespace {

// Quotes one argument the way CommandLineToArgvW reads it back.
std::wstring quote(const std::wstring& arg) {
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
  std::wstring out = L"\"";
  for (size_t i = 0;; ++i) {
    size_t slashes = 0;
    while (i < arg.size() && arg[i] == L'\\') ++i, ++slashes;
    if (i == arg.size()) {
      out.append(slashes * 2, L'\\');
      break;
    }
    if (arg[i] == L'"') out.append(slashes * 2 + 1, L'\\');
    else out.append(slashes, L'\\');
    out.push_back(arg[i]);
  }
  out.push_back(L'"');
  return out;
}

std::string last_error(const char* what) { return std::string(what) + " failed (error " + std::to_string(GetLastError()) + ")"; }

class ConPty final : public Pty {
 public:
  ConPty(HPCON pc, HANDLE in, HANDLE out, PROCESS_INFORMATION pi) : pc_(pc), in_(in), out_(out), pi_(pi) {
    // The console outlives the program in it, so its end has to be watched for: closing the console then sends out
    // what's left on the screen and ends the output, which is how read() learns of it.
    watcher_ = std::thread([this] {
      WaitForSingleObject(pi_.hProcess, INFINITE);
      close_console();
    });
  }
  ~ConPty() override {
    terminate();
    watcher_.join();
    if (in_) CloseHandle(in_);
    if (out_) CloseHandle(out_);
    CloseHandle(pi_.hThread);
    CloseHandle(pi_.hProcess);
  }

  bool write(const void* data, size_t len) override {
    auto p = static_cast<const char*>(data);
    while (len > 0) {
      DWORD n = 0;
      if (!WriteFile(in_, p, static_cast<DWORD>(len), &n, nullptr)) return false;
      p += n, len -= n;
    }
    return true;
  }

  void resize(PtySize s) override {
    // Not while the console closes: that can wait for the output to be read, and this is the window's own thread.
    const std::unique_lock lock(mu_, std::try_to_lock);
    if (lock && pc_) ResizePseudoConsole(pc_, COORD{static_cast<SHORT>(s.cols), static_cast<SHORT>(s.rows)});
  }

  size_t read(void* buf, size_t len) override {
    DWORD n = 0;
    if (!ReadFile(out_, buf, static_cast<DWORD>(len), &n, nullptr)) return 0;
    return n;
  }

  void terminate() override {
    if (WaitForSingleObject(pi_.hProcess, 0) == WAIT_OBJECT_0) return;
    // Closing the console sends CTRL_CLOSE_EVENT to everything in it.
    close_console();
    if (WaitForSingleObject(pi_.hProcess, 1000) != WAIT_OBJECT_0) TerminateProcess(pi_.hProcess, 1);
  }

  int wait() override {
    WaitForSingleObject(pi_.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi_.hProcess, &code);
    return static_cast<int>(code);
  }

 private:
  void close_console() {
    const std::lock_guard lock(mu_);
    if (pc_) ClosePseudoConsole(pc_);
    pc_ = nullptr;
  }

  std::mutex mu_;  // guards pc_
  std::thread watcher_;
  HPCON pc_;
  HANDLE in_, out_;
  PROCESS_INFORMATION pi_;
};

// The file a command's name stands for, looked up as a shell would, with PATHEXT: many tools (npm's, say) are .cmd
// files, which CreateProcess only finds by their whole name. The name itself if nothing is found.
std::wstring find_program(const std::wstring& name, const std::wstring& cwd) {
  std::wstring exts = L".COM;.EXE;.BAT;.CMD";
  wchar_t buf[32768];
  if (const DWORD n = GetEnvironmentVariableW(L"PATHEXT", buf, static_cast<DWORD>(std::size(buf))); n && n < std::size(buf)) exts = buf;
  const bool has_path = name.find_first_of(L"\\/:") != std::wstring::npos;
  // A relative path is from the program's own folder, as on other systems.
  const bool relative = has_path && name.find(L':') == std::wstring::npos && name[0] != L'\\' && name[0] != L'/';
  const std::wstring base = relative && !cwd.empty() ? cwd + L"\\" + name : name;
  auto look = [&](const std::wstring& file) -> std::wstring {
    if (has_path) {
      const DWORD a = GetFileAttributesW(file.c_str());
      return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) ? file : std::wstring();
    }
    const DWORD n = SearchPathW(nullptr, file.c_str(), nullptr, static_cast<DWORD>(std::size(buf)), buf, nullptr);
    return n && n < std::size(buf) ? std::wstring(buf, n) : std::wstring();
  };
  const size_t slash = name.find_last_of(L"\\/"), dot = name.rfind(L'.');
  if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash))
    if (std::wstring found = look(base); !found.empty()) return found;
  for (size_t at = 0; at < exts.size();) {
    const size_t end = std::min(exts.find(L';', at), exts.size());
    if (end > at)
      if (std::wstring found = look(base + exts.substr(at, end - at)); !found.empty()) return found;
    at = end + 1;
  }
  return name;
}

}  // namespace

std::unique_ptr<Pty> Pty::spawn(const SpawnOptions& o, std::string& error) {
  if (o.argv.empty()) {
    error = "no program to run";
    return nullptr;
  }
  HANDLE in_read = nullptr, in_write = nullptr, out_read = nullptr, out_write = nullptr;
  if (!CreatePipe(&in_read, &in_write, nullptr, 0) || !CreatePipe(&out_read, &out_write, nullptr, 0)) {
    error = last_error("CreatePipe");
    return nullptr;
  }
  HPCON pc = nullptr;
  const HRESULT hr = CreatePseudoConsole(COORD{static_cast<SHORT>(o.size.cols), static_cast<SHORT>(o.size.rows)}, in_read, out_write, 0, &pc);
  CloseHandle(in_read);    // the console holds its own copies
  CloseHandle(out_write);
  if (FAILED(hr)) {
    error = "CreatePseudoConsole failed";
    CloseHandle(in_write);
    CloseHandle(out_read);
    return nullptr;
  }

  SIZE_T attr_size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
  std::string attr_buf(attr_size, '\0');
  auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
  InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size);
  UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, pc, sizeof pc, nullptr, nullptr);

  STARTUPINFOEXW si{};
  si.StartupInfo.cb = sizeof si;
  si.lpAttributeList = attrs;
  // No standard handles of ours: if this program's were redirected, the child would write there, not to its console.
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;

  // The child's environment: ours, with the changes applied.
  for (const auto& name : o.unset_env) SetEnvironmentVariableW(widen(name).c_str(), nullptr);
  for (const auto& [k, v] : o.env) SetEnvironmentVariableW(widen(k).c_str(), widen(v).c_str());

  std::wstring title = widen(o.title);  // without one it's the path of the program's file
  if (!title.empty()) si.StartupInfo.lpTitle = title.data();

  // After the environment, whose PATH is the one to look in.
  const std::wstring cwd = widen(o.cwd);
  std::wstring cmd = quote(find_program(widen(o.argv[0]), cwd));
  for (size_t i = 1; i < o.argv.size(); ++i) cmd += L" " + quote(widen(o.argv[i]));

  PROCESS_INFORMATION pi{};
  const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                                 nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si.StartupInfo, &pi);
  DeleteProcThreadAttributeList(attrs);
  if (!ok) {
    error = "couldn't start " + o.argv[0] + ": " + (GetLastError() == ERROR_FILE_NOT_FOUND ? std::string("it can't be found") : last_error("CreateProcess"));
    ClosePseudoConsole(pc);
    CloseHandle(in_write);
    CloseHandle(out_read);
    return nullptr;
  }
  return std::make_unique<ConPty>(pc, in_write, out_read, pi);
}

}  // namespace tuihost
