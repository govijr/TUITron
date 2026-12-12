#include "bench.hpp"
#include <cmath>
#include <cstdio>
#include <string>
#include <unistd.h>
using namespace sysmon;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); ++failures; } } while (false)
static Process proc(int pid, int parent, uint64_t start, uint64_t cpu, uint64_t mem) {
  Process p; p.pid = pid; p.ppid = parent; p.started = start; p.counters = true;
  p.cpu_ns = cpu; p.footprint = mem; return p;
}
int main() {
  Snapshot a, b, c;
  a.at = 10; a.processes = {proc(1, 0, 100, 1000000000, 100)};
  b.at = 11; b.processes = {proc(1, 0, 100, 1500000000, 200), proc(2, 1, 200, 250000000, 300)};
  c.at = 12; c.processes = {proc(1, 0, 100, 2000000000, 100), proc(2, 99, 200, 750000000, 200), proc(3, 1, 300, 100000000, 500)};
  BenchCollector collect(1, true, false); collect.update(a); collect.update(b); collect.update(c);
  auto r = collect.finish(2, 0, 1.2);
  CHECK(collect.root_seen());
  CHECK(std::fabs(r.cpu_seconds - 2.05) < 1e-8);
  CHECK(r.memory_peak == 800 && r.peak_processes == 3);
  CHECK(r.memory_average == 300 && r.timeline.size() == 3);
  Snapshot d; d.at = 13; d.processes = {proc(1, 0, 999, 9000000000, 999)};
  collect.update(d); auto reused = collect.finish(3, 0);
  CHECK(reused.timeline.back().processes == 0);
  BenchCollector attached(1, false, true); attached.update(a); attached.update(b);
  auto app = attached.finish(1, 0); CHECK(std::fabs(app.cpu_seconds - 0.5) < 1e-8); CHECK(!app.network_complete);
  r.label = "test \"quoted\""; r.machine = "Mac"; r.mode = "command";
  std::string err; const std::string path = "/tmp/sysmon-bench-test-" + std::to_string(getpid());
  CHECK(save_bench(path, r, err)); BenchReport loaded; CHECK(load_bench(path, loaded, err));
  CHECK(loaded.label == r.label && loaded.timeline.size() == 3 && loaded.cpu_seconds == r.cpu_seconds);
  std::remove(path.c_str());
  return failures ? 1 : 0;
}
