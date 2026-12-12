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
QT_QPA_PLATFORM=offscreen ./build/qtspike --dispatch-test    # check QtDispatcher
```

## What is here

| File | Role |
|---|---|
| `qtcanvasrep.h`, `qtcanvas.cpp` | `Canvas` on `QPainter`, in place of `IV-X11/xcanvas.c` |
| `qtresources.h`, `qtresources.cpp` | `Color`, `Brush`, `Font`, in place of `xcolor.c`, `xbrush.c`, `xfont.c` |
| `qtdispatcher.h`, `qtdispatcher.cpp` | `Dispatcher` as a guest of Qt's event loop |
| `dispatchtest.cpp` | `--dispatch-test`: `QtDispatcher` against the `select()` Dispatcher's behavior |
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

## Step 2 findings

`QtDispatcher` is installed with `Dispatcher::instance(Dispatcher*)` and
overrides `attach`/`detach`, `startTimer`/`stopTimer`, `setReady`/`anyReady`
and the protected `dispatch(timeval*)`. The base class's handler tables
stay the record of who handles which fd; a `QSocketNotifier` per fd and
mask decides when, and a single-shot `QTimer` per `startTimer()` replaces
the `TimerQueue`. `--dispatch-test` checks, headless:

- fd and timer handlers run from `QApplication::exec()`, beside Qt's own
  timers;
- `stopTimer()` cancels only the handler's earliest timer, as
  `TimerQueue::remove()` does;
- `inputReady()` returning >0 is called again without waiting on the fd,
  and returning <0 unlinks it;
- a nested `dispatch(sec, usec)` runs out its timeout when nothing arrives,
  returns early with the remainder when a handler runs, and Qt's timers
  keep firing during it;
- an untimed `dispatch()` loop, the shape of `Session::read()`, gets its
  input while Qt's timers keep firing.

What it showed:

- **Guest works with no change to Dispatch.** `dispatcher.c` and
  `iohandler.c` compile unmodified; the virtuals Stanford left are enough.
  `src/AceDispatch` is the same pattern already in the tree.
- **A ready fd must not be polled.** The `select()` Dispatcher skips
  `select()` entirely while any fd is in its ready masks, so a handler that
  returned >0 is never re-entered by the fd also showing readable. A
  level-triggered notifier left on does exactly that, and the second read
  blocks on a drained pipe. `QtDispatcher` keeps its own ready set and
  disables the fd's notifier until the handler returns 0. The base ready
  masks can't be reused from a subclass: `FdMask` is private to
  `dispatcher.c`.
- **Nested dispatch pumps Qt.** `dispatch(timeval*)` loops on
  `processEvents(WaitForMoreEvents)` until an IOHandler runs or the timeout
  passes, with a `QTimer` to wake it at the deadline. Paints and Qt timers
  are delivered inside it, so a nested InterViews read no longer freezes
  the host the way it would with a raw `select()`.
- **Return value differs slightly.** The `select()` version answers whether
  any *fd* was ready; this one whether any handler, timers included, ran.
  `Session::read()` ignores it; nothing in the tree was found depending on
  the fd-only reading.
- **Not covered:** `startChild()`/`stopChild()`. The base class catches
  `SIGCHLD` only around its own `select()`, which no longer runs.
- **The network side has a second loop.** comdraw, graphdraw and flipbook
  install `AceDispatcher`, which forwards to the ACE-lite reactor, and
  ComTerp and DrawServ call `reactor->handle_events()` directly (`update()`,
  `comterp_` main, `drawserv.c`). In a Qt build that reactor's `select()`
  has to become a guest too: the same notifier-per-fd shape inside
  `ACE-lite/reactor.c`, or `AceDispatcher` replaced by `QtDispatcher` with
  ComterpHandler's sockets linked as IOHandlers. ACE-lite is in-tree, so
  either is open. Its reentrancy rule, re-check readiness just before
  dispatching each fd, is what step 4 has to establish for `QtDispatcher`.
