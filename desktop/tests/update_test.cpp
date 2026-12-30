// Updates from start to finish on a stand-in app: a feed, a signed archive, download, check,
// unpack and swap, all through file:// addresses in a temporary folder. And every way an update
// must be refused: another key, a version or app it wasn't signed for, a damaged download.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include "feed.hpp"
#include "sign.hpp"
#include "updater.hpp"

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace tuihost;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static void write(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << s;
}
static std::string read(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

#if defined(__APPLE__)
static const char* kApp = "Test.app";
static fs::path marker(const fs::path& app) { return app / "Contents" / "version.txt"; }
#elif defined(_WIN32)
static const char* kApp = "Test";
static fs::path marker(const fs::path& app) { return app / "version.txt"; }
#else
static const char* kApp = "Test.AppImage";
static fs::path marker(const fs::path& app) { return app; }
#endif

// Makes an archive of the app at `version`, and returns its path.
static fs::path make_archive(const fs::path& work, const std::string& version) {
  const fs::path src = work / ("src-" + version);
  fs::remove_all(src);
  write(marker(src / kApp), "version " + version);
  const fs::path archive = work / ("Test-" + version + ".tar.gz");
#if defined(_WIN32)
  write(src / kApp / "tuitron.toml", "new");
  write(src / kApp / "Test.exe", "new");
  write(src / kApp / "app" / "d\xc3\xa9j\xc3\xa0.txt", "new");
  const std::string cmd = "cd /d \"" + (src / kApp).string() + "\" && %SystemRoot%\\System32\\tar.exe -czf ..\\..\\" + archive.filename().string() + " .";
#else
  const std::string cmd = "COPYFILE_DISABLE=1 tar -czf '" + archive.string() + "' -C '" + src.string() + "' " + kApp;
#endif
  CHECK(std::system(cmd.c_str()) == 0);
  return archive;
}

static void versions() {
  using update::compare_versions;
  CHECK(compare_versions("1.2.10", "1.10.0") < 0);
  CHECK(compare_versions("1.10.0", "1.9.9") > 0);
  CHECK(compare_versions("1.0", "1.0.0") == 0);
  CHECK(compare_versions("v2.0.0", "1.99") > 0);
  CHECK(compare_versions("1.0.0-beta.2", "1.0.0") < 0);
  CHECK(compare_versions("1.0.0-beta.10", "1.0.0-beta.9") > 0);
  CHECK(compare_versions("1.0.0-alpha", "1.0.0-beta") < 0);
  CHECK(compare_versions("1.0.0+build.5", "1.0.0") == 0);

  update::Feed f;
  f.version = "1.2.0";
  f.notes = "Quotes \" and\nlines";
  f.platforms["macos-arm64"] = {"https://x/a.tar.gz", "c2ln", 42};
  f.platforms["linux-x86_64"] = {"https://x/b.tar.gz", "c2ln", 7};
  std::string error;
  const auto back = update::parse_feed(update::to_json(f), error);
  CHECK(back && back->version == "1.2.0" && back->notes == f.notes && back->platforms.size() == 2 && back->platforms.at("macos-arm64").size == 42);
  CHECK(!update::parse_feed("{\"notes\":\"no version\"}", error));
  CHECK(!update::parse_feed("not json", error));
}

int main() {
  versions();
  const fs::path work = fs::temp_directory_path() / ("tuitron-update-test-" + std::to_string(getpid()));
  fs::remove_all(work);
  const fs::path installed = work / "Applications" / kApp;
  auto reset_app = [&] {
    fs::remove_all(installed);
    write(marker(installed), "version 1.0.0");
#if defined(_WIN32)
    write(installed / "tuitron.toml", "old");
    write(installed / "Test.exe", "old");
    write(installed / "app" / "gone.txt", "old");
    write(installed / "unins000.exe", "not the app's");
#endif
  };
  auto url = [](const fs::path& p) { return (p.string()[0] == '/' ? "file://" : "file:///") + p.generic_string(); };
  reset_app();

  const auto seed = *sign::generate();
  const std::string pub = sign::base64(sign::public_key(seed));
  const std::string platform = update::platform();
  const std::string id = "dev.tuitron.updatetest";

  const fs::path archive = make_archive(work, "1.1.0");
  auto signature = [&](const fs::path& file, const std::string& version, const std::string& app_id, const sign::Seed& key) {
    return sign::base64(*sign::sign(key, sign::followed_by(sign::from_file(file), update::signed_trailer(app_id, version, platform))));
  };
  // Writes a feed offering `version` with this signature, and returns settings that read it.
  auto feed = [&](const std::string& version, const std::string& sig, uint64_t size, const std::string& plat) {
    update::Feed f;
    f.version = version;
    f.notes = "Better.";
    f.platforms[plat] = {url(archive), sig, size};
    write(work / "feed.json", update::to_json(f));
    update::Settings s;
    s.feed_url = url(work / "feed.json");
    s.public_key = pub;
    s.app_id = id;
    s.version = "1.0.0";
    s.app = installed;
    s.allow_file_urls = true;
    return s;
  };
  const uint64_t size = fs::file_size(archive);
  const std::string good = signature(archive, "1.1.0", id, seed);
  std::string message;
  update::Prepared p;
  auto untouched = [&] { return read(marker(installed)) == "version 1.0.0" && !fs::exists(installed.parent_path() / (std::string(".") + kApp + ".update")) && !fs::exists(installed / ".update"); };

  // Refused: each leaves the app as it was, and nothing behind.
  {
    auto s = feed("1.1.0", good, size, platform);
    s.public_key = sign::base64(sign::public_key(*sign::generate()));  // another developer's key
    CHECK(update::prepare(s, p, message) == update::Outcome::Failed && untouched());
    CHECK(message.find("signature") != std::string::npos);
  }
  CHECK(update::prepare(feed("2.0.0", good, size, platform), p, message) == update::Outcome::Failed && untouched());  // relabelled
  CHECK(update::prepare(feed("1.1.0", signature(archive, "1.1.0", "dev.other.app", seed), size, platform), p, message) ==
            update::Outcome::Failed &&
        untouched());  // signed for another app
  CHECK(update::prepare(feed("1.1.0", good, size + 1, platform), p, message) == update::Outcome::Failed && untouched());  // incomplete
  CHECK(update::prepare(feed("1.1.0", good, size - 10, platform), p, message) == update::Outcome::Failed && untouched());  // too big
  {
    auto s = feed("1.1.0", good, size, platform);
    s.allow_file_urls = false;  // a real app only fetches over https
    CHECK(update::prepare(s, p, message) == update::Outcome::Failed && untouched());
    s.feed_url = "http://example.com/feed.json";
    std::string error;
    CHECK(!update::download(s.feed_url, work / "x", 0, false, error) && error.find("https") != std::string::npos);
  }
  // Nothing to do.
  CHECK(update::prepare(feed("1.0.0", good, size, platform), p, message) == update::Outcome::UpToDate && untouched());
  CHECK(update::prepare(feed("0.9.0", good, size, platform), p, message) == update::Outcome::UpToDate && untouched());
  CHECK(update::prepare(feed("1.1.0", good, size, "plan9-mips"), p, message) == update::Outcome::UpToDate && untouched());

  // The real thing.
  {
    const auto s = feed("1.1.0", good, size, platform);
    CHECK(update::prepare(s, p, message) == update::Outcome::Ready);
    CHECK(p.version == "1.1.0" && p.notes == "Better." && fs::exists(p.staged));
    CHECK(read(marker(installed)) == "version 1.0.0");  // not swapped until install
    std::string error;
    CHECK(update::install(s, p, error));
    CHECK(read(marker(installed)) == "version 1.1.0");
    int left = 0;
    for (const auto& e : fs::directory_iterator(installed.parent_path())) left += e.path().filename() != kApp;
    CHECK(left == 0);  // no stage, no old copy
#if defined(_WIN32)
    std::set<std::string> names;
    for (const auto& e : fs::directory_iterator(installed)) names.insert(e.path().filename().string());
    CHECK((names == std::set<std::string>{"Test.exe", "app", "tuitron.toml", "unins000.exe", "version.txt"}));
    CHECK(read(installed / "Test.exe") == "new" && !fs::exists(installed / "app" / "gone.txt"));
    CHECK(read(installed / "app" / fs::path(L"d\u00e9j\u00e0.txt")) == "new");
#endif
  }
  // A prepared update that has gone missing isn't installed, and the app stays.
  {
    reset_app();
    const auto s = feed("1.1.0", good, size, platform);
    CHECK(update::prepare(s, p, message) == update::Outcome::Ready);
    update::discard(p);
    std::string error;
    CHECK(!update::install(s, p, error) && read(marker(installed)) == "version 1.0.0");
  }

#if defined(_WIN32)
  // A file somebody has open can't be moved: everything goes back as it was.
  {
    reset_app();
    const auto s = feed("1.1.0", good, size, platform);
    CHECK(update::prepare(s, p, message) == update::Outcome::Ready);
    std::string error;
    {
      std::ifstream held(marker(installed));
      CHECK(!update::install(s, p, error) && error.find("in use") != std::string::npos);
    }
    CHECK(read(marker(installed)) == "version 1.0.0" && read(installed / "Test.exe") == "old" && fs::exists(installed / "app" / "gone.txt"));
    CHECK(update::install(s, p, error));  // and it can be tried again
    CHECK(read(marker(installed)) == "version 1.1.0");
  }
#endif

  fs::remove_all(work);
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures ? 1 : 0;
}
