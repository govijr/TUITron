// tuitron: turns a terminal UI program into a desktop app.
//
//   tuitron init [program]   write a tuitron.toml for a program
//   tuitron check            read the config and show what it means
//   tuitron run              run the app in a window, without packaging it
//   tuitron build            package it: Name.app on macOS, a folder on Linux and Windows
//   tuitron keygen           make the key that signs updates
//   tuitron release          build a signed update and the feed that announces it

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "config.hpp"
#include "feed.hpp"
#include "package.hpp"
#include "sign.hpp"

#include <chrono>
#include <ctime>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <process.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

using namespace tuihost;

namespace {

constexpr const char* kVersion = TUITRON_VERSION;

#if defined(_WIN32)
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

int fail(const std::string& message) {
  std::fprintf(stderr, "tuitron: %s\n", message.c_str());
  return 1;
}

void usage() {
  std::printf(
      "tuitron %s: turns a terminal UI program into a desktop app.\n\n"
      "usage: tuitron <command> [options]\n\n"
      "  init [program]   write a tuitron.toml for a program (a file to bundle, or an installed command);\n"
      "                   everything after the program is passed to it, so options for init go before it\n"
      "  check            read the config and show what it resolves to\n"
      "  run              run the app in a window, without packaging it\n"
      "  mcp              an MCP server for the app while it's open, for AI agents (needs [agent] enabled = true)\n"
      "  build            build the app into dist/: Name.app on macOS, a folder elsewhere\n"
      "  package          build, then make a file to hand out: .dmg (macOS), .AppImage (Linux),\n"
      "                   .zip and, with Inno Setup, a Setup.exe (Windows)\n"
      "  notarize [file]  macOS: have Apple notarize a signed .dmg, .pkg, .zip or .app (default: package's .dmg)\n"
      "  keygen           make the private key that signs updates, and print the public key for [update]\n"
      "  release          build a signed update and write the feed that announces it, into dist/update\n\n"
      "options:\n"
      "  -c, --config FILE   default ./tuitron.toml\n"
      "  -o, --out DIR       where build puts the app, default dist next to the config\n"
      "  --sign IDENTITY     macOS: sign with this identity instead of macos.sign (\"-\" is ad hoc)\n"
      "  --notarize          macOS: notarize the disk image even if macos.notarize isn't set\n"
      "  --profile NAME      macOS: notarize with this keychain profile (implies --notarize)\n"
      "  --no-notarize       macOS: skip notarizing even if macos.notarize is set\n"
      "  --no-wait           macOS: send it to Apple and return; finish later with tuitron notarize --check\n"
      "  --check             notarize: see how a --no-wait submission went, and staple it if accepted\n"
      "                      (exits 3 while Apple is still checking it)\n"
      "  --id ID             notarize --check: the submission to look up (default: the one recorded beside the file)\n"
      "  --force             init, keygen: overwrite an existing file\n"
      "  --key FILE          keygen: where to write the key; release: the key to sign with\n"
      "                      (default ~/.tuitron/keys/<app id>.key; release also reads TUITRON_UPDATE_KEY)\n"
      "  --url URL           release: where the update will be downloaded from (default: the feed's folder)\n"
      "  --notes TEXT        release: what's new, shown to users\n\n"
      "notarization credentials, first found wins:\n"
      "  TUITRON_NOTARY_KEY (.p8 path or its text), TUITRON_NOTARY_KEY_ID, TUITRON_NOTARY_ISSUER  App Store Connect API key\n"
      "  TUITRON_NOTARY_APPLE_ID, TUITRON_NOTARY_TEAM_ID, TUITRON_NOTARY_PASSWORD          Apple ID, app-specific password\n"
      "  --profile, or macos.notarize = \"profile\"      from: xcrun notarytool store-credentials profile\n",
      kVersion);
}

fs::path self_path() {
#if defined(_WIN32)
  wchar_t buf[MAX_PATH * 4];
  const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
  return fs::path(std::wstring(buf, n));
#elif defined(__APPLE__)
  char buf[4096];
  uint32_t size = sizeof buf;
  if (_NSGetExecutablePath(buf, &size) != 0) return {};
  return fs::weakly_canonical(buf);
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec);
#endif
}

// tuitron-host lives next to tuitron, unless TUITRON_HOST says otherwise.
std::optional<fs::path> find_host(std::string& error) {
  if (const char* env = std::getenv("TUITRON_HOST"); env && *env) {
    if (fs::is_regular_file(env)) return fs::path(env);
    error = "TUITRON_HOST points at " + std::string(env) + ", which doesn't exist";
    return std::nullopt;
  }
  const fs::path host = self_path().parent_path() / (std::string("tuitron-host") + kExe);
  std::error_code ec;
  if (fs::is_regular_file(host, ec)) return host;
  error = "can't find tuitron-host next to tuitron (looked for " + host.string() + "); set TUITRON_HOST";
  return std::nullopt;
}

std::string shell_quote(const std::string& s) { return pkg::quote(s); }
bool run_quiet(const std::string& command) { return pkg::run(command); }
bool have_tool(const char* name) { return pkg::have(name); }

void write_file(const fs::path& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  f << text;
}

// Copies a file or folder, keeping permissions (programs must stay executable).
void copy_into(const fs::path& from, const fs::path& to) {
  if (fs::is_directory(from)) {
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing | fs::copy_options::copy_symlinks);
  } else {
    fs::copy_file(from, to, fs::copy_options::overwrite_existing);
    fs::permissions(to, fs::status(from).permissions());
  }
}

struct Args {
  std::string command;
  std::vector<std::string> positional;
  fs::path config = "tuitron.toml";
  fs::path out;
  std::string sign, profile, id, url, notes;
  fs::path key;
  bool force = false, notarize = false, no_notarize = false, no_wait = false, check = false;
};

std::optional<Args> parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    // What follows init's program is the program's, flags and all: tuitron init python3 -m myapp.
    if (a.command == "init" && (s == "--" || !a.positional.empty() || s.rfind("-", 0) != 0)) {
      a.positional.insert(a.positional.end(), argv + i + (a.positional.empty() && s == "--" ? 1 : 0), argv + argc);
      break;
    }
    auto value = [&]() -> std::optional<std::string> {
      if (i + 1 >= argc) {
        fail(s + " needs a value");
        return std::nullopt;
      }
      return std::string(argv[++i]);
    };
    if (s == "-h" || s == "--help" || s == "help") {
      usage();
      std::exit(0);
    } else if (s == "--version" || s == "version") {
      std::printf("tuitron %s\n", kVersion);
      std::exit(0);
    } else if (s == "-c" || s == "--config") {
      auto v = value();
      if (!v) return std::nullopt;
      a.config = *v;
    } else if (s == "-o" || s == "--out") {
      auto v = value();
      if (!v) return std::nullopt;
      a.out = *v;
    } else if (s == "--sign" || s == "--profile" || s == "--id") {
      auto v = value();
      if (!v) return std::nullopt;
      (s == "--sign" ? a.sign : s == "--profile" ? a.profile : a.id) = *v;
    } else if (s == "--url" || s == "--notes") {
      auto v = value();
      if (!v) return std::nullopt;
      (s == "--url" ? a.url : a.notes) = *v;
    } else if (s == "--key") {
      auto v = value();
      if (!v) return std::nullopt;
      a.key = *v;
    } else if (s == "--notarize") a.notarize = true;
    else if (s == "--no-notarize") a.no_notarize = true;
    else if (s == "--no-wait") a.no_wait = true;
    else if (s == "--check") a.check = true;
    else if (s == "--force") a.force = true;
    else if (s.rfind("-", 0) == 0) {
      fail("unknown option " + s + " (see tuitron --help)");
      return std::nullopt;
    } else if (a.command.empty()) a.command = s;
    else a.positional.push_back(s);
  }
  if (a.command.empty()) {
    usage();
    std::exit(2);
  }
  return a;
}

// ---- init ----

std::string toml_string(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

std::string toml_list(const std::vector<std::string>& v, size_t from) {
  std::string out = "[";
  for (size_t i = from; i < v.size(); ++i) out += (i > from ? ", " : "") + toml_string(v[i]);
  return out + "]";
}

// Whether a command's arguments name something in dir: a file (node app.js), or a Python module
// (python3 -m myapp). Such a command only works when it's started there.
bool uses_folder(const std::vector<std::string>& command, const fs::path& dir) {
  std::error_code ec;
  for (size_t i = 1; i < command.size(); ++i) {
    const std::string& arg = command[i];
    if (arg.empty() || arg[0] == '-') continue;
    if (fs::path(arg).is_relative() && fs::exists(dir / arg, ec)) return true;
    if (command[i - 1] == "-m") {
      std::string module = arg;
      for (char& c : module)
        if (c == '.') c = '/';
      if (fs::exists(dir / module, ec) || fs::exists(dir / (module + ".py"), ec)) return true;
    }
  }
  return false;
}

int cmd_init(const Args& a) {
  std::error_code ec;
  if (fs::exists(a.config, ec) && !a.force) return fail(a.config.string() + " already exists (use --force to replace it)");
  const fs::path dir = fs::absolute(a.config).parent_path();
  std::string name = dir.filename().string();
  if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
  std::string id_part;
  for (char c : safe_name(name)) id_part += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '-';

  const bool bundled = a.positional.empty() || fs::is_regular_file(a.positional[0], ec);
  const bool here = !bundled && uses_folder(a.positional, dir);
  std::string program_line, args_line = "# args = []\n";
  if (a.positional.empty()) {
    program_line = "exec = \"path/to/your-program\"   # the program to bundle, relative to this file\n"
                   "# command = [\"python3\", \"-m\", \"myapp\"]   # or run an installed command instead\n";
  } else if (bundled) {
    if (a.positional.size() > 1) args_line = "args = " + toml_list(a.positional, 1) + "\n";
    program_line = "exec = " + toml_string(fs::path(a.positional[0]).generic_string()) + "   # the program to bundle, relative to this file\n";
  } else {
    program_line = "command = " + toml_list(a.positional, 0) + "   # an installed command; it isn't bundled\n";
  }

  std::ostringstream o;
  o << "# How " << name << " becomes a desktop app. `tuitron run` tries it; `tuitron build` packages it.\n\n"
    << "[app]\n"
    << "name = " << toml_string(name) << "\n"
    << "id = \"com.example." << (id_part.empty() ? "app" : id_part) << "\"   # reverse DNS, unique to your app\n"
    << "version = \"0.1.0\"\n"
    << program_line
    << args_line
    << "# include = [\"assets\"]   # more files or folders bundled next to the program\n"
    << "# icon = \"icon.png\"      # a 1024x1024 .png, or an .icns\n"
    << (here ? "cwd = \".\"                # this folder, which the command needs; or home, or another path\n"
             : "cwd = \"home\"             # home, app (the program's folder) or a path\n")
    << "shell_env = " << (bundled ? "false" : "true")
    << "        # take PATH from the login shell (apps opened from the Dock get a minimal one)\n\n"
    << "[window]\n"
    << "size = \"100x32\"   # columns x rows\n"
    << "titlebar = \"transparent\"   # native, transparent, inline (buttons in the first row) or none\n"
    << "font_size = 13\n"
    << "# font = \"fonts/YourMono.ttf\"\n"
    << "# background = \"16161a\"\n"
    << "# foreground = \"e6e6e6\"\n\n"
    << "[env]\n"
    << "# MY_APP_MODE = \"desktop\"\n\n"
    << "# [macos]   # to share the app with other Macs (tuitron package)\n"
    << "# sign = \"Developer ID Application: Your Name (TEAMID)\"   # see: security find-identity -v -p codesigning\n"
    << "# notarize = \"my-notary-profile\"   # from: xcrun notarytool store-credentials my-notary-profile\n"
    << "#                                  # or true, with TUITRON_NOTARY_* environment variables in CI\n";
  write_file(a.config, o.str());
  std::printf("wrote %s\n", a.config.string().c_str());
  if (a.positional.empty()) std::printf("set app.exec to your program, then run `tuitron run`\n");
  else std::printf("try it with `tuitron run`, build it with `tuitron build`, or a .dmg with `tuitron package`\n");
  return 0;
}

// ---- check ----

int cmd_check(const Args& a) {
  std::string error;
  const auto c = load_config(a.config, error);
  if (!c) return fail(error);
  std::printf("%s is valid.\n\nruns:", a.config.string().c_str());
  for (const auto& s : c->argv()) std::printf(" %s", shell_quote(s).c_str());
  std::printf("\n\n%s", to_toml(*c, c->file.parent_path()).c_str());
  return 0;
}

// ---- run ----

// tuitron mcp: what an agent starts to use an app that's running. The host does the work, and so does a built
// app itself: "My App.app/Contents/MacOS/My-App" --mcp.
int cmd_mcp(const Args& a) {
  std::string error;
  if (!load_config(a.config, error)) return fail(error);
  const auto host = find_host(error);
  if (!host) return fail(error);
#if defined(_WIN32)
  const std::wstring h = host->wstring(), cfg = fs::absolute(a.config).wstring();
  return static_cast<int>(_wspawnl(_P_WAIT, h.c_str(), (L"\"" + h + L"\"").c_str(), L"--config", (L"\"" + cfg + L"\"").c_str(), L"--mcp", nullptr));
#else
  const std::string h = host->string(), config = fs::absolute(a.config).string();
  execl(h.c_str(), h.c_str(), "--config", config.c_str(), "--mcp", static_cast<char*>(nullptr));
  return fail("couldn't start " + h);
#endif
}

int cmd_run(const Args& a) {
  std::string error;
  if (!load_config(a.config, error)) return fail(error);  // fail here, in the terminal, not in a dialog
  const auto host = find_host(error);
  if (!host) return fail(error);
  const std::string config = fs::absolute(a.config).string();
#if defined(_WIN32)
  const std::wstring h = host->wstring(), flag = L"--config", cfg = fs::path(config).wstring();
  const intptr_t code = _wspawnl(_P_WAIT, h.c_str(), (L"\"" + h + L"\"").c_str(), flag.c_str(), (L"\"" + cfg + L"\"").c_str(), nullptr);
  return static_cast<int>(code);
#else
  const std::string h = host->string();
  execl(h.c_str(), h.c_str(), "--config", config.c_str(), static_cast<char*>(nullptr));
  return fail("couldn't start " + h);
#endif
}

// ---- build ----

// Makes AppIcon.icns from a .png with the macOS tools sips and iconutil.
[[maybe_unused]] bool make_icns(const fs::path& png, const fs::path& icns, std::string& error) {
  if (!have_tool("sips") || !have_tool("iconutil")) {
    error = "sips and iconutil (part of macOS) are needed to turn a .png into an icon";
    return false;
  }
  const fs::path set = icns.parent_path() / "AppIcon.iconset";
  fs::remove_all(set);
  fs::create_directories(set);
  for (int size : {16, 32, 128, 256, 512}) {
    for (int scale : {1, 2}) {
      const int px = size * scale;
      const std::string file = "icon_" + std::to_string(size) + "x" + std::to_string(size) + (scale == 2 ? "@2x" : "") + ".png";
      if (!run_quiet("sips -z " + std::to_string(px) + " " + std::to_string(px) + " " + shell_quote(png.string()) + " --out " +
                     shell_quote((set / file).string()))) {
        error = "sips couldn't read " + png.string() + " as an image";
        fs::remove_all(set);
        return false;
      }
    }
  }
  const bool ok = run_quiet("iconutil -c icns " + shell_quote(set.string()) + " -o " + shell_quote(icns.string()));
  fs::remove_all(set);
  if (!ok) error = "iconutil couldn't make an icon from " + png.string();
  return ok;
}

std::string xml_escape(const std::string& s) {
  std::string out;
  for (char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

[[maybe_unused]] std::string info_plist(const AppConfig& c, const std::string& executable, bool has_icon) {
  std::ostringstream o;
  auto kv = [&](const char* key, const std::string& value) { o << "  <key>" << key << "</key>\n  <string>" << xml_escape(value) << "</string>\n"; };
  o << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
       "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
       "<plist version=\"1.0\">\n<dict>\n";
  kv("CFBundleName", c.name);
  kv("CFBundleDisplayName", c.name);
  kv("CFBundleIdentifier", c.id);
  kv("CFBundleExecutable", executable);
  kv("CFBundlePackageType", "APPL");
  kv("CFBundleShortVersionString", c.version);
  kv("CFBundleVersion", c.version);
  kv("LSMinimumSystemVersion", c.macos.minimum_system_version);
  if (!c.macos.category.empty()) kv("LSApplicationCategoryType", c.macos.category);
  if (has_icon) kv("CFBundleIconFile", "AppIcon");
  // An app in the menu bar has no Dock icon and no menus of its own up there.
  if (c.window.menubar) o << "  <key>LSUIElement</key>\n  <true/>\n";
  o << "  <key>NSHighResolutionCapable</key>\n  <true/>\n"
       "  <key>NSSupportsAutomaticGraphicsSwitching</key>\n  <true/>\n"
       "</dict>\n</plist>\n";
  return o.str();
}

// Removes a previous build, but only if it looks like one.
bool clear_output(const fs::path& path, std::string& error) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return true;
  const bool ours = fs::exists(path / "Contents" / "Resources" / "tuitron.toml", ec) || fs::exists(path / "tuitron.toml", ec);
  if (!ours) {
    error = path.string() + " exists and wasn't made by tuitron build; move it away first";
    return false;
  }
  fs::remove_all(path, ec);
  if (ec) error = "couldn't remove the old " + path.string() + ": " + ec.message();
  return !ec;
}

// What the program needs that isn't in the app, or empty. Someone else's machine may not have it.
std::string outside_program(const AppConfig& c) {
  if (c.exec.empty()) return c.command[0];
  std::ifstream in(c.exec, std::ios::binary);
  std::string line, word;
  if (!std::getline(in, line) || line.rfind("#!", 0) != 0) return {};
  std::istringstream words(line.substr(2));
  while (words >> word) {
    const std::string name = fs::path(word).filename().string();
    if (name == "env" || name[0] == '-' || name.find('=') != std::string::npos) continue;
    return name == "sh" || name == "bash" ? std::string() : name;  // every macOS and Linux has these
  }
  return {};
}

void warn(const std::string& message) { std::fprintf(stderr, "tuitron: warning: %s\n", message.c_str()); }

// Windows: the icon as an .ico, beside the app, for the installer.
[[maybe_unused]] fs::path icon_file(const fs::path& out_dir, const AppConfig& c) { return out_dir / ("." + safe_name(c.name) + ".ico"); }

struct Built {
  fs::path root;      // Name.app, or the app folder
  fs::path launcher;  // what to run
};

// Lays out the app, bundles its libraries and (on macOS) signs it. Shared by build and package.
std::optional<Built> build_app(const AppConfig& c, const fs::path& out_dir, std::string& error) {
  const auto host = find_host(error);
  if (!host) return std::nullopt;
  const std::string exe_name = safe_name(c.name);
#if defined(__APPLE__)
  const fs::path root = out_dir / (c.name + ".app");
  const fs::path exe_dir = root / "Contents" / "MacOS";
  const fs::path resources = root / "Contents" / "Resources";
  const fs::path lib_dir = root / "Contents" / "Frameworks";
#else
  const fs::path root = out_dir / exe_name;
  const fs::path exe_dir = root;
  const fs::path resources = root;
  const fs::path lib_dir = root / "lib";
#endif
  const fs::path launcher = exe_dir / (exe_name + kExe);
  auto die = [&](std::string message) -> std::optional<Built> {
    error = std::move(message);
    return std::nullopt;
  };

  try {
    if (!clear_output(root, error)) return std::nullopt;
    fs::create_directories(exe_dir);
    fs::create_directories(resources / "app");

    // The host, named after the app, so the OS shows the app's name for it.
    copy_into(*host, launcher);

    // The program and what goes with it, under app/. The bundled config points at them there.
    AppConfig bundled = c;
    std::vector<fs::path> programs;  // native binaries whose libraries get bundled
    if (!c.exec.empty()) {
      bundled.exec = resources / "app" / c.exec.filename();
      copy_into(c.exec, bundled.exec);
      if (pkg::is_native_binary(bundled.exec)) programs.push_back(bundled.exec);
    }
    bundled.include.clear();
    for (const auto& inc : c.include) {
      std::error_code ec;
      if (!fs::exists(inc, ec)) return die("app.include: nothing at " + inc.string());
      if (inc == c.exec) continue;
      const fs::path to = resources / "app" / inc.filename();
      copy_into(inc, to);
      bundled.include.push_back(to);
    }
    if (!c.window.font.empty()) {
      fs::create_directories(resources / "fonts");
      bundled.window.font = resources / "fonts" / c.window.font.filename();
      copy_into(c.window.font, bundled.window.font);
    }
    if (!c.window.menubar_icon.empty()) {
      bundled.window.menubar_icon = resources / ("menubar" + c.window.menubar_icon.extension().string());
      copy_into(c.window.menubar_icon, bundled.window.menubar_icon);
    }
    // A path cwd inside the project would point outside the bundle once it's moved.
    if (c.cwd != "home" && c.cwd != "app") {
      const fs::path r = fs::path(c.cwd).lexically_relative(c.file.parent_path());
      if (!r.empty() && *r.begin() != "..")
        std::fprintf(stderr, "tuitron: warning: app.cwd is inside the project (%s); the built app will still use that absolute path\n", c.cwd.c_str());
    }

    [[maybe_unused]] bool has_icon = false;
    bundled.icon.clear();
    if (!c.icon.empty()) {
#if defined(__APPLE__)
      const fs::path icns = resources / "AppIcon.icns";
      if (c.icon.extension() == ".icns") copy_into(c.icon, icns);
      else if (!make_icns(c.icon, icns, error)) return std::nullopt;
#elif !defined(_WIN32)  // there it goes into the .exe
      copy_into(c.icon, resources / ("icon" + c.icon.extension().string()));
#endif
      has_icon = true;
    }

    write_file(resources / "tuitron.toml", "# Written by tuitron build. Paths are relative to this file.\n" + to_toml(bundled, resources));

    // Shared libraries: the host's (SDL and what it needs) and the program's, so the app runs on
    // machines that don't have them installed.
#if defined(_WIN32)
    for (const auto& e : fs::directory_iterator(host->parent_path()))
      if (e.is_regular_file() && e.path().extension() == ".dll") copy_into(e.path(), exe_dir / e.path().filename());
    if (!pkg::set_exe_details(launcher, c, icon_file(out_dir, c), error)) return std::nullopt;
#else
    if (!pkg::bundle_libraries(launcher, lib_dir, error, *host)) return std::nullopt;
    for (const auto& p : programs)
      if (!pkg::bundle_libraries(p, lib_dir, error)) return std::nullopt;
#endif

#if defined(__APPLE__)
    // The app can't run on a macOS older than its binaries were built for, whatever the config says.
    AppConfig listed = c;
    if (const pkg::Minimum needs = pkg::newest_minimum(root); !needs.version.empty() &&
        update::compare_versions(needs.version, c.macos.minimum_system_version) > 0) {
      listed.macos.minimum_system_version = needs.version;
      warn("the app needs macOS " + needs.version + " or later, not " + c.macos.minimum_system_version + ": " + needs.file.filename().string() +
           " was built for it." +
           (needs.file.string().rfind(resources.string(), 0) == 0  // the developer's own program, not ours
                ? ""
                : "\n  The tuitron from a release, rather than one built from source, makes apps for macOS 12 and later."));
    }
    write_file(root / "Contents" / "Info.plist", info_plist(listed, exe_name, has_icon));
    // Apple silicon runs only signed code. Ad hoc ("-") runs on this Mac; a Developer ID runs on others.
    if (!pkg::sign_app(root, c.macos, error)) return std::nullopt;
#elif !defined(_WIN32)
    std::ostringstream desktop;
    desktop << "[Desktop Entry]\nType=Application\nName=" << c.name << "\nExec=" << launcher.string() << "\nTerminal=false\n";
    if (has_icon) desktop << "Icon=" << (root / ("icon" + c.icon.extension().string())).string() << "\n";
    desktop << "StartupWMClass=" << exe_name << "\n";
    write_file(root / (exe_name + ".desktop"), desktop.str());
#endif
  } catch (const fs::filesystem_error& e) {
    return die(std::string("couldn't write the app: ") + e.what());
  }
  if (const std::string outside = outside_program(c); !outside.empty())
    warn("this app runs " + outside + ", which isn't inside it, so it only works where " + outside + (c.exec.empty() ? " and what it runs are" : " is") +
         " installed.\n  To share it, make your program a single file and bundle that with app.exec (docs/desktop.md, \"Bundling your program\").");
  return Built{root, launcher};
}

std::optional<AppConfig> load_for_build(const Args& a, std::string& error) {
  auto c = load_config(a.config, error);
  if (!c) return std::nullopt;
  if (!a.sign.empty()) c->macos.sign = a.sign;
  if (!a.profile.empty()) c->macos.notary_profile = a.profile;
  if (a.notarize || !a.profile.empty()) c->macos.notarize = true;
  if (a.no_notarize) c->macos.notarize = false;
  if (c->macos.notarize && c->macos.sign == "-") {
    error = "notarizing needs a Developer ID Application identity: set macos.sign or pass --sign";
    return std::nullopt;
  }
  return c;
}

// ---- notarize ----

// A --no-wait submission is recorded beside the file, so --check can find it.
fs::path record_path(const fs::path& file) { return file.parent_path() / (file.filename().string() + ".notarization"); }

void say(const std::string& s) {
  std::printf("%s\n", s.c_str());
  std::fflush(stdout);
}

// What to do with a submission's status: staple it, explain the rejection, or say it's still going.
// Exit codes: 0 notarized (or submitted, for --no-wait), 1 failed or rejected, 3 still being checked
// when asked with --check, so a script can poll it.
[[maybe_unused]] int finish_submission(const fs::path& file, const pkg::Submission& sub, const pkg::NotaryAuth& auth, bool checking = false) {
  std::error_code ec;
  if (sub.status == "Accepted") {
    say("Apple accepted it; attaching the ticket so it opens offline too");
    std::string error;
    if (!pkg::staple(file, error)) return fail(error);
    fs::remove(record_path(file), ec);
    say("notarized " + file.string() + ": it opens on any Mac without warnings");
    return 0;
  }
  if (sub.status == "In Progress") {
    write_file(record_path(file), sub.id + "\n");
    say("submitted as " + sub.id + "; Apple is still checking it");
    say("finish with: tuitron notarize --check " + pkg::quote(file.string()));
    return checking ? 3 : 0;
  }
  fs::remove(record_path(file), ec);
  std::string why = "Apple didn't accept it (" + (sub.status.empty() ? std::string("no status") : sub.status) + ")";
  if (!sub.message.empty()) why += ": " + sub.message;
  why += "\nApple's report:\n" + pkg::notary_log(sub.id, auth);
  return fail(why);
}

// The disk image tuitron package makes for a config, when notarize is given no file.
[[maybe_unused]] fs::path default_package(const AppConfig& c, const Args& a) {
  const fs::path out_dir = a.out.empty() ? c.file.parent_path() / "dist" : fs::absolute(a.out);
  return out_dir / (safe_name(c.name) + "-" + c.version + ".dmg");
}

int cmd_notarize(const Args& a) {
#if !defined(__APPLE__)
  (void)a;
  return fail("notarization is for macOS apps; run it on a Mac");
#else
  std::string error;
  // The config is optional here: it gives a default file and profile.
  std::optional<AppConfig> c;
  std::error_code ec;
  if (fs::exists(a.config, ec)) {
    c = load_config(a.config, error);
    if (!c) return fail(error);
  }
  fs::path file;
  if (!a.positional.empty()) file = fs::absolute(a.positional[0]);
  else if (c) file = default_package(*c, a);
  else return fail("which file? tuitron notarize path/to/App.dmg (or run it next to a tuitron.toml)");
  const std::string profile = !a.profile.empty() ? a.profile : c ? c->macos.notary_profile : std::string();

  auto auth = pkg::notary_auth(profile, error);
  if (!auth) return fail(error);

  if (a.check) {
    std::string id = a.id;
    if (id.empty()) {
      std::ifstream in(record_path(file));
      std::getline(in, id);
    }
    if (id.empty()) return fail("no submission recorded for " + file.filename().string() + "; pass --id, or submit it with tuitron notarize");
    pkg::Submission sub;
    if (!pkg::notary_info(id, *auth, sub, error)) return fail(error);
    return finish_submission(file, sub, *auth, true);
  }

  if (!pkg::check_notarizable(file, error)) return fail(error);
  pkg::Submission sub;
  if (!pkg::notary_submit(file, *auth, !a.no_wait, sub, error, say)) return fail(error);
  return finish_submission(file, sub, *auth);
#endif
}

int cmd_build(const Args& a) {
  std::string error;
  const auto c = load_for_build(a, error);
  if (!c) return fail(error);
  const fs::path out_dir = a.out.empty() ? c->file.parent_path() / "dist" : fs::absolute(a.out);
  const auto built = build_app(*c, out_dir, error);
  if (!built) return fail(error);

  std::printf("built %s\n", built->root.string().c_str());
#if defined(__APPLE__)
  std::printf("signed %s\n", c->macos.sign == "-" ? "ad hoc (runs on this Mac; set macos.sign to share it)" : ("as " + c->macos.sign).c_str());
  std::printf("open it with: open %s\n", pkg::quote(built->root.string()).c_str());
#elif defined(_WIN32)
  std::printf("run it with: %s\n", built->launcher.string().c_str());
#else
  std::printf("run it with: %s (or install %s.desktop into ~/.local/share/applications)\n", built->launcher.string().c_str(),
              safe_name(c->name).c_str());
#endif
  return 0;
}

// build, then a file to hand out: a .dmg on macOS (signed and notarized if configured), an
// AppImage on Linux, a .zip and an installer on Windows.
int cmd_package(const Args& a) {
  std::string error;
  const auto c = load_for_build(a, error);
  if (!c) return fail(error);
#if defined(__APPLE__)
  // Find credentials before spending time on a build that couldn't be notarized.
  std::optional<pkg::NotaryAuth> auth;
  if (c->macos.notarize) {
    auth = pkg::notary_auth(c->macos.notary_profile, error);
    if (!auth) return fail(error);
  }
#endif
  const fs::path out_dir = a.out.empty() ? c->file.parent_path() / "dist" : fs::absolute(a.out);
  const auto built = build_app(*c, out_dir, error);
  if (!built) return fail(error);
  std::printf("built %s\n", built->root.string().c_str());
  const std::string base = safe_name(c->name) + "-" + c->version;

#if defined(__APPLE__)
  const fs::path dmg = out_dir / (base + ".dmg");
  if (!pkg::make_dmg(built->root, dmg, c->name, error)) return fail(error);
  if (c->macos.sign != "-" && !pkg::sign_file(dmg, c->macos.sign, error)) return fail(error);
  say("made " + dmg.string());
  if (auth) {
    pkg::Submission sub;
    if (!pkg::notary_submit(dmg, *auth, !a.no_wait, sub, error, say)) return fail(error);
    return finish_submission(dmg, sub, *auth);
  } else if (c->macos.sign == "-") {
    say("signed ad hoc, so other Macs will refuse it; set macos.sign and macos.notarize to share it");
  } else {
    say("signed but not notarized, so other Macs will warn before opening it; set macos.notarize to fix that");
  }
#elif defined(_WIN32)
  const fs::path zip = out_dir / (base + ".zip");
  std::string out;
  if (!pkg::run("tar -a -c -f " + pkg::quote(zip.string()) + " -C " + pkg::quote(out_dir.string()) + " " + pkg::quote(built->root.filename().string()), &out))
    return fail("couldn't make the zip:\n" + out);
  say("made " + zip.string());
  if (pkg::find_inno_setup().empty()) {
    say("to make an installer too, install Inno Setup (winget install JRSoftware.InnoSetup) and run this again");
  } else {
    const fs::path setup = out_dir / (base + "-Setup.exe");
    if (!pkg::make_installer(built->root, built->launcher, *c, icon_file(out_dir, *c), setup, error)) return fail(error);
    say("made " + setup.string());
    say("neither is signed, so Windows may warn people the first time they open one");
  }
#else
  std::string arch;
  pkg::run("uname -m", &arch);
  while (!arch.empty() && (arch.back() == '\n' || arch.back() == '\r')) arch.pop_back();
  const fs::path image = out_dir / (base + "-" + arch + ".AppImage");
  if (!pkg::make_appimage(built->root, *c, image, error)) return fail(error);
  say("made " + image.string());
#endif
  return 0;
}

// ---- updates ----

fs::path default_key_path(const std::string& app_id) {
  const char* home = std::getenv("HOME");
#if defined(_WIN32)
  if (!home) home = std::getenv("USERPROFILE");
#endif
  return fs::path(home ? home : ".") / ".tuitron" / "keys" / ((app_id.empty() ? std::string("update") : app_id) + ".key");
}

// A key file: comment lines, then the private key in base64.
std::optional<sign::Seed> read_key(const std::string& text) {
  std::istringstream in(text);
  std::string line, body;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#') body += line;
  return sign::from_base64<32>(body);
}

int cmd_keygen(const Args& a) {
  std::string error;
  std::optional<AppConfig> c;
  std::error_code ec;
  if (fs::exists(a.config, ec)) {
    c = load_config(a.config, error);
    if (!c) return fail(error);
  }
  const fs::path path = a.key.empty() ? default_key_path(c ? c->id : "") : fs::absolute(a.key);
  if (fs::exists(path, ec) && !a.force)
    return fail(path.string() + " exists. A new key can't sign updates for apps already out there; pass --force only if you mean to replace it");
  // Not next to the project, where it could be committed by accident.
  if (c && !a.key.empty()) {
    const fs::path r = path.lexically_relative(c->file.parent_path());
    if (!r.empty() && *r.begin() != "..")
      std::fprintf(stderr, "tuitron: warning: %s is inside the project; keep it out of version control\n", path.string().c_str());
  }
  const auto seed = sign::generate();
  if (!seed) return fail("couldn't get random bytes from the system");
  fs::create_directories(path.parent_path(), ec);
  {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return fail("couldn't write " + path.string());
    f << "# tuitron update signing key" << (c ? " for " + c->id : std::string()) << ". Keep it secret and backed up: updates\n"
      << "# signed with any other key are refused, so losing it means users must reinstall by hand.\n"
      << sign::base64(*seed) << "\n";
  }
#if !defined(_WIN32)
  fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
  const std::string pub = sign::base64(sign::public_key(*seed));
  std::printf("wrote the private key to %s (only you can read it)\n\n", path.string().c_str());
  std::printf("add this to tuitron.toml:\n\n[update]\nfeed = \"https://example.com/%s/feed.json\"\npublic_key = \"%s\"\n\n",
              c ? safe_name(c->name).c_str() : "myapp", pub.c_str());
  std::printf("for CI, put the key's last line in a secret named TUITRON_UPDATE_KEY.\n");
  return 0;
}

std::string now_utc() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

int cmd_release(const Args& a) {
  std::string error;
  const auto c = load_for_build(a, error);
  if (!c) return fail(error);
  if (!c->update.enabled()) return fail("add an [update] section to tuitron.toml first (tuitron keygen prints one)");

  // The key, from the flag, the environment (CI) or where keygen put it.
  std::optional<sign::Seed> seed;
  std::string from;
  if (!a.key.empty()) {
    std::ifstream in(a.key, std::ios::binary);
    if (!in) return fail("couldn't read " + a.key.string());
    std::ostringstream s;
    s << in.rdbuf();
    seed = read_key(s.str()), from = a.key.string();
  } else if (const char* env = std::getenv("TUITRON_UPDATE_KEY"); env && *env) {
    seed = read_key(env), from = "TUITRON_UPDATE_KEY";
  } else {
    const fs::path p = default_key_path(c->id);
    std::ifstream in(p, std::ios::binary);
    if (!in) return fail("no signing key: pass --key, set TUITRON_UPDATE_KEY, or make one with tuitron keygen");
    std::ostringstream s;
    s << in.rdbuf();
    seed = read_key(s.str()), from = p.string();
  }
  if (!seed) return fail(from + " doesn't hold a signing key");
  if (sign::base64(sign::public_key(*seed)) != c->update.public_key)
    return fail("the key in " + from + " doesn't match update.public_key, so the app would refuse what it signs");

  std::string base = a.url;
  if (base.empty()) base = c->update.feed.substr(0, c->update.feed.rfind('/'));
  while (!base.empty() && base.back() == '/') base.pop_back();

#if defined(__APPLE__)
  std::optional<pkg::NotaryAuth> auth;
  if (c->macos.notarize) {
    auth = pkg::notary_auth(c->macos.notary_profile, error);
    if (!auth) return fail(error);
  }
#endif
  const fs::path out_dir = a.out.empty() ? c->file.parent_path() / "dist" : fs::absolute(a.out);
  const auto built = build_app(*c, out_dir, error);
  if (!built) return fail(error);
  say("built " + built->root.string());

  const std::string platform = update::platform();
  const fs::path dir = out_dir / "update";
  std::error_code ec;
  fs::create_directories(dir, ec);
  const std::string name = safe_name(c->name) + "-" + c->version + "-" + platform + ".tar.gz";
  const fs::path archive = dir / name;
  fs::remove(archive, ec);

#if defined(__APPLE__)
  // The app itself is notarized and stapled, as it's what users end up running.
  if (auth) {
    pkg::Submission sub;
    if (!pkg::notary_submit(built->root, *auth, true, sub, error, say)) return fail(error);
    if (sub.status != "Accepted") return finish_submission(built->root, sub, *auth);
    if (!pkg::staple(built->root, error)) return fail(error);
    say("notarized " + built->root.filename().string());
  } else if (c->macos.sign == "-") {
    say("warning: signed ad hoc, so the update only runs on this Mac; set macos.sign to share it");
  }
  // COPYFILE_DISABLE keeps macOS's ._ metadata files out of the archive.
  std::string out;
  if (!pkg::run("COPYFILE_DISABLE=1 tar -czf " + pkg::quote(archive.string()) + " -C " + pkg::quote(out_dir.string()) + " " +
                    pkg::quote(built->root.filename().string()),
                &out))
    return fail("couldn't make the archive:\n" + out);
#elif defined(_WIN32)
  // What's in the folder, not the folder. Made from inside it under a plain name, so no path is on tar's command line.
  const fs::path plain = out_dir / ".update.tar.gz";
  fs::remove(plain, ec);
  std::string out;
  if (!pkg::run("cd /d " + pkg::quote(built->root.string()) + " && \"%SystemRoot%\\System32\\tar.exe\" -czf ..\\.update.tar.gz .", &out))
    return fail("couldn't make the archive:\n" + out);
  fs::rename(plain, archive, ec);
  if (ec) return fail("couldn't write " + archive.string());
#else
  const fs::path image = out_dir / (safe_name(c->name) + ".AppImage");
  if (!pkg::make_appimage(built->root, *c, image, error)) return fail(error);
  std::string out;
  if (!pkg::run("tar -czf " + pkg::quote(archive.string()) + " -C " + pkg::quote(out_dir.string()) + " " + pkg::quote(image.filename().string()), &out))
    return fail("couldn't make the archive:\n" + out);
#endif

  const auto sig = sign::sign(*seed, sign::followed_by(sign::from_file(archive), update::signed_trailer(c->id, c->version, platform)));
  if (!sig) return fail("couldn't read " + archive.string() + " to sign it");

  // The feed: this platform is added to one for the same version (from another machine's
  // release, say), or it starts a new one.
  const fs::path feed_path = dir / "feed.json";
  update::Feed feed;
  if (std::ifstream in(feed_path); in) {
    std::ostringstream s;
    s << in.rdbuf();
    if (auto old = update::parse_feed(s.str(), error); old && old->version == c->version) feed = *old;
    else if (old && update::compare_versions(old->version, c->version) > 0)
      say("warning: replacing a feed for a newer version (" + old->version + ")");
  }
  feed.version = c->version;
  if (!a.notes.empty()) feed.notes = a.notes;
  feed.date = now_utc();
  feed.platforms[platform] = {base + "/" + name, sign::base64(*sig), fs::file_size(archive, ec)};
  write_file(feed_path, update::to_json(feed));

  say("signed " + archive.string());
  say("wrote " + feed_path.string());
  say("");
  say("upload both to " + base + "/, the feed last, so it never points at a file that isn't there yet.");
  say("apps on older versions will offer " + c->version + " the next time they start.");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const auto args = parse(argc, argv);
  if (!args) return 2;
  if (args->command == "init") return cmd_init(*args);
  if (args->command == "check") return cmd_check(*args);
  if (args->command == "run") return cmd_run(*args);
  if (args->command == "mcp") return cmd_mcp(*args);
  if (args->command == "build") return cmd_build(*args);
  if (args->command == "package") return cmd_package(*args);
  if (args->command == "notarize") return cmd_notarize(*args);
  if (args->command == "keygen") return cmd_keygen(*args);
  if (args->command == "release") return cmd_release(*args);
  return fail("unknown command " + args->command + " (see tuitron --help)");
}
