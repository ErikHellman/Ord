# Plan: crash reports and usage counts with Vaka

Decided on 2026-12-30, as proposed: on by default with a notice at the first launch, no
key in builds of others, and the feedback form later. `docs/privacy.md` is the page for users, and
`docs/progress.md` says what is done.

## The principles of Kiri, for Ord

They come from Kiri's [privacy page](https://kiri.hellsoft.se/privacy.html) and its documents.

| Kiri | Ord |
| --- | --- |
| Crash reports and usage counts are anonymous, and each has a switch in Settings ▸ Privacy | The same, as a new part "Privacy" of the settings |
| Both are on until the user turns them off. Turning one off works at once and deletes what still waits | The same |
| Crash reports have addresses and the names of libraries, no memory | The same (see below) |
| Never file names, paths, host names or text | The same. A test proves it for each event (see step 2) |
| One exception: what the user types in the search of the help, unless it looks personal | The same, with the same filter: addresses, paths, long numbers and keys are dropped |
| Nothing about files on hosts | The same |
| Goes over HTTPS to `vaka.hellman.cloud`, a domain of Hellman Software | The same |
| Test launches send nothing. Development, debug and release builds are separate environments | The same. Only the packages count as `production` |
| A public page lists all that is collected, and changes together with the code | `docs/privacy.md`, which the help shows too. A test compares its table with the events in the code |
| A feedback form, with a screenshot only if the user wants it, and one question on the third day | Later, as a step of its own |

## Crash reports: addresses, never memory

Vaka has no kit for C++, but it takes JSON over HTTP, and it takes minidumps of Crashpad and Breakpad.
**A minidump contains the stack of each thread, and that can hold text of the user's file.** This would
break the most important rule. So Ord sends only:

- the signal, such as "segmentation fault", but not the address that it was about, because a broken pointer
  can consist of letters of the text
- the addresses of the calls of the thread that crashed
- for each library of the stack: its name without the folder, its build id and where it was loaded
- the version of Ord and Qt, the distribution, the desktop, and Wayland or X11

Vaka turns addresses into names with the debug files of the same build, which it finds by the build id.

How it works: at a crash, a small handler writes these numbers to a file, with
calls that are safe at that moment, and then lets the system handle the crash as usual. Nothing is sent
then. **The next launch** sends the file, after the first frame, if the switch is on. If it is off, Ord
does not write the file. A freeze of two seconds or more is reported in the same way, as in Kiri: a
thread sees that the window does not answer, and takes the addresses of the main thread.

One difference from Kiri: a path such as `/home/name/bin/ord` would contain the name of the user, so
Ord cuts the folders from all names.

## Usage counts

The names are those of Kiri, so that both can be compared. The whole list is in `docs/privacy.md` and in
`src/core/usage.cpp`, and a test compares the two. The properties are only words from fixed lists, such as
the language and a class of size, never a free text except the help search. `launch` also gets the desktop,
the session type and the package. Each run is a session with a start and an end. Files, folders and hosts
over SSH are not counted.

A random number, made at the first launch, tells installations apart and nothing about the person. It
can be replaced in the settings. The privacy page of Kiri says that the server keeps only a scrambled
version of this number and does not store the address of the computer. The page for Ord says the same.

## Cost

Launch must not change. Nothing of this runs before the first frame, except setting the crash handler
(less than 0.1 ms). `QtNetwork` is linked already and starts only with the first batch, some seconds
after the launch. Batches go at most once a minute and at quit wait no longer than 300 ms. Without a
network they wait in a file of at most 1 MB. Limits: the first frame within 1 ms of today, and less than
3 MB more memory after the first batch. A regression above that is a fault.

## Steps

| | Step | Done when |
| --- | --- | --- |
| 1 | A core part without Qt that builds events and batches, and one that keeps the queue | Tests compare the JSON with the contract of Vaka |
| 2 | A closed list of events and properties in one file. Code cannot send anything that is not there | A test opens files with secret names, texts and hosts, does everything that counts, and finds none of these words in what would be sent |
| 3 | The sender, tested against a small server on this computer | It backs off, stops at errors, and sends nothing when the switches are off |
| 4 | The crash handler and the freeze watcher | Tests crash a real Ord on purpose, in normal and nested ways, and read the file |
| 5 | Settings ▸ Privacy, the notice at the first launch, `docs/privacy.md` | Looked at in light and dark, and read by Orca |
| 6 | Keys and debug files: the packages get the key while they build, and `tools/package` uploads the debug files after a question | A test crash of each package shows names and lines in Vaka |
| 7 | Measure, and look at a first real report together | The limits above hold |

Steps 1 to 5 need no account and send nothing out of this computer. Step 6 is the first that touches Vaka.

A build from the source has no key and cannot send anything. So a distribution or a person who builds
Ord gets a program without this part, and only our own packages have it.

## The contract with the server

From `docs/ingest.md` of Vaka. A batch is JSON to `/ingest/v1/batch`, with the key in `X-Vaka-Key`.

- Crashes: the place of the crash is the first frame, and each library has its GNU build ID as `code_id`.
- Freezes: the type `AppHang`, with the tag `mechanism` = `hang`.
- A crash in the last run also ends its session, with the same `session_id` and the status `crashed`. A freeze
  that never ended gives `abnormal`.
- Answers: 400 drops the batch, 401 stops until the next launch, 413 halves it, and 429, 503 or no answer
  try again after one to five minutes.
- The server stores only a hash of the random number.

## Rules that the code keeps

- Nothing is sent before the notice was on the screen for 30 seconds, or the user closed it.
- Turning a switch off deletes the waiting data of that kind. Without crash reports there is no handler, and
  the files of earlier crashes go, too.
- Only one Ord at a time owns `~/.local/state/ord/vaka`. The report of an Ord that still runs stays.
- A build without `ORD_VAKA_KEY` or `ORD_VAKA_ENDPOINT` does not contain the sender. A test checks it.
- The key is not in the repository. The packages of the project get it while they build.
- Ord starts the small program `ord-send` for each batch. Encryption takes about 6 MB that a program does
  not get back, and this way Ord does not have them. A build without a key does not have `ord-send` either.
