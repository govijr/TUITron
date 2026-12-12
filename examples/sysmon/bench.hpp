#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "sample.hpp"

namespace sysmon {
struct BenchPoint {
  double elapsed = 0, cpu = 0, memory = 0;
  int processes = 0;
};
struct BenchReport {
  std::string label, scenario, machine, mode;
  double duration = 0, interval = 0, cpu_seconds = 0, memory_average = 0, memory_peak = 0;
  double disk_read = 0, disk_write = 0, net_in = 0, net_out = 0;
  int peak_processes = 0, samples = 0, exit_code = 0;
  bool network_requested = false, network_complete = true, counters_complete = true;
  std::vector<BenchPoint> timeline;
};

// Tracks process identities, not just PIDs, so a reused PID is never attributed to a run.
class BenchCollector {
 public:
  BenchCollector(int root, bool launched, bool network);
  void update(const Snapshot& snapshot);
  BenchReport finish(double duration, int exit_code, double root_cpu_seconds = -1);
  bool root_seen() const { return root_seen_; }
 private:
  struct Seen { uint64_t started = 0, cpu = 0, read = 0, written = 0, in = 0, out = 0; bool counters = false, net = false; };
  int root_;
  bool launched_, root_seen_ = false, network_;
  double first_at_ = 0, last_at_ = 0, memory_area_ = 0, last_memory_ = 0, root_cpu_ = 0;
  BenchReport report_;
  std::unordered_map<int, Seen> seen_;
};
bool save_bench(const std::string& path, const BenchReport& report, std::string& error);
bool load_bench(const std::string& path, BenchReport& report, std::string& error);
int bench_cli(int argc, char** argv);
}
