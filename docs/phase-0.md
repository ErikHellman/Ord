# Phase 0: results

Question: do C++ and Qt Quick reach the goals for launch, memory and input latency?
**Answer: yes on this laptop, also in its power-saver profile.** The window frame is correct on
GNOME 51 too.

## Conditions

Framework laptop with Ryzen 7 7840U and Radeon 780M, display 2256 × 1504 at 60 Hz and scale 2.
CachyOS, kernel 7.4.0, Hyprland 0.57.2, Qt 6.12.1, Mesa 26.3.3, GCC 16.2.1. Charger connected,
power profile power-saver, load about 1. Release build, real Hyprland session, 2026-12-29.

## Gates

| Gate | Limit | Result | |
| --- | --- | --- | --- |
| Launch, first frame with text given to the compositor | 150 ms | median 101, p95 110 ms | pass |
| The same frame, or a newer one, on the screen | none set | median 124, p95 141 ms | |
| Memory (PSS) 3 s after start | 100 MB | 36 MB | pass |
| A key is drawn in the next frame (16.7 ms) | every key | median 8.6, p95 16.7 ms | pass, see below |
| Window frame correct | | GNOME 51, KWin, Weston and Hyprland | pass, see [window-frame.md](window-frame.md) |

- **Launch** counts from the start of the process, not from `main`, with a warm disk cache, 25
  runs. About 29 ms pass before `main`, most of it for loading the Qt libraries.
- **Memory** leaves out graphics memory, which is 127 MB more, see
  [graphics-memory.md](graphics-memory.md).
- **Keys**: 200 key events at random moments, sent inside the program, so the way from the
  keyboard through the compositor is not included. In a small file, 192 of 200 frames were ready
  within 16.7 ms and all within 20 ms. In some runs one key took 55 to 64 ms, always near the
  start, after a pause. The screen shows the key after 40 ms (median). Of that, about 30 ms are
  spent in the compositor and display. KWin without a real display does not show the slow key.

### The slow key

In about half of the first typing runs on Hyprland, one key near the start took 55 to 67 ms.

| Where | Slow keys (over 20 ms) |
| --- | --- |
| Hyprland, real display, earlier runs, also with software drawing | about 1 in every second run |
| Hyprland, real display, another animated window visible, Ord without focus | 0 of 636 |
| Hyprland nested in a headless KWin, with focus | 0 of 600 |
| KWin and Weston, headless | 0 |

So it is not Ord, its GPU backend or the compositor alone. What is left is the path to the real
display, most likely the panel or the GPU leaving a power saving state after a still picture.
That is not proven: it needs a run with a quiet screen, or the driver's debug files, which only
root can read. `ORD_BENCH=pauses` types after pauses and prints when each frame started.

## Backends

| | Vulkan (default) | OpenGL | Software |
| --- | --- | --- | --- |
| Launch, frame given (median / p95) | 101 / 110 ms | 127 / 144 ms | 72 / 81 ms |
| Launch, on the screen (median / p95) | 124 / 141 ms | 152 / 170 ms | 91 / 117 ms (20 of 25 runs) |
| Memory (PSS) | 36 MB | 45 MB | 28 MB |
| Graphics memory, before the depth buffer was removed | 136 MB | 101 MB | 0 MB |
| Key to frame (median / p95) | 8.6 / 16.7 ms | 9.4 / 16.8 ms | 9.1 / 16.5 ms |
| Work for each scrolled frame (median / p95) | 0.6 / 1.0 ms | 0.6 / 0.9 ms | 1.8 / 2.3 ms |

Ord uses Vulkan if the system has a GPU for it, and OpenGL if not. Software drawing starts
fastest, but its work grows with the window size and with animations.

## A 100 MB file

The first frame with text came 80 ms after the start (one run). Key to frame is 9.4 ms (median),
as in a small file. Scrolling 400 frames holds 60 frames per second, with one longer interval of
44 ms at the start. PSS is 134 MB, because the file is kept in memory.

## What made the launch faster

| Change | Effect (median) |
| --- | --- |
| Load the graphics driver and fonts on other threads (headless Weston) | 186 → 141 ms |
| Start the driver thread after `QGuiApplication`, which needs the same loader lock | 141 → 135 ms |
| Vulkan instead of OpenGL (Hyprland) | 131 → 100 ms |

Also, the first frame no longer waits for the D-Bus calls of the accessibility bridge.

## What made keys faster

Qt's threaded render loop keeps a queue of finished frames while something moves, and the gliding
caret always moves during typing. With the basic loop and swap interval 0, key to frame fell from
25 to 8 ms, and key to screen from 57 to 40 ms. The compositor still limits Ord to 60 frames per
second. An idle window draws two frames per second while the caret blinks, and none after 10 s.

## Text rendering

At scale 2, `Native` gives the sharpest text. `Qt` has color fringes from subpixel smoothing and
`Curve` has uneven stems. Speed was not compared between the three.

## Not tested, and known limits

- GNOME with a GPU, X11, NVIDIA and Intel GPUs, and cold starts after a reboot.
- Touchpad scrolling with a real device, and input methods with a real one such as Fcitx.
- Ord cannot save. Lines do not wrap, and only the first 16 KB of a line are shown.
- With the basic loop, slow work on the main thread stops animations. Such work must stay on
  other threads.
- If Vulkan finds a GPU but fails later, there is no switch to OpenGL.
  `QSG_RHI_BACKEND=opengl` is the way around it.

## After the GNOME fixes

Reading the desktop settings, the snapped look and the missing depth buffer do not make Ord
slower. Headless Weston, scale 2, old and new build in turn, 2 × 15 launches each:

| | Before | After |
| --- | --- | --- |
| Launch, frame given (medians) | 95.3 and 97.5 ms | 95.4 and 94.3 ms |
| Launch, on the screen (medians) | 109.5 and 114.2 ms | 111.7 and 110.7 ms |

After: key to frame 8.2 ms (median), 16.5 ms (p95), slowest 17.6 ms; PSS 36 MB.

Repeat the measurements with `bench/bench.py startup memory typing scrolling idle`.
