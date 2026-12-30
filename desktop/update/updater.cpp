#include "updater.hpp"

#include <curl/curl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#include "sign.hpp"

#if !defined(_WIN32)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace tuihost::update {

namespace {

bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// https anywhere; http only to this machine (to test a feed locally); file only for tests.
bool allowed_url(const std::string& url, bool allow_file) {
  if (starts_with(url, "https://")) return true;
  for (const char* local : {"http://localhost:", "http://localhost/", "http://127.0.0.1:", "http://127.0.0.1/"})
    if (starts_with(url, local)) return true;
  return allow_file && starts_with(url, "file://");
}

struct Sink {
  std::ofstream* file;
  uint64_t got = 0, limit = 0;
  bool too_big = false;
};

size_t write_cb(char* data, size_t size, size_t n, void* user) {
  auto* s = static_cast<Sink*>(user);
  const size_t len = size * n;
  if (s->limit && s->got + len > s->limit) {
    s->too_big = true;
    return 0;  // stops the transfer
  }
  s->file->write(data, static_cast<std::streamsize>(len));
  s->got += len;
  return *s->file ? len : 0;
}

#if !defined(_WIN32)
// Runs a program and waits; no shell, so nothing in the arguments is interpreted.
bool run(const std::vector<std::string>& argv, bool wait = true) {
  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  pid_t pid = 0;
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
#if defined(POSIX_SPAWN_SETSID)
  if (!wait) posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);
#endif
  const int rc = posix_spawnp(&pid, args[0], nullptr, &attr, args.data(), environ);
  posix_spawnattr_destroy(&attr);
  if (rc != 0) return false;
  if (!wait) return true;
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

[[maybe_unused]] std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

}  // namespace

bool download(const std::string& url, const fs::path& to, uint64_t limit, bool allow_file, std::string& error) {
  if (!allowed_url(url, allow_file)) {
    error = "refused to download from " + url + ": updates need an https:// address";
    return false;
  }
  static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
  if (ready != CURLE_OK) {
    error = "couldn't start the network library";
    return false;
  }
  std::ofstream file(to, std::ios::binary | std::ios::trunc);
  if (!file) {
    error = "couldn't write " + to.string();
    return false;
  }
  CURL* curl = curl_easy_init();
  if (!curl) {
    error = "couldn't start a download";
    return false;
  }
  Sink sink{&file, 0, limit};
  char curl_error[CURL_ERROR_SIZE] = {};
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, allow_file ? "https,http,file" : "https,http");
  // Release hosts such as GitHub redirect to their storage: follow, but only over https.
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "tuitron-updater/0.1");
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
  // Slow networks are fine; a stalled one isn't.
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 512L);
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curl_error);
  const CURLcode rc = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(curl);
  file.close();
  if (rc == CURLE_OK && file) return true;
  if (sink.too_big) error = "the download from " + url + " was bigger than expected";
  else if (rc == CURLE_HTTP_RETURNED_ERROR) error = url + " answered with error " + std::to_string(status);
  else error = "couldn't download " + url + ": " + (curl_error[0] ? curl_error : curl_easy_strerror(rc));
  std::error_code ec;
  fs::remove(to, ec);
  return false;
}

#if !defined(_WIN32)  // Windows' are in updater_windows.cpp
std::optional<fs::path> current_app(std::string& why) {
#if defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string exe(size, '\0');
  if (_NSGetExecutablePath(exe.data(), &size) != 0) {
    why = "couldn't find where the app is";
    return std::nullopt;
  }
  std::error_code ec;
  fs::path p = fs::canonical(exe.c_str(), ec);
  if (ec) p = exe.c_str();
  if (p.string().find("/AppTranslocation/") != std::string::npos) {
    why = "move the app to the Applications folder, then open it from there, to get updates";
    return std::nullopt;
  }
  for (fs::path dir = p.parent_path(); !dir.empty() && dir != dir.root_path(); dir = dir.parent_path())
    if (dir.extension() == ".app") return dir;
  why = "it isn't running as an app (tuitron build makes one)";
  return std::nullopt;
#else
  if (const char* image = std::getenv("APPIMAGE"); image && *image) return fs::path(image);
  why = "only the AppImage (tuitron package) can update itself";
  return std::nullopt;
#endif
}

bool unpack(const fs::path& archive, const fs::path& into) { return run({"tar", "-xzf", archive.string(), "-C", into.string()}); }

std::optional<fs::path> find_app(const Settings&, const fs::path& unpacked) {
  fs::path app;
  int found = 0;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(unpacked, ec)) {
#if defined(__APPLE__)
    const bool match = e.is_directory() && e.path().extension() == ".app";
#else
    const bool match = e.is_regular_file() && e.path().extension() == ".AppImage";
#endif
    if (match) app = e.path(), ++found;
  }
  return found == 1 ? std::optional(app) : std::nullopt;
}

void clean_up(const fs::path&) {}
void after_relaunch() {}
#endif

Outcome prepare(const Settings& s, Prepared& out, std::string& message) {
  const auto key = sign::from_base64<32>(s.public_key);
  if (!key) {
    message = "The app's update key is missing or damaged, so it can't check updates.";
    return Outcome::Failed;
  }
  // The stage sits beside the app: swapping is then a rename on one disk, and a folder the user
  // can't write to is found out before anything is downloaded.
#if defined(_WIN32)
  const fs::path writable = s.app, stage = s.app / ".update";  // the app is a folder, and its files are what's swapped
#else
  const fs::path writable = s.app.parent_path(), stage = writable / ("." + s.app.filename().string() + ".update");
#endif
  std::error_code ec;
  fs::remove_all(stage, ec);
  fs::create_directories(stage / "new", ec);
  if (ec) {
    message = "It can't update itself because it can't write to " + writable.string() + ".";
    return Outcome::Failed;
  }
  auto fail = [&](std::string m) {
    fs::remove_all(stage, ec);
    message = std::move(m);
    return Outcome::Failed;
  };

  std::string error;
  const fs::path feed_file = stage / "feed.json";
  if (!download(s.feed_url, feed_file, 1 << 20, s.allow_file_urls, error)) return fail("Couldn't check for updates: " + error);
  const auto feed = parse_feed(read_file(feed_file), error);
  if (!feed) return fail("Couldn't check for updates: " + error);
  if (compare_versions(feed->version, s.version) <= 0) {
    fs::remove_all(stage, ec);
    message = "You have the newest version (" + s.version + ").";
    return Outcome::UpToDate;
  }
  const auto it = feed->platforms.find(s.platform);
  if (it == feed->platforms.end()) {
    fs::remove_all(stage, ec);
    message = "Version " + feed->version + " is out, but not for this computer (" + s.platform + ") yet.";
    return Outcome::UpToDate;
  }
  const Asset& asset = it->second;
  const auto sig = sign::from_base64<64>(asset.signature);
  if (!sig) return fail("The update's signature is damaged, so it wasn't installed.");

  const fs::path archive = stage / "update.tar.gz";
  constexpr uint64_t kMax = uint64_t{4} << 30;
  if (!download(asset.url, archive, asset.size ? asset.size : kMax, s.allow_file_urls, error)) return fail("Couldn't download the update: " + error);
  if (asset.size && fs::file_size(archive, ec) != asset.size) return fail("The update didn't download completely; it'll try again later.");
  if (!sign::verify(*key, *sig, sign::followed_by(sign::from_file(archive), signed_trailer(s.app_id, feed->version, s.platform))))
    return fail("The update's signature doesn't match this app's key, so it wasn't installed.");

  // Only now, signed by the developer, is it unpacked.
  if (!unpack(archive, stage / "new")) return fail("Couldn't unpack the update.");
  fs::remove(archive, ec);
  const auto staged = find_app(s, stage / "new");
  if (!staged) return fail("The update doesn't hold the app in the expected form.");
  out = {feed->version, feed->notes, *staged, stage};
  message = "Version " + feed->version + " is ready.";
  return Outcome::Ready;
}

void discard(const Prepared& p) {
  std::error_code ec;
  if (!p.stage_dir.empty()) fs::remove_all(p.stage_dir, ec);
}

#if !defined(_WIN32)
bool install(const Settings& s, const Prepared& p, std::string& error) {
  std::error_code ec;
  if (!fs::exists(p.staged, ec)) {
    error = "the update is gone from " + p.staged.string();
    return false;
  }
  const fs::path old = s.app.parent_path() / ("." + s.app.filename().string() + ".old");
  fs::remove_all(old, ec);
  fs::rename(s.app, old, ec);
  if (ec) {
    error = "couldn't move the old version aside: " + ec.message();
    return false;
  }
  fs::rename(p.staged, s.app, ec);
  if (ec) {
    error = "couldn't put the new version in place: " + ec.message();
    std::error_code back;
    fs::rename(old, s.app, back);
    return false;
  }
#if !defined(__APPLE__)
  fs::permissions(s.app, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
#endif
  fs::remove_all(old, ec);
  discard(p);
  return true;
}

bool relaunch(const fs::path& app) {
#if defined(__APPLE__)
  return run({"/usr/bin/open", "-n", app.string()}, false);
#else
  return run({app.string()}, false);
#endif
}
#endif

}  // namespace tuihost::update
