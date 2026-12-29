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

About 65 MB with OpenGL and 105 MB with Vulkan do not depend on the window size. They belong
to the driver. The rest is window buffers. A smaller texture atlas and other text render types
change it by less than 5 MB. Without a depth buffer, graphics memory falls by 11 MB but PSS
grows by 6 MB, so Ord keeps the default.
