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
| Files on a host (SSH) | phase 4 | |
| Editing | partly | Format Document follows Prettier for JSON, YAML, TOML and XML. Missing: long plain texts in YAML are not wrapped again as Prettier does, and the keys and quotes of JSON5 stay as they are. |
| Folding | done | |
| Syntax highlighting | done | 23 languages with tree-sitter, a simple lexer for the others and for texts above 10 MB. |
| Find and replace | done | Regular expressions are those of PCRE2, not ICU. There is no search text that all programs share on Linux. |
| Command palette, language picker, Go to Line | partly | Commands, tabs, files of the folder, recent files, themes, languages, lines, `>` for commands. Missing: articles of the help (phase 5). |
| Help | phase 5 | The list of all keys (F1) is there. |
| Git blame, changes, branch | done | No program that a repository names runs, also no filter. The short form of the branch in a narrow window is not tested. |
| Markdown preview | done | A page of its own, without a web engine. Diagrams: flowchart, sequence, state, class, entity, pie and Gantt. The other kinds of Mermaid show as code with a message, and the colors that a diagram sets are ignored. HTML in Markdown shows without its style sheets, and `<details>` is always open. Footnotes and formulas show as text. |
| CSV files as a table | done | What a screen reader says about the table is not tested (phase 5). |
| Calendars, mails and RTF | partly | All that Kiri lists. Missing in mails: `<style>` sheets are ignored and layouts with columns become one column. Missing in RTF: pictures in WMF and EMF, headers, footers and footnotes. A table in a table loses its lines. |
| Hex view | done | For all files, also for those that nothing else can show. |
| Programs and libraries | phase 4 | |
| Large files and live logs | done | Tried with 5.1 GB. Binary files and UTF-16 show as text in the viewer. |
| Pictures and archives, videos and sounds | partly | Pictures: fit, zoom, and animated GIF, PNG and WebP. WebP, AVIF and HEIC need a package of the distribution, and the Ubuntu package cannot show them. Archives, videos and sounds come in phase 4. |
| Fonts and certificates | phase 4 | |
| Office and iWork documents | phase 4 | iWork documents have accepted gaps. |
| PDFs | phases 4 and 5 | |
| Zoom | partly | Text, pictures, SVG, tables, hex, pages and diagrams. PDFs and videos come with phase 4. |
| Status bar | partly | Text, hex and tables. The other views come with phase 4. |
| Themes and animations | partly | Six themes, light, dark and high contrast, typing animations, levels of motion. Missing: translucent windows (phase 5). The icon does not follow the theme. |
| Settings | partly | General, Shortcuts and Default app, with the preview width and pictures from elsewhere. A key that another command has moves to the new command after a question. The setting for the title bar applies to windows that open later. |
| Updates, feedback and privacy | decided | Ord sends nothing to any server. Packages bring the updates. |

## Differences on purpose

- Ctrl takes the place of ⌘. `ord` alone opens a new window if Ord runs already.
- The middle mouse button pastes the selected text, as in other Linux programs.
- The window has its own title bar on Wayland. The settings have a switch for the bar of the system.
