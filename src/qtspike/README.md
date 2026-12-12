# qtspike

The Qt spike from issue #788: a Qt-owned window drawing InterViews content
through a Qt-backed `Canvas`. Standalone, outside the imake build.

## Build and run

```bash
cd src/qtspike
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt6
cmake --build build
./build/qtspike                                              # a window
QT_QPA_PLATFORM=offscreen ./build/qtspike --grab out.png     # render to a file
```

## What is here

| File | Role |
|---|---|
| `qtcanvasrep.h`, `qtcanvas.cpp` | `Canvas` on `QPainter`, in place of `IV-X11/xcanvas.c` |
| `qtresources.h`, `qtresources.cpp` | `Color`, `Brush`, `Font`, in place of `xcolor.c`, `xbrush.c`, `xfont.c` |
| `main.cpp` | a `QWidget` hosting a Glyph tree: labels, boxes, glue, paths, a transform |

The InterViews layout and glyph sources (`box.c`, `label.c`, `layout.c`,
and the rest listed in `CMakeLists.txt`) compile unmodified. The backend is
chosen at link time, by compiling these files instead of libIV's IV-X11 ones.

## Step 1 findings

- **Link-time substitution works.** About 20 backend-neutral InterViews
  sources build against Qt with no changes; the backend is two
  implementation files.
- **The host allocates the way `Window` does.** The root allotment's origin
  sits at the requisition's alignment times the span. With any other origin
  the boxes lay out off the canvas.
- **Qt double-buffers every widget**, so `front_buffer()`/`back_buffer()`
  have nothing to choose between. That bears on the double-buffer
  category (B) of `doc/QT-INTEGRATION-DESIGN.md` section 4.
- **Damage is whole-widget** here: any damage calls `QWidget::update()`.
  Region damage maps onto `update(QRect)` and is part of the same B work.
- **One point per logical pixel.** Qt's device-pixel ratio handles HiDPI
  below that, so the spike needs no resolution logic of its own.
- **Fonts need no display.** X logical font names and "Family size" both
  resolve to a `QFont`; metrics come from `QFontMetricsF`.
