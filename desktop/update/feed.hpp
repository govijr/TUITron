// The update feed: a JSON file, written by tuitron release, saying what the newest version is and
// where to get it for each platform. The feed itself isn't signed: each archive's signature
// covers the archive, the app's id, the version and the platform (signed_trailer), so a feed
// changed on the way can't offer an old archive as a new version, or one app's as another's.
//
//   {
//     "version": "1.2.0",
//     "notes": "Faster startup.",
//     "date": "2026-12-13T10:00:00Z",
//     "platforms": {
//       "macos-arm64": {"url": "https://…/MyApp-1.2.0-macos-arm64.tar.gz", "signature": "base64…", "size": 9123456},
//       "linux-x86_64": {…}
//     }
//   }
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace tuihost::update {

struct Asset {
  std::string url, signature;  // signature: Ed25519 over the archive's bytes, base64
  uint64_t size = 0;
};

struct Feed {
  std::string version, notes, date;
  std::map<std::string, Asset> platforms;
};

std::optional<Feed> parse_feed(const std::string& json, std::string& error);
std::string to_json(const Feed& feed);

// What each signature covers after the archive's bytes, so a signed archive can't be offered
// as another app, another version or another platform than it was made for.
std::string signed_trailer(const std::string& app_id, const std::string& version, const std::string& platform);

// This machine's name in the feed: macos-arm64, macos-x86_64, linux-x86_64, linux-arm64, windows-x86_64…
std::string platform();

// Compares versions such as 1.2.10 and 1.10.0, part by part as numbers. A pre-release
// (1.2.0-beta.1) comes before its release. Returns <0, 0 or >0.
int compare_versions(const std::string& a, const std::string& b);

}  // namespace tuihost::update
