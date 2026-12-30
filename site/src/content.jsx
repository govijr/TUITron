import { Fragment } from "react";
import { CopyButton } from "./copy.jsx";

export const slug = s => s.toLowerCase().replace(/[^a-z0-9]+/g, "-");
// Every page is a section of one document, so heading IDs are scoped by page.
export const sectionId = (page, name) => `${page}-${slug(name)}`;

export function Inline({ text }) {
  return text.split(/(`[^`]+`|\*\*[^*]+\*\*|\[[^\]]+\]\([^)\s]+\))/g).map((part, i) => {
    if (part.startsWith("`") && part.endsWith("`")) return <code key={i}>{part.slice(1,-1)}</code>;
    if (part.startsWith("**") && part.endsWith("**")) return <b key={i}>{part.slice(2,-2)}</b>;
    const link = part.match(/^\[([^\]]+)\]\(([^)\s]+)\)$/);
    return link ? <a key={i} href={link[2].startsWith("https:") ? link[2] : "#"+link[2]}>{link[1]}</a> : <Fragment key={i}>{part}</Fragment>;
  });
}

function Highlight({ source }) {
  return source.split(/("[^"\n]*"|\b(?:import|from|await|new|const|try|finally|return|if|export|tuitron|cmake|brew|claude|int|using|namespace|def|for|in|True|true|false)\b)/g)
    .map((part,i) => i%2 ? <span key={i} className={part.startsWith('"') ? "str" : "key"}>{part}</span> : part);
}

function Listing({ lang, source }) {
  return <div className="listing"><div>{lang}<CopyButton source={source} label="Copy code"/></div><pre><code><Highlight source={source}/></code></pre></div>;
}

// The first row is the headings.
function Table({ rows: [head, ...rows] }) {
  return <div className="table"><table><thead><tr>{head.map(h => <th key={h} scope="col">{h}</th>)}</tr></thead>
    <tbody>{rows.map(row => <tr key={row[0]}>{row.map((cell, i) => <td key={i}><Inline text={cell}/></td>)}</tr>)}</tbody></table></div>;
}

export function Block({ block }) {
  if (typeof block === "string") return <p><Inline text={block}/></p>;
  const [lang, source] = block;
  if (lang === "Table") return <Table rows={source}/>;
  if (lang === "Image") return <figure><img src={source.src} alt={source.alt} width={source.w} height={source.h} loading="lazy"/><figcaption>{source.text}</figcaption></figure>;
  if (lang === "Note") return <aside className="note"><Inline text={source}/></aside>;
  return <Listing lang={lang} source={source}/>;
}
