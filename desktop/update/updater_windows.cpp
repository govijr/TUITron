// Windows' part of updating. The app is a folder there, and one with a running program in it can't be renamed or
// deleted. But the files in it can be renamed, the running .exe and its DLLs included. So the old ones are moved into
// a folder beside them, the new ones take their places, and the next start deletes the old.
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "updater.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace tuihost::update {

namespace {

constexpr const wchar_t* kFrom = L"TUITRON_UPDATED_FROM";

fs::path own_exe() {
  std::wstring buf(32768, L'\0');
  buf.resize(GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size())));
  return buf;
}

HANDLE start(const std::wstring& command, const fs::path& cwd, DWORD flags) {
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::wstring text = command;
  if (!CreateProcessW(nullptr, text.data(), nullptr, nullptr, FALSE, flags, nullptr, cwd.wstring().c_str(), &si, &pi)) return nullptr;
  CloseHandle(pi.hThread);
  return pi.hProcess;
}

// Renames, waiting a little for whoever has the file open: a program that's just ended, or a virus scanner.
bool move(const fs::path& from, const fs::path& to, std::string& error) {
  for (int i = 0;; ++i) {
    if (MoveFileExW(from.c_str(), to.c_str(), 0)) return true;
    const DWORD e = GetLastError();
    if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) || i == 30) {
      error = "couldn't move " + from.filename().string() + (e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED ? ": it's in use" : " (error " + std::to_string(e) + ")");
      return false;
    }
    Sleep(100);
  }
}

// If the installer put the app there, Settings > Apps shows the version it wrote down: keep that right.
void set_listed_version(const Settings& s, const std::string& version) {
  const std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + fs::path(s.app_id).wstring() + L"_is1";
  wchar_t where[32768];
  DWORD size = sizeof where;
  if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"InstallLocation", RRF_RT_REG_SZ, nullptr, where, &size) != ERROR_SUCCESS) return;
  std::error_code ec;
  if (!fs::equivalent(where, s.app, ec)) return;  // another copy
  const std::wstring v = fs::path(version).wstring();
  RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), L"DisplayVersion", REG_SZ, v.c_str(), static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
}

}  // namespace

std::optional<fs::path> current_app(std::string& why) {
  const fs::path dir = own_exe().parent_path();
  std::error_code ec;
  if (fs::is_regular_file(dir / "tuitron.toml", ec)) return dir;
  why = "it isn't running as an app (tuitron build makes one)";
  return std::nullopt;
}

bool unpack(const fs::path& archive, const fs::path& into) {
  // Windows' own tar, by its whole path: another one may come first in PATH. Run in the folder, so that no path, which
  // tar might not be able to spell, is on its command line.
  wchar_t system[MAX_PATH];
  if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
  const std::wstring relative = archive.lexically_relative(into).wstring();
  const HANDLE p = start(L"\"" + std::wstring(system) + L"\\tar.exe\" -xzf \"" + relative + L"\"", into, CREATE_NO_WINDOW);
  if (!p) return false;
  WaitForSingleObject(p, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(p, &code);
  CloseHandle(p);
  return code == 0;
}

std::optional<fs::path> find_app(const Settings& s, const fs::path& unpacked) {
  std::error_code ec;
  std::vector<fs::path> programs;
  for (const auto& e : fs::directory_iterator(unpacked, ec))
    if (e.is_regular_file() && e.path().extension() == ".exe") programs.push_back(e.path());
  if (programs.size() != 1 || !fs::is_regular_file(unpacked / "tuitron.toml", ec)) return std::nullopt;
  // The app may have a new name, but shortcuts open the old one's file.
  if (const fs::path own = own_exe(); fs::equivalent(own.parent_path(), s.app, ec) && programs[0].filename() != own.filename()) {
    fs::rename(programs[0], unpacked / own.filename(), ec);
    if (ec) return std::nullopt;
  }
  return unpacked;
}

bool install(const Settings& s, const Prepared& p, std::string& error) {
  std::error_code ec;
  if (!fs::exists(p.staged / "tuitron.toml", ec)) {
    error = "the update is gone from " + p.staged.string();
    return false;
  }
  const fs::path old = s.app / (".old-" + std::to_string(GetTickCount64()));
  if (!fs::create_directory(old, ec)) {
    error = "couldn't write to " + s.app.string();
    return false;
  }
  SetFileAttributesW(old.c_str(), FILE_ATTRIBUTE_HIDDEN);
  std::vector<fs::path> names;
  for (const auto& e : fs::directory_iterator(p.staged, ec)) names.push_back(e.path().filename());
  // Only what the new version brings is replaced: the uninstaller, and files the user put there, stay.
  std::vector<std::pair<fs::path, fs::path>> done;  // from, to
  auto step = [&](const fs::path& from, const fs::path& to) {
    if (!move(from, to, error)) return false;
    done.emplace_back(from, to);
    return true;
  };
  bool ok = !names.empty();
  for (const auto& name : names) {
    if (fs::exists(s.app / name, ec)) ok = step(s.app / name, old / name);
    ok = ok && step(p.staged / name, s.app / name);
    if (!ok) break;
  }
  if (!ok) {
    std::string ignored;
    for (auto it = done.rbegin(); it != done.rend(); ++it) move(it->second, it->first, ignored);
    fs::remove_all(old, ec);
    return false;
  }
  set_listed_version(s, p.version);
  fs::remove_all(old, ec);  // what's still running stays, until clean_up
  discard(p);
  return true;
}

void clean_up(const fs::path& app) {
  std::error_code ec;
  std::vector<fs::path> left;
  for (const auto& e : fs::directory_iterator(app, ec)) {
    const std::wstring name = e.path().filename().wstring();
    if (e.is_directory(ec) && (name.rfind(L".old-", 0) == 0 || name == L".update")) left.push_back(e.path());
  }
  for (const auto& p : left) fs::remove_all(p, ec);
}

void after_relaunch() {
  wchar_t text[32];
  const DWORD n = GetEnvironmentVariableW(kFrom, text, 32);
  if (!n || n >= 32) return;
  SetEnvironmentVariableW(kFrom, nullptr);
  // The old one still has the global shortcut and its files for a moment.
  if (const HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, std::wcstoul(text, nullptr, 10))) {
    WaitForSingleObject(p, 10000);
    CloseHandle(p);
  }
}

bool relaunch(const fs::path& app) {
  SetEnvironmentVariableW(kFrom, std::to_wstring(GetCurrentProcessId()).c_str());
  const HANDLE p = start(L"\"" + (app / own_exe().filename()).wstring() + L"\"", app, 0);
  if (p) CloseHandle(p);
  return p != nullptr;
}

}  // namespace tuihost::update
