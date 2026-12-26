# comdraw Test Suite

See `src/comterp_/tests/TESTING.md` for the full coverage taxonomy,
scoring methodology, and scripting conventions (label format, `ok=ok&&(...)`
accumulation, the five LLM-authoring rules, intentional-error handling).
This document covers only what is different or additional at the comdraw
layer.

## What is Different Here

comdraw is comterp plus graphics in one process: no sockets, no separate
server to launch. That makes these closer to unit tests than the `drawmo`
integration suite in `src/drawserv_/tests/` -- but unlike plain `comterp_`
scripts, they exercise commands that touch a real GUI canvas (`select()`,
`group()`, raster paint, editor style state), so they need a mapped X11
window, not just an interpreter.

comdraw's startup seed `update()` (`src/comdraw/main.c`) realizes the
canvas before any `-runfile`/`-runexpr` script or interactive input runs,
so the window is already mapped by the time a test's first `select()` or
`group()` call needs it -- no explicit wait is required.

## Running Tests

```bash
comdraw -stdin_off -runfile src/comdraw/tests/run_all.comt   # scripted/CI
comdraw -runfile src/comdraw/tests/run_all.comt               # interactive
comdraw -runexpr 'run("src/comdraw/tests/run_all.comt");exit'
run("src/comdraw/tests/run_all.comt")                          # from the prompt/socket
```

Use `-stdin_off` for non-interactive runs: with stdin closed
(piped/backgrounded) comdraw quits on the stdin EOF instead of blocking on
a prompt that will never get input. CI (`.github/workflows/ci.yml`) runs
the `-runexpr ... exit` form headless under `xvfb-run -a`, with a
"substituting fixed font" guard for missing X core fonts on the runner.

Each script accumulates into `ok` and returns it; `run_all.comt`
aggregates all scripts' results into its own `ok` and prints a final
pass/FAIL summary line. There is no separate orchestrator here (unlike
`drawmo` for DrawServ) -- `run_all.comt` itself is the entry point.

## Test Inventory

| script          | funcs                                                                 | covers |
|-----------------|------------------------------------------------------------------------|--------|
| pixelfunc.comt  | raster() peek() poke() pokeline()                                     | packed-int and r,g,b/r,g,b,a tuple forms for pixel read/write, round-tripped through peek() |
| gsexim.comt     | select() at() export() import()                                        | graphic-state export/import round-trip in-process: export(:string :percomp)'s string is the command that recreates the graphic |
| group.comt      | rect() select() group() ungroup() size()                              | group() collapses a selection into one group graphic; ungroup() dissolves it back |
| gsget.comt      | brush() pattern() patternmask() colors() colorsrgb() font() fontbyname() | bare (no-arg) getters return the literal that reproduces the editor's current default; set-then-get round trips |
| dotattr.comt    | dot-assign dot-read setattr() frame()                                 | `comp.key=val` as sugar for `setattr(comp :key val)`, coexisting with explicit setattr() calls |
| lastkey.comt    | lastkey() keyname_test() help() index()                               | registration, `:reset`/`:shiftcapture` state, the XF86-keysym/SUPER_FLAG regression, a naming-vocabulary smoke test, and keyname_test()'s hidden-from-help() status; see its own header for why `lastkey()`'s actual keypress path can't be scripted headlessly |
| paste.comt      | paste()                                                                | `paste()` requires `parent()==nil`, refusing to double-append an already-parented graphic, and refuses a non-compview argument rather than casting one |
| rasterrgb.comt  | raster(:rgb ...)                                                       | flat/nested/packed pixel-value forms, told apart by element count against w*h |
| zoomap.comt     | zoo.who() zoo.haslegs() zoo.countlegs() zoo.dance() zoo.help() dot-chaining | integration coverage for the `examples/zoomap.comt` kid demo -- find by name/motion/food, chain straight into a found graphic's facts with no `attrlist()` wrapper, an empty result and the natural next mistake of dotting into it unwrapped, and the persisting `:asked` field across self-bound method calls |
| spirograph.comt | spiro() gallery() surprise() recipes() spin() orbit() orb3d() clearpaper() oops() | integration coverage for the `examples/spirograph.comt` kid demo -- basic/`:epi`/`:color`/`:cx`/`:cy` spiro() variants, the three friendly-error branches, gallery()/recipes()/surprise(), the two SECRETS (dot-write persistence, `curve.recipe()`), orbit()/orb3d() both too-small and for real, and orb3d();orb3d() true-position continuity across calls |
| deletestream.comt | delete() rect() ellipse()                                            | `delete($$frame)` -- clearing the whole canvas by feeding delete() a stream directly instead of looping with at()/delete() by hand; empty-canvas no-op and a real multi-graphic clear |
| import.comt     | import()                                                               | reading a drawtool-format file from disk (not the in-process export(:string)/run(:str) round-trip gsexim.comt covers) -- a recognized top-level object imports promptly, and an unrecognized one fails the read and returns rather than hanging |
| importgs.comt   | import() export() children() brush() colors() pattern() font() | importing graphics that leave out graphic state -- every shape survives with none at all, what is missing is filled from the editor's current brush, pattern, colors and font exactly as `rect()` would, state the file supplies is kept, state an enclosing `picture()` supplies is inherited rather than overridden, and text given a default font stays where the file put it, including after being saved and read back |
| opengs.comt     | export() select() at() size()                                          | opening such a file as the document, from the command line -- every shape survives with no graphic state, missing state is filled in and supplied state kept; the Open and Revert dialogs share the code but need a user to click them |
| frontback.comt  | front() back() delete() rect()                                         | front()/back() reject a wrong-typed argument and a view whose comp is already gone (deleted) instead of appending it to the Clipboard, returning nil in both cases; a live graphic still works normally afterward |
| carousel.comt | trans() front() raster() mod() carousel.next()                            | integration coverage for the `examples/carousel.comt` coverflow demo -- front slot widest and centered with side slots shrinking symmetrically, `carousel.next()` rotates the deck and every slot converges back to the same target geometry regardless of which photo now occupies it, and repeated advances wrap the photo library instead of erroring |
| quarterpusher.comt | pusher.pushstep() pusher.drop() growkeep() trimkeep()                  | integration coverage for the `examples/quarterpusher.comt` coin-pusher demo -- coinlayer's child order keeps the table behind every coin, growkeep()/trimkeep() (the wobble-preserving growgroup()/trimgroup() wrappers) never bake coinlayer's live wobble into a stationary graphic's own transform across repeated drops and falls, and a coin reaching the cliff falls cleanly (trimgroup()-before-delete(), no group corruption) |
| attreditundo.comt | attredit_test() undo() redo() undoable() setattr()                      | the attribute dialog's edit as a command: replace semantics (a key left out of the new list goes away, where `setattr()` merges), an undo step that restores the whole prior list, one call being one step however many keywords it wrote, one component's undo leaving another's list alone, `attredit_test()`'s hidden-from-`help()` status, an undo snapshot that survives a later write through an array the edit shared with the caller, and a non-compview object argument returning nil rather than crashing; see its own header for why the widget half stays manual |
| announdo.comt | annoedit_test() undo() redo() undoable()                                 | the annotation edit as a command: one free-text string per component (a second edit replaces it outright, there being nothing to merge), undo restoring the prior string rather than clearing it, `:clear` as the undoable way to remove one, one edit being one step, and one component's undo leaving another's annotation alone; `annoedit_test()` reads as well as writes, since nothing else exposes an annotation to a script, and rejects a non-compview object argument |
| setattrundo.comt | setattr() undo() redo() attrlist() | the scripted attribute write as a command: `setattr()` builds its SetAttrCmd through the same kit factory the dialog uses, so one call is one undo step however many keywords it writes, undoing the write that first created an attribute removes it rather than zeroing it, one component's undo leaves another's list alone, `setattr()` merges where the dialog replaces, and a non-compview object argument returns nil rather than being cast to a view.  Also the three writes that are refused rather than performed: a value holding the component's own list is refused outright, while a comp outside the document -- taken out by `undo()`, or never pasted under `pastemode(1)` -- takes the write in place with no command logged; plus a func merged in taking the component's list as its home |
| dotattrundo.comt | dot-assign dot-read undo() redo() setattr() attrlist() func() | `comp.field=val` as a command: the dot can't see the value, so in lhs context it hands back the completing func with [compview, field] and AssignFunc appends the value -- one SetAttrCmd serves both spellings.  Covers the write's return value and single undo step, undo removing a created attribute vs. restoring a prior one, a write through a func-frame binding, a variable of the field's own name not shadowing it, `attrlist(comp)` being the component's own list rather than a copy, and the three places the lhs hook must not fire (a method call, a read, a plain attrlist).  Also what a write through a command must not do: build one for a comp outside the document, whether `undo()` removed it or `pastemode(1)` never pasted it (the write merges in place instead, logging nothing), and store the component's own list into itself (refused outright).  Plus the func home the write sets.  dotattr.comt covers the read/write behavior itself |
| dupattr.comt | dup() select() at() setattr() children() group() delete() | duplicating a component gives the duplicate its own array, nested array, attrlist, and object attribute values rather than the original's, at every depth of the component tree (a duplicated group's children included) and of the value itself (an attrlist value's own values included), with sharing still available as the explicit act of assigning one component's attribute to the other's.  Also a list two of the component's attributes hold, which is duplicated once so the copy's own sharing is what the original's was, and a ref whose component has been destroyed, which leaves the attribute holding a subjectless view and must duplicate rather than crash; see its own header for why a stream value, which takes the same duplication branch, has no script route into an attribute list |
| hidden.comt | rect() hide() show() setattr() undo() redo() export() run() pastemode() paste() attredit_test() hiddenflag_test() | the `:hidden` attribute as what hides a graphic: a constructor keyword hides it from the start, `hide()`/`show()` write the attribute as one undoable step (undoing the write that created it removes it and shows the graphic), the dot, `setattr()` and the dialog's replace all move the graphic with it, and the exported script carries it so running that script -- what a DrawServ peer does with a pasted comp -- builds the graphic hidden; a comp outside the document hides in place and stays hidden once pasted.  `hiddenflag_test()` is the test-only read of the graphic and view hide flags |
| picture.comt | picture() export() run() group() ungroup() undo() redo() pastemode() paste() annoedit_test() | `picture()` as the command a group exports as: children build unpasted and land only in the group, the paste is one undo step, and the exported text of a group -- nested, styled, transformed, annotated, or made by `group()` -- rebuilds one that exports identically.  One case holds every leaf with a create command and is read back in a panned and zoomed viewer, so anything the text left to the editor would show.  Also the DrawServ spelling (`rectangle()`), `pastemode(1)`, an empty group, evaluation inside a func, and the refusals: a child already parented, not a graphic, or given twice makes no group, and the call discards what it built unless a variable holds it |
| colorundo.comt | colors() undo() redo() select() group() export() | undoing a color change puts back the colors and background fill the graphic had, compared by export string: a group with neither of its own goes back to leaving both to its children, redo reapplies the change, and a `:fillbg 0` graphic with a visible background color stays unfilled |
| pasteundo.comt | paste() undo() redo() delete() dup() group() ungroup() export() | a graphic a logged command holds out of the document can be pasted back, and outlives that command: after an undone create, `delete()`, undone `dup()`, undone `group()`, and `ungroup()`, through the redo half being cleared and the undo half reaching its depth cap.  Also two commands holding the same graphic at once, where discarding one leaves it for the other's undo |
| importtiff.comt | import() peek() | TIFF files in either byte order -- uncompressed, PackBits and LZW, in strips and in tiled separate color planes -- import with the right colors the right way up, and a file cut short imports as nil |

`run_all.comt` runs these in the order above, each wrapped in
`if(run("./script.comt") :then ... :else ...;ok=false)`.

## What Belongs Here vs comterp_/tests vs drawserv_/tests

- Purely interpreter-level behavior (no graphic on screen, no editor state)
  belongs in `src/comterp_/tests/`, not here -- it doesn't need a window and
  runs under plain `comterp`.
- Graphical scripting that needs a live comdraw canvas but never leaves the
  process -- create/select/style/export a graphic, dot-assign attributes,
  read pixels -- belongs here.
- Anything that requires two live processes talking over a socket (`remote()`,
  distributed drawlink/select-lock propagation) belongs in
  `src/drawserv_/tests/`, driven by `drawmo`. A single comdraw process has no
  peer to talk to.
- Commands that need a real X11 KeyPress/ButtonPress event (not just a mapped
  window) -- `lastkey()`'s own return value, for instance -- can't be
  scripted in any of the three suites: there's no XTest under CI's `xvfb`.
  The pattern for covering these as much as possible without one: add a
  TEST-ONLY command that calls the same production logic directly with
  synthetic input, bypassing the event source (see `keyname_test()`,
  `src/ComUnidraw/unifunc.h`/`.c`, and `ComEditor::keyname()` in
  `src/ComUnidraw/comeditor.c`), and mark it `hidden` (see
  `ComFunc::hidden()`/`ComTerp::add_command()`'s `hidden` argument) so it
  doesn't clutter `help()` for ordinary driving-script authors. Pair it with
  a `*_keytest.comt` example under `src/comdraw/examples/` (manual,
  human-at-a-keyboard, deliberately excluded from every automated suite) for
  the coverage no script can reach.

## Adding a New Test

1. Write `funcname.comt` following the header/`ok`/label conventions in
   `src/comterp_/tests/TESTING.md`.
2. If the script needs the GUI (`select()`, `group()`, raster paint), no
   extra setup is needed -- comdraw's startup `update()` has already mapped
   the window by the time the script runs.
3. Register it in `run_all.comt`:
   ```
   if(run("./funcname.comt")
     :then print("pass: funcname\n")
     :else print("FAIL: funcname\n");ok=false)
   ```
4. Add a row to the Test Inventory table above.
