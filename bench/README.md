# TUItron and Electron, compared

How the numbers on the site and in the launch video were measured.

Apple M4 Pro, macOS 26.7.2, on battery. Electron 45.8.3, xterm.js 6.0.0 with its WebGL renderer, node-pty 1.1.0.
TUItron 0.2.0, from the release build. 30 December 2026.

| | Electron | TUItron | |
|---|---|---|---|
| App size (.app, arm64) | 262.9 MB, 258 files | 9.0 MB, 7 files | 29x |
| 100 MB of output, 1,057,069 lines (median of 9) | 2,029 ms | 463 ms | 4.4x |
| Memory after that, all processes (median of 5) | 256 MB | 68 MB | 3.8x |
| Launch to text on screen, warm (median of 9) | 292 ms | 202 ms | 1.4x |
| Memory of the magazine app, idle (median of 3) | 97 MB | 64 MB | 1.5x |

The last two aren't in the video.

- **Size:** `electron-app` is one static page with no framework, packaged with @electron/packager and asar. The other is
  TUItron's `mag` example. Same article and fonts. mag also reflows its text and has a ball to drag; the page doesn't.
- **Output:** `flood.c` runs in both. It prints, then asks the terminal for the cursor's position, which it answers only
  after reading everything before. Electron's background throttling is off.
- **Memory:** the sum of `footprint` for every process the app starts, `flood` included.
- **Launch:** `launch.swift` starts the program and watches its window from outside until there's text in it.
- **Launch video:** window footage is of real runs, stretched to the median time and then slowed 2x.
