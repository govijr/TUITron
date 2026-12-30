import { useEffect, useRef } from "react";
import { Benchmark } from "./benchmark.jsx";
import { Features } from "./features.jsx";

// Plays while it's on the screen, and waits to be asked where less motion is wanted.
function Race() {
  const video = useRef(null);
  useEffect(() => {
    if (matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    const seen = new IntersectionObserver(([entry]) => entry.isIntersecting ? video.current?.play().catch(() => {}) : video.current?.pause(), { threshold: .4 });
    seen.observe(video.current);
    return () => seen.disconnect();
  }, []);
  return <figure className="race"><video ref={video} src="./race.mp4" poster="./race.jpg" width="1920" height="1080" muted loop playsInline controls preload="none"
    aria-label="Electron and TUItron side by side: TUItron's app is 29 times smaller, prints a million lines 4.4 times faster and uses 3.8 times less memory."/></figure>;
}

// Top of the docs, under the hero: what it is, the race, what it does and the numbers.
export function Intro() {
  return <div className="intro">
    <p>TUItron turns terminal programs into desktop apps. Your program draws text, <b>libghostty</b> runs the terminal, and people get an app with a window, an icon and an installer. The magazine app below is <b>9 MB</b>. The same one in Electron is <b>263 MB</b>.</p>
    <Race/>
    <Features/>
    <Benchmark/>
  </div>;
}
