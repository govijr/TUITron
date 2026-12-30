#include "feed.hpp"

#include <cctype>
#include <vector>

#include "tuitron/wire.hpp"

namespace tuihost::update {

using tuitron::wire::Value;

std::optional<Feed> parse_feed(const std::string& json, std::string& error) {
  Value v;
  if (!tuitron::wire::parse(json, v) || v.kind != Value::Kind::Object) {
    error = "the update feed isn't valid JSON";
    return std::nullopt;
  }
  Feed f;
  f.version = v.str("version");
  f.notes = v.str("notes");
  f.date = v.str("date");
  if (f.version.empty()) {
    error = "the update feed has no version";
    return std::nullopt;
  }
  if (const Value* p = v.get("platforms"); p && p->kind == Value::Kind::Object) {
    for (const auto& [name, a] : p->fields) {
      if (a.kind != Value::Kind::Object) continue;
      Asset asset{a.str("url"), a.str("signature"), static_cast<uint64_t>(a.num("size"))};
      if (!asset.url.empty() && !asset.signature.empty()) f.platforms[name] = asset;
    }
  }
  return f;
}

std::string to_json(const Feed& f) {
  using tuitron::wire::dump;
  // One platform per line, so a change to the feed reads well in a diff.
  std::string out = "{\n  \"version\": " + dump(f.version);
  if (!f.notes.empty()) out += ",\n  \"notes\": " + dump(f.notes);
  if (!f.date.empty()) out += ",\n  \"date\": " + dump(f.date);
  out += ",\n  \"platforms\": {";
  bool first = true;
  for (const auto& [name, a] : f.platforms) {
    out += first ? "\n    " : ",\n    ";
    first = false;
    out += dump(name) + ": " + dump(Value::object().set("url", a.url).set("signature", a.signature).set("size", a.size));
  }
  return out + (first ? "}\n}\n" : "\n  }\n}\n");
}

std::string signed_trailer(const std::string& app_id, const std::string& version, const std::string& platform) {
  return "\ntuitron-update-v1\nid=" + app_id + "\nversion=" + version + "\nplatform=" + platform + "\n";
}

std::string platform() {
#if defined(__APPLE__)
  const std::string os = "macos";
#elif defined(_WIN32)
  const std::string os = "windows";
#else
  const std::string os = "linux";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
  return os + "-arm64";
#elif defined(__x86_64__) || defined(_M_X64)
  return os + "-x86_64";
#else
  return os + "-other";
#endif
}

namespace {
// "1.2.3-beta.4+build" → numbers {1,2,3}, pre-release "beta.4"; build metadata is ignored.
void split(const std::string& v, std::vector<std::string>& core, std::string& pre) {
  std::string s = v;
  if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
  if (const size_t plus = s.find('+'); plus != std::string::npos) s.erase(plus);
  if (const size_t dash = s.find('-'); dash != std::string::npos) pre = s.substr(dash + 1), s.erase(dash);
  size_t start = 0;
  for (;;) {
    const size_t dot = s.find('.', start);
    core.push_back(s.substr(start, dot - start));
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
}

int compare_part(const std::string& a, const std::string& b) {
  auto numeric = [](const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
      if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
  };
  if (numeric(a) && numeric(b)) {
    const std::string x = a.substr(std::min(a.find_first_not_of('0'), a.size() - 1));
    const std::string y = b.substr(std::min(b.find_first_not_of('0'), b.size() - 1));
    if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
    return x.compare(y) < 0 ? -1 : x == y ? 0 : 1;
  }
  if (numeric(a) != numeric(b)) return numeric(a) ? -1 : 1;  // numbers before words, as semver says
  return a.compare(b) < 0 ? -1 : a == b ? 0 : 1;
}
}  // namespace

int compare_versions(const std::string& a, const std::string& b) {
  std::vector<std::string> ca, cb;
  std::string pa, pb;
  split(a, ca, pa);
  split(b, cb, pb);
  for (size_t i = 0; i < std::max(ca.size(), cb.size()); ++i) {
    const std::string x = i < ca.size() ? ca[i] : "0", y = i < cb.size() ? cb[i] : "0";
    if (const int c = compare_part(x, y)) return c;
  }
  if (pa.empty() != pb.empty()) return pa.empty() ? 1 : -1;  // 1.0.0 is after 1.0.0-beta
  auto dots = [](const std::string& p) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
      const size_t dot = p.find('.', start);
      out.push_back(p.substr(start, dot - start));
      if (dot == std::string::npos) return out;
      start = dot + 1;
    }
  };
  const auto xa = dots(pa), xb = dots(pb);
  for (size_t i = 0; i < std::min(xa.size(), xb.size()); ++i)
    if (const int c = compare_part(xa[i], xb[i])) return c;
  return xa.size() == xb.size() ? 0 : xa.size() < xb.size() ? -1 : 1;
}

}  // namespace tuihost::update
