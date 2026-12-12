#include "bench.hpp"
#include <fstream>
#include <iomanip>
#include <cmath>

namespace sysmon {
bool save_bench(const std::string& path, const BenchReport& r, std::string& error) {
  std::ofstream f(path, std::ios::out | std::ios::trunc);
  if (!f) { error = "cannot open " + path; return false; }
  f << "SYSMON_BENCH 1\n" << std::quoted(r.label) << '\n' << std::quoted(r.scenario) << '\n'
    << std::quoted(r.machine) << '\n' << std::quoted(r.mode) << '\n' << std::setprecision(17)
    << r.duration << ' ' << r.interval << ' ' << r.cpu_seconds << ' ' << r.memory_average << ' ' << r.memory_peak << ' '
    << r.disk_read << ' ' << r.disk_write << ' ' << r.net_in << ' ' << r.net_out << '\n'
    << r.peak_processes << ' ' << r.samples << ' ' << r.exit_code << ' ' << r.network_requested << ' '
    << r.network_complete << ' ' << r.counters_complete << '\n' << r.timeline.size() << '\n';
  for (const auto& p : r.timeline) f << p.elapsed << ' ' << p.cpu << ' ' << p.memory << ' ' << p.processes << '\n';
  f.close();
  if (!f) { error = "cannot write " + path; return false; }
  return true;
}
bool load_bench(const std::string& path, BenchReport& r, std::string& error) {
  std::ifstream f(path);
  std::string magic; int version = 0; size_t count = 0;
  BenchReport next;
  if (!(f >> magic >> version) || magic != "SYSMON_BENCH" || version != 1 ||
      !(f >> std::quoted(next.label) >> std::quoted(next.scenario) >> std::quoted(next.machine) >> std::quoted(next.mode)
        >> next.duration >> next.interval >> next.cpu_seconds >> next.memory_average >> next.memory_peak >> next.disk_read >> next.disk_write
        >> next.net_in >> next.net_out >> next.peak_processes >> next.samples >> next.exit_code >> next.network_requested
        >> next.network_complete >> next.counters_complete >> count) || count > 1000000) {
    error = "invalid benchmark report: " + path; return false;
  }
  for (size_t i = 0; i < count; ++i) {
    BenchPoint p;
    if (!(f >> p.elapsed >> p.cpu >> p.memory >> p.processes) || !std::isfinite(p.elapsed) || !std::isfinite(p.cpu) || !std::isfinite(p.memory)) {
      error = "invalid benchmark timeline: " + path; return false;
    }
    next.timeline.push_back(p);
  }
  r = std::move(next); return true;
}
}
