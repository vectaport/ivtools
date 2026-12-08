# comdraw examples

Runnable comdraw scripts that demonstrate graphical scripting — unlike
`../tests/`, these are not pass/fail tests (none return an `ok` boolean,
none are registered in `run_all.comt`); they are meant to be watched and
played with.

Run any of them from the repo root with:

```
comdraw -runfile src/comdraw/examples/<name>.comt
```

The script draws its picture, then leaves you at the `(comt)` prompt with
the drawing (and any funcs the script defined) live in the session.

## The examples

- **petals.comt** — six closed-spline petals in a ring, then a spin
  animation: the whole picture is grouped (`group()`) so `rotate()`
  pivots about the shared center, paced by `update(usec)`.
  *The script is the picture.*

- **zoomap.comt** — a zoo map you can ask questions.  Every animal
  carries facts attached with `setattr()` (`:name :legs :eats :moves`)
  or one at a time by dot-assignment (`pig.legs=4`);
  typed queries walk the component tree (`frame()`, `at()`, dot-access)
  and flash the matches (`select()` + `update()`).  Try `zoohelp()`,
  `who("swims")`, `haslegs(4)`, `countlegs()`, `dance()`.  Written to be
  buildable-along by a kid: the drawing is the database, the queries are
  one-screen funcs.  *The drawing is the datastore.*

- **spirograph.comt** — the toy with the gear-ring and the pen-hole
  wheel, driven from the prompt: `spiro(R r d)` takes the same teeth
  counts as the real thing (`:epi` rolls outside; try `gallery()`,
  `surprise()`, `spin()`, `spirohelp()`).  Each curve is ONE
  `closedspline()` from a computed point list — no interpolation solve
  needed, because a spirograph is a sum of two circular harmonics and
  sampled sinusoids are eigenvectors of the B-spline's (1,4,1)/6 knot
  filter: divide each radius by its eigenvalue `(2+cos wh)/3` and the
  spline lands exactly on the true curve at every knot, ~10 control
  points per harmonic cycle.  Every curve remembers its parameters via
  dot-assignment (`curve.R=96` — `setattr()` spelled as plain
  assignment), and `recipes()` prints back the re-typeable `spiro()`
  command for each.  `orbit()` then turns the curves into planets:
  spring-gravity toward the shared center of gravity, short-range
  repulsion when they bump, each spinning on its own axis.
  *The prompt is the control panel.*

- **etchasketch.comt** — two knobs, one pen, no lifting.  `h(n)` and
  `v(n)` turn the knobs (the knob graphics visibly rotate — each is an
  ellipse grouped with its tick mark so the tick orbits the axle, the
  petals.comt trick), each turn etches one line segment, the pen clamps
  at the glass edges, and `shake()` wiggles the toy and erases only the
  graphics tagged `kind="etch"`.  Pen state escapes the knob funcs with
  `local(penx)=` — the session-scope escape from LANGUAGE.md's scoping
  rules — and a knob turn is just the expression `h(3)`, so anything
  that can send an expression can turn a knob: a second player over
  `remote()`, or a trackball daemon split into two axes piping deltas.
  *The knobs are the wire.*

- **lastkey_keytest.comt** — not a toy, a diagnostic: an interactive,
  manual test of `lastkey()`'s full key vocabulary — Esc/Tab/Backspace/
  Enter/Space/Delete as their own C character literals; every printable-
  ASCII key (letters, digits, and all punctuation: brackets, braces,
  parens, quotes, colon/semicolon, comma/period, every shifted-numeric
  symbol) as itself; F1-F12/Home/End/PgUp/PgDn fixed, shift-blind; arrows
  and Insert case-varying, shift/caps-lock signaled by uppercasing the
  name — `"UP"`, `"INS"` — rather than a prefix. Requires a human pressing
  real keys — there's no way to script X11 keyboard events reliably
  enough to automate it — so it stays here rather than in
  `run_all.comt`/CI. Re-run it by hand whenever `ComEditor::keyname()`
  changes. `keytest()` for plain keys, `lastkey_shiftcapture()` for the
  `:shiftcapture`-captured versions.

- **carousel.comt** — a coverflow-style photo carousel: 5 visible slots in
  an arc, the center one full-size, the rest shrinking and dropping as they
  recede.  Builds the photo library, lays out the first 5, and leaves a
  `carousel` object behind; calling `carousel.next()` slides everything one
  slot forward, retires the front photo past the back, and spins the next
  library photo in to fill the gap (`trans()` + `front()` under an
  `update(usec)`-paced animation loop, same primitives DrawServ already
  relays between linked editors — see `src/DrawServ/HACKING.md`).  `next`
  is a func value parsed once, when `carousel` is built, so repeating
  `carousel.next()` never re-reads or re-parses a file the way repeating
  `run(...)` would; the deck lives as fields on `carousel` itself, since a
  func's plain assignments only persist back into fields of the same
  attrlist it was called through (same idiom as `zoomap.comt`'s `zoo`).
  Advancing is driven from outside rather than by an internal loop inside
  `next()`: nesting the animation's own `for`/`while` in one more `for()`
  was observed to hang comterp's postfix re-evaluation.  *The slot is the
  seat; the photo just circulates.*

- **quotecard.comt** — a random quote from the web, typeset on a card.
  A `curl | jq | fold` pipeline is read through `open(:pipe)`, and
  `list(substr($$pp "\n" :nonil))` turns its output into a list of
  clean lines in one expression; each line becomes a `text()`, centered
  on the card by comparing `center()` of the two graphics.  `newquote()`
  swaps in another (deleting only graphics tagged `kind="quote"`),
  `slideshow(n)` runs a few.  Quotes are fetched 50 at a time and saved
  in `~/.cache/quotecard.json`.  Needs `curl`, `jq`, and a network
  connection.  *The shell is just another stream.*

- **rast.comt** -- no graphics yet, the imaging-side building block: a
  sliding row-window over a packed `string(w*h UIntType)` raster, sized
  for kernel filters (blur, sharpen, edge detection) without ever
  materializing the whole window at once. `rast.sldwin` holds only the
  rows the current kernel height needs around the row being processed;
  `rast.krnorig` is that row's index within `rast.sldwin`. Calling
  `rast.advance()` once per output row grows the window from nothing at
  the top edge, holds it steady in the middle, and shrinks it again at
  the bottom -- the column direction gets edge handling for free from a
  plain `@` index (past a string's length is nil, same as a stream past
  its end), but the row direction is bulk-loaded a whole row at a time,
  so it tracks its own grow/shrink state explicitly instead.
  *The window is just the rows you actually need.*

- **shorebirds.comt** — Pacific Sanderlings in flight.  `flightdemo()`
  glides one bird along a sine-wave path, banking into its own tangent
  (`atan2()` of the path's slope) and flapping as it goes; every move,
  turn and wingbeat is one absolute `trans(... :set)`, carousel.comt's
  no-drift idiom.  `murmurate(n steps)` then flies a flock: each bird
  steers only by its own small neighbor set (alignment, cohesion,
  separation), and that nearest-neighbor graph is never recomputed
  globally — a bird drops neighbors that drift out of range and picks
  up closer ones its neighbors introduce, gossip-style.  Each
  `flock.tick()` computes every bird's next state from last tick's
  committed state, then commits them all at once, so no bird ever sees
  another's half-updated position.  *Nobody sees the whole flock.*

zoomap.comt is the reference implementation of the "Askable Map"
pattern; the genre write-up (anatomy, error pedagogy, design rules,
the drawserv distribution path) is `doc/SPATIAL-APPLICATIONS.md`.
