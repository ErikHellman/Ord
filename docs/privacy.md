<!-- SPDX-FileCopyrightText: 2026 The Ord authors
SPDX-License-Identifier: Apache-2.0
section: Ord itself
words: privacy telemetry analytics tracking internet crash report freeze usage anonymous data
run: settings
-->

# What Ord sends

Ord never sends your files, their names or anything you type in them. To make Ord better, its packages can send two things: reports when it crashes or freezes, and counts of which features are used, with what you search for in this help. Both are anonymous, and each has a switch.

Only the packages that the project itself makes can send anything. Another build of Ord, such as one that you or your distribution made from the source, has no key and not even the code for it. **Settings ▸ Privacy** says which one you have.

Both are on until you turn them off. A notice says so the first time, and nothing is sent before you had time to read it.

## Turn it off

Open {settings} and find **Privacy**. Turn off **Crash reports**, **Usage counts** or both. It works at once: Ord stops sending that kind of data, and deletes what still waits to be sent. Without crash reports, Ord does not write a report when it crashes.

The same switches are in `~/.config/ord/ord.conf`. Write them before the first start of Ord, and it never sends anything:

```
[General]
crash-reports=false
usage-counts=false
```

## What anonymous means here

- Ord makes a random number the first time it starts, so that the server can tell two installations apart. It has nothing to do with you, your account or your computer. The server stores only a scrambled version of it. **New Number** in the settings makes another one.
- Ord never asks for a name, an address or an account.
- The server does not store the internet address of your computer.
- Nothing has the name of a file, a folder or a host, a path, or any text of a document.
- The one text is what you search for in this help. Ord leaves it out if it looks like an address, a path, a file, a long number or a key.

## Crash reports

When Ord crashes, it writes a small file and sends it the next time it starts. When Ord does not answer for two seconds or more, it reports that, too. A report has:

- What happened, such as "Segmentation fault", or how long Ord did not answer.
- Where: the memory addresses of the calls in Ord and in the libraries it uses, with the file names of those libraries and the numbers of their builds. No folders, and nothing of what was in the memory.
- The version of Ord and of Qt, the name and version of your distribution, your desktop, and whether it uses Wayland or X11.
- When it happened, a random number for this run of Ord, and the random number from above.

## Usage counts

Each event also has the time, the version of Ord, the name and version of your distribution, and the two random numbers. This list is complete. A test compares it with the program.

| Event | When | What it says |
| --- | --- | --- |
| `launch` | Ord starts | `color_theme`, `appearance` (light, dark or like the system), `motion`, `wrap_lines`, `typing_animations`, `custom_font` (only whether there is one), `text_scale`, `desktop` (such as GNOME), `session` (Wayland or X11), `package` (such as Fedora) |
| `file_open` | A file opens | `language` (such as Python), `size` (a range such as 10 to 100 KB) |
| `viewer_open` | A picture, video, sound, PDF, archive, Office document, program, MIDI file, font or certificate opens | `kind` (which of these), `format` (such as PNG) |
| `folder_open` | A folder opens | Only that it happened |
| `markdown_preview` | The preview of a Markdown file opens | `beside` (whether it is beside the text) |
| `svg_preview` | The preview of an SVG drawing opens | `beside` |
| `table_preview` | A CSV file shows as a table | `beside` |
| `calendar_preview` | The preview of a calendar opens | `beside` |
| `mail_preview` | The preview of a mail opens | `beside` |
| `rtf_preview` | The preview of a rich text opens | `beside` |
| `markdown_mermaid` | A preview shows a Mermaid diagram | Only that it happened |
| `palette_open` | The command palette opens | `kind` (the palette, Go to Line or the languages) |
| `find_open` | Find opens | `replace` (whether it is Find and Replace) |
| `sidebar_find_open` | Find opens in the sidebar | Only that it happened |
| `split_open` | Two things show side by side | `kind` (two tabs, or a file and its preview), `source` (how, such as from the sidebar) |
| `git_blame` | Git blame turns on or off | `on` |
| `git_change_revert` | A change goes back to the last commit | `kind` (added, changed or deleted lines) |
| `pdf_annotate` | You add something to a PDF | `tool` (such as highlight) |
| `help_search` | A search in this help ends | `query` (what you typed, at most 100 characters), `results` (how many articles are a good match), `place` (this window or the palette), `article` (the one you opened), `position` (its place in the list) |
| `help_command` | You press the button of an article | `command` (which one), `ran` (whether it could run) |
| `shortcut_record` | You start to change a keyboard shortcut | `command` (which one, not the keys) |
| `shortcut_change` | A keyboard shortcut changes | `kind` (set, removed or reset), `command` (which one, not the keys) |
| `screen_view` | The settings, the list of shortcuts or this help opens | `screen` (which of them) |

A run of Ord also says when it starts and ends, and whether it crashed.

Files, folders and hosts that you open over SSH are not counted.

## Where it goes

Everything goes over an encrypted connection to `vaka.hellman.cloud`. Vaka is a service for crash reports and counts, made and run by Hellman Software AB. It is used only to find faults and to decide what to improve. It is never sold, never shared with others and never used for advertising.

What still waits is in `~/.local/state/ord/vaka` on your computer, at most 1 MB.

## What else uses the network

Only what you ask for: files on a host, and pictures from elsewhere in a preview after you allow them. A server can see that you opened the file when such a picture loads. New versions of Ord come with the packages of your distribution.
