# Ord - A beautiful and fast text editor for Linux desktop

Ord is a text editor for source code and text. It has tabs, saves files safely, keeps unsaved text
and tabs for the next launch, and has find and replace, syntax colors, several carets, folders, Git,
read-only view of very large files, and six themes. It shows Markdown with diagrams, tables, SVG,
pictures, calendars, mails, RTF, PDFs, office documents, videos, sounds, archives, programs, fonts,
certificates and the bytes of all files. It edits files on other computers through ssh. [docs/progress.md](docs/progress.md) lists what is there and what is not.

The project is at <https://github.com/ErikHellman/Ord>.

## Build

You need GCC 16, CMake 4.2, Ninja, mold, ccache, Qt 6.12 (Base, Declarative, Wayland, Svg, with
private headers), md4c, libarchive, freetype, harfbuzz, zlib, wayland-protocols and GoogleTest.
`tools/get-pdfium` gets the library for PDFs from its release on GitHub. These are optional and load at their first use: Qt
Multimedia for videos and sounds, LibreOffice for office documents, FluidSynth for MIDI files,
OpenSSH for other computers and libsecret for their passwords. The `asan` and `tsan` presets use Clang.

```sh
git clone https://github.com/ErikHellman/Ord.git
cd Ord
tools/get-pdfium
cmake --preset release
cmake --build --preset release
ctest --preset release
build/release/src/app/ord --dark README.md
```

Ord is light or dark like the desktop. `--light` and `--dark` override that.
`tools/check` runs all checks: format, licenses, lint, and the tests with each sanitizer.
GitHub runs the same checks for each pull request, and the tests of the release build.

`tools/fuzz` gives random files to all readers.
`tools/help-pictures build/release/src/app/ord` makes the pictures of the help again.

Presets: `release` (GCC, hardened), `debug` (GCC), `asan` (address and undefined behavior
sanitizers), `tsan` (thread sanitizer) and `fuzz`.

## Packages

```sh
tools/package arch        # or fedora, ubuntu
tools/test-package arch
```

They need podman, and build in containers. The results are in `build/packages`. Ubuntu has an older
Qt, so its package brings one: put the archives of Qt 6.12.1 (with Multimedia) from download.qt.io in a folder, and
its path in `ORD_QT`.

### Releases

1. Raise the version in `CMakeLists.txt`, `packaging/arch/PKGBUILD` and `packaging/fedora/ord.spec`.
2. When that is on `main`, run `gh workflow run release.yml`. It builds and tests the three packages and
   makes a draft of the release.
3. Read the draft on GitHub and publish it. That also makes the tag.

The packages can send crash reports and usage counts only if the repository has the variable `VAKA_URL`
and the secrets `VAKA_INGEST_KEY` and `VAKA_TOKEN`. Without one of them, they have no code for that. A
local build needs `ORD_VAKA_ENDPOINT` and `ORD_VAKA_KEY`.

## Layout

| Folder | Content |
| --- | --- |
| `src/core` | Text buffer, undo, file load. No Qt. |
| `src/app` | The `ord` program: Qt Quick scene, editor view, window frame. |
| `tests` | GoogleTest tests of both. |
| `bench` | `bench.py` measures launch, memory, typing and scrolling. |
| `packaging` | Files for the packages of Arch, Fedora and Ubuntu. |
| `docs` | Findings and decisions. |
| `website` | The website, and how to make its pictures and colors. |

## Settings for development

| Variable | Values |
| --- | --- |
| `ORD_FRAME` | `floating` or `tiling`: overrides the frame chosen for the desktop |
| `ORD_TEXT_RENDER` | `qt`, `native` or `curve` |
| `ORD_TRACE_STARTUP` | `1`: write the time of each startup step to stderr |
| `QSG_RHI_BACKEND` | `vulkan` or `opengl` (Qt). The default is Vulkan if a GPU supports it |
| `ORD_BENCH` | Used by `bench/bench.py` |

## License

Apache License 2.0, see [LICENSE](LICENSE). Ord links dynamically to Qt under the LGPL 3
and uses no Qt module that is available only under the GPL.
