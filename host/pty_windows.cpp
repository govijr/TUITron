// Windows: ConPTY (Windows 10 1809 or later).
// UNTESTED: written alongside the POSIX version but not yet built or run on Windows.
#include "pty.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

namespace axhost {
namespace {

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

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
  ConPty(HPCON pc, HANDLE in, HANDLE out, PROCESS_INFORMATION pi) : pc_(pc), in_(in), out_(out), pi_(pi) {}
  ~ConPty() override {
    terminate();
    wait();
    if (pc_) ClosePseudoConsole(pc_);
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

  void resize(PtySize s) override { ResizePseudoConsole(pc_, COORD{static_cast<SHORT>(s.cols), static_cast<SHORT>(s.rows)}); }

  size_t read(void* buf, size_t len) override {
    DWORD n = 0;
    if (!ReadFile(out_, buf, static_cast<DWORD>(len), &n, nullptr)) return 0;
    return n;
  }

  void terminate() override {
    if (WaitForSingleObject(pi_.hProcess, 0) == WAIT_OBJECT_0) return;
    // Closing the console sends CTRL_CLOSE_EVENT and ends the output pipe, which unblocks read().
    if (pc_) {
      ClosePseudoConsole(pc_);
      pc_ = nullptr;
    }
    if (WaitForSingleObject(pi_.hProcess, 1000) != WAIT_OBJECT_0) TerminateProcess(pi_.hProcess, 1);
  }

  int wait() override {
    WaitForSingleObject(pi_.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi_.hProcess, &code);
    return static_cast<int>(code);
  }

 private:
  HPCON pc_;
  HANDLE in_, out_;
  PROCESS_INFORMATION pi_;
};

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

  std::wstring cmd;
  for (const auto& a : o.argv) cmd += (cmd.empty() ? L"" : L" ") + quote(widen(a));

  // The child's environment: ours, with the changes applied.
  for (const auto& name : o.unset_env) SetEnvironmentVariableW(widen(name).c_str(), nullptr);
  for (const auto& [k, v] : o.env) SetEnvironmentVariableW(widen(k).c_str(), widen(v).c_str());

  PROCESS_INFORMATION pi{};
  const std::wstring cwd = widen(o.cwd);
  const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                                 nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si.StartupInfo, &pi);
  DeleteProcThreadAttributeList(attrs);
  if (!ok) {
    error = "couldn't start " + o.argv[0] + ": " + last_error("CreateProcess");
    ClosePseudoConsole(pc);
    CloseHandle(in_write);
    CloseHandle(out_read);
    return nullptr;
  }
  return std::make_unique<ConPty>(pc, in_write, out_read, pi);
}

}  // namespace axhost
