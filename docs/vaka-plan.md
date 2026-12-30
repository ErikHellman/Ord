# Plan: crash reports and usage counts with Vaka

A plan only. Until it is decided, Ord sends nothing to any server.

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

- the signal, such as "segmentation fault", and for a failed check of our own its place in the code
- the addresses of the calls of the thread that crashed
- for each library of the stack: its name without the folder, its build id and where it was loaded
- the version of Ord and Qt, the distribution, the desktop, Wayland or X11, and the graphics backend

Vaka turns addresses into names with the debug files of the same build, which it finds by the build id.

How it works: at a crash, a small handler writes these numbers to a file that was opened before, with
calls that are safe at that moment, and then lets the system handle the crash as usual. Nothing is sent
then. **The next launch** sends the file, after the first frame, if the switch is on. If it is off, Ord
does not write the file. A freeze of two seconds or more is reported in the same way, as in Kiri: a
thread sees that the window does not answer, and takes the addresses of the main thread.

One difference from Kiri: a path such as `/home/name/bin/ord` would contain the name of the user, so
Ord cuts the folders from all names.

## Usage counts

The names are those of Kiri, so that both can be compared: `launch`, `file_open`, `viewer_open`,
`markdown_preview`, `table_preview`, `svg_preview`, `palette_open`, `find_open`, `split_open`,
`folder_open`, `git_blame`, `pdf_annotate`, `help_search`, `shortcut_record` and `screen_view`. The
properties are only words from fixed lists, such as the language and a class of size, never a free text
except the help search. `launch` also gets the desktop, the session type and the package.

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

## Decisions for Erik

1. **A notice at the first launch?** Kiri has both switches on and says so on its privacy page. The
   same for Ord follows your principles. Suggested in addition: one short notice in the window that says
   it and leads to the switches, with nothing sent before it was shown. People on Linux, and
   distributions, often look closely at this.
2. **No sending from builds of others?** Suggested: yes, as above: only our own packages have the key.
3. **A project "ord-linux" in Vaka?** It has to be created, with a key for writing only. Vaka also needs a
   token for uploading debug files, which stays outside of the repository.
4. **The feedback form** now or later? Suggested: later.
