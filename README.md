# Ord - A beautiful and fast text editor for Linux desktop

Ord is in phase 1: the editor. It has tabs, saves files safely, wraps long lines, and keeps
unsaved text after a crash. Find, syntax colors and more follow.

## Build

You need GCC 16, CMake 4.4, Ninja, mold, ccache, Qt 6.12 (Base, Declarative, Wayland, with
private headers), wayland-protocols and GoogleTest. The `asan` and `tsan` presets use Clang.

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
build/release/src/app/ord --dark README.md
```

Ord is light or dark like the desktop. `--light` and `--dark` override that.
`tools/check` runs all checks: format, licenses, lint, and the tests with each sanitizer.

Presets: `release` (GCC, hardened), `debug` (GCC), `asan` (address and undefined behavior
sanitizers) and `tsan` (thread sanitizer).

## Layout

| Folder | Content |
| --- | --- |
| `src/core` | Text buffer, undo, file load. No Qt. |
| `src/app` | The `ord` program: Qt Quick scene, editor view, window frame. |
| `tests` | GoogleTest tests of both. |
| `bench` | `bench.py` measures launch, memory, typing and scrolling. |
| `docs` | Findings and decisions. |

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
