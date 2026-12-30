// Measured 2026-12-30 on an M4 Pro, macOS 26.7. The method and the raw results are in bench/README.md.
const rows = [
  ["App size", "9.0 MB", "262.9 MB", "29×"],
  ["Printing 1,057,069 lines", "463 ms", "2,029 ms", "4.4×"],
  ["Memory after that", "68 MB", "256 MB", "3.8×"],
  ["Memory when idle", "64 MB", "97 MB", "1.5×"],
  ["Launch to text on screen", "202 ms", "292 ms", "1.4×"],
];

export function Benchmark() {
  return <section className="bench" aria-labelledby="benchmark">
    <h2 id="benchmark">29× smaller than Electron</h2>
    <p>The same app, built with both. Electron got its best case: one static page with no framework, and for the terminal, xterm.js with its WebGL renderer.</p>
    <table>
      <thead><tr><th scope="col"><span className="sr">Measure</span></th><th scope="col">TUItron</th><th scope="col">Electron</th><th scope="col"><span className="sr">Difference</span></th></tr></thead>
      <tbody>{rows.map(([name, ours, theirs, times]) => <tr key={name}><th scope="row">{name}</th>
        <td className="best">{ours}</td><td>{theirs}</td><td>{times}</td></tr>)}</tbody>
    </table>
    <p className="fine">Medians of 3 to 9 runs on an M4 Pro with macOS 26.7. Electron 45.8.3, xterm.js 6, TUItron 0.2.0. Memory counts every process. If your app needs web pages, use Electron. If it could be a TUI, it doesn’t need 263 MB. <a href="https://github.com/govijr/TUITron/tree/main/bench">How it was measured</a></p>
  </section>;
}
