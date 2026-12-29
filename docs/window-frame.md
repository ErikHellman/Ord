# Window frame and shadow

Finding for Qt 6.12.1 on Wayland, from the installed headers and tests in private Weston 16
and KWin sessions, GNOME 51 and Hyprland on 2026-12-29.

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
- Windows snapped to an edge of the screen have square corners and no shadow. The margin stays
  as an invisible edge, so the free side still resizes. Qt knows the state only privately
  (`QWaylandWindow::toplevelWindowTilingStates`).
- The side and order of the buttons and light or dark come from the settings portal
  (`org.gnome.desktop.wm.preferences` and `org.freedesktop.appearance`). Without a portal:
  minimize, maximize and close on the right, and light. Ord waits at most 40 ms for the first
  values, and follows changes while it runs.
- An inactive window has a weaker title, buttons and shadow.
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

## GNOME 51

Fedora Workstation 45 live system (Mutter 51.0) in QEMU without a GPU, so Ord used its OpenGL
fallback with software rendering. Real pointer events came from QEMU, and the window was
measured in screenshots.

| Check | Result |
| --- | --- |
| Move by dragging the top row | correct |
| Resize from 4 edges and 4 corners | correct |
| Double click and button to maximize and restore | correct, same place and size after |
| Snap to the left half, and restore | correct; round corners and shadow fixed |
| Resize the free edge of a snapped window | correct |
| Window menu with the right button | correct |
| Clicks 4 and 8 px outside the window | stay with Ord (resize) |
| Clicks 13, 20 and 30 px outside | reach the window below |
| Minimize, maximize and close buttons | correct |
| Button side and order, light and dark | fixed; at start and while running |
| Inactive window | fixed |
| Scale 1, 1.5 and 2 | same size in logical pixels, sharp text |

At scale 1.5 and 2, resize was tested from three sides, and move, maximize, restore and snap
too. Screenshots: `bench/results/phase-0-gnome.png` and `phase-0-gnome-scale-1.5.png`.

## Hyprland

Tiled, in the real session: square corners, no shadow, no buttons, and the background reaches
all four edges, in light and dark. The compositor adds its own round corners and border.

## Risks and open points

- Private Qt API: it can change in any Qt release, also in a minor one. Its use is limited to
  one file, and a build with a new Qt shows a change at once.
- X11 gets no margin, so there it has no shadow and cannot be resized at its edges.
- KDE does not offer its button layout through the portal, so Ord uses the default there.
- Not tested: GNOME with a real GPU, several monitors with different scales, touch input,
  snapping on KWin, and floating windows on Hyprland.
