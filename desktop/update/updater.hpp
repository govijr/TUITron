// Finding, fetching, checking and installing an update. No user interface and no threads of its
// own: the host runs prepare() on a thread of its own and asks the user, the tests call it
// directly.
//
// An update is an archive (.tar.gz) holding the new app: Name.app on macOS, Name.AppImage on
// Linux, and what's in the app's folder on Windows. It's downloaded and unpacked beside the running app (so swapping them is a rename on
// the same disk), and only unpacked once its signature checks out.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "feed.hpp"

namespace tuihost::update {

namespace fs = std::filesystem;

struct Settings {
  std::string feed_url, public_key;  // public_key: base64, from the app's tuitron.toml
  std::string app_id, version;       // the running app's
  fs::path app;                      // the running app: Name.app, the AppImage, or the folder on Windows
  std::string platform = update::platform();
  bool allow_file_urls = false;      // tests only
};

// An update downloaded, checked and unpacked, ready to swap in.
struct Prepared {
  std::string version, notes;
  fs::path staged;     // the new app
  fs::path stage_dir;  // where it was unpacked; removed by install() or discard()
};

enum class Outcome { UpToDate, Ready, Failed };

// The installed app this process runs from: the enclosing .app on macOS, $APPIMAGE on Linux,
// the .exe's folder on Windows.
// Nothing, with the reason, for builds that can't update themselves (run from a build folder,
// a Linux app folder, or a Mac app still in Downloads that macOS has moved to
// a read-only place).
std::optional<fs::path> current_app(std::string& why);

// Looks at the feed and, if there's a newer version for this platform, downloads, verifies and
// unpacks it. `message` says what happened, for the user.
Outcome prepare(const Settings& s, Prepared& out, std::string& message);

// Swaps the prepared app in for the running one. The old one is removed; if anything fails
// it's put back.
bool install(const Settings& s, const Prepared& p, std::string& error);
void discard(const Prepared& p);

// The steps of prepare() that differ between systems: unpacking, and finding the app in what was unpacked.
bool unpack(const fs::path& archive, const fs::path& into);
std::optional<fs::path> find_app(const Settings& s, const fs::path& unpacked);

// Windows, at the next start: waits for the version before to end, and deletes what's left of it.
void after_relaunch();
void clean_up(const fs::path& app);

// Starts the app again, as a new process, for after install(). Call just before exiting.
bool relaunch(const fs::path& app);

// Downloads a URL into a file, at most `limit` bytes (0: no limit). Used for the feed too.
bool download(const std::string& url, const fs::path& to, uint64_t limit, bool allow_file, std::string& error);

}  // namespace tuihost::update
