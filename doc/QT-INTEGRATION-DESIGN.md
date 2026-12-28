# Qt Integration Design Notes

Status: **investigation, not started**. Captured so the reasoning doesn't have
to be reconstructed when the Qt work actually begins. Nothing here is
implemented; nothing here is committed to.

## The problem

X11/InterViews (the `Glyph` toolkit) and Qt will have to coexist in the same
process for the indefinite future — this isn't a big-bang port. The goal is
an abstraction that *hides* which toolkit is under the hood, confined to a
few judicious locations, rather than `#ifdef QT` sprinkled through
application code. A hard constraint on top of that: the whole point of
moving to Qt is to shed the X11 dependency, not relocate it — any design
that only works by reparenting X11 windows or otherwise assumes an X11
substrate defeats the purpose.

Long-term direction: Qt widgets become the norm for application chrome;
Glyph/X11 code is what should shrink to a diminishing set of legacy panels,
not the other way around.

This turns out to be one shared piece of rendering infrastructure, one case
that needs no bridge at all, one still-open question about who owns the
event loop, and an inventory of where X11 reaches above InterViews today,
which is where the work starts.

## 1. One shared rendering substrate: a Qt-backed `Canvas`

`Canvas` (`src/include/InterViews/canvas.h`) already sits behind a clean
bridge: the abstract class never leaks a platform type, and `CanvasRep` is
only forward-declared there, concretely defined today in `IV-X11`
(`src/include/IV-X11/xcanvas.h`). Any `Glyph` renders through this contract,
via `Glyph::draw(Canvas*, const Allocation&) const`
(`src/include/InterViews/glyph.h`).

Unidraw's `Painter` does not. It is the InterViews 2.6 class, implemented
in `src/IV-2_6/xpainter.c`: it takes a `Canvas*` for its target, but draws
with its own Xlib GCs directly onto `CanvasRep::xdrawable_` rather than
through `Canvas::fill_rect()`, `line()` and the rest. OverlayUnidraw's
`OverlayPainter` subclasses it to draw images. So
Unidraw's drawing needs a Qt-backed `Painter` beside the Qt-backed
`CanvasRep` — section 4 inventories what that involves.

A single new `CanvasRep` implementation, translating `Canvas`'s calls
(`fill_rect()`, `line()`, `character()`, `image()`, ...) onto `QPainter`
inside a plain `QWidget::paintEvent()`, together with a 2.6 `Painter`
painting onto that same `QPainter`, serves **both** Unidraw's drawing
surface and any remaining Glyph-composed chrome simultaneously. There is no separate "port the canvas" problem and "bridge
the chrome" problem — it's the same one piece of infrastructure, used
wherever legacy Glyph-composed content still exists: the Unidraw canvas
today, plus any not-yet-ported Glyph panels (e.g. something in the shape of
`scrollfield`'s grid), each embedded as one `QWidget` region inside an
otherwise Qt-native window. As individual legacy panels get rewritten in
native Qt over time, they simply stop needing this path — nothing about the
substrate itself changes.

### Rejected alternatives (recorded so they don't get rediscovered)

- **Wrap live Qt chrome widgets as `Glyph` subclasses**, rendering them by
  drawing off-screen into a `QImage` and blitting through `Canvas::image()`.
  Rejected: throws away Qt's own accelerated compositing, costs a
  full-frame software copy on every repaint, and breaks anything that needs
  a genuine native window — IME, accessibility, GL/video widgets,
  correctly-timed cursor blink.
- **Give those wrapped widgets a real native window and reparent it** as an
  X11 child of an InterViews-owned window (classic foreign-window
  embedding). Gets native painting and native input for free, but is
  X11-specific — Wayland has no equivalent primitive, and Qt has been
  deprecating APIs like `QX11EmbedWidget` for exactly that reason. Defeats
  the actual goal of the port.

Both of these assumed the top-level window stays InterViews/X11-owned and
Qt content is the guest smuggled in. Avoiding X11 entirely requires the
opposite assumption, which is what sections 1 and 2 are built on: **Qt owns
the top-level window**, via its own portable QPA backend (X11, Wayland,
Win32, Cocoa alike), and legacy Glyph content is the guest, carried by the
Qt-backed `Canvas` above.

## 2. New chrome needs no bridge at all

Once Qt owns the top-level window, newly written chrome is just built
directly with native Qt widgets and layouts (`QPushButton`, `QMenuBar`,
`QLayout`, ...). No `Glyph` wrapping, no factory abstraction, no X11
anywhere in that path — new chrome doesn't need to participate in the
legacy `Glyph` tree at all.

This supersedes an earlier idea in this investigation: a `QtKit : public
WidgetKit` (paired with a `-Dqt_kit` build flag, mirroring
`motif_kit`/`openlook_kit`/`sgi_motif_kit`/`bw_kit`) that would return Qt
widgets wrapped as `Glyph`s from `WidgetKit`'s factory methods. That would
only matter if new chrome still needed to compose into a `Glyph` tree — it
doesn't, once Qt owns the window. `WidgetKit`'s existing Motif/OpenLook/
SGI-Motif/Mono selection (`src/InterViews/kit.c`) stays exactly as it is
today, serving only whatever legacy Glyph-composed content still exists
behind the Qt-backed `Canvas` from section 1. It isn't something that needs,
or benefits from, a Qt sibling kit.

## 3. Event-loop splicing

InterViews' `Dispatcher` (`Dispatch/dispatcher.h`) and Qt's
`QApplication::exec()` can't both be "the" outer loop in one process. One
has to own the process and drive the other as a guest.

**There's already a precedent for exactly this shape in the codebase.**
`ComTerpIOHandler` (`src/ComUnidraw/comterp-iohandler.{h,c}`) is explicitly
documented as "class for splicing comterp into Unidraw event loop": it
registers comterp's input fd with
`Dispatcher::instance().link(fd, Dispatcher::ReadMask, this)`, and whenever
that fd is readable, `Dispatcher` calls `inputReady()`, which cranks the
comterp REPL for one input line before handing control back. `Dispatcher`
never stops being the one true outer loop; comterp is a guest driven by
fd-readiness. This is the template for splicing anything into anything else
in this codebase.

**Given sections 1 and 2, the direction is effectively settled, not just
favored:** Qt owns the top-level window, which means Qt owns native input
delivery for both newly written chrome and the embedded legacy-`Canvas`
region. For any of that input to arrive anywhere, `QApplication::exec()`
has to be the outer loop. `Dispatcher` becomes the guest, spliced in the
mirror image of the `ComTerpIOHandler` pattern: a `Dispatcher` subclass
wraps each linked fd in a `QSocketNotifier` and each timer in a `QTimer`,
and those drive the `IOHandler`s (see the answers at the end of this
section).

One more piece of work this reframing surfaces: input landing on the
embedded legacy-`Canvas` `QWidget` needs translating from `QEvent` into
InterViews' `Event`/`Handler` dispatch for just that one region — Qt
delivers it natively as far as the widget boundary, but the legacy
`Glyph`/Unidraw code inside that region still expects InterViews `Event`s.
Native Qt chrome elsewhere needs no such translation; it handles its own
input entirely natively.

### `update()` is already the model for what this section proposes

`update()` is the command that already does, at REPL-script granularity,
what this section proposes doing at the event-loop level: pause execution
so that whatever's arrived — or arrives within a bounded `usec` window —
gets handled, then resume the script. Two implementations exist today,
differing in how far they reach, and both already cover Unidraw, comterp,
and Glyph events:

- Plain comterp's `update()` (`UpdateFunc::execute`,
  `src/ComTerp/ctrlfunc.c:508`) is a bounded single-pass poll of the ACE
  reactor: `ComterpHandler::reactor_singleton()->handle_events(timeout)`.
- comdraw's `update()` (`UpdateUnidrawFunc::execute`,
  `src/ComUnidraw/unifunc.c:111`) reaches further: it forces a repaint
  (`unidraw->Update(true)`), then temporarily reconfigures a timeout and
  calls `OverlayUnidraw::Run()` (`src/OverlayUnidraw/ovunidraw.c:130`),
  which is itself a `while (alive() && !session->done() && ...) {
  session->read(e, ...); ... }` loop — the same shape as the outer
  application loop, entered recursively from inside a comterp script that
  is already running inside that same outer loop (via the
  `ComTerpIOHandler` splice above).

**The Qt extension is the natural next step of this mechanism, not a new
one.** Once `Dispatcher` is a guest fed into Qt via `QSocketNotifier`s, a
single `QCoreApplication::processEvents(QEventLoop::AllEvents, timeout)`
call can replace both existing implementations at once: it covers Qt-native
chrome events directly, and Unidraw/comterp/Glyph events indirectly, since
`Dispatcher`'s own fds are just more `QSocketNotifier`s serviced on the way
through. `update()` goes from two mechanisms down to one.

### The reentrancy invariant this requires

Escape-and-resume only works if everything reachable from the call point
survives being reentered. That's not a risk to design around — it's the
actual content of building a foundational toolkit rather than a one-off
application, where getting this right is exactly the job. It has a concrete
precedent: comdraw's startup seed `update(1000000)` once triggered a
use-after-free where the reactor pump inside `update()` fired stdin's close
handler, and `ComterpHandler::destroy()` freed the live interpreter
(`if (comterp_->running()) delete_later(); else delete comterp_`) because
`running()` was false — even though that interpreter's own `execute()` call
was still on the stack above it. Fixed by adding a `running()` guard
bracket around the inline-eval `ComTerpServ::run` overloads so destruction
defers instead of freeing an object still executing. It was the second
occurrence of this same invariant being missed (the first was the
`ComTerpServ::runfile` reactor-reentrancy UAF, "worked example 2" in
`config/SANITIZE.md`) — a standing invariant the framework has to hold
everywhere `update()` (or its equivalent) can be called from, not a bug
that, once patched, stays patched by construction.

Qt sharpens this rather than avoiding it: `QCoreApplication::processEvents()`
is explicitly designed to nest to unbounded depth (it's how modal dialogs
work — an `exec()` called from a slot that's itself inside another
`exec()`). So the depth an `update()`-triggered pump can recurse to is no
longer "one level of splice," it's unbounded. Every object reachable from
anything an `update()`-triggered pump can invoke — including the new
`Dispatcher`↔`QSocketNotifier` bridge objects themselves — needs to hold
the same "defer my own teardown while I'm still on the stack" invariant.
That should be verified at the point each new bridge class is designed, the
same way `running()` verifies it for `ComTerpServ` today, not discovered
reactively per crash the way the last two instances were.

**The open questions, as the spike in `src/qtspike` answered them.**
Its `README.md` has the detail and the tests behind each answer.

**Does `Dispatcher` need a single-pass entry point safe to call from a
`QSocketNotifier` callback?** No. The splice runs the other way round:
nothing calls `Dispatcher::dispatch()` from a notifier. A `QtDispatcher`
subclass is installed with `Dispatcher::instance(Dispatcher*)`, and its
`QTimer`s call the `IOHandler`s directly, while its notifiers record the
fd and leave the handler to a posted event. `dispatcher.c` and
`iohandler.c` compile unmodified, because the virtuals Stanford left
(`attach`/`detach`, `startTimer`/`stopTimer`, `setReady`/`anyReady` and
the protected `dispatch(timeval*)`) are enough. Both public `dispatch()`
overloads land in `dispatch(timeval*)`. Overriding it makes a nested
dispatch, the kind `update()` and `Session::read()` do, into a nested
`QEventLoop`. That loop ends when a handler runs, when window input
arrives, or when the timeout passes. A zero timeout is a single
`processEvents()`. Two things don't carry over directly:

- **A handler that returns >0 needs a ready set of its own.** Its fd has
  to stop being polled until the handler returns 0, and the base class's
  `FdMask` is private to `dispatcher.c`.
- **`startChild()`/`SIGCHLD` isn't covered.** The base class catches
  `SIGCHLD` only around its own `select()`, which no longer runs.

**Which fds need `QSocketNotifier` wrappers?** Whatever is passed to
`link()`, with no wrapper per source. `attach()` is virtual, so comterp's
spliced stdin and any socket an `IOHandler` serves get a notifier
automatically.

The X11 connection drops out entirely. Qt owns the window-system
connection, and input arrives as Qt events, so the widget host calls
`QtDispatcher::wake()` for each event it delivers. That stands in for the
display fd, whose readiness under X ends a nested dispatch.

The fds that remain a question are the ones not on `Dispatcher` at all:

- **The ACE-lite reactor's.** comdraw, graphdraw and flipbook forward
  through `AceDispatcher` to it.
- **The fds ComTerp and DrawServ poll themselves**, by calling
  `reactor->handle_events()` directly.

In a Qt build the reactor is a guest too, and still the `Dispatcher`
through `AceDispatcher`, so nothing above it changes. Its one blocking
`select()` is `ACE_Reactor::wait()`, which a Qt build supplies:
`QtDispatcher::select()` puts a notifier on each fd, runs a `QEventLoop`
until one fires, input arrives or the time is up, and then asks the real
`select()` what is ready. The reactor keeps its own timers and dispatches
its own handlers, after the loop has returned rather than from inside a
Qt signal. So `update()`, `AceDispatcher` and DrawServ's polls all go
through one mechanism. An external libACE has no such hook, so a Qt build
uses the in-tree ACE-lite.

**Scoping the `QEvent`→`Event` translation against `Window::receive()`
and `Window::target()`.** Done, and it ports directly. The widget host
does what `Window::target()` does: it runs `Hit` at the pointer and
`Glyph::pick()` on the tree, and honors the grabber for everything but
keys. `hit.c` and `handler.c` compile unchanged. `EventRep` is plain data
that keeps X's conventions above it:

- **Keysyms:** the values are X keysyms (section 4, E).
- **Modifier and button masks:** X's bits, because `keymask()` is read
  raw. `comeditor.c` tests `Mod4Mask`.
- **Button state:** X's before-the-event reading, which `left_is_down()`
  callers rely on.

So the X numbering is part of the public `Event` API, not just its
keysyms, and `ivstd/keysyms.h` carries the masks and the modifier keysyms
as well.

A synchronous `Event::read()` loop works and repaints inside the loop. It
needs a queue the widget feeds while a reader waits, and in a full port
that queue belongs in a Qt `Display`.

What the public API still lacks:

- **A true unshifted lookup on Qt.** `Event::base_keysym()` answers it under
  X. Qt reports one shift level, so for anything but a letter the Qt
  version returns the symbol produced until it has platform layout data
  (section 4, E).
- **Caps Lock state.** Qt's modifiers don't carry it.
- **What `control_is_down()` means on a Mac.** Qt swaps Control and
  Command unless told not to. That is a decision for the port, not a
  mapping detail.

**Auditing the bridge classes for the reentrant-teardown invariant.**
Done for `QtDispatcher` and the widget host, under AddressSanitizer, by
`--reenter-test`. That test pumps nested dispatches from inside fd, timer
and window handlers, and tears each piece down while a caller is still on
the stack. What it established:

- **A handler that pumps sees its own fd again,** as it does under
  `select()`. The `running()` discipline stays each handler's own job; Qt
  doesn't take it over.
- **A notifier can be deleted inside its own signal.** `deleteLater()` is
  enough, even with deferred deletes forced at the nested level.
- **A handler can't be called from the notifier's signal.** Qt's Cocoa
  plugin delivers notifiers while it initializes `NSApplication`, but not
  timers or `quit()`, so a nested dispatch started there never ends.
- **Timers can be cancelled and rearmed from a nested dispatch,** because
  a timer leaves the table before its handler runs.
- **Posted work needs a context object whose lifetime matches its
  owner's.** A posted lambda that captured a since-deleted dispatcher was
  the one use-after-free the audit found.
- **A window can be destroyed under its own `event()`, at any depth.** A
  `deleteLater()` posted from a nested pump runs inside a later nested
  pump. So the host touches nothing after `handle()`, and
  `Event::handle()` holds a reference to the handler for the call.
- **The stack of nested waits belongs to the thread,** not to any one
  dispatcher.

`--reactor-test` does the same for the ACE-lite reactor as a guest: waits
nested in its handlers and in Qt's callbacks, and fds closed under an outer
wait. When one wait nests in another, the outer one returns as soon as the
inner has, so that the reactor starts over with its current fds.

`ComterpHandler` needs no Qt-side analog, but its teardown under a nested
`update()` is not yet audited on Qt. That comes with comdraw.

## 4. Where X11 reaches above InterViews

A Qt backend can replace `IV-X11` cleanly only if nothing above the
InterViews layers depends on X11 directly. Today several ivtools layers
do: they include `IV-X11`'s private headers to reach the `*Rep` objects
behind `Canvas`, `Window`, `Event`, `Display` and `Raster`, and some call
Xlib outright. Sealing that boundary is the first step of the port. It is
ordinary refactoring, useful on its own, and checkable by the existing CI
with X11 still underneath.

The window system has two backends to replace, not one:

- **InterViews 3.1** — `Canvas`, `Window`, `Event`, `Display`, `Font`,
  `Raster` and the rest, in `src/IV-X11` (about 7,900 lines over 13 files).
- **InterViews 2.6** — `Painter`, `Bitmap`, `Pattern`, in `src/IV-2_6`'s
  `xpainter.c`, `xbitmap2_6.c`, `xpattern.c`, `xevent2_6.c` and `xinter.c`.
  Unidraw draws through this `Painter`.

Both are Stanford layers: they get new backend implementations alongside
the X11 ones, not reshaping. Everything below is ivtools' own code, where
root-cause fixing applies.

The leaks fell into five kinds, listed hardest first. All five are
sealed.

### A. Rasters and the painter

Rasters are sealed. `OverlayRaster` and `GrayRaster` use only public calls:

- `Raster` can put off getting memory for its pixels (`allocate()`,
  `allocated()`), take a new size (`reset()`), report and set whether pixels
  have changed since the last flush (`modified()`), and store a pixel value
  directly (`poke_pixel()`) and read it back (`peek_pixel()`). `freeze()`
  drops the client's copy of the pixels of one that is done changing: on X a
  raster can hold a shared memory segment, and macOS allows 32 in all.
- `Display` gives the pixel value of a color (`find_pixel()`) and, on a
  display with a writable colormap, cells to put colors in (`alloc_cells()`,
  `store_cell()`). `alloc_cells()` is false on a display with fixed colors,
  which is every display Qt has.

`gray_init()` and `color_init()` still decide what goes in the cells, so
8-bit PseudoColor displays keep their gray and color ramps.

The painter is sealed. `OverlayPainter` works out a scaled or rotated
picture pixel by pixel, in a `Raster` of its own that it caches by
transform. The backend only puts a finished picture on the canvas, through
two methods of the 2.6 `Painter`:

- `RasterCopy()` copies a raster, untransformed, where the image's outline,
  the painter's clip rectangle and any clip polygon overlap, blending it if
  it is translucent;
- `RasterBounds()` gives the box around the part of the outline that shows,
  so that a hugely magnified image is worked out only there.

Both backends clip to the same pixels, since `QRegion` fills a polygon with
X's region code. The scaling and rotating loops are shared, so those match
too.

Pattern fills are sealed. `Color(const Color&, const Pattern&)` is a color
painted only where the pattern's bits are set, which the Pattern menu in
`OverlayUnidraw/ovkit.c` uses for its samples. On X the pattern's `Pixmap`
becomes the color's stipple; on Qt `Canvas` fills and strokes with a
texture brush.

### B. Double-buffer and damage-repair internals

Sealed. `Canvas` has public methods for both, each with an X11 and a Qt
implementation:

| Method | Does | Used by |
|---|---|---|
| `double_buffer()` | gives the canvas an off-screen buffer of its current size | `ovviewer.c` |
| `start_buffering()`, `finish_buffering()` | bracket drawing that isn't shown as it happens | `ovviewer.c`, `ovdamage.c` |
| `present()` | shows what was drawn, all of it or one rectangle | `ovviewer.c`, `ovdamage.c` |
| `start_repair()`, `finish_repair()` | confine drawing to the damage, then show it and clear the damage | `IVGlyph/figure.c`, `glyphs/morpher/morpher.c` |

The damage rectangle itself is the existing `damage_area()`.

Outside `start_buffering()`, drawing shows at once, as rubberbands and
selection handles need. On X that drawing goes to the window alone and the
buffer never holds it. On Qt the buffer is the only copy of the pixels, so
it does.

### C and D. Events, windows, fonts and selections

Sealed. The code above InterViews reads these through public methods, each
with an X11 and a Qt implementation:

| Method | Answers | Used by |
|---|---|---|
| `Event::pointer_pixel()` | the pointer in window pixels from the top-left | `ovunidraw.c`, `ovviewer.c` |
| `Event::is_configure()` | whether the window moved or resized | `ovunidraw.c` |
| `Event::base_keysym()` | the keysym without Shift applied | `Unidraw/editor.c` |
| `Window::pposition()` | the window's last known position in screen pixels | `ovunidraw.c`, `ovviewer.c` |
| `Window::dump()` | an image of the window written to a file: `xwd` format on X, PNG on Qt | `ovcmds.c` |
| `SelectionManager::request_text()`, `requested_text()` | the selection as text, asked for and then collected | `InterViews/field.c` |
| `Font::print_name()` | the font's print name, beside the existing `size()` | `ComUnidraw/grfunc.c` |

`Window::receive()` finds the `SelectionManager` an X selection event names,
so the clipboard is answered as the primary selection is, with no help from
`IVGlyph/textwindow.c`.

The Qt side has no print name to give yet, and `Font::print_name()` returns
nil there.

### E. Key symbols

`Event::keysym()` is public API, and the values it returns are X keysyms.
That numbering stays the toolkit-independent vocabulary. It is a de facto
standard beyond X11 — xkbcommon, and with it Wayland, uses the same values —
so the X11 backend passes keysyms through unchanged, and a Qt backend
translates `Qt::Key` plus modifiers to those values inside
`Event::keysym()`.

The code above InterViews that interprets them (`ComUnidraw/comeditor.c`,
`IVGlyph/textview.c`, `ComGlyph/comtextview.c`, `OverlayUnidraw/ovkit.c`)
takes the `XK_*` names from `src/include/ivstd/keysyms.h`, an ivtools-owned
header with the same names and values as X11's, not from X11's own headers.

`Event::base_keysym()` is separate from `keysym()` because
`Unidraw/editor.c` always binds the unshifted symbol, while `keysym()` picks
one by Shift.

### What the Qt side asks of A and B

The spike gives B a second backend to design against. A it touches only
from outside, since rasters were out of its scope.

**B. Drawing has to be valid outside a repaint.** A `QPainter` can paint
a widget only inside `paintEvent()`. In the spike, a `Canvas` call made at
any other time is dropped. Unidraw's direct drawing needs it:

- **Rubberbands** draw straight onto the canvas with XOR between events.
- **The 2.6 `Painter`** draws whenever it is called. dclock, for one,
  draws its digits from a timer.

So the buffer belongs to the canvas, and drawing calls target it at any
time. It is a `Pixmap` under X and a `QImage` under Qt, which
`paintEvent()` copies to the widget. Qt already double-buffers every
widget, so the Qt side never chooses between front and back buffers:
`front_buffer()`/`back_buffer()` are X-side detail. Qt can repaint a
widget for its own reasons, so from `start_buffering()` to
`finish_buffering()` the widget copies a second image, holding the pixels
as last presented.

The rest maps directly:

- **`present()` of a rectangle** is `update(QRect)`, after copying it to that
  second image while buffering.
- **The damage** is a rectangle the rep keeps, widened to whole pixels.
- **`start_repair()`/`finish_repair()`** hold a `QPainter` on the image,
  clipped to the damage. A 2.6 `Painter` drawing during a repair uses it
  too, its own clip narrowing the damage.

Rubberbands draw through the 2.6 `Painter`, which does XOR on the image
with `QPainter`'s raster operations. Unidraw's own rubberbands work this way
in idraw.

**What of `CanvasRep` is X-specific.** The Qt rep needed only the
widget, the active painter, the pixel size and points per pixel, a
transformer stack, the current path, and a clip stack. Everything else in
`xcanvas.h` is X detail that stays inside `IV-X11`:

- `GC`s;
- `XDrawable`s;
- `Region`s;
- the stipple `Pixmap`;
- the pixel value;
- the `XFontStruct`;
- the text and path render buffers.

**A. The raster interface should hand over an image, not pixels to
push.** The Qt `Raster` and `Bitmap` exist, and the 2.6 `Painter` and
`Canvas` draw them. What that means for OverlayUnidraw:

- **The pixel store is a `QImage`** in `Format_RGB32`, owned by the raster.
  Pixel access is direct memory, with no `XGetImage` round trip to cache
  against.
- **The per-pixel loops stay in `ovpainter.c`,** working on `Raster`s, so
  scaled and rotated images have the same pixels on both. `QPainter` does
  the last step, the clipped copy.
- **`flush()`/`flushrect()` become damage** on the canvas that shows the
  raster, with no server pixmap to update.
- **The PseudoColor colormap code has no Qt counterpart:** `alloc_cells()`
  is false, as on a TrueColor X display.

So A's interface wants three things from each backend:

- an image it can read and write;
- a "copy this raster with this clip" call;
- a "this rectangle changed" call.

### Outside the port

- `src/ivxt` embeds InterViews in Xt/Motif. It is X11-only by definition
  and stays out of a Qt build.

### Order of work

1. C, D and E: done.
2. B, the public `Canvas` additions: done.
3. A, pattern fills, rasters and `OverlayPainter`: done.
4. idraw, which links nothing above UniIdraw and so doesn't wait for A: runs on Qt.
5. drawtool, with the ACE-lite reactor as its `Dispatcher`: runs on Qt.
6. comdraw, which adds stdin and `update()`, and then drawserv.
7. Then the Qt work is backends only — a Qt `CanvasRep`/`Window`/`Event`
   for 3.1 and a Qt `Painter` for 2.6 — with nothing above them changing.

### iOS, if it becomes a target

Qt supports iOS, but sealing the X11 boundary is not sufficient for it:
iOS has no `fork`/`exec` (comterp's subprocess features and
subprocess-driven tests), sandboxed file paths, restricted background
networking (`comterp_listen`, DrawServ), touch input in place of Unidraw's
three-button mouse model, and Qt-for-iOS licensing that pushes App Store
distribution toward a commercial license.
