# Progress

What Ord can do, next to the [feature list of Kiri](https://github.com/ErikHellman/kiri/blob/79e4a6a/docs/FEATURES.md).
"Done" means that the behavior is there and tests cover it. "Partly" lists what is missing.

| Section of Kiri | State | What is there, what is missing |
| --- | --- | --- |
| Launch | done | All tabs, windows and unsaved text come back after quitting, a crash or the end of the desktop session. Three choices for "Reopen at launch". `ord` alone opens a new window if Ord runs already. The hint names no command to install, because the package brings it. |
| Files, encodings and saving | done | A large question names Open Read-Only first. Drops of files come through a real compositor and are not tested. |
| Tabs and windows | done | Dragging with a real compositor is not tested. The desktop decides what a double-click on the title bar does. |
| Side by side | done | Dragging tabs and files with a real compositor is not tested. |
| Folder sidebar | done | `ord.desktop` offers Ord for folders, and the default file manager stays. Dragging folders with a real compositor is not tested. |
| Files on a host (SSH) | done | Through the `ssh` of the system. Passwords can go to the Secret Service (GNOME Keyring, KWallet). Password sign-in and sudo are tested with stand-ins. SFTP gives times in whole seconds, so Ord does not see a change of the same size within one second. Save As does not reach a host. |
| Editing | partly | Format Document follows Prettier for JSON, YAML, TOML and XML. Missing: long plain texts in YAML are not wrapped again as Prettier does, and the keys and quotes of JSON5 stay as they are. |
| Folding | done | |
| Syntax highlighting | done | 23 languages with tree-sitter, a simple lexer for the others and for texts above 10 MB. |
| Find and replace | done | Regular expressions are those of PCRE2, not ICU. There is no search text that all programs share on Linux. |
| Command palette, language picker, Go to Line | done | Commands, tabs, files of the folder, recent files, themes, languages, lines, articles of the help. `>` finds only commands, `?` only articles. |
| Help | done | A window (Shift+F1) with 30 articles, 15 pictures, a search that accepts typing mistakes and keys, and buttons that run the commands. The articles show the keys that the user has. There is no feedback form yet. |
| Git blame, changes, branch | done | No program that a repository names runs, also no filter. The short form of the branch in a narrow window is not tested. |
| Markdown preview | done | A page of its own, without a web engine. Diagrams: flowchart, sequence, state, class, entity, pie and Gantt. The other kinds of Mermaid show as code with a message, and the colors that a diagram sets are ignored. HTML in Markdown shows without its style sheets, and `<details>` is always open. Footnotes and formulas show as text. |
| CSV files as a table | done | A screen reader reads the cells with the names of their columns. |
| Calendars, mails and RTF | partly | All that Kiri lists. Missing in mails: `<style>` sheets are ignored and layouts with columns become one column. Missing in RTF: pictures in WMF and EMF, headers, footers and footnotes. A table in a table loses its lines. |
| Hex view | done | For all files, also for those that nothing else can show. |
| Programs and libraries | partly | ELF, PE and Mach-O with symbols, filter, sort, and bytes in hex. Missing: names of Swift stay as they are, and `.pdb` files are not read. |
| Large files and live logs | done | Tried with 5.1 GB. Binary files and UTF-16 show as text in the viewer. |
| Pictures and archives, videos and sounds | partly | WebP, AVIF and HEIC need a package of the distribution, and the Ubuntu package cannot show them. MIDI needs FluidSynth and a sound font. Nobody has listened to the sound yet. |
| Fonts and certificates | done | |
| Office and iWork documents | partly | Word, Excel, PowerPoint and OpenDocument through LibreOffice, whose layout can differ. iWork documents have accepted gaps, and those that are folders do not open. |
| PDFs | done | Pages, zoom, find, copy, links and passwords. Annotations: highlight, underline, strikethrough, notes with replies, text boxes and a pen, with undo and recovery. Signed and encrypted files take them only in a copy, or not at all, and Ord says why. Annotate a Copy is tested without its dialog. |
| Zoom | done | Pinches need a real touchpad and are not tested. |
| Status bar | done | |
| Themes and animations | partly | Six themes, light, dark and high contrast, typing animations, levels of motion. Translucent windows where the desktop can blur what is behind them. The icon does not follow the theme. |
| Settings | partly | General, Shortcuts and Default app, with the preview width and pictures from elsewhere. A key that another command has moves to the new command after a question. The setting for the title bar applies to windows that open later. |
| Updates, feedback and privacy | partly | Crash reports, freezes and usage counts for Vaka, each with a switch, and a notice before the first one goes out. Only the packages of the project have the key, so other builds cannot send anything. `docs/privacy.md` lists all of it. Packages bring the updates. Missing: the feedback form, and names of functions in the crash reports until the debug files are uploaded. |

## Differences on purpose

- Ctrl takes the place of ⌘. `ord` alone opens a new window if Ord runs already.
- The middle mouse button pastes the selected text, as in other Linux programs.
- The window has its own title bar on Wayland. The settings have a switch for the bar of the system.
