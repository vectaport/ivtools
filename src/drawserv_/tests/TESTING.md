# DrawServ Test Suite

See `src/comterp_/tests/TESTING.md` for the full coverage taxonomy,
scoring methodology, and scripting conventions. This document covers
only what is different or additional at the DrawServ layer.

## What is Different Here

DrawServ tests are **integration tests**, not unit tests. They require:

- A working X11 display (drawserv opens a window on startup)
- `drawserv`, `comterp_listen`, and supporting binaries on `PATH`
- `lsof` or `nc`, and `perl`, for port probing (falls back gracefully)
- Free TCP ports in the 20000+ range

Tests are not `.comt` scripts run directly under `comterp`. They are
run via the `drawmo` orchestrator, which is itself a ComTerp script
(`#! /usr/bin/env comterp_listen`) that launches live drawserv
instances, communicates with them via `remote()` over TCP, and shuts
them down. Each test function manages its own process lifecycle.

## Running Tests

```bash
# run all tests
./drawmo

# run a specific test
./drawmo --tests updown

# run multiple tests
./drawmo --tests updown,updown1

# show help
./drawmo --help
```

`drawmo` exits 0 on full pass, 1 on any failure. All test progress and
failure messages go to stderr; the exit code is the CI signal.

### Running on a private display

```bash
xvfb-run -a ./drawmo --tests ringpair10
```

Run directly, `drawmo` opens every drawserv window on your own display, where a
stray click or keystroke can land in a test. `xvfb-run -a` gives the run a
virtual display of its own. On macOS the wrapper is `src/scripts/xvfb-run`:
call it by path (`../../scripts/xvfb-run -a ./drawmo`) or put `src/scripts` on
`PATH`. It uses the `Xvfb` that XQuartz installs.

Only the display is private. TCP ports are still shared with any other drawserv
or comdraw on the machine.

### Runs in GitHub Actions CI (headless, under xvfb)

The hosted CI (`.github/workflows/ci.yml`) runs the full suite under xvfb and
blocks on it. This was thought to need a real X server, but the blocker turned
out to be networking, not the GUI: drawmo dialed `"localhost"`, which on the
runner resolves to IPv6 `::1` first, while the comterp/drawserv acceptors bind
IPv4 only (`ACE_INET_Addr(port)` → `INADDR_ANY`). Every callback hit
`ECONNREFUSED`, so the child `drawserv` looked like it "never called back" when in
fact it had started fine. The harness now uses `127.0.0.1` literals (no resolver
in the path), so the child maps its window under xvfb and calls back over IPv4
loopback exactly as on a real display.

The deeper fix -- have the listener accept IPv6 too (dual-stack), so `"localhost"`
works regardless of resolver order -- is ACE-build-dependent (`ACE_HAS_IPV6`) and
is left to the in-tree ACE-lite work. Until then, distributed
ivtools across IPv6-preferring hosts should use IPv4 literals.

## Port Convention

drawmo listens on port 10002 for callbacks from drawserv instances.
drawserv instances start at port 20002, stepping by 10000 per instance
(20002, 30002, ...). `find_open_port` checks that both `ds_port` and
`ds_port-1` (the import port) are free before using them.

Free means two things: no process shows on the port (`lsof` or `nc`),
and a bind with `SO_REUSEADDR`, the one drawserv makes, succeeds
(`perl`). Linux draws the local ports of outgoing connections from
32768-60999, which covers the 40002 and 50002 instances. Such a
connection leaves its port in `TIME_WAIT` after closing: no process
holds it, yet a listener cannot bind it.

## Infrastructure Functions

These are defined at the top of `drawmo` and shared across all tests:

`find_open_port(:base_port n)` — scans upward from `base_port` in
steps of 10 until both `ds_port` and `ds_port-1` are free.

`kill_port(:kill_port_num n)` — kills the process listening on port n,
using `lsof` if available, falling back to `fuser`.

`drawserv_running(:ds_running_port n)` — true while a drawserv process
still carries `-comdraw n` in its argv; every wait-for-exit loop polls
it rather than building its own `pgrep`. The pattern lives in this one
place because it has two subtleties: `[d]rawserv` keeps `pgrep -f` from
matching the shell that runs the probe (whose argv holds the pattern —
Linux procps matches it, BSD pgrep doesn't, so an unbracketed pattern
hangs only in CI), and the trailing `( |$)` bounds the port so 20002
doesn't also match a node carrying 200022.

`reap_leftovers(:dummy 0)` — shuts down any drawserv still holding a
port `find_open_port` handed out, polling `drawserv_running()` to find
and then confirm it, and empties the list of handed-out ports. Its two
`pkill` calls keep the pattern inline, since a boolean helper cannot
express them. The dispatch loop calls it after every test, whatever the
test returned. A test's own teardown is still its job; this is the
backstop for the paths that never reach it, and on a test that cleaned
up after itself it prints nothing.

That list of handed-out ports is created once and only ever mutated in
place, which is a ComTerp scoping rule and not a style choice. A func
cannot rebind an outer symbol — `f=func(n=n+1;n)` leaves the outer `n`
alone, because the assignment is local — but it can mutate an outer
list: `lst,x` appends to it and `at(lst 0 :del)` removes from it. What
the func holds is the object rather than the symbol, so a later
top-level `live_ports=list()` would orphan the object
`find_open_port` appends through, and ports would quietly stop being
recorded. Hence `reap_leftovers` drains the list it has instead of
replacing it.

`updown` launch pattern — each test uses the same structure:
1. Find a free port pair
2. Set `global(drawserv_up)=false`
3. Launch drawserv with `-runexpr` that calls back to drawmo on
   `callback_port` to set `global(drawserv_up)=true`
4. Spin in `update(poll_usec)` until the callback fires or timeout
5. Connect via `socket()`, run assertions via `remote()`
6. Shut down with `remote(sock "exit" :nowait)` and `close(sock)`

The spin loop uses `update()` rather than `usleep()` so drawmo's own
ComTerp event loop keeps processing incoming connections during the wait.

## What `remote()` Does, and Why Shutdown Has Three Steps

`remote(sock cmd)` writes the command plus a newline, then reads **one
newline-terminated line** back, one byte at a time, and — unless you pass
`:str` — runs that line through the *local* interpreter and returns its value.
One line per call, no more, no less.

So a command that answers with exactly one line can be asked on any socket.
`size(select())` and `grid(:table)` are such commands. `:nowait` skips the read
entirely, which is right only when nothing is coming back, or when something
else is reading that socket.

The shutdown sequence in step 6 is three things and needs all three:

1. `remote(sock "exit" :nowait)` — `exit` sends **no reply**, so a blocking
   `remote()` on it waits for a line that never comes.
2. `close(sock)` — after the peer exits, this end sits in `CLOSE_WAIT` still
   holding the port.
3. `kill_port()` only for one that did not go. It kills **by port**, and
   `lsof -ti` lists every process holding that port, this end included — so
   killing a port you are still connected to kills the test itself.

Shut down by asking, not by killing; check with `drawserv_running()` and
kill only what stayed. Killing by port while connected is silent:
the test dies with SIGTERM and reports nothing, which reads exactly like a hang.

## Test Inventory

### updown

**What:** Launch a drawserv, verify it responds to `sid()`, shut it down.

**Checks:**
- drawserv starts and calls back within 60 seconds
- `socket()` connects successfully
- `remote(sock "sid()")` returns a non-blank value

**Purpose:** Smoke test. If this fails, nothing else will work.

### updown1

**What:** Launch a drawserv, verify the initial state of its tables,
shut it down.

**Checks:**
- drawserv starts and calls back
- `remote(sock "drawlink(:table)")` returns an empty list (`size==0`)
- `remote(sock "sid(:table)")` returns a list with exactly 1 entry
  (the freshly-opened empty drawing)

**Note on serialization:** `sid(:table)` returns a list of attrlists.
For a freshly-launched drawserv with one drawing, that is a singleton
list serialized as `{(:key ... :sid ...),}` — the trailing comma is
required for the remote parser to reconstruct it as a list rather than
a bare attrlist. This relies on the `comvalue.c` singleton list
trailing-comma fix and the attrlist-in-list parenthesization fix. The
assertion is `size(sidtable)==1`.

**Purpose:** Verifies that a freshly-launched drawserv has a clean
drawlink table and exactly one sid entry. This is the baseline against
which connected-peer tests will diff.

### pauseunpause

**What:** Link ds1 -> ds2. Call `draft()` on ds1, create a graphic there,
confirm ds2 does not see it, call `share()` on ds1, confirm ds2 then
receives it.

**Checks:**
- `draft()` returns true, `share()` returns false
- ds2's `grid(:table)` stays empty for several real polling intervals
  while ds1 is paused
- `grid_has_id()` finds the graphic's id on ds2 after `share()`

**Purpose:** Verifies that `draft()` withholds a node's own outgoing
command distribution without disturbing the link itself, and that
`share()` flushes exactly what was held.

### pauseundo

**What:** Link ds1 -> ds2. `draft()` ds1, create a graphic, `undo()` it
locally, then `share()`.

**Checks:**
- the graphic exists on ds1 right after creation, and is gone after
  `undo()`
- ds2 never sees it, even after `share()` and several real polling
  intervals

**Purpose:** Verifies that `undo()` withholds a still-buffered,
not-yet-sent command rather than leaving it queued to go out regardless
of the local reversal.

### pauserelay

**What:** Chain ds1 -> ds2 -> ds3. `draft()` the middle hop (ds2), then
create a graphic on ds1.

**Checks:**
- ds2 applies the incoming command right away despite being paused
- ds3 receives the relay promptly, without waiting for ds2's `share()`
- `share()` on ds2 (which has nothing of its own buffered) does not
  echo the relay back to ds1

**Purpose:** Verifies that `draft()` only withholds a node's own locally
originated commands — a command arriving over a link for relay keeps
flowing immediately, source-link exclusion intact.

### ringpair, ringpair7, ringpair10

**What:** Build two independent chains of `chainlen` drawservs each, then
link the two ends of the pair -- A's tail to B's head, and B's tail to A's
head -- at once, so the session-id propagation waves the two closing links
start can cross each other while both links are still forming. `ringpair`
runs at `chainlen=5` (10 nodes); `ringpair7` reruns the same function at
`chainlen=7` (14 nodes); `ringpair10` reruns it at `chainlen=10` (20 nodes)
for a longer fragment still. All three are part of `all`.

CI excludes all three: the simultaneous-close race from issue #575 that
they're built to probe is itself intermittent under the hosted runner's
load, so any of the three can fail CI on a run where the closing links
just happen not to cross -- seen on both `ringpair` and `ringpair7`
across separate runs, with no code change involved (see the drawmo step
in `.github/workflows/ci.yml`). Run any of the three locally with
e.g. `./drawmo --tests ringpair10`; plain `./drawmo` with no arguments
still runs all of them.

**Checks:**
- both chains build cleanly, with `ring_test`'s per-hop settle-poll
- after the pair is closed and settles, the physical link count and active
  edge count across all `2*chainlen` nodes matches one of two accepted
  outcomes: **joined** (`2*chainlen` links, `2*chainlen-1` active edges, one
  closing link benched as redundant, every node's `sid(:table)` holding all
  `2*chainlen` sessions) or **separate** (`2*chainlen-2` links, all active,
  each chain's nodes still holding only their own `chainlen` sessions). A
  ring (more active edges than `2*chainlen-1`) or a node cut off from its
  own chain always fails.

**Purpose:** `cycletest()` only sees a cycle already present in the local
session-id table at handshake time. A cycle formed by two propagation waves
crossing after both links already exist is a case ordinary link-at-a-time
testing (`ring`) cannot reach, however many chain hops it uses, because
`ring` closes its loop with a single link against an already-settled
network. The linkfreeze protocol (`DrawServ::freeze_fragment()` et al. in
`src/DrawServ/drawserv.h`; see issue #575) serializes the two closings
against forming a cycle, but freezing is instant/non-blocking, so when both
closings land at the same instant either one wins and the other is benched,
or both decline and the chains stay separate -- both outcomes are safe and
accepted.

### ringpairslow

**What:** `ringpair` at `chainlen=3` (6 nodes) with every chain link slowed
by `drawlink(:debug 100000)` before the pair is closed. Each command a node
sends over a slowed link arrives prefixed with `usleep(100000);`, so the
far end waits 100ms before acting on it. The freeze and session-id waves
then take a tenth of a second or more per hop, while the two closings leave
drawmo back to back, so the second closing's handshake almost always starts
before the first closing's wave reaches it.

That matters because `ringpair` accepts only outcomes where the waves
cross. When they don't, the first closing settles, the second one's
`cycletest()` sees the finished cycle and refuses it, and the pair ends with
`2*chainlen-1` links, all active, every node holding every session. That
outcome is safe (it is what `cycle` checks for), but the crossing never
happened. Plain `ringpair` fails it with "closings did not overlap".
`ringpairslow` makes it rare instead of a matter of luck, and when it still
happens (a long enough stall between drawmo's two sends), reports "race not
exercised this run" and passes rather than failing a healthy run. At 6 nodes
it is cheap enough to stay in `all` and run in CI, where the larger
`ringpair` tests are excluded.

**Checks:** everything `ringpair` checks, plus the knob itself: on A0 (a
single link) `drawlink(:debug usec :linkid lid)` returns 1, an unknown
`:linkid` returns 0, and `drawlink(:table)`'s `debug` column reads back
`usec`. On every other node `drawlink(:debug usec)` returns that node's link
count.

### frontback

**What:** ds1 creates two large overlapping circles, colored and centered on
the page (r2 after r1, so r2 is naturally in front), plus a bold label
naming the test; after both circles propagate to ds2, ds1 sends r2 to the
back, then back to the front, over the link. Not a graphic-state test --
lives in `updown.comt` with the other link/propagation tests, not
`gstests.comt`.

**Checks:**
- both graphics reach ds2
- ds2's own structure order matches ds1's creation order before any reorder
- ds2's order tracks ds1's `back()`, then its `front()`

**Purpose:** `front()`/`back()` had no `DrawServCmd` counterpart before
`LinkFrontCmd`/`LinkBackCmd` (issue #589) -- an interactive z-order change
never reached a peer once a link was up, unlike the one-shot z-order fixup
DrawServ already does when a link first forms. Position is checked with
`index(list($$(frame())) grid(id))` rather than either graphic's own
serialized form, since a reorder does not touch that.

### move

**What:** ds1 creates one circle and moves it across the window in equal
steps; after each step, confirms ds2's copy has tracked the same absolute
position. Not a graphic-state test -- lives in `updown.comt` with the other
link/propagation tests, not `gstests.comt`.

**Checks:**
- the circle reaches ds2
- ds2's transform matches the expected absolute position after every step,
  not just the last one

**Purpose:** `move()` had no `DrawServCmd` counterpart before `LinkMoveCmd`
(issue #376's Group A) -- an interactive or scripted move never reached a
peer once a link was up. Unlike `front()`/`back()`, `move()`'s delta is not
safe to replay as-is (apply it twice and the graphic is somewhere else), so
`LinkMoveCmd` relays each step's resulting absolute position via `trans()`
instead, the same idempotent wire form `LinkTransformCmd` uses. Position is
checked with `trans(grid(id))` rather than a position embedded in the
graphic's own serialized form, since a move does not touch that.

### transform

**What:** ds1 creates one circle, then applies `move()`, a uniform `scale()`,
a non-uniform `scale()`, and `rotate()` on it in sequence; after each op,
confirms ds2's copy converges on the SAME resulting transform ds1 itself now
reports. Lives in `updown.comt` alongside `move`, not `gstests.comt`, for the
same reason.

**Checks:**
- the circle reaches ds2
- after each of the four ops, `trans(grid(id))` on ds2 matches `trans(grid(id))`
  read back from ds1 (not a hand-computed matrix)

**Purpose:** `scale()`/`rotate()` had no `DrawServCmd` counterpart before
`LinkScaleCmd`/`LinkRotateCmd` joined `LinkMoveCmd` (issue #376). Unlike
`move()`'s delta, a scale or rotation's resulting transform depends on each
comp's own alignment/center point, so rather than reproduce that geometry in
the test (or in `dist_script()` itself), `LinkScaleCmd`/`LinkRotateCmd` read
back each relayable comp's now-current transform after `Execute()` has
already applied it (see `linkcmd.h`), and the test checks against ds1's own
`trans()` output rather than an independently computed expectation. The
non-uniform `scale()` step exercises the same `LinkScaleCmd` relay the
interactive Stretch tool goes through -- Stretch builds a plain `ScaleCmd`
with unequal sx/sy and a corner alignment rather than a distinct command
class, and `LinkScaleCmd::dist_script()` is alignment-agnostic, so there is
no separate `LinkStretchCmd`.

### sel

Two spokes on a hub, which is the arrangement where an answer between spokes is
not delivered by the node that produced it. Spoke 1 draws and holds a graphic;
spoke 2 reaches for it and must be **refused**, with the refusal routed home
across the hub; spoke 1 lets go and spoke 2 reaches again and must be
**granted**, likewise across the hub. Before the refusal named its asker it went
back one hop and stopped, leaving the spoke that asked stuck in
`WaitingToBeSelected` with no retry to rescue it — a request is only made from
`NotSelected`.

### frameimport

**What:** launches one drawserv, `import()`s a `drawtool(frame(rectangle(...)))`
file (the shape `export(frame)` produces) over the wire via `remote()`, and
checks the result and its `export()` round-trip.

**Checks:**
- `import()` returns an `ObjectType` (not nil, not a failed read)
- the re-exported text contains `frame(` -- the frame wrapper itself was
  read, not silently dropped
- the re-exported text contains the rectangle's own coordinates -- the
  frame's contents survived, not just an empty frame

**Purpose:** only `DrawCatalog`/`FrameCatalog::ReadComp` recognize the
`frame` object name; plain `OverlayCatalog::ReadComp` (what comdraw uses)
does not, so this needs a live drawserv and can't be covered by
`comdraw/tests/import.comt`'s subprocess pattern.

### setattr

**What:** two drawservs, ds1 linked to ds2. ds1 creates a circle, then
changes its attributes with `setattr(grid("uuid") :key val)` -- one keyword,
then several in one call -- and finally **ds2** changes the same attribute,
so the change travels back the other way.

**Checks:**
- ds2 sees a single-keyword change
- ds2 sees a multi-keyword change intact, with the earlier key untouched
- a change made on ds2 reaches ds1 and settles at the same value on both
- a 300-element array set by `setattr()` arrives whole -- past the print
  cutoff, so an elided `{N more}` rendering would show as a short count
- a rect built with `pastemode(1)`, given attributes (including a
  300-element array) while it has no grid id, then pasted, arrives on ds2
  with every attribute whole: attributes set off-canvas travel in the
  paste's own script, not as `setattr()` calls
- `c1.dotted=42` on ds1 reaches ds2, and `c2.dotted=43` on ds2 (through a
  handle from `grid()`) reaches ds1 and settles on both: dot-assignment builds
  the same `SetAttrCmd`, so it crosses as the same `setattr()` call
- a rect built with `:hidden 1` on ds1 arrives on ds2 with its graphic
  hidden, `show()` on ds1 shows it on ds2, and `hide()` on ds2 hides it on
  both: `:hidden` crosses as an ordinary attribute, and `hide()`/`show()`
  are `setattr()` calls of it.  The far node's graphic hide flag is read
  with `hiddenflag_test()`, not just the attribute

**Purpose:** `LinkSetAttrCmd` is the first distributed command that names its
own target instead of acting on the selection, so it emits no
`select()`/`:unlock` bracket and has no owning session to stamp as the
change's origin -- it excludes the link the change arrived on instead (see
*Commands that name their own target* in `src/DrawServ/HACKING.md`). The
ds2-to-ds1 leg is what tests that: with the exclusion wrong the change
ping-pongs between the two nodes forever, so the symptom is this test
hanging rather than failing an assertion.

### pastegroup

**What:** two drawservs, ds1 linked to ds2. ds1 builds and pastes
`picture(rect(... :hp 3) picture(ellipse(... :d 2) :e 5) :team 9)`, a group
nesting a second group, and the test follows its four grid ids through the
commands that act on them. A third node, linked last, checks what a new link
is sent.

**Checks:**
- both nodes hold the same four ids, and on ds2 each names the comp in the
  same place in the tree, with `.team`, `.hp`, `.e` and `.d` intact
- `setattr()` on the rect from ds1 reaches ds2, and on the ellipse from ds2
  reaches ds1
- `select()` of the rect on ds2 selects it there and leaves its row
  `NotSelected` on both nodes: a child's id is only a name, and the lock is
  the top-level group's
- `dup()` on ds1 gives the copy four new ids, and ds2 receives it whole
- `delete()` of the group on ds1 tombstones all four ids on both nodes, and
  `undo()` on ds1 revives all four there
- ds3, linked to ds1 afterward, receives both groups whole, ids included

**Purpose:** a group's text is `picture(...)` holding each child's own text,
and `DrawServ::add_grid()` gives every descendant an id, which travels as
`:grid`/`:sid` among that child's keywords. Without it a child has no name on
the far node, and `setattr()` on it never crosses.

### replaychain

**What:** three drawservs chained ds0--ds1--ds2. ds0 creates a circle and
deletes it, and ds2 replays the circle's saved script with its `:grid` and
`:sid`.

**Checks:**
- the replay revives the same id on all three nodes
- each node then holds exactly one graphic

**Purpose:** a relayed create leaves out the link it arrived on, not the
link toward the session its `:sid` names. Here `:sid` names ds0, so with
the wrong exclusion ds1 sends the replay back to ds2 rather than on to ds0.
ds0 keeps the circle deleted, and ds2 takes the echo for a copy and gives
it a new id.

### groupcmd

**What:** two drawservs, ds1 linked to ds2. ds1 makes a rect and an
ellipse, groups them with `group(:team 9)`, then ungroups the group.

**Checks:**
- ds2 holds the group under ds1's id, with both members and `:team 9`
- `setattr()` on a grouped member reaches ds2
- `ungroup()` on ds2 of the group ds1 holds is refused, and the group
  stays whole on both nodes
- ds1's `ungroup()` tombstones the group's id on both nodes, and both
  members stay, with nothing echoed back as a copy
- `undo()` on ds1 revives the group's id there
- `setattr()` on a member after the ungroup still reaches ds2

**Purpose:** `group()` and `ungroup()` change the structure of graphics
both nodes already hold, so they cross by grid id. Without
`LinkGroupCmd`/`LinkUngroupCmd` the two canvases disagree on structure,
and a later command naming the group has nothing to find on the far node.

### kids

**What:** four drawservs in a star on the hub, each one taught the real
`../examples/kid.comt` down the connection it is driven on, each asked for
two creatures of its own choosing, and then every table required to hold
the same drawing. It lives in `kids.comt` rather than in `updown.comt` or
`gstests.comt` because what it covers is an example rather than a drawserv
feature — the way `src/comdraw/tests/spirograph.comt` covers its demo.

**Checks:**
- `kid.play` is a func on every node after the script is loaded
- every kid reports drawing the two it was asked for
- all four canvases settle at the same non-zero `size(children())`

**Purpose:** the example is the only thing in the tree that exercises a
`func` written inside the attrlist literal it is stored into, reading its
own object's other fields back out — `kid.colour` and `kid.animal` from
inside `kid.play`. A capture rule that gives such a func nothing to read
leaves it drawing an empty canvas rather than erroring, so the failure is
invisible to the suites that do not run the example: every kid still
reports the count it was asked for, and every table agrees, at zero. The
agreement check requires a non-zero count for that reason.

The kids are put on `kid.pace=0` here. The pauses are what makes the demo
look like four children at a table; a test only needs the drawings.

## agreetest — counting runs rather than trusting one

`agreetest` is not a drawmo test and is run on its own:

```
./agreetest --runs 10 --kids 4
```

It runs the same scenario n times and tallies how many came out consistent:
every node holding the one graphic it drew, every node seeing all of them. The
four-node case answers differently to identical input, so a single run of it will
tell you a change fixed something or broke something when it did neither — a
claim about anything distributed should move the tally rather than produce one
good run. It went 0 of 4 to 8 of 8 across one fix, and that number is what
located the bug.

It is shell rather than comterp, unlike everything else here. Driving several
drawservs and reading answers back from each is worth getting right in a demo,
but in a test whose whole job is to be trusted it is one more thing that can be
wrong about the test rather than about drawserv.

## What Belongs Here vs comterp_/tests

Functions registered only in DrawServ (`sid()`, `drawlink()`,
`select()` with `:lock`/`:unlock`, distributed brush/color commands)
must be tested here — they are unknown to `comterp`.

Serialization round-trips that only need `print(:str)`/`run(:str)` can
be tested in `src/comterp_/tests/` without drawserv. Use the DrawServ
layer only when the test requires a live drawing session, TCP
communication, or a DrawServ-specific command.

## Adding a New Test

1. Write a `funcname_test=func(...)` following the updown launch pattern above,
   in **`updown.comt`** (link/propagation tests) or **`gstests.comt`**
   (graphic-state tests). A test that covers an example rather than a
   drawserv feature gets a file of its own, as `kids.comt` does, so that
   what it is pinned to stays legible. `drawmo` itself keeps only the arg parsing, the shared
   helpers (`kill_port`, `find_open_port`, `grid_has_id`), the two `run()` loaders
   that pull in those files, and the dispatch block. (The loaders are separate
   top-level statements with no trailing `;` on purpose: a func binds its symbol
   only when evaluated, but a caller resolves that symbol at parse time, so each
   file must finish loading before the dispatch is parsed.)
2. Add it to the `switch` in the argument parser:
   `:tests_flag tests_flag=true; ...`
3. Add it to the `if(t==\`name || t==\`all ...)` dispatch block
4. Document it in this file under Test Inventory
5. Update the usage `print()` strings at the top of `drawmo`

Keep each test function self-contained — it finds its own port, launches
its own drawserv, and cleans up on both pass and fail paths. Cleaning up
on the fail paths is still the test's job even though `reap_leftovers`
backstops it: the test can ask its nodes to exit, the orderly shutdown
the three steps above describe, where the backstop can only signal them.
