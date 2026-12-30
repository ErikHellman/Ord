# Progress

What Ord can do, next to the [feature list of Kiri](https://github.com/ErikHellman/kiri/blob/79e4a6a/docs/FEATURES.md).
"Done" means that the behavior is there and tests cover it. "Partly" lists what is missing.

| Section of Kiri | State | What is there, what is missing |
| --- | --- | --- |
| Launch | partly | Start hint with recent files, unsaved text after a crash. Missing: Reopen at launch and "Open a folder" (phase 2). |
| Files, encodings and saving | partly | All encodings and line endings, safe save, recovery copies, files that change on the disk, places in 500 files, drops of files and text, a menu on the right button. Missing: quitting without a question (phase 2). |
| Tabs and windows | partly | Tabs, own windows, moving and merging, list of all tabs, full screen (F11). Missing: the menu of a tab (phase 2). Dragging with a real compositor is not tested. |
| Side by side | phase 2 | |
| Folder sidebar | phase 2 | |
| Files on a host (SSH) | phase 4 | |
| Editing | partly | Indentation, .editorconfig, comments, lists and links in Markdown, several carets. Missing: Format Document (phase 2). |
| Folding | phase 2 | |
| Syntax highlighting | done | 23 languages with tree-sitter, a simple lexer for the others and for texts above 10 MB. |
| Find and replace | done | Regular expressions are those of PCRE2, not ICU. There is no search text that all programs share on Linux. |
| Command palette, language picker, Go to Line | partly | Commands, tabs, recent files, themes, languages, lines. Missing: files of the folder (phase 2) and articles of the help (phase 5). |
| Help | phase 5 | The list of all keys (F1) is there. |
| Git blame, changes, branch | phase 2 | |
| Markdown preview | phase 3 | |
| CSV files as a table | phase 3 | |
| Calendars, mails and RTF | phase 3 | |
| Hex view | phase 3 | |
| Programs and libraries | phase 4 | |
| Large files and live logs | phase 2 | Until then, a large file loads as a whole. |
| Pictures and archives, videos and sounds | phases 3 and 4 | |
| Fonts and certificates | phase 4 | |
| Office and iWork documents | phase 4 | iWork documents have accepted gaps. |
| PDFs | phases 4 and 5 | |
| Zoom | partly | Text from 60% to 300% with keys, wheel and pinch. The other views come with their phases. |
| Status bar | partly | Language, position, indentation, encoding, line endings, length of the selection. The other views come with their phases. |
| Themes and animations | partly | Six themes, light, dark and high contrast, typing animations, levels of motion. Missing: translucent windows (phase 5). The icon does not follow the theme. |
| Settings | phase 2 | The settings have no window yet. Theme, wrapping, line numbers and zoom change with commands. The others are in `~/.config/ord`. |
| Updates, feedback and privacy | decided | Ord sends nothing to any server. Packages bring the updates. |

## Differences on purpose

- Ctrl takes the place of ⌘. `ord` alone opens a new window if Ord runs already.
- The middle mouse button pastes the selected text, as in other Linux programs.
- The window has its own title bar on Wayland. A setting for the bar of the system comes in phase 2.
