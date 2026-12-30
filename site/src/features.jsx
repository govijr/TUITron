import { Inline } from "./content.jsx";

// Name, description and the section with more.
const features = [
  ["Any TUI, any language", "Point it at a command in Python, Go, Rust, Node or C++. You get a real app with its own window, icon and Dock entry.", "quickstart"],
  ["In the menu bar", "One line turns a TUI into a dropdown under an icon, with a global shortcut. On Windows it lives in the tray.", "menubar"],
  ["Native features", "Menus, file dialogs, a settings window, badges and notifications, from a few lines in your own language.", "native"],
  ["Open to agents", "Switch it on and AI agents can read the screen and press keys through MCP, once the user says yes.", "agents"],
  ["Ship in one command", "`tuitron package` makes a signed `.dmg`, an AppImage or a Windows installer, with everything inside.", "packaging"],
  ["Updates built in", "Apps download new versions in the background, check their signature and restart into them.", "updates"],
  ["Real pixels", "Or build with the C++ library: proportional type, charts, images and animation, in a terminal or a window.", "library"],
  ["Still a terminal app", "The same program keeps running in Ghostty, kitty or over SSH. Nothing about it has to change.", "overview"],
];

export function Features() {
  return <section className="features" aria-labelledby="features">
    <h2 id="features">What it does</h2>
    <ul>{features.map(([name, text, page]) => <li key={name}>
      <h3><a href={`#${page}`}>{name}</a></h3><p><Inline text={text}/></p></li>)}</ul>
  </section>;
}
