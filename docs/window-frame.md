# Window frame and shadow

Finding for Qt 6.12.1 on Wayland, from the installed headers and tests in private Weston 16
and KWin sessions on 2026-12-29.

## The problem

A window that draws its own shadow needs a surface larger than the visible window. The
compositor must know the visible part (`xdg_surface.set_window_geometry`), or it places,
snaps and maximizes the shadow too. Qt has no public API for that.

## Options

1. **Decoration plugin** (`QWaylandAbstractDecoration`, private). `margins(ShadowsOnly)`
   gives Qt the shadow size. The decoration is painted with QPainter into an image, outside
   the Qt Quick scene, so the top row could not animate with the rest of the window. The
   plugin must also be built for each exact Qt version.
2. **Custom margins** (`QNativeInterface::Private::QWaylandWindow::setCustomMargins`,
   private). The scene draws everything, and Qt leaves the margins out of the window geometry.
3. **Our own `set_window_geometry` calls.** Qt sends its own on each resize, so the two would
   compete.

## Decision

Option 2, in `src/app/window_frame.cpp`:

- The scene has a transparent margin of 32 px, with a `RectangularShadow` in it.
- `QWindow::setMask` limits the input region, so clicks on the outer 22 px of the shadow go
  to the window below. The inner 10 px resize the window.
- Maximized and full screen windows have no margin, no shadow and square corners.
- Tiling compositors (Hyprland, Sway, niri, river, i3, dwl) get no margin, no shadow, no
  buttons and an opaque surface. They are recognized by `XDG_CURRENT_DESKTOP`.
- The window menu is `xdg_toplevel.show_window_menu`, sent directly, because Qt offers it
  only to decoration plugins.

KWin reported this for a window of 960 × 680:

| State | Window as KWin sees it | Surface with shadow |
| --- | --- | --- |
| Normal | 960 × 680 at 220, 110 | 1024 × 744 at 188, 78 |
| Maximized | 1400 × 900 (the whole output) | 1400 × 900 |
| Restored | 960 × 680 at 220, 110 | 1024 × 744 at 188, 78 |

## Risks and open points

- Private Qt API: it can change in any Qt release, also in a minor one. Its use is limited to
  one file, and a build with a new Qt shows a change at once.
- A window that is snapped to half of the screen keeps its shadow and round corners, because
  Qt does not report that state in public API. `QWaylandWindow` has it privately.
- X11 gets no margin, so there it has no shadow and cannot be resized at its edges.
- Not tested: GNOME (planned in a virtual machine), and dragging, edge resize and the window
  menu with a real pointer.
