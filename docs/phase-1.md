# Phase 1: results

The editor has all parts that phase 1 names. [progress.md](progress.md) lists each section of the
feature list and what is missing.

## Measurements

Same laptop as in [phase 0](phase-0.md), power profile power-saver, 2026-12-30. Headless Weston 16
at scale 2, both builds in turn. Not measured on the real screen in this phase.

| | Limit | Phase 0 | Phase 1 |
| --- | --- | --- | --- |
| Launch, first frame with text (median of 30) | 150 ms | 94.6 ms | 100.2 ms |
| The same frame on the screen (median of 30) | none | 111.3 ms | 116.9 ms |
| Memory (PSS), small plain text | 100 MB | 35 MB | 44 MB |
| Memory (PSS), small C++ file with syntax colors | 100 MB | 36 MB | 55 MB |
| Memory (PSS), text of 100 MB | none | 134 MB | 143 MB |
| Graphics memory | none | 141 MB | 141 MB |
| Key to frame, small file (median / p95 / slowest) | next frame | 9.0 / 16.7 / 17.1 ms | 9.5 / 17.0 / 17.9 ms |
| Key to frame, text of 100 MB (median / p95 / slowest) | next frame | 9.1 / 16.6 / 17.4 ms | 9.2 / 16.8 / 17.7 ms |
| Work for each scrolled frame (median / p95) | none | 0.5 / 0.7 ms | 0.8 / 1.1 ms |

- Memory grew by more than 10%. It pays for the parser, its tables and tree, more fonts and the
  parts of the window. Returning free memory to the system gives nothing back.
- 21 of 200 keys took a little more than 16.7 ms, in phase 0 it was 9. None took 18 ms or more.
- The fading caret draws about 22 frames per second in an idle window, in phase 0 it was 2. It
  stops after 10 seconds without input, and then the window draws nothing.
- The first parse of a C++ file of 7.3 MB takes 1.9 s and 240 MB in the background.

## Tests

222 tests, all of them also with the address, undefined behavior and thread sanitizers. Six fuzz
tests ran 40 to 45 seconds each, twice, without a finding: `tools/fuzz`.

## Not tested

- File dialogs on a real desktop. The tests use a portal of their own.
- Dragging tabs, files and text with a real pointer and compositor.
- Everything that phase 0 lists: GNOME with a GPU, X11, other GPUs, real input methods.
