#include "quakes.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <locale>
#include <sstream>
#include <unordered_set>

#include "tuitron/loop.hpp"
#include "tuitron/text.hpp"

namespace globe {

namespace {
constexpr size_t kMaxBytes = 16 << 20, kMaxQuakes = 20000;

// Reads one row and moves past it. Quoted fields can hold commas, newlines and "" for a quote.
bool read_row(std::string_view s, size_t& i, std::vector<std::string>& out) {
  out.clear();
  if (i >= s.size()) return false;
  std::string field;
  bool quoted = false;
  for (; i < s.size(); ++i) {
    const char c = s[i];
    if (quoted) {
      if (c != '"') field += c;
      else if (i + 1 < s.size() && s[i + 1] == '"') field += '"', ++i;
      else quoted = false;
    } else if (c == '"') {
      quoted = true;
    } else if (c == ',') {
      out.push_back(std::move(field));
      field.clear();
    } else if (c == '\n') {
      ++i;
      break;
    } else if (c != '\r') {
      field += c;
    }
  }
  out.push_back(std::move(field));
  return true;
}

double number(const std::string& s) {
  // Unlike strtod, this doesn't depend on the language settings. (std::from_chars would do, but
  // older Xcode versions don't have it for floating point.)
  if (s.empty() || std::isspace(static_cast<unsigned char>(s[0]))) return NAN;
  std::istringstream in(s);
  in.imbue(std::locale::classic());
  double v = 0;
  in >> v;
  return in && in.peek() == std::char_traits<char>::eof() && std::isfinite(v) ? v : NAN;
}

double read_time(const std::string& s) {
  std::tm t{};
  int ms = 0, used = 0;
  if (std::sscanf(s.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d.%3dZ%n", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec,
                  &ms, &used) != 7 || used != static_cast<int>(s.size()) || t.tm_year < 1970 || t.tm_year > 9999 || t.tm_mon < 1 ||
      t.tm_mon > 12 || t.tm_mday < 1 || t.tm_mday > 31 || t.tm_hour < 0 || t.tm_hour > 23 || t.tm_min < 0 || t.tm_min > 59 ||
      t.tm_sec < 0 || t.tm_sec > 60)
    return NAN;
  t.tm_year -= 1900;
  t.tm_mon -= 1;
  return static_cast<double>(timegm(&t)) + ms / 1000.0;
}
}  // namespace

double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string read_csv(std::string_view csv, std::vector<Quake>& out) {
  if (csv.substr(0, 3) == "\xEF\xBB\xBF") csv.remove_prefix(3);
  size_t at = 0;
  std::vector<std::string> row;
  // Find columns by name: their order has changed, and isn't the one USGS documents.
  enum { kTime, kLatitude, kLongitude, kDepth, kMagnitude, kId, kPlace, kType, kStatus, kCount };
  static const char* const kNames[] = {"time", "latitude", "longitude", "depth", "mag", "id", "place", "type", "status"};
  size_t column[kCount];
  std::fill(column, column + kCount, std::string::npos);
  read_row(csv, at, row);
  for (size_t i = 0; i < row.size(); ++i)
    for (int k = 0; k < kCount; ++k)
      if (row[i] == kNames[k]) column[k] = i;
  size_t width = 0;
  for (int k = 0; k < kCount; ++k) {
    if (column[k] == std::string::npos) return std::string("it isn't in the expected format (no \"") + kNames[k] + "\" column)";
    width = std::max(width, column[k] + 1);
  }

  std::vector<Quake> found;
  std::unordered_set<std::string> seen;
  size_t rows = 0, unusable = 0;
  while (found.size() < kMaxQuakes && read_row(csv, at, row)) {
    if (row.size() == 1 && row[0].empty()) continue;
    ++rows;
    Quake q;
    if (row.size() >= width) {
      if (row[column[kType]] != "earthquake" || row[column[kStatus]] == "deleted") continue;
      q.id = row[column[kId]];
      q.time = read_time(row[column[kTime]]);
      q.latitude = number(row[column[kLatitude]]);
      q.longitude = number(row[column[kLongitude]]);
      q.depth = number(row[column[kDepth]]);
      q.magnitude = number(row[column[kMagnitude]]);
      q.reviewed = row[column[kStatus]] == "reviewed";
      q.place = tuitron::visible(row[column[kPlace]]);
      std::replace(q.place.begin(), q.place.end(), '\n', ' ');
      if (q.place.empty()) q.place = "Unknown place";
    }
    if (q.id.empty() || !std::isfinite(q.time) || !(std::fabs(q.latitude) <= 90) || !(std::fabs(q.longitude) <= 180)) {
      ++unusable;
      continue;
    }
    if (std::isfinite(q.magnitude) && std::fabs(q.magnitude) > 12) q.magnitude = NAN;
    if (seen.insert(q.id).second) found.push_back(std::move(q));
  }
  if (rows && unusable == rows) return "none of its rows could be read";
  std::stable_sort(found.begin(), found.end(), [](const Quake& a, const Quake& b) { return a.time > b.time; });
  out = std::move(found);
  return "";
}

// ---- the feed ----

struct Download {
  Feed& feed;
  std::string name, body;
  bool too_big = false;

  static size_t write(char* data, size_t size, size_t n, void* self) {
    auto* d = static_cast<Download*>(self);
    if (d->body.size() + size * n > kMaxBytes) return d->too_big = true, 0;
    d->body.append(data, size * n);
    return size * n;
  }
  static int progress(void* self, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* d = static_cast<Download*>(self);
    std::lock_guard<std::mutex> g(d->feed.mu_);
    return d->feed.stop_ || d->feed.state_.name != d->name;  // it isn't wanted any more
  }
};

Feed::Feed(Options options) : opt_(std::move(options)) {
  static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
  (void)ready;
  thread_ = std::thread([this] { run(); });
}

Feed::~Feed() {
  {
    std::lock_guard<std::mutex> g(mu_);
    stop_ = true;
  }
  wake_.notify_all();
  thread_.join();
}

void Feed::choose(const std::string& name) {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (state_.name == name) return;
    const unsigned version = state_.version + 1;
    state_ = {};
    state_.name = name;
    state_.loading = true;
    state_.version = version;
    now_ = true;
  }
  wake_.notify_all();
}

void Feed::refresh() {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (state_.name.empty() || state_.loading) return;
    now_ = true;
  }
  wake_.notify_all();
}

bool Feed::poll(State& out) {
  std::lock_guard<std::mutex> g(mu_);
  if (out.version == state_.version) return false;
  out = state_;
  return true;
}

void Feed::run() {
  CURL* curl = curl_easy_init();
  long modified = 0;  // when the copy we have was made
  std::string have;   // and which feed it's from
  int failures = 0;
  std::unique_lock<std::mutex> lock(mu_);
  while (!stop_) {
    if (!now_) {
      // After failures, wait longer each time, up to five minutes.
      const double wait = std::min(std::max(300.0, opt_.every), opt_.every * std::pow(2.0, std::min(failures, 10)));
      wake_.wait_for(lock, std::chrono::duration<double>(wait), [&] { return stop_ || now_; });
      if (stop_) break;
      if (state_.name.empty()) continue;
    }
    now_ = false;
    Download d{*this, state_.name, {}};
    if (have != d.name) modified = 0, failures = 0;
    state_.loading = true;
    ++state_.version;
    lock.unlock();
    tuitron::wake();

    std::string error;
    bool same = false;
    std::vector<Quake> quakes;
    long made = -1;
    if (!curl) {
      error = "couldn't start a download";
    } else {
      const std::string url = opt_.base + d.name + ".csv";
      curl_easy_reset(curl);
      curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
      curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, opt_.insecure ? "http,https" : "https");
      curl_easy_setopt(curl, CURLOPT_USERAGENT, "tuitron-globe/0.1");
      curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");  // compressed, if possible
      curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
      curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
      curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
      curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Download::write);
      curl_easy_setopt(curl, CURLOPT_WRITEDATA, &d);
      curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
      curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Download::progress);
      curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &d);
      curl_easy_setopt(curl, CURLOPT_FILETIME, 1L);
      if (modified > 0) {  // only send it if it has changed
        curl_easy_setopt(curl, CURLOPT_TIMECONDITION, static_cast<long>(CURL_TIMECOND_IFMODSINCE));
        curl_easy_setopt(curl, CURLOPT_TIMEVALUE, modified);
      }
      const CURLcode code = curl_easy_perform(curl);
      long status = 0, unmet = 0;
      curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
      curl_easy_getinfo(curl, CURLINFO_CONDITION_UNMET, &unmet);
      curl_easy_getinfo(curl, CURLINFO_FILETIME, &made);
      if (d.too_big) error = "its answer was too big";
      else if (code == CURLE_COULDNT_RESOLVE_HOST || code == CURLE_COULDNT_CONNECT) error = "can't connect to it";
      else if (code == CURLE_OPERATION_TIMEDOUT) error = "it took too long to answer";
      else if (code != CURLE_OK) error = curl_easy_strerror(code);
      else if (status == 304 || (status == 200 && unmet)) same = true;
      else if (status != 200) error = "it answered with error " + std::to_string(status);
      else error = read_csv(d.body, quakes);
    }

    lock.lock();
    if (stop_) break;
    if (state_.name != d.name) continue;  // another feed was chosen, which set now_
    state_.loading = false;
    state_.error = error;
    ++state_.version;
    if (error.empty()) {
      failures = 0;
      have = d.name;
      state_.updated = globe::now();
      if (!same) {
        state_.quakes = std::move(quakes);
        modified = made;
      }
    } else {
      ++failures;
    }
    tuitron::wake();
  }
  if (curl) curl_easy_cleanup(curl);
}

}  // namespace globe
