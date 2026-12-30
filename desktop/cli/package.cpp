#include "package.hpp"

#include "feed.hpp"

#include <array>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace tuihost::pkg {

std::string quote(const std::string& s) {
#if defined(_WIN32)
  return "\"" + s + "\"";
#else
  std::string out = "'";
  for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
#endif
}

bool run(const std::string& command, std::string* output) {
#if defined(_WIN32)
  const std::string full = "\"" + command + " 2>&1\"";  // cmd takes off the outer quotes, and leaves the ones inside alone
  FILE* p = _popen(full.c_str(), "r");
#else
  const std::string full = command + " 2>&1";
  FILE* p = popen(full.c_str(), "r");
#endif
  if (!p) return false;
  std::array<char, 4096> buf;
  std::string out;
  size_t n;
  while ((n = std::fread(buf.data(), 1, buf.size(), p)) > 0) out.append(buf.data(), n);
#if defined(_WIN32)
  const int status = _pclose(p);
#else
  const int status = pclose(p);
#endif
  if (output) *output = std::move(out);
  return status == 0;
}

bool have(const char* tool) {
#if defined(_WIN32)
  return run(std::string("where ") + tool);
#else
  return run(std::string("command -v ") + tool);
#endif
}

bool is_native_binary(const fs::path& file) {
  std::ifstream f(file, std::ios::binary);
  unsigned char m[4] = {};
  if (!f.read(reinterpret_cast<char*>(m), 4)) return false;
  const uint32_t be = (uint32_t(m[0]) << 24) | (uint32_t(m[1]) << 16) | (uint32_t(m[2]) << 8) | m[3];
  if (be == 0xfeedfacf || be == 0xcffaedfe || be == 0xfeedface || be == 0xcefaedfe || be == 0xcafebabe) return true;  // Mach-O, fat
  if (m[0] == 0x7f && m[1] == 'E' && m[2] == 'L' && m[3] == 'F') return true;
  return m[0] == 'M' && m[1] == 'Z';  // PE
}

namespace {

[[maybe_unused]] std::vector<std::string> lines(const std::string& s) {
  std::vector<std::string> out;
  std::istringstream in(s);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  return out;
}

[[maybe_unused]] std::string trim(std::string s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  const auto b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// "@loader_path/../Frameworks" for a binary in Contents/MacOS and libraries in Contents/Frameworks.
[[maybe_unused]] std::string relative_from(const fs::path& binary, const fs::path& lib_dir, const char* origin) {
  const fs::path rel = fs::weakly_canonical(lib_dir).lexically_relative(fs::weakly_canonical(binary.parent_path()));
  const std::string r = rel.generic_string();
  return r.empty() || r == "." ? std::string(origin) : std::string(origin) + "/" + r;
}

#if defined(__APPLE__)

bool system_library(const std::string& path) { return path.rfind("/usr/lib/", 0) == 0 || path.rfind("/System/", 0) == 0; }

class MachO {
 public:
  explicit MachO(fs::path lib_dir) : lib_dir_(std::move(lib_dir)) {}
  std::string error;

  // binary: the file to change; original: where it came from, for resolving @loader_path and @rpath.
  // inherited: the rpaths of what loads it, whole. As when it runs, those count for its own @rpath libraries too.
  bool fix(const fs::path& binary, const fs::path& original, const std::vector<fs::path>& inherited = {}) {
    std::string out;
    if (!run("otool -L " + quote(binary.string()), &out)) return fail("otool couldn't read " + binary.string() + ":\n" + out);
    std::string id;
    if (std::string d; run("otool -D " + quote(binary.string()), &d)) {
      const auto l = lines(d);
      if (l.size() > 1) id = trim(l[1]);
    }
    const std::vector<std::string> rpaths = this->rpaths(binary);
    std::vector<fs::path> search;
    for (const auto& r : rpaths) search.push_back(expand(r, original));
    search.insert(search.end(), inherited.begin(), inherited.end());

    std::vector<std::string> args;
    const auto deps = lines(out);
    for (size_t i = 1; i < deps.size(); ++i) {
      std::string dep = trim(deps[i]);
      if (const auto paren = dep.rfind(" ("); paren != std::string::npos) dep = trim(dep.substr(0, paren));
      if (dep.empty() || dep == id || system_library(dep)) continue;
      if (dep.rfind("@loader_path/", 0) == 0 && fs::exists(binary.parent_path() / dep.substr(13))) continue;  // already inside the app

      const fs::path source = resolve(dep, original, search);
      if (source.empty()) return fail(binary.filename().string() + " needs " + dep + ", which can't be found");
      if (source.string().find(".framework/") != std::string::npos)
        return fail(binary.filename().string() + " needs the framework " + dep + "; bundling frameworks isn't supported yet");
      const std::string name = fs::path(dep).filename().string();
      const fs::path real = fs::canonical(source);
      if (auto it = copied_.find(name); it == copied_.end()) {
        const fs::path copy = lib_dir_ / name;
        fs::create_directories(lib_dir_);
        fs::copy_file(real, copy, fs::copy_options::overwrite_existing);
        fs::permissions(copy, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec);
        copied_[name] = real;
        if (!tool("install_name_tool -id " + quote("@rpath/" + name) + " " + quote(copy.string()))) return false;
        if (!fix(copy, real, search)) return false;
      } else if (it->second != real) {
        return fail("two different libraries are both called " + name + " (" + it->second.string() + " and " + real.string() + ")");
      }
      args.push_back("-change " + quote(dep) + " " + quote(relative_from(binary, lib_dir_, "@loader_path") + "/" + name));
    }
    // Library paths outside the app would let it load whatever is installed there instead.
    for (const auto& r : rpaths)
      if (!r.empty() && r[0] == '/') args.push_back("-delete_rpath " + quote(r));
    if (args.empty()) return true;
    std::string command = "install_name_tool";
    for (const auto& a : args) command += " " + a;
    return tool(command + " " + quote(binary.string()));
  }

 private:
  bool fail(std::string message) {
    error = std::move(message);
    return false;
  }

  bool tool(const std::string& command) {
    std::string out;
    if (run(command, &out)) return true;
    return fail(command + " failed:\n" + out);
  }

  std::vector<std::string> rpaths(const fs::path& binary) {
    std::vector<std::string> out;
    std::string text;
    if (!run("otool -l " + quote(binary.string()), &text)) return out;
    const auto l = lines(text);
    for (size_t i = 0; i < l.size(); ++i) {
      if (trim(l[i]) != "cmd LC_RPATH") continue;
      for (size_t j = i + 1; j < l.size() && j < i + 4; ++j) {
        const std::string t = trim(l[j]);
        if (t.rfind("path ", 0) == 0) {
          std::string p = t.substr(5);
          if (const auto at = p.rfind(" (offset"); at != std::string::npos) p = p.substr(0, at);
          out.push_back(p);
          break;
        }
      }
    }
    return out;
  }

  static fs::path expand(std::string p, const fs::path& original) {
    for (const char* token : {"@loader_path", "@executable_path"})
      if (p.rfind(token, 0) == 0) p = original.parent_path().string() + p.substr(std::strlen(token));
    return p;
  }

  static fs::path resolve(const std::string& dep, const fs::path& original, const std::vector<fs::path>& search) {
    std::error_code ec;
    if (dep.rfind("@rpath/", 0) == 0) {
      for (const auto& folder : search) {
        const fs::path candidate = folder / dep.substr(7);
        if (fs::exists(candidate, ec)) return candidate;
      }
      return {};
    }
    const fs::path p = expand(dep, original);
    return fs::exists(p, ec) ? p : fs::path();
  }

  fs::path lib_dir_;
  std::map<std::string, fs::path> copied_;
};

#elif !defined(_WIN32)

// Libraries every Linux desktop has, and that must come from the system (the C library, graphics
// drivers, the display server). The same idea as AppImage's exclude list.
bool system_library(const std::string& name) {
  static const char* keep[] = {"linux-vdso", "ld-linux", "libc.so", "libm.so", "libdl.so", "libpthread.so", "librt.so", "libresolv.so",
                               "libutil.so", "libstdc++.so", "libgcc_s.so", "libGL", "libEGL", "libGLX", "libGLdispatch", "libdrm.so",
                               "libgbm.so", "libvulkan.so", "libX11", "libxcb", "libXext", "libXau", "libXdmcp", "libwayland",
                               "libasound.so", "libpulse", "libdbus-1.so", "libudev.so", "libfontconfig.so", "libexpat.so", "libz.so"};
  for (const char* k : keep)
    if (name.rfind(k, 0) == 0) return true;
  return false;
}

class Elf {
 public:
  explicit Elf(fs::path lib_dir) : lib_dir_(std::move(lib_dir)) {}
  std::string error;

  // `from` is the folder a copied library came from: its dependencies are looked for there and among the libraries
  // already copied, since the copy no longer has the original's place or rpath.
  // `original`: where binary was copied from; ldd reads that, since a copy's relative rpath may lead nowhere yet.
  bool fix(const fs::path& binary, const fs::path& from = {}, const fs::path& original = {}) {
    std::string out;
    std::string ldd = "ldd " + quote((original.empty() ? binary : original).string());
    if (!from.empty()) ldd = "LD_LIBRARY_PATH=" + quote(from.string() + ":" + lib_dir_.string()) + " " + ldd;
    if (!run(ldd, &out)) return true;  // static, or not a dynamic ELF
    bool needs_rpath = false;
    for (const auto& line : lines(out)) {
      const auto arrow = line.find("=>");
      if (arrow == std::string::npos) continue;
      const std::string name = trim(line.substr(0, arrow));
      std::string path = trim(line.substr(arrow + 2));
      if (const auto paren = path.find(" ("); paren != std::string::npos) path = path.substr(0, paren);
      if (system_library(name)) continue;
      if (path == "not found") {
        error = binary.filename().string() + " needs " + name + ", which isn't installed";
        return false;
      }
      needs_rpath = true;
      if (copied_.insert(name).second) {
        const fs::path copy = lib_dir_ / name;
        fs::create_directories(lib_dir_);
        const fs::path original = fs::canonical(path);
        fs::copy_file(original, copy, fs::copy_options::overwrite_existing);
        fs::permissions(copy, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read);
        if (!fix(copy, fs::path(path).parent_path())) return false;
      }
    }
    if (!needs_rpath) return true;
    if (!have("patchelf")) {
      error = "patchelf is needed to bundle libraries on Linux (it's the package patchelf)";
      return false;
    }
    if (!run("patchelf --set-rpath " + quote(relative_from(binary, lib_dir_, "$ORIGIN")) + " " + quote(binary.string()), &out)) {
      error = "patchelf failed on " + binary.string() + ":\n" + out;
      return false;
    }
    return true;
  }

 private:
  fs::path lib_dir_;
  std::set<std::string> copied_;
};

#endif

}  // namespace

bool bundle_libraries(const fs::path& binary, const fs::path& lib_dir, std::string& error, const fs::path& original) {
#if defined(__APPLE__)
  MachO m(lib_dir);
  if (m.fix(binary, original.empty() ? binary : original)) return true;
  error = m.error;
  return false;
#elif defined(_WIN32)
  (void)binary, (void)lib_dir, (void)error, (void)original;
  return true;
#else
  Elf e(lib_dir);
  if (e.fix(binary, {}, original)) return true;
  error = e.error;
  return false;
#endif
}

// ---- macOS ----

Minimum newest_minimum(const fs::path& app) {
  Minimum newest;
  for (const auto& e : fs::recursive_directory_iterator(app)) {
    if (!e.is_regular_file() || e.is_symlink() || !is_native_binary(e.path())) continue;
    std::string out;
    if (!run("otool -l " + quote(e.path().string()), &out)) continue;
    // LC_BUILD_VERSION says "minos 12.0"; older binaries have LC_VERSION_MIN_MACOSX and "version 10.13".
    bool old_style = false;
    for (const auto& raw : lines(out)) {
      const std::string l = trim(raw);
      if (l.rfind("cmd ", 0) == 0) old_style = l == "cmd LC_VERSION_MIN_MACOSX";
      std::string version;
      if (l.rfind("minos ", 0) == 0) version = trim(l.substr(6));
      else if (old_style && l.rfind("version ", 0) == 0) version = trim(l.substr(8));
      if (!version.empty() && (newest.version.empty() || update::compare_versions(version, newest.version) > 0)) newest = {version, e.path()};
    }
  }
  return newest;
}

bool sign_file(const fs::path& file, const std::string& identity, std::string& error) {
  std::string command = "codesign --force --sign " + quote(identity);
  if (identity != "-") command += " --timestamp";
  std::string out;
  if (run(command + " " + quote(file.string()), &out)) return true;
  error = "codesign failed on " + file.filename().string() + ":\n" + out;
  return false;
}

bool sign_app(const fs::path& app, const MacConfig& mac, std::string& error) {
  if (!have("codesign")) {
    error = "codesign (part of Xcode's command line tools) is needed to sign the app";
    return false;
  }
  std::string base = "codesign --force --sign " + quote(mac.sign);
  if (mac.sign != "-") base += " --options runtime --timestamp";
  const std::string with_entitlements = base + (mac.entitlements.empty() ? "" : " --entitlements " + quote(mac.entitlements.string()));
  auto sign = [&](const std::string& command, const fs::path& p) {
    std::string out;
    if (run(command + " " + quote(p.string()), &out)) return true;
    error = "codesign failed on " + p.lexically_relative(app.parent_path()).string() + ":\n" + out;
    if (out.find("no identity found") != std::string::npos || out.find("ambiguous") != std::string::npos)
      error += "\nsee your identities with: security find-identity -v -p codesigning";
    return false;
  };
  // Innermost first: a bundle's signature covers the signatures of what's inside it.
  const fs::path contents = app / "Contents";
  std::error_code ec;
  for (const char* dir : {"Frameworks", "Resources"}) {
    if (!fs::exists(contents / dir, ec)) continue;
    std::vector<fs::path> binaries;
    for (const auto& e : fs::recursive_directory_iterator(contents / dir))
      if (e.is_regular_file() && !e.is_symlink() && is_native_binary(e.path())) binaries.push_back(e.path());
    for (const auto& b : binaries)
      if (!sign(std::string(dir) == "Frameworks" ? base : with_entitlements, b)) return false;  // programs get the entitlements
  }
  for (const auto& e : fs::directory_iterator(contents / "MacOS"))
    if (e.is_regular_file() && !sign(with_entitlements, e.path())) return false;
  if (!sign(with_entitlements, app)) return false;

  std::string out;
  if (!run("codesign --verify --deep --strict " + quote(app.string()), &out)) {
    error = "the signature doesn't verify:\n" + out;
    return false;
  }
  return true;
}

bool make_dmg(const fs::path& app, const fs::path& dmg, const std::string& volume_name, std::string& error) {
  if (!have("hdiutil")) {
    error = "hdiutil (part of macOS) is needed to make a disk image";
    return false;
  }
  const fs::path staging = dmg.parent_path() / (".dmg-" + dmg.stem().string());
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::create_directories(staging);
  std::string out;
  // ditto keeps signatures, extended attributes and symlinks exactly.
  bool ok = run("ditto " + quote(app.string()) + " " + quote((staging / app.filename()).string()), &out);
  if (ok) fs::create_directory_symlink("/Applications", staging / "Applications", ec);
  if (ok) {
    fs::remove(dmg, ec);
    ok = run("hdiutil create -volname " + quote(volume_name) + " -srcfolder " + quote(staging.string()) + " -fs HFS+ -format UDZO -ov " +
                 quote(dmg.string()),
             &out);
  }
  fs::remove_all(staging, ec);
  if (!ok) error = "couldn't make the disk image:\n" + out;
  return ok;
}

// ---- Notarization ----

NotaryAuth::NotaryAuth(NotaryAuth&& o) noexcept : args(std::move(o.args)), description(std::move(o.description)), temp_key(std::move(o.temp_key)) {
  o.temp_key.clear();
}
NotaryAuth& NotaryAuth::operator=(NotaryAuth&& o) noexcept {
  std::swap(args, o.args);
  std::swap(description, o.description);
  std::swap(temp_key, o.temp_key);
  return *this;
}
NotaryAuth::~NotaryAuth() {
  std::error_code ec;
  if (!temp_key.empty()) fs::remove(temp_key, ec);
}


namespace {

// A key written from TUITRON_NOTARY_KEY's text must not outlive the run, even one stopped with
// Ctrl-C during the wait for Apple. The path is kept in a plain buffer for the signal handler.
char g_temp_key[1024];

#if !defined(_WIN32)
extern "C" void remove_temp_key(int sig) {
  if (g_temp_key[0]) ::unlink(g_temp_key);
  std::signal(sig, SIG_DFL);
  std::raise(sig);
}
#endif

void guard_temp_key(const fs::path& path) {
  std::snprintf(g_temp_key, sizeof g_temp_key, "%s", path.string().c_str());  // .c_str() is wide on Windows
#if !defined(_WIN32)
  for (int sig : {SIGINT, SIGTERM, SIGHUP}) std::signal(sig, remove_temp_key);
#endif
}

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
}

// The value of "key": "value" in notarytool's JSON output. Enough for its flat objects.
std::string json_string(const std::string& json, const std::string& key) {
  const std::string needle = "\"" + key + "\"";
  auto at = json.find(needle);
  if (at == std::string::npos) return {};
  at = json.find(':', at + needle.size());
  if (at == std::string::npos) return {};
  at = json.find('"', at);
  if (at == std::string::npos) return {};
  std::string out;
  for (size_t i = at + 1; i < json.size() && json[i] != '"'; ++i) {
    if (json[i] == '\\' && i + 1 < json.size()) ++i;
    out += json[i];
  }
  return out;
}

void read_submission(const std::string& json, Submission& s) {
  if (auto id = json_string(json, "id"); !id.empty()) s.id = id;
  s.status = json_string(json, "status");
  s.message = json_string(json, "message");
}

// notarytool sometimes prints progress lines before its JSON.
std::string json_part(const std::string& out) {
  const auto brace = out.find('{');
  return brace == std::string::npos ? std::string() : out.substr(brace);
}

}  // namespace

std::optional<NotaryAuth> notary_auth(const std::string& profile, std::string& error) {
  NotaryAuth auth;
  const std::string key = env("TUITRON_NOTARY_KEY"), key_id = env("TUITRON_NOTARY_KEY_ID"), issuer = env("TUITRON_NOTARY_ISSUER");
  const std::string apple_id = env("TUITRON_NOTARY_APPLE_ID"), team = env("TUITRON_NOTARY_TEAM_ID"), password = env("TUITRON_NOTARY_PASSWORD");

  if (!key.empty() || !key_id.empty()) {
    if (key.empty() || key_id.empty()) {
      error = "TUITRON_NOTARY_KEY and TUITRON_NOTARY_KEY_ID go together (plus TUITRON_NOTARY_ISSUER for a team key)";
      return std::nullopt;
    }
    fs::path key_file = key;
    if (key.find("-----BEGIN") != std::string::npos) {
      // CI secrets usually hold the key's text; notarytool wants a file.
      std::error_code ec;
      key_file = fs::temp_directory_path(ec) / ("tuitron-notary-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".p8");
      {
        std::ofstream f(key_file, std::ios::binary | std::ios::trunc);
        if (!f) {
          error = "couldn't write the API key to " + key_file.string();
          return std::nullopt;
        }
      }
      fs::permissions(key_file, fs::perms::owner_read | fs::perms::owner_write, ec);
      std::ofstream(key_file, std::ios::binary | std::ios::trunc) << key << (key.back() == '\n' ? "" : "\n");
      auth.temp_key = key_file;
      guard_temp_key(key_file);
    } else if (std::error_code ec; !fs::is_regular_file(key_file, ec)) {
      error = "TUITRON_NOTARY_KEY: no file at " + key + " (it can also hold the key's text)";
      return std::nullopt;
    }
    auth.args = "--key " + quote(key_file.string()) + " --key-id \"$TUITRON_NOTARY_KEY_ID\"";
    if (!issuer.empty()) auth.args += " --issuer \"$TUITRON_NOTARY_ISSUER\"";
    auth.description = "the App Store Connect API key " + key_id;
    return auth;
  }
  if (!apple_id.empty() || !password.empty()) {
    if (apple_id.empty() || team.empty() || password.empty()) {
      error = "TUITRON_NOTARY_APPLE_ID, TUITRON_NOTARY_TEAM_ID and TUITRON_NOTARY_PASSWORD go together";
      return std::nullopt;
    }
    auth.args = "--apple-id \"$TUITRON_NOTARY_APPLE_ID\" --team-id \"$TUITRON_NOTARY_TEAM_ID\" --password \"$TUITRON_NOTARY_PASSWORD\"";
    auth.description = "the Apple ID " + apple_id;
    return auth;
  }
  if (!profile.empty()) {
    auth.args = "--keychain-profile " + quote(profile);
    auth.description = "the keychain profile " + profile;
    return auth;
  }
  error =
      "no notarization credentials. Either:\n"
      "  on your Mac:  xcrun notarytool store-credentials my-profile, then macos.notarize = \"my-profile\" or --profile my-profile\n"
      "  in CI:        TUITRON_NOTARY_KEY (.p8 path or text), TUITRON_NOTARY_KEY_ID, TUITRON_NOTARY_ISSUER\n"
      "                or TUITRON_NOTARY_APPLE_ID, TUITRON_NOTARY_TEAM_ID, TUITRON_NOTARY_PASSWORD";
  return std::nullopt;
}

bool check_notarizable(const fs::path& file, std::string& error) {
  std::error_code ec;
  if (!fs::exists(file, ec)) {
    error = "nothing at " + file.string();
    return false;
  }
  const std::string ext = file.extension().string();
  if (ext != ".dmg" && ext != ".pkg" && ext != ".zip" && ext != ".app") {
    error = "Apple notarizes .dmg, .pkg, .zip and .app files, not " + (ext.empty() ? file.filename().string() : ext);
    return false;
  }
  if (ext == ".zip") return true;  // its contents get checked by Apple
  std::string out;
  if (!run("codesign -dvv " + quote(file.string()), &out)) {
    error = file.filename().string() + " isn't signed; build it with macos.sign set to a Developer ID Application identity";
    return false;
  }
  if (out.find("Authority=Developer ID") == std::string::npos) {
    error = file.filename().string() + " isn't signed with a Developer ID identity, which notarization needs (set macos.sign)";
    return false;
  }
  if (ext == ".app" && out.find("(runtime)") == std::string::npos) {
    error = file.filename().string() + " doesn't use the hardened runtime; rebuild it with tuitron build and macos.sign set";
    return false;
  }
  return true;
}

bool notary_submit(const fs::path& file, const NotaryAuth& auth, bool wait, Submission& submission, std::string& error,
                   const std::function<void(const std::string&)>& say) {
  fs::path upload = file;
  fs::path zip;
  std::error_code ec;
  if (file.extension() == ".app") {
    zip = file.parent_path() / (".notarize-" + file.stem().string() + ".zip");
    std::string out;
    if (!run("ditto -c -k --keepParent " + quote(file.string()) + " " + quote(zip.string()), &out)) {
      error = "couldn't zip the app for upload:\n" + out;
      return false;
    }
    upload = zip;
  }
  say("sending " + file.filename().string() + " to Apple's notary service with " + auth.description +
      (wait ? " (usually a few minutes)" : ""));
  std::string out;
  const bool ok = run("xcrun notarytool submit " + quote(upload.string()) + " " + auth.args + " --output-format json --no-progress" +
                          (wait ? " --wait --timeout 1h" : ""),
                      &out);
  if (!zip.empty()) fs::remove(zip, ec);
  read_submission(json_part(out), submission);
  if (submission.id.empty()) {
    error = "the notary service didn't take the upload:\n" + out;
    if (out.find("Keychain") != std::string::npos || out.find("profile") != std::string::npos)
      error += "\nsave the profile once with: xcrun notarytool store-credentials <name>";
    return false;
  }
  if (!wait) {
    submission.status = "In Progress";
    return true;
  }
  // With --wait, a timeout also exits non-zero; the status says which.
  if (!ok && submission.status.empty()) submission.status = "In Progress";
  return true;
}

bool notary_info(const std::string& id, const NotaryAuth& auth, Submission& submission, std::string& error) {
  std::string out;
  run("xcrun notarytool info " + quote(id) + " " + auth.args + " --output-format json", &out);
  submission.id = id;
  read_submission(json_part(out), submission);
  if (submission.status.empty()) {
    error = "couldn't get the status of submission " + id + ":\n" + out;
    return false;
  }
  return true;
}

std::string notary_log(const std::string& id, const NotaryAuth& auth) {
  std::string out;
  run("xcrun notarytool log " + quote(id) + " " + auth.args, &out);
  return out;
}

bool staple(const fs::path& file, std::string& error) {
  std::string out;
  if (run("xcrun stapler staple " + quote(file.string()), &out)) return true;
  error = "Apple accepted it, but attaching the ticket failed:\n" + out;
  return false;
}

// ---- Linux ----

bool make_appimage(const fs::path& app_dir, const AppConfig& c, const fs::path& out, std::string& error) {
  if (!have("appimagetool")) {
    error = "appimagetool is needed to make an AppImage (https://github.com/AppImage/appimagetool)";
    return false;
  }
  const std::string exe = safe_name(c.name);
  const fs::path staging = out.parent_path() / (".appdir-" + exe);
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::copy(app_dir, staging, fs::copy_options::recursive | fs::copy_options::copy_symlinks);
  {
    std::ofstream run_script(staging / "AppRun");
    run_script << "#!/bin/sh\nexec \"$(dirname \"$(readlink -f \"$0\")\")/" << exe << "\" \"$@\"\n";
  }
  fs::permissions(staging / "AppRun", fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec);
  // AppImage wants the .desktop file to name the program and icon without paths.
  {
    std::ofstream desktop(staging / (exe + ".desktop"));
    desktop << "[Desktop Entry]\nType=Application\nName=" << c.name << "\nExec=" << exe << "\nIcon=" << (c.icon.empty() ? exe : "icon")
            << "\nTerminal=false\nCategories=Utility;\n";
  }
  if (c.icon.empty()) std::ofstream(staging / (exe + ".png"));  // appimagetool insists on an icon file
  std::string log;
  const bool ok = run("ARCH=$(uname -m) appimagetool " + quote(staging.string()) + " " + quote(out.string()), &log);
  fs::remove_all(staging, ec);
  if (!ok) error = "appimagetool failed:\n" + log;
  return ok;
}

}  // namespace tuihost::pkg
