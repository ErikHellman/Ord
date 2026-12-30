# Phase 5: results

Annotations in PDFs, a screen reader, input methods, reduced motion, high contrast, translucent
windows and help. [progress.md](progress.md) lists each section of the feature list and what is
missing.

## Gate: the desktop checklist and the test with Orca

| Item | Result | How it was tried |
| --- | --- | --- |
| Orca reads the editor, tabs, sidebar, palette, find, settings | yes | Orca itself, in a hidden screen, without sound |
| Orca reads tables, hex, archives, pages of Markdown and PDFs | yes | the same |
| Orca reads the annotation bar, notes, text boxes and the help | yes | the same |
| Input methods show their text at the caret | yes | a small input method in a hidden KWin |
| Reduced motion and high contrast of the desktop | yes | a stand-in for the settings portal |
| Translucent windows with blur, light and dark | yes | a hidden KWin 6.8 |
| Title bar, shadow, light and dark, tiling | yes | hidden Weston and KWin |
| Translucent windows in Hyprland, the desktop of this computer | not tried | |
| GNOME | not tried | GNOME offers no blur, so windows stay opaque there |

## What is new

- **PDFs:** highlight, underline, strikethrough, notes with replies, text boxes and a pen, with undo
  and recovery after a crash. Ord adds its changes to the end of the file and leaves the rest of it
  as it was. Signed files take annotations only in a copy, and encrypted ones take none.
- **Help:** 30 articles with a search, in a window of their own (Shift+F1) and in the palette (`?`).
- **Translucent windows:** a setting, on where the desktop can blur what is behind a window. The
  colors keep their contrast over any background.
- **Screen readers:** the editor and all views have names, roles, text and messages.

## Measurements

The laptop of [phase 0](phase-0.md), power-saver, 2026-12-30, headless Weston at scale 2. Both
builds ran in turn, twice.

| | Limit | Phase 4 | Phase 5 |
| --- | --- | --- | --- |
| Launch, first frame with text (medians of 20) | 150 ms | 109.5, 109.6 ms | 108.8, 109.9 ms |
| Memory (PSS), small C++ file | 100 MB | 61.0, 60.9 MB | 62.6, 62.5 MB |
| Memory (PSS), text of 100 MB, to edit | none | 150.8, 151.0 MB | 152.2, 152.5 MB |
| Graphics memory | none | 141 MB | 141 MB |
| Key to frame, small file (median) | next frame | 10.6, 9.2 ms | 9.5, 10.0 ms |
| Key to frame, small file (slowest) | next frame | 17.9, 18.2 ms | 18.5, 18.3 ms |
| Key to frame, text of 100 MB (median) | next frame | 9.2, 9.0 ms | 9.6, 9.5 ms |
| Work for each scrolled frame (median) | none | 0.8, 0.8 ms | 0.9, 0.9 ms |

No value is worse by more than 10%. A frame takes 16.7 ms. In 10 to 20 of 200 keys the frame came up
to 1.8 ms later than that, in both builds, and never as late as 20 ms. What the blur of a translucent
window costs the desktop is not measured, because Weston has none.

## Packages

They build and pass their tests in containers without a network, and install, start, open a PDF and an
archive, and go away again in new ones: Ubuntu 26.04 (43 MB, with its own Qt), Arch (12 MB) and
Fedora 45 (10 MB). Tests with LibreOffice and a keyring do not run in the containers, and those for
closed files and sudo not on Ubuntu, which builds as root.

## Random input

Twenty-six fuzz tests, one of them new for annotations, ran for 60 seconds each on the final readers
without a crash.

## Found and fixed

- Ctrl+A, Ctrl+C and Ctrl+Z did nothing in PDFs and in the view of bytes.
- A page that replaced another one could keep parts of the page before.
- New annotations in a PDF got their first recovery copy after 30 seconds. Now it takes 5 seconds, as
  for text, below 50 MB.
- KWin counts the area to blur from the frame of the window and not from its surface, so the blur was
  32 pixels off. Ord moves the area there. If KWin changes this, the correction has to go.
- The annotation bar could hang the program when its tools wrapped into two rows. That was new in
  this phase and never in a release. The tests now step through the bar and the help in the whole
  program.
- A closed PDF left its drawn pages in the memory, also in the graphics memory, since PDFs came in.
  The last run of the address sanitizer found it, because the new tests close a PDF in the whole
  program. The view now owns them.

## Known gaps

- **Save as root:** Ord cannot save a local file as root. The help explains `sudoedit` with Ord.
- **PDFs without a pointer:** the keyboard can select all text of a PDF but not a part of it, and
  a new note, text box or drawing needs a pointer. Annotations that exist can be selected, moved,
  opened and deleted with keys.
- **Orca:** says the names of some groups twice, and the text size setting as "100 20 percent". It
  says nothing after an undo.
- **Help:** no feedback form, because Ord sends nothing to any server.
- The icon does not follow the theme.

## Not tested

- Annotate a Copy with its real dialog.
- The voice of Orca. The test reads the words that Orca sends to it.
- Real touchpads, X11 apart from the Orca test, and GNOME and KDE on real computers.
