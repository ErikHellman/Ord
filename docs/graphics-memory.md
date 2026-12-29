# Graphics memory

PSS leaves out the memory of the GPU driver, which on a laptop with integrated graphics is
normal RAM. `bench/bench.py memory` reads it from `/proc/<pid>/fdinfo`. Measured on
2026-12-29 (Radeon 780M, Mesa 26.3.3, Qt 6.12.1, headless Weston, scale 2):

| Variant (960 × 680 window) | VRAM | GTT | PSS |
| --- | --- | --- | --- |
| OpenGL | 72 MB | 26 MB | 45 MB |
| OpenGL, small window (320 × 200) | 42 MB | 24 MB | 45 MB |
| OpenGL, no depth buffer | 60 MB | 26 MB | 51 MB |
| Vulkan | 110 MB | 35 MB | 36 MB |
| Vulkan, small window | 71 MB | 35 MB | 36 MB |

The table was measured with the threaded render loop and, if not noted, with a depth buffer.

## What Vulkan memory consists of

A log of the `vkAllocateMemory` calls of Qt (floating window with shadow, 2048 × 1488 pixels):

| Part | Size |
| --- | --- |
| Three memory blocks of Qt's allocator (textures, buffers, uploads) | 3 × 32 MB |
| Four window images | 48 MB |
| Depth and stencil buffer | 15 MB, removed |
| Multisampling | none |

- **Depth buffer**: Ord draws from back to front and does not need one. Without it, PSS stays the
  same with Vulkan (36.8 MB in 4 runs each). An earlier test with OpenGL showed 6 MB more PSS
  from a single run. `QQuickGraphicsConfiguration::setDepthBufferFor2D(false)` keeps the
  allocation, so Ord sets `QSG_NO_DEPTH_BUFFER`.
- **Blocks**: the size is fixed inside Qt, and most of it is unused. A smaller texture atlas
  changes nothing. The only way out is an allocator of our own passed to QRhi, which must have
  the same binary layout as Qt's private copy. That is too fragile now. A setting in Qt itself
  would be the right solution.
- **Window images**: Mesa uses four when frames do not wait in a queue. Three would save about
  12 MB, but the queue makes keys slower by one frame.

In the real Hyprland session, graphics memory fell from 136 to 127 MB.
