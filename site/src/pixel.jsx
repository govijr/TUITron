// Pixel art: the palette, the TUITRON wordmark and the prompt that is its logo.

export const palette = {
  navy: "#1d1e33", yellow: "#ffcb1f", red: "#ff4127",
  blue: "#3f66ff", pink: "#ff8fb6", cream: "#f6f0e4"
};

// TUITRON, seven blocks tall with stems two wide and one block between letters.
const mark = [
  "######.##.##.#####.######.####...###..##..##",
  "..##...##.##...#.....##...##.##.##.##.###.##",
  "..##...##.##...#.....##...##.##.##.##.###.##",
  "..##...##.##...#.....##...####..##.##.######",
  "..##...##.##...#.....##...##.##.##.##.##.###",
  "..##...##.##...#.....##...##.##.##.##.##.###",
  "..##....###..#####...##...##.##..###..##..##",
];

function cells(draw) {
  return mark.flatMap((row, y) => [...row].flatMap((c, x) => c === "#" ? [draw(x, y)] : []));
}

export function PixelMark({ color = palette.cream, className = "", label = "TUITRON" }) {
  return <svg className={`pixel-mark ${className}`} viewBox={`0 0 ${mark[0].length} ${mark.length}`} role="img" aria-label={label} shapeRendering="crispEdges">
    <path fill={color} d={cells((x, y) => `M${x} ${y}h1v1h-1z`).join("")}/>
  </svg>;
}

// Logo: a shell prompt, its chevron in four bands of the palette, 10 by 8 blocks.
// public/logo.svg is the same drawing, centred on a square for the favicon.
const prompt = [
  [palette.yellow, "M0 0h2v1h1v1h-2v-1h-1z"],
  [palette.red, "M2 2h2v1h1v1h-2v-1h-1z"],
  [palette.blue, "M3 4h2v1h-1v1h-2v-1h1z"],
  [palette.pink, "M1 6h2v1h-1v1h-2v-1h1z"],
  [palette.yellow, "M5 6h5v2h-5z"],
];

export function LogoPrompt() {
  return <svg className="prompt" viewBox="0 0 10 8" aria-hidden="true" shapeRendering="crispEdges">
    {prompt.map(([fill, d]) => <path key={d} fill={fill} d={d}/>)}
  </svg>;
}
