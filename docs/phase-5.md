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

MEASUREMENTS

## Packages

PACKAGES

## Random input

FUZZ

## Found and fixed

- Ctrl+A, Ctrl+C and Ctrl+Z did nothing in PDFs and in the view of bytes.
- A page that replaced another one could keep parts of the page before.
- New annotations in a PDF got their first recovery copy after 30 seconds. Now it takes 5 seconds, as
  for text, below 50 MB.
- KWin counts the area to blur from the frame of the window and not from its surface, so the blur was
  32 pixels off. Ord moves the area there. If KWin changes this, the correction has to go.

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
