// axtui: turns a terminal UI program into a desktop app.
//
//   axtui init [program]     write an axtui.toml for a program
//   axtui check              read the config and show what it means
//   axtui run                run the app in a window, without packaging it
//   axtui build              package it: Name.app on macOS, a folder on Linux and Windows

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

using namespace axhost;

namespace {

constexpr const char* kVersion = "0.1.0";

#if defined(_WIN32)
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

int fail(const std::string& message) {
  std::fprintf(stderr, "axtui: %s\n", message.c_str());
  return 1;
}

void usage() {
  std::printf(
      "axtui %s: turns a terminal UI program into a desktop app.\n\n"
      "usage: axtui <command> [options]\n\n"
      "  init [program]   write an axtui.toml for a program (a file to bundle, or an installed command)\n"
      "  check            read the config and show what it resolves to\n"
      "  run              run the app in a window, without packaging it\n"
      "  build            package the app into dist/: Name.app on macOS, a folder elsewhere\n\n"
      "options:\n"
      "  -c, --config FILE   default ./axtui.toml\n"
      "  -o, --out DIR       where build puts the app, default dist next to the config\n"
      "  --force             init: overwrite an existing axtui.toml\n",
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

// axtui-host lives next to axtui, unless AXTUI_HOST says otherwise.
std::optional<fs::path> find_host(std::string& error) {
  if (const char* env = std::getenv("AXTUI_HOST"); env && *env) {
    if (fs::is_regular_file(env)) return fs::path(env);
    error = "AXTUI_HOST points at " + std::string(env) + ", which doesn't exist";
    return std::nullopt;
  }
  const fs::path host = self_path().parent_path() / (std::string("axtui-host") + kExe);
  std::error_code ec;
  if (fs::is_regular_file(host, ec)) return host;
  error = "can't find axtui-host next to axtui (looked for " + host.string() + "); set AXTUI_HOST";
  return std::nullopt;
}

std::string shell_quote(const std::string& s) {
#if defined(_WIN32)
  return "\"" + s + "\"";
#else
  std::string out = "'";
  for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
#endif
}

bool run_quiet(const std::string& command) {
#if defined(_WIN32)
  return std::system((command + " >NUL 2>&1").c_str()) == 0;
#else
  return std::system((command + " >/dev/null 2>&1").c_str()) == 0;
#endif
}

bool have_tool(const char* name) {
#if defined(_WIN32)
  return run_quiet(std::string("where ") + name);
#else
  return run_quiet(std::string("command -v ") + name);
#endif
}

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
  fs::path config = "axtui.toml";
  fs::path out;
  bool force = false;
};

std::optional<Args> parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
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
      std::printf("axtui %s\n", kVersion);
      std::exit(0);
    } else if (s == "-c" || s == "--config") {
      auto v = value();
      if (!v) return std::nullopt;
      a.config = *v;
    } else if (s == "-o" || s == "--out") {
      auto v = value();
      if (!v) return std::nullopt;
      a.out = *v;
    } else if (s == "--force") a.force = true;
    else if (s.rfind("-", 0) == 0) {
      fail("unknown option " + s + " (see axtui --help)");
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

int cmd_init(const Args& a) {
  std::error_code ec;
  if (fs::exists(a.config, ec) && !a.force) return fail(a.config.string() + " already exists (use --force to replace it)");
  const fs::path dir = fs::absolute(a.config).parent_path();
  std::string name = dir.filename().string();
  if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
  std::string id_part;
  for (char c : safe_name(name)) id_part += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '-';

  std::string program_line;
  if (a.positional.empty()) {
    program_line = "exec = \"path/to/your-program\"   # the program to bundle, relative to this file\n"
                   "# command = [\"python3\", \"-m\", \"myapp\"]   # or run an installed command instead\n";
  } else if (fs::is_regular_file(a.positional[0], ec)) {
    program_line = "exec = \"" + fs::path(a.positional[0]).generic_string() + "\"   # the program to bundle, relative to this file\n";
  } else {
    std::string list;
    for (const auto& p : a.positional) list += (list.empty() ? "\"" : ", \"") + p + "\"";
    program_line = "command = [" + list + "]   # an installed command; it isn't bundled\n";
  }

  std::ostringstream o;
  o << "# How " << name << " becomes a desktop app. `axtui run` tries it; `axtui build` packages it.\n\n"
    << "[app]\n"
    << "name = \"" << name << "\"\n"
    << "id = \"com.example." << (id_part.empty() ? "app" : id_part) << "\"   # reverse DNS, unique to your app\n"
    << "version = \"0.1.0\"\n"
    << program_line
    << "# args = []\n"
    << "# include = [\"assets\"]   # more files or folders bundled next to the program\n"
    << "# icon = \"icon.png\"      # a 1024x1024 .png, or an .icns\n"
    << "cwd = \"home\"             # home, app (the program's folder) or a path\n"
    << "shell_env = " << (a.positional.empty() || fs::is_regular_file(a.positional[0], ec) ? "false" : "true")
    << "        # take PATH from the login shell (apps opened from the Dock get a minimal one)\n\n"
    << "[window]\n"
    << "size = \"100x32\"   # columns x rows\n"
    << "font_size = 13\n"
    << "# font = \"fonts/YourMono.ttf\"\n"
    << "# background = \"16161a\"\n"
    << "# foreground = \"e6e6e6\"\n\n"
    << "[env]\n"
    << "# MY_APP_MODE = \"desktop\"\n";
  write_file(a.config, o.str());
  std::printf("wrote %s\n", a.config.string().c_str());
  if (a.positional.empty()) std::printf("set app.exec to your program, then run `axtui run`\n");
  else std::printf("try it with `axtui run`, package it with `axtui build`\n");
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
bool make_icns(const fs::path& png, const fs::path& icns, std::string& error) {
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

std::string info_plist(const AppConfig& c, const std::string& executable, bool has_icon) {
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
  kv("LSMinimumSystemVersion", "12.0");
  if (has_icon) kv("CFBundleIconFile", "AppIcon");
  o << "  <key>NSHighResolutionCapable</key>\n  <true/>\n"
       "  <key>NSSupportsAutomaticGraphicsSwitching</key>\n  <true/>\n"
       "</dict>\n</plist>\n";
  return o.str();
}

// Removes a previous build, but only if it looks like one.
bool clear_output(const fs::path& path, std::string& error) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return true;
  const bool ours = fs::exists(path / "Contents" / "Resources" / "axtui.toml", ec) || fs::exists(path / "axtui.toml", ec);
  if (!ours) {
    error = path.string() + " exists and wasn't made by axtui build; move it away first";
    return false;
  }
  fs::remove_all(path, ec);
  if (ec) error = "couldn't remove the old " + path.string() + ": " + ec.message();
  return !ec;
}

int cmd_build(const Args& a) {
  std::string error;
  const auto loaded = load_config(a.config, error);
  if (!loaded) return fail(error);
  const AppConfig& c = *loaded;
  const auto host = find_host(error);
  if (!host) return fail(error);

  const fs::path out_dir = a.out.empty() ? c.file.parent_path() / "dist" : fs::absolute(a.out);
  const std::string exe_name = safe_name(c.name);
#if defined(__APPLE__)
  const fs::path root = out_dir / (c.name + ".app");
  const fs::path exe_dir = root / "Contents" / "MacOS";
  const fs::path resources = root / "Contents" / "Resources";
#else
  const fs::path root = out_dir / exe_name;
  const fs::path exe_dir = root;
  const fs::path resources = root;
#endif

  try {
    if (!clear_output(root, error)) return fail(error);
    fs::create_directories(exe_dir);
    fs::create_directories(resources / "app");

    // The host, named after the app, so the OS shows the app's name for it.
    copy_into(*host, exe_dir / (exe_name + kExe));

    // The program and what goes with it, under app/. The bundled config points at them there.
    AppConfig bundled = c;
    if (!c.exec.empty()) {
      bundled.exec = resources / "app" / c.exec.filename();
      copy_into(c.exec, bundled.exec);
    }
    bundled.include.clear();
    for (const auto& inc : c.include) {
      std::error_code ec;
      if (!fs::exists(inc, ec)) return fail("app.include: nothing at " + inc.string());
      const fs::path to = resources / "app" / inc.filename();
      if (inc == c.exec) continue;
      copy_into(inc, to);
      bundled.include.push_back(to);
    }
    if (!c.window.font.empty()) {
      fs::create_directories(resources / "fonts");
      bundled.window.font = resources / "fonts" / c.window.font.filename();
      copy_into(c.window.font, bundled.window.font);
    }
    // A path cwd inside the project would point outside the bundle once it's moved.
    if (c.cwd != "home" && c.cwd != "app") {
      const fs::path r = fs::path(c.cwd).lexically_relative(c.file.parent_path());
      if (!r.empty() && *r.begin() != "..")
        std::fprintf(stderr, "axtui: warning: app.cwd is inside the project (%s); the built app will still use that absolute path\n", c.cwd.c_str());
    }

    bool has_icon = false;
    bundled.icon.clear();
    if (!c.icon.empty()) {
#if defined(__APPLE__)
      const fs::path icns = resources / "AppIcon.icns";
      if (c.icon.extension() == ".icns") copy_into(c.icon, icns);
      else if (!make_icns(c.icon, icns, error)) return fail(error);
      has_icon = true;
#else
      copy_into(c.icon, resources / ("icon" + c.icon.extension().string()));
      has_icon = true;
#endif
    }

    write_file(resources / "axtui.toml", "# Written by axtui build. Paths are relative to this file.\n" + to_toml(bundled, resources));

#if defined(__APPLE__)
    write_file(root / "Contents" / "Info.plist", info_plist(c, exe_name, has_icon));
    // Apple silicon only runs signed code; an ad-hoc signature is enough on this Mac.
    // Signing for other Macs (Developer ID, notarization) comes with `axtui sign`.
    if (have_tool("codesign") && !run_quiet("codesign --force --deep --sign - " + shell_quote(root.string())))
      std::fprintf(stderr, "axtui: warning: ad-hoc signing failed; the app may not open on Apple silicon\n");
#elif !defined(_WIN32)
    std::ostringstream desktop;
    desktop << "[Desktop Entry]\nType=Application\nName=" << c.name << "\nExec=" << (root / exe_name).string() << "\nTerminal=false\n";
    if (has_icon) desktop << "Icon=" << (root / ("icon" + c.icon.extension().string())).string() << "\n";
    desktop << "StartupWMClass=" << exe_name << "\n";
    write_file(root / (exe_name + ".desktop"), desktop.str());
#endif
  } catch (const fs::filesystem_error& e) {
    return fail(std::string("couldn't write the app: ") + e.what());
  }

  std::printf("built %s\n", root.string().c_str());
#if defined(__APPLE__)
  std::printf("open it with: open %s\n", shell_quote(root.string()).c_str());
#elif defined(_WIN32)
  std::printf("run it with: %s\n", (root / (exe_name + kExe)).string().c_str());
#else
  std::printf("run it with: %s (or install %s.desktop into ~/.local/share/applications)\n", (root / exe_name).string().c_str(), exe_name.c_str());
#endif
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const auto args = parse(argc, argv);
  if (!args) return 2;
  if (args->command == "init") return cmd_init(*args);
  if (args->command == "check") return cmd_check(*args);
  if (args->command == "run") return cmd_run(*args);
  if (args->command == "build") return cmd_build(*args);
  return fail("unknown command " + args->command + " (see axtui --help)");
}
