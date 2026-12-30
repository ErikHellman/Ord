# Phase 3: results

Previews of Markdown with diagrams, tables, SVG, pictures, calendars, mails and RTF, and the bytes of
all files. There is no web engine, and nothing in a file runs. [progress.md](progress.md) lists each
section of the feature list and what is missing.

## Gate: tests for the behavior of Kiri pass

445 tests, also with the address, undefined behavior and thread sanitizers. Tests cover each preview
that the feature list names. One of them runs a server on this computer, and proves that a page loads
nothing from it before the reader accepts.

| Preview | Reader |
| --- | --- |
| Markdown | md4c, then a page model of Ord. HTML in it has an own small reader without scripts. |
| Diagrams in Markdown | own: flowchart, sequence, state, class, entity, pie and Gantt |
| CSV and TSV | own |
| SVG, pictures | Qt Svg and the picture readers of Qt. The SVG reader gets no path to other files. |
| Calendars, mails, RTF | own |

## Measurements

The laptop of [phase 0](phase-0.md), power-saver, 2026-12-30, headless Weston 16 at scale 2. Both
builds ran in turn.

| | Limit | Phase 2 | Phase 3 |
| --- | --- | --- | --- |
| Launch, first frame with text (medians of 20) | 150 ms | 106.7, 104.8 ms | 108.0, 106.9 ms |
| Memory (PSS), small C++ file | 100 MB | 58.7 MB | 60.0 MB |
| Memory (PSS), text of 100 MB, to edit | none | 147.7 MB | 149.3 MB |
| Graphics memory | none | 141 MB | 141 MB |
| Key to frame, small file (median / p95 / slowest) | next frame | 10.8 / 17.0 / 18.2 ms | 9.4 / 16.7 / 17.5 ms |
| Key to frame, text of 100 MB (median / p95 / slowest) | next frame | 10.3 / 16.8 / 17.9 ms | 9.0 / 16.4 / 17.6 ms |
| Work for each scrolled frame (median / p95) | none | 0.8 / 1.1 ms | 0.8 / 1.1 ms |

No value is worse by more than 10%. With a preview open:

| | Memory (PSS) | Processor time to show it |
| --- | --- | --- |
| Markdown, SVG, calendar, mail, RTF, small table | 51 to 63 MB | at most 80 ms |
| Table with 1,000,000 rows, 36 MB | 167 MB | 0.5 s |
| Markdown of 8 MB, 120,000 blocks | 172 MB | 1.1 s |

The processor time has steps of 10 ms and includes the animation of the switch.

## Packages

They build and pass the tests in a container without a network, and install, start, show an RTF page
and go away again in a new one: Ubuntu 26.04 (29 MB, with its own Qt), Arch (6 MB) and Fedora 45
(5 MB).

## Random input

Nineteen fuzz tests, nine of them new, ran for 90 seconds each on the final readers. They found one
crash before: a row of a table that begins in an open cell. A test covers it.

## Found and fixed

- In the light look, pages had the colors of the dark one, and nobody could read them.
- Black text on a color that the author chose became light in the dark look.
- A Markdown text of 8 MB needed 685 MB for its colors. Above 1.5 MB it has none now.

## Known gaps

- **Markdown:** style sheets in HTML are ignored, `<details>` is always open, and footnotes and
  formulas show as text. An animated picture from the internet does not move.
- **Diagrams:** other kinds, such as mind maps and git graphs, show as code with a message. Colors
  that a diagram sets are ignored.
- **Mails:** style sheets are ignored, and layouts with columns become one column.
- **RTF:** no pictures in WMF and EMF, no headers, footers and footnotes.
- **Pictures:** WebP, AVIF and HEIC need a package of the distribution. The Ubuntu package cannot
  show them.

## Not tested

- Everything that needs a real pointer and compositor, such as a pinch on a diagram.
- A narrow window that becomes wider for a preview beside the text.
- Pictures from the real internet over HTTPS. The tests use a server on this computer.
- What a screen reader says about pages and tables. That is phase 5.
- X11, and GNOME and KDE on real computers.
