# sysmon

sysmon watches this Mac in the chip style of the video: the CPU cores, memory, network,
CPU cycles, and the processes with their connections. It reads public system interfaces (libproc, Mach and sysctl), plus
`nettop`, which comes with macOS. Nothing needs root, and it contacts no server.

The wall (`w`) is the playful view: a field of chips lit into a shape that keeps moving. The shape is seeded from this
Mac's chip, memory and boot time, so it's the same on every run until a reboot. Each core lights its own band, memory
sets the colours, network sets the network color and arrows, cycles set how fast it morphs, and the chips are labelled with the
busiest process names and the ports of open connections.

```
cmake -S . -B build && cmake --build build -j       # from the repository root
./build/bin/sysmon                                  # live, in a terminal with the kitty graphics protocol
./build/bin/sysmon --dump                           # one reading, as text
./build/bin/sysmon --shot sysmon.png --size 120x40  # a picture, without a terminal
./build/bin/sysmon --shot wall.png --view wall --at 3  # the wall, three seconds into its motion
ctest --test-dir build -R sysmon --output-on-failure            # the rate maths, the wall, and a check of this Mac's readings
```

## Benchmark an app or command

`sysmon bench` saves a local report containing elapsed time, sampled CPU time, summed process memory
footprint, disk I/O, process count, and a timeline. It tracks the selected process and descendants.

```sh
sysmon bench --output before.bench --scenario 'production build' -- npm run build
sysmon bench --repeat 3 --output after.bench --image after.png --scenario 'production build' -- npm run build
sysmon bench compare before.bench after.bench
sysmon bench --app "Visual Studio Code" --duration 60 --scenario 'idle'
sysmon bench --pid 1234 --duration 60 --scenario 'open and search project'
```

The app must already be running. App matching uses the executable or outer `.app` bundle name; if multiple
roots match, choose a PID. For an unattended timed run use `--no-prompt`. Reports default to a unique
`sysmon-bench-*.bench` file in the current directory. `--image` exports a visual report. With `--repeat`,
the reported numbers are per-metric medians and the timeline and process count come from one representative run.
The command exit status is propagated; failed commands stop repeats.

Samples are estimates, not energy measurements. Very short-lived processes, detached helpers and processes
that exit between samples can be missed; the command root's CPU time also uses its exit accounting. Memory is
the sum of process footprints, so shared usage may be counted more than once. Network counters are off by default;
`--network` opts into `nettop`, and unavailable data is reported as partial. A timed app run ends early if the
selected root exits. Comparisons work best with the same machine, scenario, duration and sampling settings.
CPU, disk and network totals reflect the entire observed run and aren't normalized for duration. Reports include
the command or scenario supplied by the user, so review them before sharing.

In the live dashboard, click a card or press `1`–`4` to inspect it; use left/right in the CPU view to change core.
Select a process and press Enter for its history, related processes and connections. `/` filters by name or PID
(Enter applies, Escape clears), `e` shows recent threshold events, and `s` changes sort. On the wall, `f` changes
the emphasis and `l` toggles its legend. Space pauses, `w` switches views, and `q` quits. Process histories and
events are kept only for this run; their chart times are approximate when sampling intervals vary.

Sysmon checks terminal colors every two seconds. It uses the reported foreground, background and ANSI palette;
when foreground or background is unavailable (including in Rex 1.0.2), it approximates them with ANSI colors 7 and 0.
Other missing colors use TUItron defaults, and accents may be adjusted for readability. Screenshot mode uses the
default palette because it has no terminal to query.

| Keys | |
|---|---|
| `w` | switch between the dashboard and the wall |
| `s` | change the sort: CPU, cycles, memory, disk or network (dashboard) |
| `r` | start the wall again from a new seed (wall) |
| space | pause |
| `q` | quit |

- **Cycles and instructions** come from the CPU's own counters for each process, so IPC is real.
- **Memory reads** are page-ins and faults: the reads the kernel makes when memory has to be fetched. Hardware counters
  for DRAM traffic and cache misses need root and the kernel's performance counters, so they aren't shown.
- **Network requests** are the sockets each process has open, with their addresses and TCP state, and each process's
  bytes from `nettop`. The HTTP requests themselves need a proxy in the path, so they aren't visible here.
- **Other users' processes**, such as root's, can't be read without `sudo`, so they're left out of the table and totals.
- Addresses are shown as numbers. Names aren't looked up.
