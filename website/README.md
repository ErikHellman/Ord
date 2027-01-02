<!-- SPDX-FileCopyrightText: 2026 The Ord authors -->
<!-- SPDX-License-Identifier: Apache-2.0 -->

# The website of Ord

Static HTML, CSS and one script, without a framework and without a build step. To see it, run
`python3 -m http.server` in this folder.

| File | Content |
| --- | --- |
| `index.html` | The page. It is complete without the script, in Honey, light or dark like the system |
| `style.css` | The layout |
| `themes.css` | The colors, made from the palettes of the app by `tools/website-themes` |
| `main.js` | The theme picker, the kinds of files, the distributions and the copy buttons |
| `shots/` | Real windows of Ord, made by `tools/website-pictures` with the files in `tools/website/sailing` |
| `assets/` | The icon and the picture for links in chats |
| `fonts/` | Nunito (SIL Open Font License) |

- The folder goes to the root of GitHub Pages. `/packages/` there belongs to the package
  repositories, so do not use this path. **A merge to `main` publishes the page.**
- When a theme of the app changes, run `tools/website-themes` and `tools/website-pictures`.
- Git keeps each version of a picture. Make only those that change:
  `tools/website-pictures path/to/ord hero palette`.
- The numbers under "Speed" come from `docs/phase-5.md` and `docs/phase-2.md`. Change them only after
  a new measurement.
- When a feature changes, compare the page with `docs/progress.md`.
- The page uses no cookies, no analytics and nothing from other servers.
