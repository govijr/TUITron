#include "config.hpp"

#include <toml++/toml.hpp>

#include "keys.hpp"
#include "sign.hpp"

#include <cctype>
#include <cstdio>
#include <sstream>

namespace tuihost {
namespace {

bool valid_id(const std::string& id) {
  if (id.empty() || id.front() == '.' || id.back() == '.' || id.find('.') == std::string::npos) return false;
  for (char c : id)
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-') return false;
  return true;
}

// Updates are only as safe as their signature, but the feed should still not be readable or
// changeable on the way: https, except on this machine for testing.
bool valid_feed_url(const std::string& url) {
  if (url.rfind("https://", 0) == 0) return url.size() > 8;
  for (const char* local : {"http://localhost:", "http://localhost/", "http://127.0.0.1:", "http://127.0.0.1/"})
    if (url.rfind(local, 0) == 0) return true;
  return false;
}

bool valid_hex(const std::string& s) {
  const std::string h = !s.empty() && s[0] == '#' ? s.substr(1) : s;
  if (h.size() != 6) return false;
  for (char c : h)
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
  return true;
}

template <typename View>
std::vector<std::string> strings(const View& node, const char* key, std::string& error) {
  std::vector<std::string> out;
  if (!node) return out;
  const toml::array* arr = node.as_array();
  if (!arr) {
    error = std::string(key) + " must be a list of strings, like [\"a\", \"b\"]";
    return out;
  }
  for (const auto& v : *arr) {
    if (auto s = v.value<std::string>()) out.push_back(*s);
    else {
      error = std::string(key) + " must contain only strings";
      return {};
    }
  }
  return out;
}

fs::path resolve(const fs::path& base, const std::string& p) {
  if (p.empty()) return {};
  fs::path path(p);
  if (!p.empty() && p[0] == '~') {
    if (const char* home = std::getenv("HOME")) path = fs::path(home) / p.substr(p.size() > 1 && p[1] == '/' ? 2 : 1);
  }
  return (path.is_absolute() ? path : base / path).lexically_normal();
}

std::string quote(const std::string& s) {
  std::ostringstream o;
  o << toml::value<std::string>(s);
  return o.str();
}

std::string rel(const fs::path& p, const fs::path& base) {
  const fs::path r = p.lexically_relative(base);
  if (!r.empty() && *r.begin() != "..") return r.generic_string();
  return p.generic_string();
}

}  // namespace

std::vector<std::string> AppConfig::argv() const {
  std::vector<std::string> out;
  if (!command.empty()) out = command;
  else out.push_back(exec.string());
  out.insert(out.end(), args.begin(), args.end());
  return out;
}

std::string safe_name(const std::string& name) {
  std::string out;
  for (char c : name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (std::isalnum(u) || c == '-' || c == '_' || c == '.' || u >= 0x80) out += c;
    else if (c == ' ' && !out.empty() && out.back() != '-') out += '-';
  }
  while (!out.empty() && (out.back() == '-' || out.back() == '.')) out.pop_back();
  return out.empty() ? "app" : out;
}

std::optional<AppConfig> load_config(const fs::path& file, std::string& error) {
  toml::table t;
  try {
    t = toml::parse_file(file.string());
  } catch (const toml::parse_error& e) {
    const auto& at = e.source().begin;
    error = file.string() + ":" + std::to_string(at.line) + ":" + std::to_string(at.column) + ": " + std::string(e.description());
    return std::nullopt;
  }

  AppConfig c;
  c.file = fs::absolute(file).lexically_normal();
  const fs::path base = c.file.parent_path();
  auto fail = [&](const std::string& message) {
    error = file.string() + ": " + message;
    return std::nullopt;
  };

  for (auto&& [key, value] : t)
    if (key != "app" && key != "window" && key != "env" && key != "macos" && key != "update" && key != "agent")
      return fail("unknown section [" + std::string(key.str()) + "]; expected [app], [window], [env], [macos], [update] or [agent]");

  const auto app = t["app"];
  if (!app.is_table()) return fail("missing the [app] section");
  for (auto&& [key, value] : *app.as_table()) {
    static const char* known[] = {"name", "id", "version", "exec", "command", "args", "include", "icon", "cwd", "shell_env"};
    bool ok = false;
    for (const char* k : known) ok = ok || key == k;
    if (!ok) return fail("unknown key app." + std::string(key.str()));
  }

  c.name = app["name"].value_or(std::string());
  c.id = app["id"].value_or(std::string());
  c.version = app["version"].value_or(c.version);
  if (c.name.empty()) return fail("app.name is required");
  if (!valid_id(c.id)) return fail("app.id must look like com.example.myapp (letters, digits, dots and hyphens)");

  const std::string exec = app["exec"].value_or(std::string());
  std::string list_error;
  c.command = strings(app["command"], "app.command", list_error);
  c.args = strings(app["args"], "app.args", list_error);
  for (const auto& inc : strings(app["include"], "app.include", list_error)) c.include.push_back(resolve(base, inc));
  if (!list_error.empty()) return fail(list_error);
  if (exec.empty() == c.command.empty()) return fail("set exactly one of app.exec (a program to bundle) or app.command (an installed command)");
  if (!exec.empty()) {
    c.exec = resolve(base, exec);
    std::error_code ec;
    if (!fs::is_regular_file(c.exec, ec)) return fail("app.exec: no program at " + c.exec.string());
  }
  if (const auto icon = app["icon"].value<std::string>()) {
    c.icon = resolve(base, *icon);
    std::error_code ec;
    if (!fs::is_regular_file(c.icon, ec)) return fail("app.icon: no file at " + c.icon.string());
  }
  c.cwd = app["cwd"].value_or(c.cwd);
  if (c.cwd != "home" && c.cwd != "app") c.cwd = resolve(base, c.cwd).string();
  if (c.cwd == "app" && c.exec.empty()) return fail("app.cwd = \"app\" needs app.exec");
  c.shell_env = app["shell_env"].value_or(c.shell_env);

  if (const auto win = t["window"]; win) {
    if (!win.is_table()) return fail("[window] must be a section");
    for (auto&& [key, value] : *win.as_table()) {
      static const char* known[] = {"title", "lock_title", "size", "font", "font_size", "padding", "background", "foreground", "titlebar", "mode", "hotkey", "menubar_icon"};
      bool ok = false;
      for (const char* k : known) ok = ok || key == k;
      if (!ok) return fail("unknown key window." + std::string(key.str()));
    }
    WindowConfig& w = c.window;
    w.title = win["title"].value_or(std::string());
    w.lock_title = win["lock_title"].value_or(false);
    if (const auto size = win["size"].value<std::string>()) {
      unsigned cols = 0, rows = 0;
      if (std::sscanf(size->c_str(), "%ux%u", &cols, &rows) != 2 || cols < 2 || rows < 1 || cols > 1000 || rows > 1000)
        return fail("window.size must look like \"100x32\" (columns x rows)");
      w.cols = static_cast<uint16_t>(cols), w.rows = static_cast<uint16_t>(rows);
    }
    if (const auto font = win["font"].value<std::string>()) {
      w.font = resolve(base, *font);
      std::error_code ec;
      if (!fs::is_regular_file(w.font, ec)) return fail("window.font: no file at " + w.font.string());
    }
    w.font_size = win["font_size"].value_or(w.font_size);
    if (w.font_size < 4 || w.font_size > 96) return fail("window.font_size must be between 4 and 96");
    w.padding = win["padding"].value_or(w.padding);
    if (w.padding < 0 || w.padding > 200) return fail("window.padding must be between 0 and 200");
    w.background = win["background"].value_or(w.background);
    w.foreground = win["foreground"].value_or(w.foreground);
    if (!valid_hex(w.background) || !valid_hex(w.foreground)) return fail("window colours must look like \"1e1e24\"");
    w.titlebar = win["titlebar"].value_or(w.titlebar);
    if (w.titlebar != "native" && w.titlebar != "transparent" && w.titlebar != "inline" && w.titlebar != "none")
      return fail("window.titlebar must be \"native\", \"transparent\", \"inline\" or \"none\"");
    const std::string mode = win["mode"].value_or(std::string("window"));
    if (mode != "window" && mode != "menubar") return fail("window.mode must be \"window\" or \"menubar\"");
    w.menubar = mode == "menubar";
    w.hotkey = win["hotkey"].value_or(std::string());
    if (!w.hotkey.empty()) {
      const auto keys = parse_keys(w.hotkey);
      if (!keys || !keys->modified()) return fail("window.hotkey must be a key with cmd, ctrl or alt, like \"cmd+shift+g\"");
    }
    if (const auto icon = win["menubar_icon"].value<std::string>()) {
      w.menubar_icon = resolve(base, *icon);
      std::error_code ec;
      if (!fs::is_regular_file(w.menubar_icon, ec)) return fail("window.menubar_icon: no file at " + w.menubar_icon.string());
    }
  }

  if (const auto mac = t["macos"]; mac) {
    if (!mac.is_table()) return fail("[macos] must be a section");
    for (auto&& [key, value] : *mac.as_table()) {
      static const char* known[] = {"sign", "entitlements", "notarize", "minimum_system_version", "category"};
      bool ok = false;
      for (const char* k : known) ok = ok || key == k;
      if (!ok) return fail("unknown key macos." + std::string(key.str()));
    }
    MacConfig& m = c.macos;
    m.sign = mac["sign"].value_or(m.sign);
    if (m.sign.empty()) m.sign = "-";
    if (const auto ent = mac["entitlements"].value<std::string>()) {
      m.entitlements = resolve(base, *ent);
      std::error_code ec;
      if (!fs::is_regular_file(m.entitlements, ec)) return fail("macos.entitlements: no file at " + m.entitlements.string());
    }
    if (const auto n = mac["notarize"]; n) {
      if (const auto b = n.value<bool>(); b && n.is_boolean()) m.notarize = *b;
      else if (const auto profile = n.value<std::string>(); profile && !profile->empty()) {
        m.notarize = true;
        m.notary_profile = *profile;
      } else {
        return fail("macos.notarize must be a keychain profile name, or true to use TUITRON_NOTARY_* environment variables");
      }
    }
    if (m.notarize && m.sign == "-") return fail("macos.notarize needs macos.sign set to a Developer ID Application identity");
    m.minimum_system_version = mac["minimum_system_version"].value_or(m.minimum_system_version);
    m.category = mac["category"].value_or(std::string());
  }

  if (const auto up = t["update"]; up) {
    if (!up.is_table()) return fail("[update] must be a section");
    for (auto&& [key, value] : *up.as_table()) {
      static const char* known[] = {"feed", "public_key", "check_on_start"};
      bool ok = false;
      for (const char* k : known) ok = ok || key == k;
      if (!ok) return fail("unknown key update." + std::string(key.str()));
    }
    UpdateConfig& u = c.update;
    u.feed = up["feed"].value_or(std::string());
    u.public_key = up["public_key"].value_or(std::string());
    u.check_on_start = up["check_on_start"].value_or(u.check_on_start);
    if (!valid_feed_url(u.feed))
      return fail("update.feed must be an https:// address (http:// only for localhost, to test)");
    if (!sign::from_base64<32>(u.public_key))
      return fail("update.public_key must be the public key tuitron keygen printed (base64, 44 characters)");
  }

  if (const auto agent = t["agent"]; agent) {
    if (!agent.is_table()) return fail("[agent] must be a section");
    for (auto&& [key, value] : *agent.as_table())
      if (key != "enabled") return fail("unknown key agent." + std::string(key.str()));
    if (!agent["enabled"].is_boolean()) return fail("agent.enabled must be true or false");
    c.agent = agent["enabled"].value_or(false);
  }

  if (const auto env = t["env"]; env) {
    if (!env.is_table()) return fail("[env] must be a section");
    for (auto&& [key, value] : *env.as_table()) {
      const auto s = value.value<std::string>();
      if (!s) return fail("env." + std::string(key.str()) + " must be a string");
      c.env[std::string(key.str())] = *s;
    }
  }
  return c;
}

std::string to_toml(const AppConfig& c, const fs::path& relative_to) {
  std::ostringstream o;
  auto list = [&](const std::vector<std::string>& v) {
    std::string s = "[";
    for (size_t i = 0; i < v.size(); ++i) s += (i ? ", " : "") + quote(v[i]);
    return s + "]";
  };
  o << "[app]\n";
  o << "name = " << quote(c.name) << "\n";
  o << "id = " << quote(c.id) << "\n";
  o << "version = " << quote(c.version) << "\n";
  if (!c.command.empty()) o << "command = " << list(c.command) << "\n";
  else o << "exec = " << quote(rel(c.exec, relative_to)) << "\n";
  if (!c.args.empty()) o << "args = " << list(c.args) << "\n";
  if (!c.icon.empty()) o << "icon = " << quote(rel(c.icon, relative_to)) << "\n";
  o << "cwd = " << quote(c.cwd == "home" || c.cwd == "app" ? c.cwd : rel(c.cwd, relative_to)) << "\n";
  o << "shell_env = " << (c.shell_env ? "true" : "false") << "\n";
  const WindowConfig& w = c.window;
  o << "\n[window]\n";
  if (!w.title.empty()) o << "title = " << quote(w.title) << "\n";
  if (w.lock_title) o << "lock_title = true\n";
  o << "size = \"" << w.cols << "x" << w.rows << "\"\n";
  if (!w.font.empty()) o << "font = " << quote(rel(w.font, relative_to)) << "\n";
  o << "font_size = " << w.font_size << "\n";
  o << "padding = " << w.padding << "\n";
  o << "background = " << quote(w.background) << "\n";
  o << "foreground = " << quote(w.foreground) << "\n";
  o << "titlebar = " << quote(w.titlebar) << "\n";
  if (w.menubar) o << "mode = \"menubar\"\n";
  if (!w.hotkey.empty()) o << "hotkey = " << quote(w.hotkey) << "\n";
  if (!w.menubar_icon.empty()) o << "menubar_icon = " << quote(rel(w.menubar_icon, relative_to)) << "\n";
  if (c.agent) o << "\n[agent]\nenabled = true\n";
  if (c.update.enabled()) {
    o << "\n[update]\n";
    o << "feed = " << quote(c.update.feed) << "\n";
    o << "public_key = " << quote(c.update.public_key) << "\n";
    o << "check_on_start = " << (c.update.check_on_start ? "true" : "false") << "\n";
  }
  if (!c.env.empty()) {
    o << "\n[env]\n";
    for (const auto& [k, v] : c.env) o << quote(k) << " = " << quote(v) << "\n";
  }
  return o.str();
}

}  // namespace tuihost
