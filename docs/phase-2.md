# Phase 2: results

Folders, git, two tabs side by side, folding, Format Document, large files, live output, the session,
the settings window and packages. [progress.md](progress.md) lists each section of the feature list
and what is missing.

## Gate: the alpha installs and starts

`tools/package` builds in a container without a network, and runs all tests there.
`tools/test-package` installs the result in a new container, starts Ord on a headless Weston, opens
a second file, ends it, and removes the package.

| Distribution | Package | Qt | Installs, starts, keeps the tabs, removes |
| --- | --- | --- | --- |
| Arch | 5 MB | of Arch | yes |
| Fedora 45 | 4 MB | of Fedora | yes |
| Ubuntu 26.04 | 28 MB | its own 6.12.1 and ICU 73.2, because Ubuntu has Qt 6.10 | yes |

## Measurements

The laptop of [phase 0](phase-0.md), power-saver, 2026-12-30, headless Weston 16 at scale 2. Both
builds ran in turn, twice, so the numbers of phase 1 differ a little from its own page.

| | Limit | Phase 1 | Phase 2 |
| --- | --- | --- | --- |
| Launch, first frame with text (medians of 20) | 150 ms | 105.5, 102.4 ms | 105.0, 102.1 ms |
| Launch with three tabs of the last session | 150 ms | none | 98 ms |
| Memory (PSS), small C++ file | 100 MB | 55 MB | 58.5 MB |
| Memory (PSS), folder with 20,000 files | 100 MB | none | 54 MB |
| Memory (PSS), text of 100 MB, to edit | none | 143.5 MB | 148 MB |
| Memory (PSS), text of 100 MB, not opened yet | none | none | 49 MB |
| Graphics memory | none | 141 MB | 141 MB |
| Key to frame, small file (median / p95 / slowest) | next frame | 9.8 / 16.8 / 17.4 ms | 9.4 / 16.7 / 18.2 ms |
| Key to frame, text of 100 MB (median / p95 / slowest) | next frame | 9.2 / 16.8 / 17.3 ms | 8.6 / 16.9 / 17.6 ms |
| Work for each scrolled frame (median / p95) | none | 0.8 / 1.0 ms | 0.8 / 1.0 ms |

- No value is worse by more than 10%.
- A key in the command search takes 2 to 4 ms with 20,000 files, and 14 ms with three words that
  all files have. It was 13 to 75 ms before.
- A log of 5.1 GB opens at once. Counting its lines takes 0.2 s and a search 0.5 s.

## Tests

331 tests, also with the address, undefined behavior and thread sanitizers. Ten fuzz tests ran for
60 seconds each without a finding.

## Found and fixed

- A git repository could name a program that ran when Ord read the repository: if a file was closed
  at the wrong moment, or if the name of the filter had a `=`. Tests cover both.
- Changes in a folder went unseen while Ord still set up its watch of the folder.
- The full message of a commit did not always come.

## Not tested

- Everything that needs a real pointer and compositor: dragging tabs, files and folders.
- The packages on real installations with a GPU, on GNOME and KDE. The containers have no GPU.
- The system title bar, and "Show in File Manager" with a real file manager.
- X11.
