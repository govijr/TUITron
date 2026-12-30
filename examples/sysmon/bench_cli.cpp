#include "bench.hpp"
#include "format.hpp"
#include "palette.hpp"
#include "tuitron/tuitron.hpp"
#include "tuitron/test.hpp"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <thread>

namespace sysmon {
namespace {
using Clock = std::chrono::steady_clock;
struct Options {
  std::string app, label, scenario, output, image;
  int pid = 0, repeats = 1;
  double duration = 60, interval = 0.5;
  bool network = false, no_prompt = false;
  std::vector<std::string> command;
};
void help() {
  std::puts("sysmon bench -- command [args...]\n"
            "sysmon bench --app NAME [--duration SECONDS] [--scenario TEXT]\n"
            "sysmon bench --pid PID [--duration SECONDS]\n"
            "sysmon bench compare BEFORE AFTER\n\n"
            "Options before --: --output FILE --image FILE.png --label TEXT\n"
            "  --scenario TEXT --repeat N --interval SECONDS --network --no-prompt\n"
            "Reports are saved locally. --repeat reports the median of each metric.\n"
            "Network sampling is opt-in. Apps must already be running.\n");
}
bool number(const char* s, double& out, double low, double high) {
  char* end = nullptr; out = std::strtod(s, &end);
  return end != s && *end == 0 && std::isfinite(out) && out >= low && out <= high;
}
std::string automatic_path() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return "sysmon-bench-" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()) + "-" + std::to_string(getpid()) + ".bench";
}
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
int find_app(const std::string& name, const Snapshot& s) {
  std::vector<const Process*> matches;
  for (const auto& p : s.processes)
    if (lower(p.name) == lower(name) || (!p.app_name.empty() && lower(p.app_name) == lower(name))) matches.push_back(&p);
  if (matches.size() > 1) {
    const auto candidates = matches;
    matches.erase(std::remove_if(matches.begin(), matches.end(), [&](const Process* p) {
      return std::any_of(candidates.begin(), candidates.end(), [&](const Process* parent) { return parent->pid == p->ppid; });
    }), matches.end());
  }
  if (matches.size() == 1) return matches[0]->pid;
  if (matches.empty()) std::fprintf(stderr, "sysmon: no running process named '%s'; use --pid to select a process\n", name.c_str());
  else {
    std::fprintf(stderr, "sysmon: multiple processes named '%s'; choose one with --pid:\n", name.c_str());
    for (const auto* p : matches) std::fprintf(stderr, "  %d  %s\n", p->pid, p->name.c_str());
  }
  return 0;
}
void show(const BenchReport& r) {
  std::printf("\n  SYSMON BENCH  %s\n  %s · %s · %s\n\n", r.label.c_str(), r.machine.c_str(), r.mode.c_str(), r.scenario.c_str());
  std::printf("  Duration       %.2f s\n  CPU time       %.3f core-s\n", r.duration, r.cpu_seconds);
  std::printf("  Memory         %s average  ·  %s peak\n", size_text(r.memory_average, 1024).c_str(), size_text(r.memory_peak, 1024).c_str());
  std::printf("  Disk           %s read  ·  %s written\n", size_text(r.disk_read).c_str(), size_text(r.disk_write).c_str());
  if (r.network_requested) std::printf("  Network        %s received  ·  %s sent%s\n", size_text(r.net_in).c_str(), size_text(r.net_out).c_str(), r.network_complete ? "" : "  (partial)");
  else std::puts("  Network        not collected (use --network)");
  std::printf("  Processes      %d peak  ·  %d samples  ·  %.2fs interval\n", r.peak_processes, r.samples, r.interval);
  if (!r.counters_complete) std::puts("  Some process counters were unavailable; totals are partial.");
  std::puts("  Sampled process tree; short-lived or reparented processes may be missed.");
  if (r.mode.find("command") != std::string::npos) std::printf("  Command exit   %d\n", r.exit_code);
}
void change(const char* name, double a, double b, bool bytes) {
  const std::string before = bytes ? size_text(a, 1024) : printf_text("%.2f", a);
  const std::string after = bytes ? size_text(b, 1024) : printf_text("%.2f", b);
  const std::string diff = a > 0 ? printf_text("%+.1f%%", (b - a) * 100 / a) : (b == 0 ? "0%" : "n/a");
  std::printf("  %-16s %12s %12s %10s\n", name, before.c_str(), after.c_str(), diff.c_str());
}
int compare(const char* a, const char* b) {
  BenchReport x, y; std::string err;
  if (!load_bench(a, x, err) || !load_bench(b, y, err)) { std::fprintf(stderr, "sysmon: %s\n", err.c_str()); return 1; }
  std::printf("\n  BENCHMARK COMPARISON\n  Before: %s (%s)\n  After:  %s (%s)\n\n  %-16s %12s %12s %10s\n", x.label.c_str(), x.machine.c_str(), y.label.c_str(), y.machine.c_str(), "METRIC", "BEFORE", "AFTER", "CHANGE");
  change("Duration (s)", x.duration, y.duration, false);
  change("CPU (core-s)", x.cpu_seconds, y.cpu_seconds, false);
  change("Avg memory", x.memory_average, y.memory_average, true);
  change("Peak memory", x.memory_peak, y.memory_peak, true);
  change("Disk read", x.disk_read, y.disk_read, true);
  change("Disk written", x.disk_write, y.disk_write, true);
  if (x.network_requested && y.network_requested && x.network_complete && y.network_complete) {
    change("Network in", x.net_in, y.net_in, true); change("Network out", x.net_out, y.net_out, true);
  } else std::puts("  Network comparison unavailable or incomplete.");
  if (!x.counters_complete || !y.counters_complete) std::puts("  Some process counters were unavailable.");
  if (x.machine != y.machine || x.scenario != y.scenario || x.mode != y.mode || x.interval != y.interval) std::puts("  Conditions differ: compare with care.");
  return 0;
}
bool image_report(const std::string& path, const BenchReport& r) {
  using namespace tuitron;
  RunOptions opts; opts.background = rgb(0x10151b);
  Tester t([&](Ui& ui) {
    const Palette p(ui.theme);
    std::vector<float> cpu, memory;
    for (const auto& x : r.timeline) { cpu.push_back(static_cast<float>(x.cpu)); memory.push_back(static_cast<float>(x.memory / (1024 * 1024))); }
    ChartOptions a; a.color = p.coral; a.min = 0;
    ChartOptions b; b.color = p.cyan; b.min = 0;
    return col({text("SYSMON / BENCH", ui.theme.strong, true).scale(1.6f),
      text(r.label + "  ·  " + r.machine, ui.theme.muted).clip(),
      text(r.scenario + "  ·  " + printf_text("%.2f s", r.duration), ui.theme.faint).clip(),
      row({panel(ui, "CPU TIME", text(printf_text("%.2f core-s", r.cpu_seconds), p.coral, true).scale(1.5f)).grow(),
           panel(ui, "PEAK MEMORY", text(size_text(r.memory_peak, 1024), p.cyan, true).scale(1.5f)).grow()}).gap(ui.ch).height(ui.lh * 5),
      row({panel(ui, "CPU %", line_chart(ui, cpu, a)).grow(), panel(ui, "MEMORY MB", line_chart(ui, memory, b)).grow()}).gap(ui.ch).grow(),
      text("Disk read " + size_text(r.disk_read) + "  ·  written " + size_text(r.disk_write) + "  ·  " + std::to_string(r.samples) + " samples", ui.theme.fg).clip(),
      text("Sampled process tree · short-lived processes may be missed", ui.theme.faint).clip()}).gap(ui.lh * 0.6f).pad(ui.ch * 2, ui.lh);
  }, TermSize{100, 32, 14, 28}, opts);
  return t.save(path);
}
double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}
BenchReport aggregate(const std::vector<BenchReport>& rs) {
  BenchReport r = rs.front();
  auto mid = [&](auto member) { std::vector<double> v; for (const auto& x : rs) v.push_back(x.*member); return median(std::move(v)); };
  r.duration = mid(&BenchReport::duration); r.cpu_seconds = mid(&BenchReport::cpu_seconds);
  r.memory_average = mid(&BenchReport::memory_average); r.memory_peak = mid(&BenchReport::memory_peak);
  r.disk_read = mid(&BenchReport::disk_read); r.disk_write = mid(&BenchReport::disk_write);
  r.net_in = mid(&BenchReport::net_in); r.net_out = mid(&BenchReport::net_out);
  for (const auto& x : rs) { r.counters_complete &= x.counters_complete; r.network_complete &= x.network_complete; }
  auto best = std::min_element(rs.begin(), rs.end(), [&](const auto& a, const auto& b) { return std::fabs(a.duration-r.duration) < std::fabs(b.duration-r.duration); });
  r.timeline = best->timeline; r.samples = best->samples; r.peak_processes = best->peak_processes;
  r.mode += " (median of " + std::to_string(rs.size()) + "; timeline from a representative run)";
  return r;
}
int run_one(const Options& o, BenchReport& report) {
  const bool command = !o.command.empty();
  Snapshot initial = sample(o.network);
  int root = o.pid;
  if (!command && !root) root = find_app(o.app, initial);
  if (!command && !root) return 1;
  if (!command && std::none_of(initial.processes.begin(), initial.processes.end(), [&](const Process& p) { return p.pid == root; })) {
    std::fprintf(stderr, "sysmon: PID %d is not running or not visible\n", root); return 1;
  }
  if (!command && !o.no_prompt) {
    std::fprintf(stderr, "Benchmarking %s (PID %d) for %.1f seconds. %s\nPress Enter to start, or Ctrl-C to cancel.\n",
      o.app.empty() ? "process" : o.app.c_str(), root, o.duration, o.scenario.c_str());
    if (std::getchar() == EOF) { std::fprintf(stderr, "sysmon: no input; use --no-prompt for unattended runs\n"); return 1; }
    initial = sample(o.network);
    if (std::none_of(initial.processes.begin(), initial.processes.end(), [&](const Process& p) { return p.pid == root; })) {
      std::fprintf(stderr, "sysmon: process exited before the benchmark started\n"); return 1;
    }
  }
  int gate[2] = {-1, -1};
  if (command) {
    if (pipe(gate) != 0) { std::perror("sysmon: pipe"); return 1; }
    const pid_t child = fork();
    if (child < 0) { std::perror("sysmon: fork"); close(gate[0]); close(gate[1]); return 1; }
    if (child == 0) {
      close(gate[1]); char b; ssize_t n;
      do { n = read(gate[0], &b, 1); } while (n < 0 && errno == EINTR);
      close(gate[0]);
      if (n != 1) _exit(126);
      std::vector<char*> args;
      for (const auto& arg : o.command) args.push_back(const_cast<char*>(arg.c_str()));
      args.push_back(nullptr);
      execvp(args[0], args.data());
      std::fprintf(stderr, "sysmon: cannot run %s: %s\n", args[0], std::strerror(errno));
      _exit(127);
    }
    close(gate[0]); root = child;
    initial = sample(o.network);
  }
  BenchCollector collector(root, command, o.network);
  collector.update(initial);
  if (!collector.root_seen()) {
    if (command) { close(gate[1]); int status; waitpid(root, &status, 0); }
    std::fprintf(stderr, "sysmon: could not observe the selected process\n"); return 1;
  }
  const auto root_before = std::find_if(initial.processes.begin(), initial.processes.end(), [&](const Process& p) { return p.pid == root; });
  const uint64_t root_started = root_before == initial.processes.end() ? 0 : root_before->started;
  const auto start = Clock::now();
  if (command) { char b = 1; [[maybe_unused]] auto written = write(gate[1], &b, 1); close(gate[1]); }
  int status = 0; rusage usage{}; bool exited = false;
  double next_sample = o.interval;
  for (;;) {
    if (command) {
      const pid_t got = wait4(root, &status, WNOHANG, &usage);
      if (got == root) exited = true;
      else if (got < 0 && errno != EINTR) { std::perror("sysmon: wait4"); return 1; }
    }
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    if (exited) break;
    if (elapsed >= next_sample || (!command && elapsed >= o.duration)) {
      Snapshot next = sample(o.network);
      collector.update(next);
      next_sample = std::chrono::duration<double>(Clock::now() - start).count() + o.interval;
      if (!command && (elapsed >= o.duration || std::none_of(next.processes.begin(), next.processes.end(), [&](const Process& p) {
          return p.pid == root && (!root_started || !p.started || p.started == root_started);
        }))) break;
    }
    std::this_thread::sleep_for(std::chrono::duration<double>(command ? 0.01 : std::min(0.05, o.interval)));
  }
  const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
  const int code = command ? WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1 : 0;
  const double root_cpu = command ? usage.ru_utime.tv_sec + usage.ru_utime.tv_usec / 1e6 + usage.ru_stime.tv_sec + usage.ru_stime.tv_usec / 1e6 : -1;
  report = collector.finish(elapsed, code, root_cpu);
  report.interval = o.interval;
  report.machine = initial.cpu_model.empty() ? "Mac (model unavailable)" : initial.cpu_model;
  if (!o.scenario.empty()) report.scenario = o.scenario;
  else if (command) {
    for (const auto& arg : o.command) { if (!report.scenario.empty()) report.scenario += " "; report.scenario += arg; }
  } else report.scenario = "manual task";
  report.label = o.label.empty() ? (command ? o.command[0] : o.app.empty() ? "PID " + std::to_string(root) : o.app) : o.label;
  report.mode = command ? "command" : "app / timed";
  return 0;
}
}  // namespace

int bench_cli(int argc, char** argv) {
  if (argc == 0 || (argc == 1 && (!std::strcmp(argv[0], "--help") || !std::strcmp(argv[0], "-h")))) { help(); return 0; }
  if (!std::strcmp(argv[0], "compare")) {
    if (argc != 3) { std::fprintf(stderr, "usage: sysmon bench compare BEFORE AFTER\n"); return 2; }
    return compare(argv[1], argv[2]);
  }
  Options o;
  for (int i = 0; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--") { for (++i; i < argc; ++i) o.command.emplace_back(argv[i]); break; }
    if (a == "--network") { o.network = true; continue; }
    if (a == "--no-prompt") { o.no_prompt = true; continue; }
    if (a == "--help" || a == "-h") { help(); return 0; }
    if (i + 1 >= argc) { std::fprintf(stderr, "sysmon: missing value for %s\n", a.c_str()); return 2; }
    const char* value = argv[++i]; double n = 0;
    if (a == "--app") o.app = value;
    else if (a == "--pid" && number(value, n, 1, 2147483647) && std::floor(n) == n) o.pid = static_cast<int>(n);
    else if (a == "--duration" && number(value, n, 0.5, 86400)) o.duration = n;
    else if (a == "--interval" && number(value, n, 0.1, 10)) o.interval = n;
    else if (a == "--repeat" && number(value, n, 1, 100) && std::floor(n) == n) o.repeats = static_cast<int>(n);
    else if (a == "--scenario") o.scenario = value;
    else if (a == "--label") o.label = value;
    else if (a == "--output") o.output = value;
    else if (a == "--image") o.image = value;
    else { std::fprintf(stderr, "sysmon: invalid option or value: %s\n", a.c_str()); return 2; }
  }
  if ((o.command.empty() ? 0 : 1) + (o.app.empty() ? 0 : 1) + (o.pid ? 1 : 0) != 1) {
    std::fprintf(stderr, "sysmon: choose exactly one of --app, --pid, or -- command\n"); return 2;
  }
  std::vector<BenchReport> runs;
  for (int i = 0; i < o.repeats; ++i) {
    if (o.repeats > 1) std::fprintf(stderr, "sysmon: run %d/%d\n", i + 1, o.repeats);
    BenchReport r;
    const int rc = run_one(o, r); if (rc) return rc;
    runs.push_back(r);
    if (r.exit_code) break;
  }
  BenchReport result = runs.size() > 1 ? aggregate(runs) : runs.front();
  if (runs.size() != static_cast<size_t>(o.repeats)) result.mode += " (repeat stopped on failure)";
  if (!o.command.empty() && runs.back().exit_code) result.exit_code = runs.back().exit_code;
  if (o.output.empty()) o.output = automatic_path();
  std::string error;
  if (!save_bench(o.output, result, error)) { std::fprintf(stderr, "sysmon: %s\n", error.c_str()); return 1; }
  show(result);
  std::printf("  Saved          %s\n", o.output.c_str());
  if (!o.image.empty()) {
    if (!image_report(o.image, result)) { std::fprintf(stderr, "sysmon: could not write image %s\n", o.image.c_str()); return 1; }
    std::printf("  Image          %s\n", o.image.c_str());
  }
  return result.exit_code;
}
}
