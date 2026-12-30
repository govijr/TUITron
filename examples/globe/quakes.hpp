// Earthquakes, from the US Geological Survey's CSV feeds.
#pragma once
#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace globe {

struct Quake {
  std::string id, place;
  double time = 0;  // seconds since 1970, UTC
  double latitude = 0, longitude = 0;
  double depth = 0;      // km; NaN if unknown
  double magnitude = 0;  // NaN if unknown
  bool reviewed = false;  // by a person
};

// Reads a feed into `out`, newest first, leaving out rows it can't use and anything that
// isn't an earthquake. Returns why it couldn't, or "". Having no earthquakes isn't an error.
std::string read_csv(std::string_view csv, std::vector<Quake>& out);

// Fetches a feed in the background, and again whenever it's due.
class Feed {
 public:
  struct Options {
    std::string base = "https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/";
    double every = 60;      // seconds. USGS updates its feeds once a minute
    bool insecure = false;  // for tests: allows http
  };
  explicit Feed(Options options);
  ~Feed();  // stops straight away, even in the middle of a download
  Feed(const Feed&) = delete;
  Feed& operator=(const Feed&) = delete;

  void choose(const std::string& name);  // such as "all_day"
  void refresh();

  struct State {
    std::string name;
    std::vector<Quake> quakes;  // the last ones that arrived, even if it's failing now
    double updated = 0;         // when they were last known to be current; 0 if never
    std::string error;          // why the last try failed, or ""
    bool loading = false;
    unsigned version = 0;       // changes whenever any of this does
  };
  // Copies the state if its version isn't `out`'s. It calls tuitron::wake() when there's something new.
  bool poll(State& out);

 private:
  void run();

  Options opt_;
  std::mutex mu_;
  std::condition_variable wake_;
  State state_;
  bool stop_ = false, now_ = false;
  std::thread thread_;
  friend struct Download;
};

double now();  // seconds since 1970

}  // namespace globe
