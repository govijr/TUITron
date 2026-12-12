#include "bench.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sysmon {
namespace {
double delta(uint64_t a, uint64_t b) { return a >= b ? static_cast<double>(a - b) : 0; }
}
BenchCollector::BenchCollector(int root, bool launched, bool network) : root_(root), launched_(launched), network_(network) {
  report_.network_requested = network;
}
void BenchCollector::update(const Snapshot& s) {
  if (report_.samples == 0) first_at_ = s.at;
  const double dt = report_.samples ? std::max(0.0, s.at - last_at_) : 0;
  std::unordered_map<int, const Process*> active;
  for (const auto& p : s.processes) active[p.pid] = &p;
  std::unordered_set<int> members;
  for (const auto& [pid, old] : seen_) {
    auto it = active.find(pid);
    if (it != active.end() && old.started && it->second->started == old.started) members.insert(pid);
  }
  if (!root_seen_) {
    auto root = active.find(root_);
    if (root != active.end()) { members.insert(root_); root_seen_ = true; }
  }
  bool changed = true;
  while (changed) {
    changed = false;
    for (const auto& p : s.processes)
      if (members.count(p.ppid) && !members.count(p.pid)) { members.insert(p.pid); changed = true; }
  }
  double memory = 0, cpu_delta = 0;
  int count = 0;
  if (network_ && !s.nettop) report_.network_complete = false;
  for (int pid : members) {
    const auto& p = *active.at(pid);
    ++count;
    memory += p.counters ? static_cast<double>(p.footprint) : 0;
    if (!p.counters || !p.started) report_.counters_complete = false;
    if (network_ && !p.has_net) report_.network_complete = false;
    auto found = seen_.find(pid);
    const bool same = found != seen_.end() && p.started && found->second.started == p.started;
    const Seen prev = same ? found->second : Seen{};
    // App attach starts with a baseline; descendants first observed in a launched command
    // were born in the run and their lifetime counters are part of the work.
    const bool count_first = !same && launched_ && report_.samples > 0;
    if (p.counters && ((same && prev.counters) || count_first)) {
      const double cpu = delta(p.cpu_ns, prev.cpu) / 1e9;
      cpu_delta += cpu;
      report_.cpu_seconds += cpu;
      if (pid == root_) root_cpu_ += cpu;
      report_.disk_read += delta(p.disk_read, prev.read);
      report_.disk_write += delta(p.disk_written, prev.written);
    }
    if (network_ && p.has_net && ((same && prev.net) || count_first)) {
      report_.net_in += delta(p.net_in, prev.in);
      report_.net_out += delta(p.net_out, prev.out);
    }
    seen_[pid] = {p.started, p.cpu_ns, p.disk_read, p.disk_written, p.net_in, p.net_out, p.counters, p.has_net};
  }
  if (dt > 0) memory_area_ += last_memory_ * dt;
  last_memory_ = memory;
  report_.memory_peak = std::max(report_.memory_peak, memory);
  report_.peak_processes = std::max(report_.peak_processes, count);
  report_.timeline.push_back({std::max(0.0, s.at - first_at_), dt > 0 ? cpu_delta / dt * 100 : 0, memory, count});
  ++report_.samples;
  last_at_ = s.at;
}
BenchReport BenchCollector::finish(double duration, int exit_code, double root_cpu_seconds) {
  report_.duration = std::max(0.0, duration);
  if (root_cpu_seconds >= 0 && launched_ && root_cpu_seconds > root_cpu_)
    report_.cpu_seconds += root_cpu_seconds - root_cpu_;
  const double observed = std::max(0.0, last_at_ - first_at_);
  report_.memory_average = observed > 0 ? memory_area_ / observed : 0;
  report_.exit_code = exit_code;
  return report_;
}
}
