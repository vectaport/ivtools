/*
 * Copyright (c) 2025 Scott E. Johnston
 *
 * Permission to use, copy, modify, distribute, and sell this software and
 * its documentation for any purpose is hereby granted without fee, provided
 * that the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation, and that the names of the copyright holders not be used in
 * advertising or publicity pertaining to distribution of the software
 * without specific, written prior permission.  The copyright holders make
 * no representations about the suitability of this software for any purpose.
 * It is provided "as is" without express or implied warranty.
 *
 * THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
 * SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY SPECIAL,
 * INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING
 * FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION
 * WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * linkcmd.h - DrawServ mixin and Link* command variants for distributed
 * graphic state changes.
 */

#ifndef linkcmd_h
#define linkcmd_h

#include <FrameUnidraw/framecmds.h>
#include <GraphUnidraw/graphcmds.h>
#include <Unidraw/Commands/brushcmd.h>
#include <Unidraw/Commands/colorcmd.h>
#include <Unidraw/Commands/font.h>
#include <Unidraw/Commands/patcmd.h>
#include <Unidraw/Commands/struct.h>
#include <Unidraw/Commands/transforms.h>
#include <OverlayUnidraw/ovcmds.h>
#include <OverlayUnidraw/setattrcmd.h>
#include <cstdint>
#include <string>
#include <vector>
#include <uuid/uuid.h>
#if !defined(__APPLE__) && !defined(IV_UUID_STRING_T_DEFINED)
#define IV_UUID_STRING_T_DEFINED
typedef char uuid_string_t[37];  /* Apple-only type; Linux libuuid lacks it */
#endif

class DrawServ;

//: mixin for Commands that generate distributed scripts in DrawServ
// Mix into any Command subclass to provide dist_script() for use
// by DrawServ::ExecuteCmd when distributing commands to remote drawservs.
class DrawServCmd {
public:
    DrawServCmd() { uuid_clear(_dist_owner_sid); }
    virtual const char* dist_script() = 0;
    // return ComTerp script to distribute, or empty string if none.

    const uuid_t& dist_owner_sid() { return _dist_owner_sid; }
    // session id of the owner dist_script() was last generated for (cleared
    // if none); ExecuteCmd excludes the link toward this session.
protected:
    uuid_t _dist_owner_sid;
};

//: BrushCmd with distributed script generation for DrawServ
// Mixes BrushCmd with DrawServCmd to provide dist_script() that
// serializes the brush change for distribution to remote drawservs.
class LinkBrushCmd : public BrushCmd, public DrawServCmd {
public:
    LinkBrushCmd(ControlInfo*, PSBrush* = nil);
    LinkBrushCmd(Editor* = nil, PSBrush* = nil);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),...);brush(linepat,width);select(s)"
    // for all LocallySelected graphics, or empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: SetTransformCmd with distributed script generation for DrawServ
// The odd one of the relays, in a way that makes it simpler rather than
// harder.  Brush, colour, pattern and font all apply to whatever is selected,
// so their scripts have to carry a select(grid(...) :unlock key) bracket to
// tell the far node what to apply them to.  trans() names its target, and the
// command carries it in its clipboard, so the script is just the call.
//
// What goes on the wire is the ABSOLUTE resulting matrix, not the delta this
// command holds.  A delta accumulates -- deliver it twice and the graphic has
// moved twice -- while an absolute transform is idempotent, so a repeat or an
// out-of-order arrival is harmless.  That is the same reasoning that put
// absolute perspectives on the wire for subscribed viewers, and it is why
// trans() was worth relaying before move/scale/rotate.
class LinkTransformCmd : public SetTransformCmd, public DrawServCmd {
public:
    LinkTransformCmd(Editor* = nil, Transformer* = nil);

    virtual const char* dist_script();
    // return "trans(grid(uuid) a00,a01,a10,a11,a20,a21)" for the graphic this
    // command targets, or empty string if it has no distributed identity yet.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: FontCmd with distributed script generation for DrawServ
// Mixes FontCmd with DrawServCmd to provide dist_script() that serializes
// the font change for distribution to remote drawservs.
//
// fontnum is the menu index from font(), fontname the name given to
// fontbyname() -- whichever one made this command is what dist_script()
// replays, same as LinkPatternCmd and LinkColorCmd.
//
// Sending the font's own X name instead, for both paths, looks tempting: it is
// self-describing where a menu index depends on both nodes enumerating the
// same font resources.  It is also lossy.  A wildcarded X name carries no
// FONT_NAME or POINT_SIZE property, so FindFont defaults the print font and
// size, and the far node ends up with the right screen font but a blank
// PostScript name and a different line height -- text that lays out
// differently.  Replaying the original call keeps all three.
class LinkFontCmd : public FontCmd, public DrawServCmd {
public:
    LinkFontCmd(ControlInfo*, PSFont* = nil, int fontnum = 0, const char* fontname = nil);
    LinkFontCmd(Editor* = nil, PSFont* = nil, int fontnum = 0, const char* fontname = nil);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);font(n);select(s :lock key)"
    // for all LocallySelected graphics, or empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
    int _fontnum;
    std::string _fontname;
};

//: PatternCmd with distributed script generation for DrawServ
// Mixes PatternCmd with DrawServCmd to provide dist_script() that
// serializes the pattern change for distribution to remote drawservs.
// patnum is the menu index from pattern(), maskargs the literal argument
// text from patternmask() -- whichever one made this command is what
// dist_script() replays, so the far node runs the same call, same idea as
// LinkColorCmd carrying fgnum/bgnum.
class LinkPatternCmd : public PatternCmd, public DrawServCmd {
public:
    LinkPatternCmd(ControlInfo*, PSPattern* = nil, int patnum = 0, const char* maskargs = nil);
    LinkPatternCmd(Editor* = nil, PSPattern* = nil, int patnum = 0, const char* maskargs = nil);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);pattern(patnum);select(s :lock key)"
    // for all LocallySelected graphics, or empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
    int _patnum;
    std::string _maskargs;
};

//: ColorCmd with distributed script generation for DrawServ
// Mixes ColorCmd with DrawServCmd to provide dist_script() that
// serializes the color change for distribution to remote drawservs.
// fgnum/bgnum are the menu indices from colors() -- carried through
// from ColorFunc::execute() so dist_script() can emit colors(fgn bgn)
// matching the local command exactly, same pattern as LinkBrushCmd.
class LinkColorCmd : public ColorCmd, public DrawServCmd {
public:
    LinkColorCmd(ControlInfo*, PSColor* fg, PSColor* bg, int fgnum, int bgnum);
    LinkColorCmd(Editor* = nil, PSColor* fg = nil, PSColor* bg = nil, int fgnum = 0, int bgnum = 0);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),...:unlock key);colors(fgnum bgnum);select(s :lock key)"
    // for all LocallySelected graphics, or empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
    int _fgnum, _bgnum;
};

//: FrontCmd with distributed script generation for DrawServ
// Mixes FrontCmd with DrawServCmd to provide dist_script() that
// serializes a move-to-front for distribution to remote drawservs.
// front() itself applies to whatever its clipboard holds -- the current
// selection, or a single explicit compview argument -- and it is
// Execute() itself that populates that clipboard (FrontCmd::Execute()),
// not the caller in the common case, so DrawServ::ExecuteCmd must run
// Execute() before calling dist_script() for this command, the reverse
// of the other Link*Cmd variants above (which read the live selection
// directly and so generate their script before executing). dist_script()
// then selects the same comps by grid id at the far end and replays a
// bare front(), the same select(:unlock)/select(:lock) bracket
// LinkBrushCmd uses.
class LinkFrontCmd : public FrontCmd, public DrawServCmd {
public:
    LinkFrontCmd(ControlInfo*);
    LinkFrontCmd(Editor* = nil);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);front();select(s :lock key)"
    // for every comp in this command's clipboard this node may relay, or
    // empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: BackCmd with distributed script generation for DrawServ
// Mixes BackCmd with DrawServCmd to provide dist_script() that
// serializes a move-to-back for distribution to remote drawservs; same
// Execute()-before-dist_script() ordering requirement as LinkFrontCmd,
// for the same reason (BackCmd::Execute() populates the clipboard).
class LinkBackCmd : public BackCmd, public DrawServCmd {
public:
    LinkBackCmd(ControlInfo*);
    LinkBackCmd(Editor* = nil);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);back();select(s :lock key)"
    // for every comp in this command's clipboard this node may relay, or
    // empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: MoveCmd with distributed script generation for DrawServ
// Mixes MoveCmd with DrawServCmd to relay a move as the ABSOLUTE resulting
// transform of each moved comp, not the delta move() carries -- move()
// applies to whatever is selected, like brush/color/pattern/font, but
// unlike them a delta accumulates (apply it twice and the graphic is
// somewhere else), where an absolute transform is idempotent (see
// LinkTransformCmd). So this walks the live selection the way LinkBrushCmd
// does, and for each comp it may relay, computes where the move lands and
// emits a trans() call there -- the same wire form LinkTransformCmd uses --
// rather than replaying move(dx,dy) itself.
class LinkMoveCmd : public MoveCmd, public DrawServCmd {
public:
    LinkMoveCmd(ControlInfo*, float = 0, float = 0);
    LinkMoveCmd(Editor* = nil, float = 0, float = 0);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);trans(grid(uuid)
    // a00,...,a21);...;select(s :lock key)", one trans() per comp in the
    // live selection this node may relay, or empty string if none.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: ScaleCmd with distributed script generation for DrawServ
// Mixes ScaleCmd with DrawServCmd to relay a scale (uniform or, via the
// interactive Stretch tool, non-uniform) as the ABSOLUTE resulting
// transform of each comp, same reasoning as LinkMoveCmd. Unlike a move's
// delta, a scale's resulting transform depends on each comp's own
// alignment point (Graphic::Scale() scales about a point derived from the
// comp's own bounds, converted through its parent chain) -- rather than
// reproduce that per-comp geometry here, DrawServ::ExecuteCmd runs
// Execute() before calling dist_script() for this command (like
// LinkFrontCmd/LinkBackCmd, the reverse of LinkMoveCmd's ordering), and
// dist_script() simply reads back each relayable comp's now-current
// transform.
class LinkScaleCmd : public ScaleCmd, public DrawServCmd {
public:
    // 4 is Center (IV-2_6/InterViews/alignment.h) spelled as a literal --
    // the bare name collides with the "current" IV library's own Center
    // under this translation unit's naming mode at this point in the file.
    LinkScaleCmd(ControlInfo*, float = 1, float = 1, Alignment = 4);
    LinkScaleCmd(Editor* = nil, float = 1, float = 1, Alignment = 4);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);trans(grid(uuid)
    // a00,...,a21);...;select(s :lock key)", one trans() per comp in the
    // live selection this node may relay, or empty string if none. Must be
    // called after Execute() -- see class comment.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: RotateCmd with distributed script generation for DrawServ
// Mixes RotateCmd with DrawServCmd to relay a rotation as the ABSOLUTE
// resulting transform of each comp, same reasoning as LinkScaleCmd
// (Graphic::Rotate() turns about each comp's own center) -- same
// Execute()-before-dist_script() ordering requirement.
class LinkRotateCmd : public RotateCmd, public DrawServCmd {
public:
    LinkRotateCmd(ControlInfo*, float = 0);
    LinkRotateCmd(Editor* = nil, float = 0);

    virtual const char* dist_script();
    // return "s=select();select(grid(uuid),... :unlock key);trans(grid(uuid)
    // a00,...,a21);...;select(s :lock key)", one trans() per comp in the
    // live selection this node may relay, or empty string if none. Must be
    // called after Execute() -- see LinkScaleCmd's class comment.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: GraphDupCmd with distributed script generation for DrawServ
// Mixes GraphDupCmd with DrawServCmd to relay a duplicate as the full
// definition of each new comp it creates. Unlike the other Link*Cmd's,
// the comps being relayed don't exist until Execute() runs, so
// DrawServ::ExecuteCmd always calls Execute() before dist_script() for
// this command, then dist_script() registers each new comp with
// DrawServ::add_grid() and writes its Script Definition(), the same
// per-comp scripting DrawServ::ExecuteCmd already does inline for
// PASTE_CMD.
class LinkDupCmd : public GraphDupCmd, public DrawServCmd {
public:
    LinkDupCmd(ControlInfo*, Clipboard* = nil);
    LinkDupCmd(Editor* = nil, Clipboard* = nil);

    virtual const char* dist_script();
    // return a ';'-separated Script Definition() for each comp this
    // Execute() created, or empty string if none. Must be called after
    // Execute() -- see class comment.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::string _dist_script_buf;
};

//: GraphDeleteCmd with distributed script generation for DrawServ
// Mixes GraphDeleteCmd with DrawServCmd to relay a delete by grid id to
// linked peers. Execute()/Unexecute() keep gridtable/compidtable in sync
// with the delete whether or not any peer is linked.
class LinkDeleteCmd : public GraphDeleteCmd, public DrawServCmd {
public:
    LinkDeleteCmd(ControlInfo*, Clipboard* = nil);
    LinkDeleteCmd(Editor* = nil, Clipboard* = nil);

    virtual void Execute();
    // capture ownership, run the base delete, then unregister each grid
    // id. Capture must come first: deleting clears the live selection,
    // which wipes GraphicId::selected() before dist_script() reads it.

    virtual void Unexecute();
    // undo the delete and re-register each target's grid id.

    virtual const char* dist_script();
    // return a ';'-separated script removing each comp Execute() deleted,
    // built from what Execute() already captured.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    struct DistTarget {
        OverlayComp* comp;
        std::string idstr;
        uuid_t id;
        boolean relayable;
        boolean locallyowned;
        uint32_t selectorkey;
        uuid_t selector;
    };
    void capture_one(DrawServ*, OverlayComp*);
    void capture_dist_state();
    // fill _dist_targets from the clipboard, or from the live selection
    // when a menu delete leaves the clipboard nil until Execute() runs.
    std::vector<DistTarget> _dist_targets;
    std::string _dist_script_buf;
};

// Mixes SetAttrCmd with DrawServCmd to provide dist_script() that emits one
// setattr() per target, naming it by grid id.  Attributes carry no lock, so
// unlike the graphic-state commands there is no select() :unlock bracket and
// no selection ownership to consult -- a target already in the grid table is
// relayable, one not yet distributed has nowhere to go.
class LinkSetAttrCmd : public SetAttrCmd, public DrawServCmd {
public:
    LinkSetAttrCmd(ControlInfo*, AttributeList* = nil);
    LinkSetAttrCmd(Editor* = nil, AttributeList* = nil);

    virtual const char* dist_script();
    // return a ';'-separated setattr() per target in the clipboard, or ""
    // for a replace() command:  the wire form merges, and removing a key
    // the far side still has would need a call that does not exist yet.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);
protected:
    std::string _dist_script_buf;
};

// Ownership of one graphic a group or ungroup acts on, read before it runs.
struct LinkStructTarget {
    OverlayComp* comp;
    std::string idstr;
    uuid_t id;
    boolean named;
    boolean relayable;
    boolean locallyowned;
    boolean unlocked;
    uint32_t selectorkey;
    uuid_t selector;
    std::vector<OverlayComp*> kids;
};

//: FrameGroupCmd with distributed script generation for DrawServ
// Relays a group by naming its members under their owner's :unlock/:lock
// bracket and passing the new group's attributes, :grid and :sid among
// them, to group(), so every node registers the same id.
class LinkGroupCmd : public FrameGroupCmd, public DrawServCmd {
public:
    LinkGroupCmd(ControlInfo*, OverlayComp* dest = nil);
    LinkGroupCmd(Editor* = nil, OverlayComp* dest = nil);

    virtual void Execute();
    // capture the members' ownership, group them, then give the group a
    // grid id and its members' lock.

    virtual void Unexecute();
    // undo the group here only, and tombstone the group's id.

    virtual const char* dist_script();
    // return the bracketed group() call, or "" when a member has no id
    // or is not relayable. Must be called after Execute().

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::vector<LinkStructTarget> _members;
    std::string _dist_script_buf;
};

//: FrameUngroupCmd with distributed script generation for DrawServ
// Relays an ungroup by naming each group under its owner's :unlock/:lock
// bracket. The group's id is tombstoned and its children, which keep their
// ids, take over its lock.
class LinkUngroupCmd : public FrameUngroupCmd, public DrawServCmd {
public:
    LinkUngroupCmd(ControlInfo*);
    LinkUngroupCmd(Editor* = nil);

    virtual void Execute();
    // leave out any group held by another node, hand each remaining
    // group's lock to its children, ungroup, then tombstone the group ids.

    virtual void Unexecute();
    // regroup here only, and revive each group's id with this node as owner.

    virtual const char* dist_script();
    // return the bracketed ungroup() call, built from what Execute()
    // captured.

    virtual Command* Copy();
    virtual ClassId GetClassId();
    virtual boolean IsA(ClassId);

protected:
    std::vector<LinkStructTarget> _groups;
    std::string _dist_script_buf;
};

#endif
