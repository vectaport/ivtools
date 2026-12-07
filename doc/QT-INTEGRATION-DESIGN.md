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
`OverlayPainter` subclasses it and adds more direct Xlib of its own. So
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
mirror image of the `ComTerpIOHandler` pattern: wrap `Dispatcher`'s fd set
in `QSocketNotifier`(s) and call into `Dispatcher::dispatch()` (or a
non-blocking/single-pass variant, if one exists or needs to be added) from
the notifier callback.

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

**Open questions to resolve when this work starts:**
- Does `Dispatcher` have (or need) a non-blocking/single-pass entry point
  safe to call from inside a `QSocketNotifier` callback, given its normal
  mode is presumably a blocking `select`/`poll` loop? Needs to be checked
  against the actual `Dispatch/dispatcher.c` implementation.
- Which fd(s) does `Dispatcher` actually track that would need
  `QSocketNotifier` wrappers (X11 connection, comterp's own spliced-in fds,
  anything else registered via `link()`)?
- The `QEvent`→InterViews-`Event` translation for the embedded
  legacy-`Canvas` region: scope it against `Window::receive(const Event&)`
  and `Window::target(const Event&)` (`src/include/InterViews/window.h`)
  once this work starts.
- Audit every new bridge/handler class introduced by this splice (the
  `Dispatcher`↔`QSocketNotifier` adapter, any Qt-side analog of
  `ComterpHandler`) for the same reentrant-teardown invariant `running()`
  established for `ComTerpServ`, given nesting depth is now unbounded.

Not resolved here. Revisit when the Qt work actually begins.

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

The leaks fall into five kinds. A through D are listed hardest first, and
the suggested order of work is the reverse; E, key symbols, is small and
belongs with the early work.

### A. Rasters and the painter

| File | X11 use |
|---|---|
| `OverlayUnidraw/ovpainter.c` | About 54 Xlib calls, all raster-related: an `XImage` cache keyed by transform, `XGetImage`/`XPutImage` pixel loops for scaled or rotated raster drawing, region clipping (`XPolygonRegion`, `XIntersectRegion`), stencil pixmaps. Concentrated in `OverlayPainter::DoRasterRect` and its helpers. |
| `OverlayUnidraw/ovraster.{c,h}` | About 26 calls. `flush()`/`flushrect()` push the image to a server `Pixmap`. `gray_init()`/`color_init()` allocate writable colormap cells with `XAllocColorCells`/`XStoreColor`, which only means something on 8-bit PseudoColor displays. |
| `OverlayUnidraw/ovrestimage.c` | `XBlackPixel`, `XGetPixel` and `find_color` for pixel readback. |
| `OverlayUnidraw/grayraster.c` | One `XPutPixel`, plus `RasterRep` fields (`modified_`, `pheight_`). |
| `OverlayUnidraw/ovkit.c`, `GraphUnidraw/graphkit.c` | Store a pattern's `Pixmap` directly into a color's `stipple_`. |

Fix: a raster interface in OverlayUnidraw — pixel access, flush, blit with
a transform and clip — with one X11 implementation, so a Qt one can sit on
`QImage`. The PseudoColor colormap code is likely dead on every current
display and can go behind that interface rather than being ported.

### B. Double-buffer and damage-repair internals

| File | X11 use |
|---|---|
| `OverlayUnidraw/ovviewer.c` | Writes `CanvasRep` directly: `unbind()`/`bind()`, `clip_`, swapping `xdrawable_` between `copybuffer_` and `drawbuffer_`, `swapbuffers()`. |
| `OverlayUnidraw/ovdamage.c` | `XCopyArea` from draw buffer to copy buffer, and swaps `xdrawable_`. |
| `IVGlyph/figure.c`, `glyphs/morpher/morpher.c` | `CanvasRep::damage_`, `start_repair()`, `finish_repair()`. |

Fix: a few public `Canvas` methods — draw to the back buffer, copy back to
front, read the damage rectangle. `Canvas` is a 3.1 class, so this is a
small additive change to a Stanford layer.

### C. Raw XEvent reads

| File | X11 use |
|---|---|
| `OverlayUnidraw/ovunidraw.c` | `ConfigureNotify`; `xmotion.x`/`.y`; `WindowRep` geometry. |
| `OverlayUnidraw/ovviewer.c` | `MotionNotify` and `EnterNotify` coordinates; `WindowRep`. |
| `ComUnidraw/comeditor.c` | `KeyPress` type. |
| `Unidraw/editor.c` | `KeyPress` plus `XkbKeycodeToKeysym`. |

Fix: most of these read what the public `Event` API already provides
(`type()`, `pointer_x()`, `keysym()`), so the rewrite is mechanical.
`ConfigureNotify` needs a resize event type or callback.

### D. One-offs

| File | X11 use | Fix |
|---|---|---|
| `OverlayUnidraw/ovcmds.c` | Shells out to `xwd -id <xwindow_>` for a screen dump | A backend method, or render the canvas to an image |
| `ComUnidraw/grfunc.c` | `XLoadQueryFont`, `XGetFontProperty` to resolve a font's name and size | A font query on the `Font` API |
| `IVGlyph/textwindow.c` | Handles `SelectionRequest`/`SelectionNotify` by atom name | Belongs inside `IV-X11`'s selection code |
| `OverlayUnidraw/ovipcmds.c`, `ovpainter.h`, `ovraster.h` | Private headers included for types only | Drop or forward-declare once A is done |

### E. Key symbols

`Event::keysym()` is public API, but the values it returns are X keysyms,
and the code that interprets them names those values through X11's own
headers:

| File | X11 use |
|---|---|
| `ComUnidraw/comeditor.c` | `<X11/keysym.h>`; about 31 `XK_*` constants (arrows, modifiers and others). |
| `IVGlyph/textview.c` | `<X11/keysymdef.h>` under `XK_MISCELLANY`; about 18 `XK_*` constants in its key map. |
| `ComGlyph/comtextview.c` | The same pattern as `textview.c`; about 18 `XK_*` constants. |
| `OverlayUnidraw/ovkit.c` | `<X11/keysym.h>`; 6 `XK_*` constants. |

Fix: keep X keysym numbering as the toolkit-independent vocabulary. It is
a de facto standard beyond X11 — xkbcommon, and with it Wayland, uses the
same values — so the X11 backend passes keysyms through unchanged. Serve
the constants these files use from an ivtools-owned header, so nothing
above InterViews includes X11 to get them. A Qt backend translates
`Qt::Key` plus modifiers to those values inside `Event::keysym()`.
`Unidraw/editor.c`'s `XkbKeycodeToKeysym(..., 0, 0)` (C above) is not a
plain `Event::keysym()` call: it always takes the unshifted symbol, while
`Event::keysym()` picks one by Shift. It needs a public `Event` method that
keeps the unshifted lookup.

### Outside the port

- `src/ivxt` embeds InterViews in Xt/Motif. It is X11-only by definition
  and stays out of a Qt build.
- `InterViews/field.c`, `menu.c` and `printer.c` include X11 headers; as
  Stanford code they are handled by the backends, not reshaped.

### Order of work

1. D, C and E: about two dozen small, mechanical sites.
2. B: the public `Canvas` additions.
3. A: the raster interface, where most of the effort and risk sits.
4. Then the Qt work is backends only — a Qt `CanvasRep`/`Window`/`Event`
   for 3.1 and a Qt `Painter` for 2.6 — with nothing above them changing.

### iOS, if it becomes a target

Qt supports iOS, but sealing the X11 boundary is not sufficient for it:
iOS has no `fork`/`exec` (comterp's subprocess features and
subprocess-driven tests), sandboxed file paths, restricted background
networking (`comterp_listen`, DrawServ), touch input in place of Unidraw's
three-button mouse model, and Qt-for-iOS licensing that pushes App Store
distribution toward a commercial license.
