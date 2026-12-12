# mag

mag reads Markdown set as magazine pages: a headline in a display face with its lines
balanced, a drop cap, columns justified on one baseline grid, pull quotes across the gutter that both columns wrap
around, pictures with captions, and a glowing circle you drag through the text with the mouse. With no file it shows an
essay about why this is possible in a terminal.

It follows [pretext](https://github.com/chenglou/pretext): every word is measured once, and laying the pages out again
is only arithmetic over those widths. All the pages take well under a millisecond, so they follow the window, the
settings and the circle on every frame.

```
./build/bin/mag                                    # the essay
./build/bin/mag notes.md                           # a file, or - for standard input
./build/bin/mag --shot page.png --size 160x48 --orb  # a picture, without a terminal
ctest --test-dir build -R mag --output-on-failure           # line breaking, Markdown, and what lands on each page
```

| Keys | |
|---|---|
| ← →, space, Page Up and Down, the wheel, a click on either half | turn pages |
| `j` | justify with Knuth and Plass, greedily as browsers do, or not at all |
| `g` | tint each space by how far it stretches, to compare those three |
| `c`; `o`; `+` `-` | columns; the circle; the size |
| `q` | quit |

The Markdown: a short line before the `#` title is the kicker, a `##` right after the title is the deck, and a
paragraph starting `By ` is the byline. In the body, `##` is a heading, `>` a pull quote, `![caption](picture.jpg)` a
picture and `---` a break. Straight quotes become curly, and `--` a dash.

- **Type:** Iowan Old Style for the text, Didot for display and Avenir Next for labels, all with macOS.
  `--serif`, `--display` and `--sans` change them. `--light` sets it on paper.
- Lines break at spaces, and after hyphens and dashes. There is no hyphenation dictionary, so very narrow columns
  stretch more than a book's would.
- Text runs down both sides of the circle, and of a pull quote in one wide column: each line is set on the left, then
  goes on across the gap. A side narrower than seven ems is left empty. Pull quotes move out of the circle's way.
