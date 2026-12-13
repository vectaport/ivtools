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
QT_QPA_PLATFORM=offscreen ./build/qtspike --event-test       # check Qt input as Events
QT_QPA_PLATFORM=offscreen ./build/qtspike --reenter-test     # pump and tear down mid-dispatch
./build/qtspike --event-demo                                 # click, drag and type by hand
```

`--reenter-test` means most under AddressSanitizer, which the spike's own
sources and the InterViews sources it compiles get from one option:

```bash
cmake -S . -B build-asan -DCMAKE_PREFIX_PATH=/path/to/Qt6 -DQTSPIKE_ASAN=ON
cmake --build build-asan
QT_QPA_PLATFORM=offscreen ./build-asan/qtspike --reenter-test
```

To compare against the original X11 rendering, with XQuartz or Xvfb, the
installed `libIV` and Python's PIL:

```bash
./x11/compare.sh compare.png      # X11 on the left, Qt on the right, at 2x
```

## What is here

| File | Role |
|---|---|
| `qtcanvasrep.h`, `qtcanvas.cpp` | `Canvas` on `QPainter`, in place of `IV-X11/xcanvas.c` |
| `qtresources.h`, `qtresources.cpp` | `Color`, `Brush`, `Font`, in place of `xcolor.c`, `xbrush.c`, `xfont.c` |
| `qtdispatcher.h`, `qtdispatcher.cpp` | `Dispatcher` as a guest of Qt's event loop |
| `dispatchtest.cpp` | `--dispatch-test`: `QtDispatcher` against the `select()` Dispatcher's behavior |
| `qteventrep.h`, `qtevent.cpp` | `Event` on Qt input events, in place of `IV-X11/xevent.c` |
| `glyphwidget.h`, `glyphwidget.cpp` | the `QWidget` host: allocate, draw, and pick input as `Window` does |
| `eventtest.cpp` | `--event-test`: picking, X's state and keysym conventions, a grab, a drag loop |
| `reentertest.cpp` | `--reenter-test`: nested pumps from inside handlers, and fds, timers, the dispatcher and the window torn down while a caller is on the stack |
| `tree.h`, `tree.cpp` | the demo Glyph tree: labels, boxes, glue, paths, a transform |
| `x11/xtree.cpp`, `x11/compare.sh`, `x11/compare.py` | the same tree in an X11 InterViews window, captured under Xvfb beside the Qt render |
| `main.cpp` | the command-line modes |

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
- **A nested wait is a nested `QEventLoop`, quit by whoever delivers.**
  `processEvents(WaitForMoreEvents)` in a loop looks equivalent and isn't:
  events Qt has posted don't count as the progress it waits for, so once
  the condition is met by a posted event it can block in `poll()` with
  nothing left to wake it. `QtDispatcher::dispatch()` and `Event::read()`
  each push a `QEventLoop` and the handler run or the queued event quits
  the innermost one.

## Step 3 findings

`qtevent.cpp` replaces `IV-X11/xevent.c` the way `qtcanvas.cpp` replaces
`xcanvas.c`: `EventRep` is plain data in `Event`'s own free store, filled
from a Qt `QMouseEvent`, `QEnterEvent` or `QKeyEvent`. `GlyphWidget` does
what `Window::target()` does: `Hit` at the pointer, `Glyph::pick()` on the
tree, the grabber honored for everything but keys. `hit.c` and
`handler.c` compile unchanged. `--event-test` checks, headless, with
synthesized Qt events:

- a press and release reach the `Handler` of the glyph under the pointer,
  and a click on glue reaches none;
- `pointer_x/y` are points from the bottom-left;
- a `grab()` on press keeps motion and the release over another glyph;
- a Unidraw-style drag loop, `do r.read(); while (r.type() != up)`, reads
  its motions synchronously while the widget repaints inside the loop;
- keys go to the handler under the last pointer position, with X keysyms:
  `a`, Shift+`a`, Ctrl+`a` (mapkey `^A`), Return, keypad Enter, F5, Left,
  `!`, and Shift itself in the `XK_Shift_L..XK_Hyper_R` range
  `comeditor.c` tests.

What it showed:

- **X's numbering is the vocabulary beyond keysyms too.** `keymask()` is
  read raw (`comeditor.c` tests `Mod4Mask`), so the Qt rep reports X's
  modifier and button bits. `ivstd/keysyms.h` has neither those masks nor
  the modifier keysyms between `XK_Shift_L` and `XK_Hyper_R`; the spike
  spells them as literals.
- **Button state is X's before-the-event state.** X's `state` on a press
  excludes the button pressed and on a release still includes it; Qt's
  `buttons()` is the after state. `left_is_down()` callers depend on the X
  reading, so the rep adjusts.
- **Qt reports one shift level.** For letters both of X's levels follow
  from the key; for anything else Qt gives only the symbol produced
  (Shift+1 is `!`, with no `1` beside it). `Event::keysym()` is right
  either way, since it answers for the current Shift. `editor.c`'s
  unshifted lookup is not: its public `Event` method (section E) needs
  platform layout data, from `nativeVirtualKey()` or similar.
- **`comeditor.c` reads `e.rep()->xevent_.type`.** That reaches into the X
  rep from above InterViews and won't compile against this one;
  `e.type() == Event::key` says the same thing.
- **macOS swaps Control and Command.** Qt's `ControlModifier` is Command
  unless `AA_MacDontSwapCtrlAndMeta` is set. Which one `control_is_down()`
  means on a Mac is a decision for the port, not a mapping detail.
- **Caps Lock state isn't in Qt's modifiers**, so `capslock_is_down()` is
  always false here.
- **Synchronous reads work; direct drawing doesn't.** The drag loop runs
  as written, and its damage repaints inside the loop (3 paints for 3
  motions at 30ms). But Unidraw's rubberbands draw straight onto the
  canvas with XOR between events, and a `QPainter` can only paint a widget
  inside `paintEvent()`. Rubberbands become damage plus repaint, or an
  overlay: part of B, the double-buffer and damage category.
- **`Event::read()` here keeps its own queue.** The X version reads through
  `Session` and `Display`. A full port replaces those too, and the queue
  moves into the Qt `Display`.
- **Spike classes must not reuse InterViews class names.** The scope macros
  rename `Box` to `ivBox` in every file that includes InterViews headers, so
  a local `Box` silently became a second definition of InterViews' and
  crashed in `Box::request()`.

## Step 4 findings

Every scenario in `--reenter-test` passes under AddressSanitizer, in three
runs, alongside the step 2 and 3 suites. Two needed changes to the bridge;
the rest held as built.

- **A handler that pumps sees its own fd again.** Four bytes on one pipe
  reached its handler four calls deep, each inside the previous call's
  nested `dispatch()`. The `select()` Dispatcher does the same, since
  `notify()` leaves the fd in the mask while calling. Qt doesn't change
  the invariant comterp already lives by: a handler that can pump has to
  survive being reentered, as `ComTerpServ`'s `running()` bracket does.
- **Notifiers survive being torn down inside their own signal.** A handler
  pumping a nested dispatch had its fd unlinked by another handler, which
  also detached itself, and a forced `DeferredDelete` flush at that level
  changed nothing. `deleteLater()` is enough; no notifier graveyard is
  needed.
- **Timers are safe to cancel and rearm from a nested dispatch**, because
  `expire()` takes a timer out of the table before calling its handler.
- **Posted work needs a context object.** Deleting a `QtDispatcher` with a
  ready fd queued for its drain left a `QTimer::singleShot` lambda holding
  a dangling `this`, a use-after-free ASan caught on the next pump. The
  drain is now tied to a `QObject` the dispatcher owns, so its deletion
  cancels it. That is the general rule for the port's bridge classes: a
  lambda capturing `this` gets a context object with the same lifetime.
- **A window can be deleted under its own handler.** A timer that closed
  and `deleteLater()`'d the window while a press handler was pumping had
  it destroyed inside that same handler's next pump, with the widget's
  `event()` still on the stack. That is safe only because
  `GlyphWidget::event()` touches no member after `handle()`, and because
  `Event::handle()` holds a reference to the handler. A Qt `Window` has to
  keep both: the same "defer my own teardown while I'm on the stack"
  invariant, now reachable at whatever depth the nesting goes.
- **Window input has to wake a nested dispatch.** Under X the display
  connection is one of the Dispatcher's fds, so input ends a nested
  `dispatch()` the way any handler does. Here input arrives as Qt events,
  and without help a drag whose release arrived during a timer's
  150ms pump waited out the whole pump. `GlyphWidget` now calls
  `QtDispatcher::wake()` for each event it delivers, and the release ends
  the drag in about 20ms. In a full port the Qt `Display` makes that call.
- **The wait stack is per thread, not per dispatcher.** Nested
  `QEventLoop`s stack on the thread, so the stack `wake()` quits is
  static.
- **Test classes need file scope too.** Two test files each defining a
  `Reader` linked into one class, and ASan reported one's methods reading
  past the other's layout. The same linker trap as the `Box` collision in
  step 3, so each test's classes live in an anonymous namespace.

## Against X11

`x11/compare.sh` draws `tree.cpp`'s Glyph tree with the installed X11
InterViews under Xvfb, and with the Qt backend offscreen, and sets the
two side by side. They match by eye: the same layout, the same stroke and
fill extents, the same dash spacing, and the rotated square turned the
same way about the same corner. Measured, the box, rectangle, dashed line
and circle land on the same pixels to within one, the edge of
antialiasing. What differs:

- **X11 assumes 75 dpi.** Unless the `dpi` attribute is set,
  `DisplayRep::set_dpi()` makes a point 75/72 of a pixel, so X11 draws
  everything about 4% larger than the spike's one point per logical
  pixel. The comparison sets `dpi` to 72. A Qt `Display` has to choose:
  honor the same attribute and default, so existing documents keep their
  on-screen size, or take Qt's logical pixel as the point.
- **Translucent colors are stippled on X11 and blended on Qt.** The
  circle's 0.6 alpha is a dither pattern on X and a real blend here.
  Drawings that relied on the stipple's look will render differently.
- **Text comes from different fonts.** X uses the server's bitmap Times
  and a scaled Helvetica, Qt the platform's own. The body line is 264
  pixels wide on X and 256 here, which makes the X window 7 pixels wider,
  since the line's natural width sets the column. Layouts sized by text
  shift by that much; nothing else does.
