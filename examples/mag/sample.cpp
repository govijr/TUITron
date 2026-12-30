#include "article.hpp"

namespace mag {

const char* kSample = R"(THE INTERFACE ISSUE
# The Grid Was Never the Point
## For fifty years the terminal has set every letter in the same-sized box. What happens when it doesn't have to?
By the TUItron desk

Every terminal you have ever used is a sheet of graph paper. Each letter gets one square, whether it is a narrow *i* or a wide *m*, and the squares never move. That rule made the machines of the 1970s possible: a character generator could be a few kilobytes of ROM, and a screen could be redrawn by sending it one byte per square. The rule outlived the reason for it by about four decades.

Look closely at a paragraph in a monospaced face and you can see what it costs. The *i* sits alone in a field of white; the *m* is squeezed until its legs touch. Words have holes in them. Lines end wherever the last whole word happened to fit, so the right edge of a column looks like a coastline. We have learned not to notice, the way people who live by a railway stop hearing the trains.

## A page is a different machine

A printed page works by the opposite rule. Each letter takes exactly the room it needs, and the space between words is the only thing allowed to give. A compositor setting a justified column in metal would add or remove thin slivers of lead between words until every line came out the same length, and a good one would go back two or three lines to make a bad one better.

> The space between words is the only thing allowed to give.

In 1981 Donald Knuth and Michael Plass described how a computer could do the same thing, only better. Instead of filling one line at a time, their method looks at every possible place to break a whole paragraph and picks the set of breaks that keeps the spacing most even overall. A line that would have been loose borrows a word from the line above; a tight one passes a word along. It is the algorithm inside TeX, and almost nowhere else, because web browsers still fill lines greedily, one at a time, and hope.

## Measuring without looking

The hard part has never been the arithmetic. It is knowing how wide each word is. A browser finds out by laying out the text and then asking where everything ended up, which is slow enough that interfaces avoid doing it. Cheng Lou's *pretext* library made a simple observation: measure each word once, keep the numbers, and every later layout is just addition. Rewrapping a thousand paragraphs for a new width becomes a loop over a list of floats.

That split---prepare once, lay out as often as you like---is what makes this page possible. The reader you are looking at measured every word of this essay when it started. Since then, every column, every line and every gap between words has been recomputed from those numbers whenever anything changed: the size of your window, the number of columns, the way lines are justified, or the glowing circle you can drag through the text with the mouse.

---

## Pixels, not cells

None of this would matter if the terminal could only show cells. But modern terminals such as kitty, Ghostty and WezTerm accept pictures, and a picture can hold anything. TUItron draws its whole interface as one: real anti-aliased type in a proportional face, at whatever size the design calls for, positioned to the pixel.

> Rewrapping a thousand paragraphs becomes a loop over a list of floats.

So the old constraint simply falls away. A headline can be set in a display face at five times the body size, with its lines balanced so that none is left hanging. The first letter of an article can drop three lines deep, and the lines beside it can make room. A quotation can sit across two columns, and both columns can wrap around it. These are ordinary moves in print. In a terminal they look like a magic trick.

## What it is for

It would be easy to call this a toy. But the terminal is where a great deal of reading now happens: documentation, logs, release notes, long answers from tools that write in paragraphs. Most of it is set as if it were still 1978. Text that is comfortable to read gets read; text that is not gets skimmed.

There is also something clarifying about building it this way. With no browser underneath, there is no layout engine to blame. Every decision is in the open---how wide a space may stretch, when a word may break at a hyphen, how many lines a heading needs below it---and every one of them can be changed and seen at once. Press *j* to compare Knuth and Plass with greedy justification and with a ragged edge, and *g* to see how hard each space is working.

The grid was a solution to a problem we no longer have. The page is still here, waiting to be used.
)";

}  // namespace mag
