# Phase 4: results

Files on other computers through ssh, and views for PDFs, office documents, videos, sounds, MIDI,
archives, programs, fonts and certificates. [progress.md](progress.md) lists each section of the
feature list and what is missing.

## Gate: the features match Kiri, except PDF annotations and iWork

560 tests, also with the address, undefined behavior and thread sanitizers. The gate holds with the
gaps below.

| View | Reader | Loads |
| --- | --- | --- |
| Files on a host | the `ssh` of the system, with an SFTP client of Ord | with the first host |
| PDFs | PDFium | with the first PDF |
| Word, Excel, PowerPoint, OpenDocument | LibreOffice in a program of its own without network, then the PDF view | with each document |
| Videos and sounds | Qt Multimedia with FFmpeg | with the first one |
| MIDI | FluidSynth with a sound font of the system | with the first one |
| Archives | libarchive. Nothing is unpacked. | with the first one |
| Programs and libraries, certificates | own, and Qt for certificates | |
| Fonts | FreeType and HarfBuzz | |

The tests for ssh start an own `sshd` on this computer, as the normal user and with keys that live
only as long as the test. No test connects to another computer.

## Measurements

The laptop of [phase 0](phase-0.md), power-saver, 2026-12-30, headless Weston at scale 2. Both
builds ran in turn, twice.

| | Limit | Phase 3 | Phase 4 |
| --- | --- | --- | --- |
| Launch, first frame with text (medians of 20) | 150 ms | 104.8, 104.9 ms | 106.2, 107.0 ms |
| Memory (PSS), small C++ file | 100 MB | 60.0 MB | 61.0 MB |
| Memory (PSS), text of 100 MB, to edit | none | 149.0, 148.8 MB | 151.2, 150.9 MB |
| Graphics memory | none | 141 MB | 141 MB |
| Key to frame, small file (median) | next frame | 9.8, 9.7 ms | 9.7, 10.1 ms |
| Key to frame, small file (slowest) | next frame | 17.5, 17.7 ms | 17.2, 17.4 ms |
| Key to frame, text of 100 MB (median) | next frame | 8.9, 8.8 ms | 8.3, 8.2 ms |
| Work for each scrolled frame (median) | none | 0.8, 0.9 ms | 0.9, 0.8 ms |

No value is worse by more than 10%. Six seconds after the launch with one file, Ord alone used:

| File | Memory (PSS) |
| --- | --- |
| C++ text, for comparison | 68 MB |
| Certificate, archive, PDF, document of Word, program, font | 58 to 67 MB |
| MP3 | 80 MB |
| Video, 1280 × 720 | 117 MB |

LibreOffice is a process of its own and not in these numbers.

## Packages

They build and pass their tests in containers without a network, and install, start, open a PDF and an
archive, and go away again in new ones: Ubuntu 26.04 (42 MB, with its own Qt and an FFmpeg under the
LGPL), Arch (10 MB) and Fedora 45 (9 MB). The Ubuntu package also opened a sound. The test containers of the
others have no Qt Multimedia, which is optional there. Tests with LibreOffice and a keyring do not
run in the containers, and those for closed files not on Ubuntu, which builds as root.

## Random input

Twenty-five fuzz tests, six of them new, ran for 90 seconds each on the final readers without a crash.
Crashes that earlier runs had found are fixed, and their inputs pass.

## Found and fixed

- Ord could crash when the Open Remote panel closed while it still connected. The thread sanitizer
  slowed the program enough to show it. A test now does the same each time.
- The panel that finds files had the same flaw with its list of files. No test shows that one.

## Known gaps

- **ssh:** SFTP gives times in whole seconds, so Ord does not see a change of the same size within
  one second. The access lists (ACL) of a file that Ord replaces on a host are not kept. With an old
  OpenSSH and sudo, a file with several names is written directly. Save As does not reach a host:
  type `host:/new/path` instead. After a wrong password, Ord asks again but does not say that it was
  wrong. Relative pictures of a Markdown file on a host do not show.
- **Office:** the layout is that of LibreOffice. A sheet of 50,000 rows takes 13 to 25 seconds.
  iWork documents that are folders do not open.
- **PDFs:** no annotations (phase 5). PDFium runs in the process of the editor, so a fault in it
  would end the editor.
- **Programs:** names of Swift stay as they are, and `.pdb` files are not read.
- **Certificates:** their reader has no fuzz test.
- **MIDI:** needs a sound font, which most systems do not have.

## Not tested

- A real other computer, a real password sign-in and a real `sudo`. Stand-ins take their place.
- KWallet. GNOME Keyring is tested with a keyring that only the test has.
- What videos, sounds and MIDI files sound like. Nobody has listened yet.
- That a macro in a document does not run is tested, but the sample also did not run when macros
  were allowed. So this test alone proves little. Ord also sets the strictest macro level, and
  LibreOffice has no network, which a test proves.
- Pinches, X11, and GNOME and KDE on real computers.
