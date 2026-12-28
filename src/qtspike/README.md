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
QT_QPA_PLATFORM=offscreen ./build/qtspike --reactor-test     # the ACE-lite reactor inside Qt's event loop
QT_QPA_PLATFORM=offscreen ./build/qtspike --canvas-test      # check buffering, damage and repair
QT_QPA_PLATFORM=offscreen ./build/qtspike --input-test       # check input reaching nested Interactors
./build/qtspike --event-demo                                 # click, drag and type by hand
./build/ivtree                                               # x11/xtree.cpp, unmodified, on Qt
./build/dclock                                               # src/dclock, unmodified, on Qt
./build/idraw                                                # src/idraw, unmodified, on Qt
```

libtiff is ivtools' own, compiled from `src/TIFF` as the X11 build does.
It reads uncompressed, PackBits and LZW files; the fax compressions (CCITT
Group 3 and 4) are left out of both builds.

`--input-test`, `idraw_drive` and `drawtool_drive` need Qt's Test module;
without it the build leaves them out.

Programs with their own `main()` have no grab mode, so the Qt backend
reads two hooks from the environment:

```bash
IVQT_GRAB=out.png IVQT_GRAB_MS=3000 QT_QPA_PLATFORM=offscreen ./build/dclock  # capture after 3s, exit
IVQT_KEYS=q IVQT_KEYS_MS=1500 QT_QPA_PLATFORM=offscreen ./build/dclock        # type q after 1.5s
```

`idraw_drive` is `idraw` playing a script of input, described in `drive.cpp`:

```bash
IVQT_SCRIPT="w 300 m 200 200 t r d 1 m 250 250 m 300 280 u 1 w 100 s out.png q" \
    QT_QPA_PLATFORM=offscreen ./build/idraw_drive            # draw a rectangle, save a picture
```

`drawtool_drive` is the same for `drawtool`. While either `drawtool` runs, a
picture sent to its import port appears in the drawing:

```bash
./build/drawtool -import 20001 &
nc localhost 20001 < picture.ppm
```

This one, for `idraw_drive`, opens a menu, draws, deletes and quits without saving, and should
exit with status 0. The menu matters: Qt sets up some of what it tears down
at exit only once a window has been deleted.

```bash
IVQT_SCRIPT="w 900 m 83 32 d 1 w 250 m 300 400 w 100 u 1 w 300 m 200 200 t r d 1 m 250 250
    m 300 280 u 1 w 200 c d w 200 c q w 700 m 300 285 w 100 t n w 3000" \
    QT_QPA_PLATFORM=offscreen ./build/idraw_drive; echo $?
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
./x11/compare.sh compare.png              # X11 on the left, Qt on the right, at 2x
./x11/compare-dclock.sh compare-dclock.png  # the installed X11 dclock beside the Qt one
```

### iPad simulator

`dclock`, `ivtree` and `drawtool` also build as iOS apps. That takes a Qt built for
the simulator, static as all iOS Qt is, which needs the desktop Qt above as
its host:

```bash
mkdir build-qt-iossim && cd build-qt-iossim
/path/to/qt-everywhere-src-6.x/qtbase/configure -platform macx-ios-clang \
    -sdk iphonesimulator -qt-host-path /path/to/Qt6 -prefix /path/to/Qt6-iossim \
    -release -nomake examples -nomake tests -- -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build . --parallel && cmake --install .
```

Then configure the spike with that Qt's `qt-cmake`, build an app, and run
it in a booted iPad simulator:

```bash
/path/to/Qt6-iossim/bin/qt-cmake -S . -B build-iossim -G Xcode \
    -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build-iossim --target dclock -- -sdk iphonesimulator -arch arm64 CODE_SIGNING_ALLOWED=NO
xcrun simctl install booted build-iossim/Debug-iphonesimulator/dclock.app
xcrun simctl launch booted org.ivtools.dclock
```

`qtspike` itself is left out of the iOS build, since its tests are
chosen from a command line an iOS app doesn't get.

### iPhone or iPad

A device needs Qt built with `-sdk iphoneos` in place of `iphonesimulator`,
Developer Mode on, and a signing team. A free Apple ID's "Personal Team"
works; it needs a bundle ID prefix of your own, and its apps stop launching
after 7 days until reinstalled. `IVQT_TEAM` takes the team ID, shown in
Xcode → Settings → Accounts:

```bash
/path/to/Qt6-ios/bin/qt-cmake -S . -B build-ios -G Xcode \
    -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DIVQT_TEAM=<team id> -DIVQT_BUNDLE_PREFIX=com.example.spike
cd build-ios
xcodebuild -project qtspike.xcodeproj -scheme dclock -configuration Debug \
    -destination 'platform=iOS,id=<device udid>' \
    -allowProvisioningUpdates -allowProvisioningDeviceRegistration build
xcrun devicectl device install app --device <device> Debug-iphoneos/dclock.app
xcrun devicectl device process launch --device <device> com.example.spike.dclock
```

The build has to name the device as its destination: that is what registers
the device with a free team, and without a registered device Apple issues
no provisioning profile. `xcrun xctrace list devices` gives the UDID. The
first launch fails until the developer certificate is trusted on the device,
under Settings → General → VPN & Device Management.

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
| `iosprocess.h` | `system()` and `wordexp()` for an iOS build, where both are unavailable: they report failure |
| `qtreactor.cpp` | the ACE-lite reactor's wait, through `QtDispatcher::select()` |
| `reactortest.cpp` | `--reactor-test`: the reactor and `AceDispatcher` waiting, nesting and closing fds inside Qt's event loop |
| `canvastest.cpp` | `--canvas-test`: drawing outside `paintEvent()`, buffering, presenting a rectangle, repairs confined to the damage, colors painted through a pattern, rasters and bitmaps, pixels a raster gets late, copying a raster through a clip |
| `inputtest.cpp` | `--input-test`: X's routing of input among nested windows, polling the pointer, a selection's text |
| `drive.cpp` | scripted input for a program with its own `main()` |
| `tree.h`, `tree.cpp` | the demo Glyph tree: labels, boxes, glue, paths, a transform |
| `x11/xtree.cpp`, `x11/compare.sh`, `x11/compare.py` | the same tree in an X11 InterViews window, captured under Xvfb beside the Qt render |
| `main.cpp` | the command-line modes |
| `qtwindowrep.h`, `qtwindow.cpp` | `Display` and the `Window` hierarchy on `QWidget`, in place of `IV-X11/xwindow.c` |
| `qtcursorrep.h`, `qtcursor.cpp` | `Cursor` as a `Qt::CursorShape` or an image, in place of `xcursor.c` |
| `qtrasterrep.h`, `qtraster.cpp`, `qtbitmap.cpp` | `Raster` and `Bitmap` in `QImage`s, in place of `xraster.c`, `xbitmap.c` and `IV-2_6/xbitmap2_6.c` |
| `qtselection.cpp` | `SelectionManager` within the process, with the system clipboard behind it, in place of `xselection.c` |
| `qtpatternrep.h`, `qtpattern.cpp` | the 2.6 `Pattern` stipple, in place of `IV-2_6/xpattern.c` |
| `qtpainter.cpp` | the 2.6 `Painter` on a canvas's back buffer, in place of `IV-2_6/xpainter.c` |
| `qtinter.cpp` | 2.6 `Interactor`, `World` and `Scene` windowing, in place of `IV-2_6/xinter.c`, which it follows function for function |
| `qtevent2_6.cpp` | `Sensor` matching and the 2.6 `Event` fields, in place of `IV-2_6/xevent2_6.c` |
| `x11/compare-dclock.sh` | the installed X11 dclock under Xvfb beside the Qt one |

`CMakeLists.txt` builds the backend and the InterViews sources into one
library, `ivqt`, and links four programs against it: `qtspike`, `ivtree`
from `x11/xtree.cpp`, `dclock` from `src/dclock`'s own sources, and `idraw`
from `src/idraw` and the Unidraw libraries under it. The last three compile
without a line changed. `InterViews/session.c` and
`style.c` and the 2.6 `interactor.c`, `world.c`, `scene.c`, `sensor.c`,
`shape.c`, `painter.c` and `tform2_6.c` compile unmodified too.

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
- **Damage is whole-widget** in the `GlyphWidget` host, which redraws
  everything in `paintEvent()`. A `Window`'s canvas is buffered: it keeps
  one damage rectangle, repairs only that, and shows it with
  `update(QRect)`.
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
  disables the fd's notifier until the handler is called again. The base
  ready masks can't be reused from a subclass: `FdMask` is private to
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
  either way, since it answers for the current Shift.
  `Event::base_keysym()`, which `editor.c` binds keys by, is not: it needs
  platform layout data, from `nativeVirtualKey()` or similar.
- **macOS swaps Control and Command.** Qt's `ControlModifier` is Command
  unless `AA_MacDontSwapCtrlAndMeta` is set. `control_is_down()` answers
  for either.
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
runs, alongside the step 2 and 3 suites. Some needed changes to the bridge;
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
- **No handler runs inside a notifier's signal.** If a process calls
  `processEvents()` before any `exec()`, Qt's Cocoa plugin first runs
  `NSApplication` briefly to initialize it (`ensureNSAppInitialized()`).
  During that run it holds back its timers and its posted events, which
  `quit()` depends on, but still delivers socket notifiers. A handler
  called from one and pumping a nested `dispatch()` would never return:
  the deadline can't fire, no quit can land, and the initialization can't
  finish until the handler returns. Whether an fd is noticed in that
  window is a race, and only on Cocoa. So a notifier only records its fd,
  and a posted drain calls the handler, which Qt holds back along with
  the rest. `QT_LOGGING_RULES="qt.eventdispatcher*=true"` shows the
  deferring.
- **A recorded fd is checked again before its handler is called.** Another
  handler can read the input in between, and a blocking read would hang.
  Fds wait in the ready set until their turn, so a nested dispatch started
  by the first of several still reaches the others.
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

## Step 5 findings

dclock runs on Qt from its unmodified sources, through `World`,
`Interactor`, `Sensor`, the 2.6 `Painter` and `Session`'s own loop. Its
digits fade in through the stipple patterns, AM/PM, the date and the
border line draw, and `q` quits it. Beside the installed X11 dclock under
Xvfb, the faces match by eye. `ivtree`, `xtree.cpp` built against the Qt
backend, renders pixel for pixel what `qtspike --grab` does. All of it,
and the three earlier suites, run clean under AddressSanitizer.

- **`session.c` needs only an fd and a queue from the `Display`.** The X
  connection's role passes to a pipe: the window widgets queue every event
  on the `Display` and write a byte, and `Session` links the read end like
  any fd. With that, `Session::run()`, `read()` with a timeout and
  `handle_display_input()` work unchanged, including dclock's
  `Read(0, fade, e)` between fade steps. `Display::open()` installs
  `QtDispatcher`, since `Session`'s loop is a `Dispatcher` loop.
- **Window events become Events, as on X.** A resize, an exposure and the
  close box are queued like input and reach `Window::receive()` from
  `Display::get()`, which is also where damage is repaired. The 3.1 path
  keeps X's order: configure, then expose, then repair on the next read.
- **Drawing outside a paint needs a back buffer.** The 2.6 `Painter`
  draws whenever it is called, from a timer, between fade steps. Each
  bound `Window`'s canvas keeps its pixels in a `QImage`; painters draw
  there and ask the widget to update, and `paintEvent()` only copies.
- **Each 2.6 `Interactor` gets a child widget,** standing in for the X
  subwindow `xinter.c` gives it. Showing or resizing it queues an expose,
  which `InteractorWindow::receive()` turns into `Redraw()`.
- **X's pixel rules carry over except at polygon edges.** With
  antialiasing off, rectangles, lines and opaque stipples land where X
  puts them. Qt's aliased polygon fill differs by one pixel along edges;
  shifting x by half a pixel brought dclock's differing pixels from about
  190 each way to about 60, all on the slanted segment edges. A y offset
  changed nothing.
- **Font metrics move layout, not just text.** dclock sizes its digits
  from the window height less the date font's height, and Qt's stand-in
  for X's `fixed` is not the same height, so with the date showing every
  digit scales slightly. Any 2.6 layout sized from `Font::Height()` will
  shift the same way.
- **Keycodes start at 8.** A 2.6 `Sensor` keeps the mouse buttons in its
  first codes, and X keycodes begin above them. The Qt event passed the
  native scan code through, which is 0 for macOS's `a` and for a
  synthetic key, so those were never caught. Keycodes are now the scan
  code plus 8, X's own convention.
- **Not covered yet:** comdraw, and so dlgviewer. ComUnidraw is the one
  library under them that the spike doesn't build.

## Step 6 findings

idraw runs on Qt, its sources and those of Unidraw and UniIdraw unmodified.
Drawing, moving, scaling, rotating, magnifying, text, undo, the menus, the
file dialogs, and saving and reopening a drawing all work from scripted
input, clean under AddressSanitizer. What it took:

- **Input is routed by X's rules, not Qt's.** Qt gives a mouse event to one
  widget, and keeps giving it to that widget while a button is down. 2.6
  controls and menus are written to X's rules: an event goes outward to the
  nearest window whose Sensor wants it, and with a button down, windows other
  than the pressed one still get motion, enter and leave. A pull-down menu is
  such a drag. `WindowWidget` does this routing itself.
- **Polling has to pump Qt.** `Event::poll()` is a server round trip on X. Qt
  learns of a release only by handling events, so a loop that polls until the
  button is up, as a text field's selection does, would never end.
  `QtDispatcher::pump()` handles window input and holds the Dispatcher's own
  handlers and timers back, since X's poll runs none.
- **A popup is an override-redirect window,** which is Qt's `ToolTip` type.
  Qt's `Popup` type takes the pointer and closes itself on a press elsewhere.
- **Unmapping a window undraws its glyph.** A dialog's `InputHandler`s keep
  the canvas they were allocated on until then.
- **Command and Control both type control characters on a Mac,** so either
  one with S saves. Command also sets X's `Mod4`.
- **A selection stays in the process.** Pasting asks its owner here, and with
  no owner here takes the system clipboard's text. Other programs don't see
  idraw's selection.

## Step 7 findings

drawtool runs on Qt, its sources unmodified and those of the libraries under
it, OverlayUnidraw and ComTerp among them, all but unmodified. Drawing, text,
fonts, colors, grouping, undo, the file dialogs, and saving and reopening a
drawing work from scripted input, clean under AddressSanitizer. Images sent to
its import port arrive while the window is in use, in the middle of a drag or
behind an open dialog. What it took:

- **The reactor waits in Qt's event loop.** drawtool installs an
  `AceDispatcher` before any window exists, and registers its import port on
  the ACE-lite reactor directly. `Display::open()` keeps that dispatcher, and
  `qtreactor.cpp` gives the reactor a wait that delivers Qt's events.
- **Handlers run after the wait, not inside a Qt signal.** The reactor asks
  only which fds are ready. Input for a window ends a wait, as X's connection
  does, and `Session` then reads it.
- **Two classes were called `AttrListFunc`,** ComTerp's and one in
  OverlayUnidraw. macOS's shared libraries keep them apart; one static link
  can't. OverlayUnidraw's is now `CompAttrFunc`.
- **`PSFont31` is on Qt's fonts,** where `psfont.c` needs fontconfig. The bold
  and italic of an X or PostScript font name now show, so the Font menu's
  entries look as they do on X.
- **The clippoly sources stay out,** as they do of an imake build without that
  optional library.
- **An import still blocks while its client is slow.** The reactor calls the
  handler at the first byte, and the handler reads to the end, as on X.

## On the iPad simulator

dclock runs on the iPad simulator with no change to its sources and only
two to the backend.

- **The event loop needed nothing.** `Session::run` never calls
  `QApplication::exec()`; it nests `QEventLoop`s through `QtDispatcher`.
  Qt's iOS event dispatcher treats the outermost `QEventLoop::exec()` as
  the root loop wherever it starts: it jumps into the UIKit run loop and
  back out when that loop exits. `Session`'s loop runs under
  `UIApplicationMain` as it is.
- **A top-level window gets the screen.** iOS has no window placement or
  sizes, so a top-level `Window` maps maximized, and its X geometry is
  ignored.
- **The canvas keeps out of the status bar.** A maximized widget covers
  the status bar and home indicator. Each top-level canvas sits in a
  `SafeAreaHost`, which holds it to its contents rect, the screen less
  the safe-area margins.
- **Rotation is a resize.** Turning the iPad arrives as a configure event,
  and dclock's own `Resize()` re-lays the digits out for landscape.

