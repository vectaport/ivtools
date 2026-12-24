## Adding a New DrawServ Distributed Command

DrawServ distributes graphic state changes (brush, color, font, etc.) to
connected instances by generating a ComTerp script that the remote
interpreter evaluates.  The mechanism uses the `DrawServCmd` mixin:

### Pattern

Any command that needs distributed propagation inherits from both the
base Unidraw command class AND `DrawServCmd`:

```cpp
class LinkBrushCmd : public BrushCmd, public DrawServCmd {
public:
    virtual const char* dist_script();
protected:
    std::string _dist_script_buf;
};
```

`DrawServCmd` is a pure mixin in `src/DrawServ/linkcmd.h`:

```cpp
class DrawServCmd {
public:
    virtual const char* dist_script() = 0;
    // return ComTerp script to distribute, or empty string if none.
};
```

### dist_script() structure

The generated script follows a fixed pattern — save the current
selection, unlock and reselect the LocallySelected graphics, apply
the command, re-lock:

```
s=select();select(grid("uuid1"),grid("uuid2") :unlock "XXXXXXXX");
brush(pat,width);
select(s :lock "XXXXXXXX")
```

The session key (`%08X` of `drawserv->sessionidkey()`) gates the
unlock/lock so only the originating instance's selection is affected.

### Commands that name their own target

A command whose own arguments name what it acts on needs none of that
bracket.  `setattr(grid("uuid") :key val)` already says which graphic
it means, so `LinkSetAttrCmd::dist_script()` emits just that call, once
per target in the command's clipboard, and never touches the remote
selection.

Two consequences follow, and they are the reason this shape exists
rather than being a shortcut:

- **No ownership gate.**  The graphic-state commands relay only
  `LinkSelection::LocallySelected` or `unlocked()` comps, because the
  lock protocol decides who may restyle a shared graphic.  Attributes
  carry no lock, so every target already registered in the grid table
  relays; one not yet distributed has nowhere to send.

- **The origin is a link, not a session.**  With no lock there is no
  owning session to stamp into `_dist_owner_sid`, so a relay instead
  excludes the link it arrived on: `DrawServ::linksid()` returns a
  session id reachable through that link, which `linkget()` maps back
  to the same link in `ExecuteCmd()`'s tail.  Get this wrong and the
  change ping-pongs between two nodes forever — `drawmo --tests
  setattr` drives a change in both directions to pin it down.

`setattr()` merges, so a command with `replace()` set (what the
attribute dialog hands back, where an entry the user deleted has to go
away) emits nothing: removing a key the far side still holds would need
a call that does not exist yet.

### A group's descendants

A group travels as its `picture(...)` text, with each child's own text
inside it. `DrawServ::script_comp()` writes that text for a paste, a
duplicate and a newly formed link alike. `DrawServ::add_grid()` gives
every descendant a grid id. Each id is written as `:grid`/`:sid` among
its own child's keywords, and the far node registers those ids the same
way when the group is pasted there. So `setattr(grid("child") ...)`
crosses with no new message type. Deleting the group tombstones every
id in its tree, and undoing the delete revives them all.

A child's id is only a name. The lock stays with the top-level group:
`LinkSelection::Reserve()` passes over a comp whose parent has a grid
id (`DrawServ::nested_grid()`). So a child selected by script is
restyled locally only, and a command that names its own target, such as
`setattr()`, is how a child is changed on every node.

`add_grid()` also replaces an id that `Copy()` carried over from a
graphic still on the canvas. A duplicate or a pasted copy then gets ids
of its own at every depth.

A create that names a tombstoned id, such as a deleted graphic's saved
script replayed with its `:grid` and `:sid`, revives that id instead.
It reaches every link, whichever node it was begun on. A node relaying it
leaves out the link it arrived on, since its `:sid` names the graphic's
creator, which can sit beyond that node rather than behind the sender.
A GUI paste never reaches `add_grid()` with a carried id: its clipboard
is filled during `Interpret()`, after `DrawServ::ExecuteCmd()` has run.

`script_comp()` writes a child marked `:readonly` too, by setting
`OverlayScript::readonly_children()` while it writes. A saved file still
leaves such children out, but a peer needs every child that has an id.

### Grouping and ungrouping shared graphics

`group()` and `ungroup()` act on graphics every node already has, so
they travel by name rather than as `picture(...)` text.
`LinkGroupCmd::dist_script()` selects the members by grid id under the
owner's `:unlock`/`:lock` bracket and calls `group()` with the new
group's attributes. Its `:grid` and `:sid` are among them, so the far
node registers the group under the same id. `group()` keeps any
keyword as the group's attribute, which is what lets the id travel.
The members keep their ids, and the group takes their lock.
`group()` keeps its members in selection order, so the script selects
them in the group's own child order, and the far node's group draws
them in the same order whichever way the sender selected them.

`LinkUngroupCmd` sends the same bracket around `ungroup()`. The group's
id is tombstoned on every node. Its children keep their ids and take
over the group's owner as their own.

A group or ungroup needs the lock on what it acts on. `group()` works
from the selection, which never holds a graphic another node owns.
`ungroup(g)` can name a group directly, so one held elsewhere is left
grouped, with a warning, rather than ungrouped here alone. A group this
node owns but has deselected is still held here, and ungroups. A group
inside another group is left whole, since an ungroup moves the children
into the frame rather than into their own parent.

Undo stays on the node that undoes, as for a delete. Undoing a group
tombstones the group's id. Undoing an ungroup revives it, with this
node as the sole owner.

### Implementation steps

1. **drawclasses.h** — add a new class ID, incrementing from the last:
   ```cpp
   #define LINK_BRUSH_CMD      9806
   #define LINK_COLOR_CMD      9807   // next in sequence
   ```

2. **linkcmd.h** — declare the new class inheriting from both the base
   command and `DrawServCmd`.  Include the base command's header.

3. **linkcmd.c** — implement constructors, `dist_script()`, `Copy()`,
   `GetClassId()`, `IsA()`.  The `dist_script()` body:
   - Guard on editor, selection, and linklist presence
   - Iterate `LinkSelection::LocallySelected` comps, collect grid UUIDs
   - Build the select/unlock/command/lock script into `_dist_script_buf`
   - Return `_dist_script_buf.c_str()`

   A command that names its own target skips the selection walk and the
   bracket entirely — see *Commands that name their own target* above.

4. **DrawServ::ExecuteCmd()** — call `dist_script()` when the command
   is a `DrawServCmd` and distribute the script to all connected links
   via `SendAllHandler`.

### Wire protocol model

`dist_script()` returns a ComTerp expression string.  The receiving
instance evaluates it in its own interpreter — the REPL IS the wire
protocol.  This means the script must be valid ComTerp and must
produce the same visual result as the local command.

## Linkfreeze Protocol

Before finalizing a link formation (`DrawLinkFunc::execute()` in
`drawfunc.c`), a node floods a "freeze" request across its own
already-established (`two_way`) links and waits for every neighbor to
echo an ack, proving its local fragment is quiescent, then runs
`cycletest()` against that now-guaranteed-stable view. Without this, two
nodes closing links into the same fragment concurrently can each see a
locally-stale, no-cycle answer and jointly close a cycle that neither
could see forming alone (issue #575). `DrawServ::freeze_fragment()` /
`unfreeze_fragment()` / `freeze_request_handle()` / `freeze_ack_handle()`
/ `freeze_release_handle()` (`drawserv.c`) implement the flood; see their
header doc comments in `drawserv.h` for the wave/echo mechanics (a
parallel, breadth-first request flood down an implicit spanning tree,
with acks climbing back up the same tree).

**Instant/non-blocking against peers.** A node already holding a freeze
declines an incoming dial (`one_way`) outright rather than waiting for
its own hold to clear — waiting would risk a symmetric deadlock against a
peer doing the same wait for the same reason.

**Frzid match as proof.** `qid` is derived from the forming link's own
`linkid` (`DrawServ::freeze_holds_linkid()`), so if the freeze already
held here carries that same qid, it's this exact dial's own flood having
reached this node by another path already — proof the far end is
reachable from here, not just a guess from finding the node busy. That
answer can't change by waiting, so `DrawLinkFunc::execute()` says so
plainly rather than suggesting a retry (a collision with an unrelated
hold, one whose qid doesn't match, is still just contention and may
clear shortly). The default action is the same either way — decline, no
connection — but a proven cycle is the one case where forming the link
anyway and benching it (see "Redundant-Link Tie-Breaking" above) would be
a deliberate choice rather than a fallback; not implemented, since
nothing today calls for a link the freeze protocol has already refused.

**Retry against itself.** The one exception is an outgoing dial
(`new_link`) finding its own freeze already active: that's virtually
always its own accept of some other, unrelated inbound link, still
pending that link's own two_way confirmation — not a peer to deadlock
against, just this node's own event loop settling itself. So instead of
declining, it pumps the reactor briefly and retries, bounded, before
giving up.

**Deferred release on accept.** An accepting node's freeze only actually
resolves once that link reaches `two_way`, a later, separate message —
releasing right after cycletest would thaw the node while that decision
is still uncommitted. The hold is carried on the `DrawLink` itself
(`pending_freeze()`/`has_pending_freeze()`/`clear_pending_freeze()` in
`drawlink.h`) and released when that message arrives, or by `linkdown()`
as a safety net if the link is torn down first (including cleaning up a
relay's `_freeze_parent`/`_freeze_sent_to` bookkeeping if the link that
dies was playing one of those roles in a freeze this node is currently a
party to — `DrawServ::freeze_link_down()`).

## Redundant-Link Tie-Breaking

`DrawServ::sessionid_register_handle()` (`drawserv.c`) detects a redundant
link when a peer's session id arrives already on record via a different
link -- both links lead to the same peer, so one is superfluous. A sid
echoed back to its own originator is not itself a cycle (propagation
reaching around a non-redundant path to its source is normal); it only
means the *link* is redundant if that link's own peer is reachable some
other way too, exactly like any other sid.

Which of the two redundant links gets benched can't go by arrival order:
the two nodes on either end of either link decide independently and can
each see a different one arrive first. Comparing `linkid()` instead works
network-wide, not just for the one pair that triggered the check -- a
link's initiator mints its linkid once and the far end copies it
unchanged, so every node comparing the same pair of links, anywhere in
the fragment, reaches the identical answer. The one safety exception:
never bench a node's own last active link over this comparison. Leaving
both connections up costs a little redundant broadcast traffic once;
losing a node's only path out is a real disconnection.

## See Also

- `src/ComTerp/HACKING.md`
- `src/DrawServ/ARCHITECTURE.md`
