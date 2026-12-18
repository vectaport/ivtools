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

#include <DrawServ/linkcmd.h>
#include <Attribute/attribute.h>
#include <Attribute/attrlist.h>
#include <ComTerp/comvalue.h>
#include <DrawServ/linkselection.h>
#include <DrawServ/drawclasses.h>
#include <DrawServ/drawlinklist.h>
#include <DrawServ/drawserv-handler.h>
#include <DrawServ/drawserv.h>
#include <DrawServ/grid.h>
#include <OverlayUnidraw/ovclasses.h>
#include <OverlayUnidraw/ovcomps.h>
#include <OverlayUnidraw/ovraster.h>
#include <OverlayUnidraw/ovviews.h>
#include <OverlayUnidraw/scriptview.h>
#include <Unidraw/Graphic/pspaint.h>
#include <Unidraw/catalog.h>
#include <Unidraw/classes.h>
#include <Unidraw/creator.h>
#include <Unidraw/editor.h>
#include <Unidraw/iterator.h>
#include <Unidraw/selection.h>
#include <Unidraw/unidraw.h>
#include <Unidraw/clipboard.h>
#include <InterViews/transformer.h>

#include <sstream>
#include <uuid/uuid.h>
#if !defined(__APPLE__) && !defined(IV_UUID_STRING_T_DEFINED)
#define IV_UUID_STRING_T_DEFINED
typedef char uuid_string_t[37];  /* Apple-only type; Linux libuuid lacks it */
#endif

/*****************************************************************************/

LinkBrushCmd::LinkBrushCmd(ControlInfo* ci, PSBrush* br) : BrushCmd(ci, br) {}
LinkBrushCmd::LinkBrushCmd(Editor* ed, PSBrush* br) : BrushCmd(ed, br) {}

const char* LinkBrushCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    PSBrush* brush = GetBrush();
    if (!brush) return _dist_script_buf.c_str();

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    boolean any = false;
    uint32_t owner_key = 0;
    Iterator it;

    /* collect comps we own or a remote owner has unlocked through us;
       stamp the owner's key and sid, not ours, so ExecuteCmd excludes the origin. */
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (grid && (grid->selected() == LinkSelection::LocallySelected ||
                     grid->unlocked())) {
            if (!any) {
                sbuf << "s=select();select(grid(";
                any = true;
                /* interim limitation: owner key and sid come from the first
                   matching comp, correct only while comps share one owner. */
                if (grid->selected() == LinkSelection::LocallySelected) {
                    owner_key = drawserv->sessionidkey();
                    uuid_copy(_dist_owner_sid, drawserv->sessionid());
                } else {
                    owner_key = grid->selectorkey();
                    uuid_copy(_dist_owner_sid, grid->selector());
                }
            } else {
                sbuf << ",grid(";
            }
            char gidstr[9];
            snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());
            sbuf << "\"" << gidstr << "\")";
        }
    }

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        if (brush->None())
            sbuf << ";brush(:none);select(s :lock \"" << keystr << "\")";
        else
            sbuf << ";brush(" << brush->GetLinePattern() << ","
                 << brush->Width() << ");select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkBrushCmd::Copy() {
    LinkBrushCmd* copy = new LinkBrushCmd(CopyControlInfo(), GetBrush());
    InitCopy(copy);
    return copy;
}

ClassId LinkBrushCmd::GetClassId() { return LINK_BRUSH_CMD; }
boolean LinkBrushCmd::IsA(ClassId id) { return id == LINK_BRUSH_CMD || BrushCmd::IsA(id); }

/*****************************************************************************/

LinkTransformCmd::LinkTransformCmd(Editor* ed, Transformer* t) : SetTransformCmd(ed, t) {}

const char* LinkTransformCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    Transformer* delta = GetTransformer();
    if (!delta) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    /* trans() names its target, so the comp comes from the clipboard, not
       the selection, but ownership still comes from the grid either way. */
    Clipboard* cb = GetClipboard();
    if (!cb) return _dist_script_buf.c_str();
    Iterator i;
    cb->First(i);
    if (cb->Done(i)) return _dist_script_buf.c_str();
    OverlayComp* comp = (OverlayComp*)cb->GetComp(i);
    if (!comp) return _dist_script_buf.c_str();

    void* ptr = nil;
    drawserv->compidtable()->find(ptr, comp);
    GraphicId* grid = (GraphicId*)ptr;
    if (!grid) return _dist_script_buf.c_str();   /* not distributed yet */

    /* relay only what this node owns or a remote owner has unlocked through
       it, the gate LinkBrushCmd applies, else two nodes bounce it forever. */
    boolean locally_owned = (grid->selected() == LinkSelection::LocallySelected);
    if (!locally_owned && !grid->unlocked())
        return _dist_script_buf.c_str();

    uint32_t owner_key = 0;
    if (locally_owned) {
        owner_key = drawserv->sessionidkey();
        uuid_copy(_dist_owner_sid, drawserv->sessionid());
    } else {
        /* forward the owner's key rather than re-derive it, so the bracket
           stays valid at the next hop; see LinkBrushCmd for why. */
        owner_key = grid->selectorkey();
        uuid_copy(_dist_owner_sid, grid->selector());
    }

    /* dist_script runs before Execute, so the graphic still holds the
       pre-delta transform; send where it will land, not the nudge. */
    Graphic* gr = comp->GetGraphic();
    if (!gr) return _dist_script_buf.c_str();
    Transformer result;
    Transformer* cur = gr->GetTransformer();
    if (cur) result = *cur;
    result.postmultiply(*delta);

    float a00, a01, a10, a11, a20, a21;
    result.matrix(a00, a01, a10, a11, a20, a21);

    char keystr[9];
    snprintf(keystr, sizeof(keystr), "%08X", owner_key);
    char gidstr[9];
    snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());

    /* the select(:unlock)/select(:lock) bracket carries the owner, not the
       address (trans() already names its graphic), for the far node's dist_script. */
    std::ostringstream sbuf;
    sbuf << "s=select();select(grid(\"" << gidstr << "\")"
	 << " :unlock \"" << keystr << "\")"
	 << ";trans(grid(\"" << gidstr << "\") "
	 << a00 << "," << a01 << "," << a10 << ","
	 << a11 << "," << a20 << "," << a21 << ")"
	 << ";select(s :lock \"" << keystr << "\")";
    _dist_script_buf = sbuf.str();

    return _dist_script_buf.c_str();
}

Command* LinkTransformCmd::Copy() {
    LinkTransformCmd* copy = new LinkTransformCmd(GetEditor(), GetTransformer());
    InitCopy(copy);
    return copy;
}

ClassId LinkTransformCmd::GetClassId() { return LINK_TRANSFORM_CMD; }
boolean LinkTransformCmd::IsA(ClassId id) {
    return id == LINK_TRANSFORM_CMD || SetTransformCmd::IsA(id);
}

/*****************************************************************************/

LinkFontCmd::LinkFontCmd(ControlInfo* ci, PSFont* font, int fontnum, const char* fontname)
  : FontCmd(ci, font), _fontnum(fontnum), _fontname(fontname ? fontname : "") {}
LinkFontCmd::LinkFontCmd(Editor* ed, PSFont* font, int fontnum, const char* fontname)
  : FontCmd(ed, font), _fontnum(fontnum), _fontname(fontname ? fontname : "") {}

const char* LinkFontCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    /* only the call that built this command knows which form to replay */
    if (_fontnum <= 0 && _fontname.empty()) return _dist_script_buf.c_str();

    if (!GetFont()) return _dist_script_buf.c_str();

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    boolean any = false;
    uint32_t owner_key = 0;
    Iterator it;

    /* same collection and relay rules as LinkBrushCmd; see its comment. */
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (grid && (grid->selected() == LinkSelection::LocallySelected ||
                     grid->unlocked())) {
            if (!any) {
                sbuf << "s=select();select(grid(";
                any = true;
                if (grid->selected() == LinkSelection::LocallySelected) {
                    owner_key = drawserv->sessionidkey();
                    uuid_copy(_dist_owner_sid, drawserv->sessionid());
                } else {
                    owner_key = grid->selectorkey();
                    uuid_copy(_dist_owner_sid, grid->selector());
                }
            } else {
                sbuf << ",grid(";
            }
            char gidstr[9];
            snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());
            sbuf << "\"" << gidstr << "\")";
        }
    }

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        if (_fontnum > 0)
            sbuf << ";font(" << _fontnum << ")";
        else
            sbuf << ";fontbyname(\"" << _fontname << "\")";
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkFontCmd::Copy() {
    LinkFontCmd* copy = new LinkFontCmd(CopyControlInfo(), GetFont(), _fontnum,
                                        _fontname.empty() ? nil : _fontname.c_str());
    InitCopy(copy);
    return copy;
}

ClassId LinkFontCmd::GetClassId() { return LINK_FONT_CMD; }
boolean LinkFontCmd::IsA(ClassId id) { return id == LINK_FONT_CMD || FontCmd::IsA(id); }

/*****************************************************************************/

LinkPatternCmd::LinkPatternCmd(ControlInfo* ci, PSPattern* pat, int patnum, const char* maskargs)
  : PatternCmd(ci, pat), _patnum(patnum), _maskargs(maskargs ? maskargs : "") {}
LinkPatternCmd::LinkPatternCmd(Editor* ed, PSPattern* pat, int patnum, const char* maskargs)
  : PatternCmd(ed, pat), _patnum(patnum), _maskargs(maskargs ? maskargs : "") {}

const char* LinkPatternCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    /* the far node needs a menu index or the patternmask bits to resolve
       this the same way; with neither, say nothing rather than guess. */
    if (_patnum <= 0 && _maskargs.empty()) return _dist_script_buf.c_str();

    if (!GetPattern()) return _dist_script_buf.c_str();

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    boolean any = false;
    uint32_t owner_key = 0;
    Iterator it;

    /* same collection and relay rules as LinkBrushCmd; see its comment. */
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (grid && (grid->selected() == LinkSelection::LocallySelected ||
                     grid->unlocked())) {
            if (!any) {
                sbuf << "s=select();select(grid(";
                any = true;
                if (grid->selected() == LinkSelection::LocallySelected) {
                    owner_key = drawserv->sessionidkey();
                    uuid_copy(_dist_owner_sid, drawserv->sessionid());
                } else {
                    owner_key = grid->selectorkey();
                    uuid_copy(_dist_owner_sid, grid->selector());
                }
            } else {
                sbuf << ",grid(";
            }
            char gidstr[9];
            snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());
            sbuf << "\"" << gidstr << "\")";
        }
    }

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        if (_patnum > 0)
            sbuf << ";pattern(" << _patnum << ")";
        else
            sbuf << ";patternmask(" << _maskargs << ")";
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkPatternCmd::Copy() {
    LinkPatternCmd* copy = new LinkPatternCmd(CopyControlInfo(), GetPattern(), _patnum,
                                              _maskargs.empty() ? nil : _maskargs.c_str());
    InitCopy(copy);
    return copy;
}

ClassId LinkPatternCmd::GetClassId() { return LINK_PATTERN_CMD; }
boolean LinkPatternCmd::IsA(ClassId id) { return id == LINK_PATTERN_CMD || PatternCmd::IsA(id); }

/*****************************************************************************/

/* format a PSColor as "#RRGGBB".  Prefer the color's own name when it is
   already a clean "#" + 6 hex-digit string (the colors("#RRGGBB") path) so
   it round-trips exactly; otherwise derive from intensities (0..1 floats),
   which is the reliable ground truth for the menu path where the name is a
   palette label like "Black".  Intensity derivation can lose a least-
   significant bit through the 8->16->8 bit X11 color path, so the name is
   preferred when it is itself an exact hex spec. */
static boolean is_hex6(const char* s) {
    if (!s || s[0] != '#') return false;
    int i;
    for (i = 1; i <= 6; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return false;
    }
    return s[7] == '\0';
}

static void color_to_hex(PSColor* c, char* out /* >= 8 bytes */) {
    if (!c || c->None()) { strcpy(out, "None"); return; }
    const char* name = c->GetName();
    if (is_hex6(name)) { strcpy(out, name); return; }
    ColorIntensity r, g, b;
    c->GetIntensities(r, g, b);
    int ri = (int)(r * 255.0 + 0.5);
    int gi = (int)(g * 255.0 + 0.5);
    int bi = (int)(b * 255.0 + 0.5);
    if (ri < 0) ri = 0; if (ri > 255) ri = 255;
    if (gi < 0) gi = 0; if (gi > 255) gi = 255;
    if (bi < 0) bi = 0; if (bi > 255) bi = 255;
    snprintf(out, 8, "#%02x%02x%02x", ri, gi, bi);
}

LinkColorCmd::LinkColorCmd(ControlInfo* ci, PSColor* fg, PSColor* bg, int fgnum, int bgnum)
    : ColorCmd(ci, fg, bg), _fgnum(fgnum), _bgnum(bgnum) {}
LinkColorCmd::LinkColorCmd(Editor* ed, PSColor* fg, PSColor* bg, int fgnum, int bgnum)
    : ColorCmd(ed, fg, bg), _fgnum(fgnum), _bgnum(bgnum) {}

const char* LinkColorCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    boolean any = false;
    uint32_t owner_key = 0;
    Iterator it;

    /* same originate-or-relay collection as LinkBrushCmd::dist_script(),
       stamped with the owner's key. */
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (grid && (grid->selected() == LinkSelection::LocallySelected ||
                     grid->unlocked())) {
            if (!any) {
                sbuf << "s=select();select(grid(";
                any = true;
                /* interim limitation: owner key and sid come from the first
                   matching comp, correct only while comps share one owner. */
                if (grid->selected() == LinkSelection::LocallySelected) {
                    owner_key = drawserv->sessionidkey();
                    uuid_copy(_dist_owner_sid, drawserv->sessionid());
                } else {
                    owner_key = grid->selectorkey();
                    uuid_copy(_dist_owner_sid, grid->selector());
                }
            } else {
                sbuf << ",grid(";
            }
            char gidstr[9];
            snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());
            sbuf << "\"" << gidstr << "\")";
        }
    }

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
        sbuf << " :unlock \"" << keystr << "\")";
        /* serialize by RGB intensities so the menu path and colors()
           path distribute identically and palette-independently */
        char fghex[8], bghex[8];
        color_to_hex(GetFgColor(), fghex);
        color_to_hex(GetBgColor(), bghex);
        sbuf << ";colors(\"" << fghex << "\" \"" << bghex << "\")";
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkColorCmd::Copy() {
    LinkColorCmd* copy = new LinkColorCmd(CopyControlInfo(),
                                          GetFgColor(), GetBgColor(),
                                          _fgnum, _bgnum);
    InitCopy(copy);
    return copy;
}

ClassId LinkColorCmd::GetClassId() { return LINK_COLOR_CMD; }
boolean LinkColorCmd::IsA(ClassId id) {
    return id == LINK_COLOR_CMD || ColorCmd::IsA(id);
}

/*****************************************************************************/

/* shared by LinkFrontCmd::dist_script() and LinkBackCmd::dist_script():
   collect grid ids from cb this node may relay (owns, or a remote owner
   has unlocked through it), stamping the owner's key/sid so ExecuteCmd
   excludes the link back toward the change's origin.  Unlike the
   graphic-state commands above, front()/back() read this command's own
   clipboard rather than the live selection -- populated by Execute()
   itself (FrontCmd::Execute()/BackCmd::Execute()), from a single
   explicit target set beforehand (FrontSelectionFunc/BackSelectionFunc)
   or, when nothing was set, from the live selection -- so this walks cb
   instead of ed->GetSelection(), and DrawServ::ExecuteCmd calls
   Execute() before dist_script() for these two commands. */
static boolean collect_relayable_grids(Clipboard* cb, DrawServ* drawserv,
                                        std::ostringstream& sbuf,
                                        uint32_t& owner_key,
                                        uuid_t owner_sid) {
    boolean any = false;
    Iterator it;
    for (cb->First(it); !cb->Done(it); cb->Next(it)) {
        OverlayComp* comp = (OverlayComp*)cb->GetComp(it);
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (!grid) continue;   /* not distributed yet */
        if (grid->selected() == LinkSelection::LocallySelected || grid->unlocked()) {
            if (!any) {
                sbuf << "s=select();select(grid(";
                any = true;
                if (grid->selected() == LinkSelection::LocallySelected) {
                    owner_key = drawserv->sessionidkey();
                    uuid_copy(owner_sid, drawserv->sessionid());
                } else {
                    owner_key = grid->selectorkey();
                    uuid_copy(owner_sid, grid->selector());
                }
            } else {
                sbuf << ",grid(";
            }
            sbuf << "\"" << grid->idstr() << "\")";
        }
    }
    return any;
}

LinkFrontCmd::LinkFrontCmd(ControlInfo* ci) : FrontCmd(ci) {}
LinkFrontCmd::LinkFrontCmd(Editor* ed) : FrontCmd(ed) {}

const char* LinkFrontCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    Clipboard* cb = GetClipboard();
    if (!cb) return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    uint32_t owner_key = 0;
    boolean any = collect_relayable_grids(cb, drawserv, sbuf, owner_key, _dist_owner_sid);

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        sbuf << ";front();select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkFrontCmd::Copy() {
    LinkFrontCmd* copy = new LinkFrontCmd(CopyControlInfo());
    InitCopy(copy);
    return copy;
}

ClassId LinkFrontCmd::GetClassId() { return LINK_FRONT_CMD; }
boolean LinkFrontCmd::IsA(ClassId id) { return id == LINK_FRONT_CMD || FrontCmd::IsA(id); }

/*****************************************************************************/

LinkBackCmd::LinkBackCmd(ControlInfo* ci) : BackCmd(ci) {}
LinkBackCmd::LinkBackCmd(Editor* ed) : BackCmd(ed) {}

const char* LinkBackCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    Clipboard* cb = GetClipboard();
    if (!cb) return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    uint32_t owner_key = 0;
    boolean any = collect_relayable_grids(cb, drawserv, sbuf, owner_key, _dist_owner_sid);

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        sbuf << ";back();select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkBackCmd::Copy() {
    LinkBackCmd* copy = new LinkBackCmd(CopyControlInfo());
    InitCopy(copy);
    return copy;
}

ClassId LinkBackCmd::GetClassId() { return LINK_BACK_CMD; }
boolean LinkBackCmd::IsA(ClassId id) { return id == LINK_BACK_CMD || BackCmd::IsA(id); }

/*****************************************************************************/

LinkMoveCmd::LinkMoveCmd(ControlInfo* ci, float dx, float dy) : MoveCmd(ci, dx, dy) {}
LinkMoveCmd::LinkMoveCmd(Editor* ed, float dx, float dy) : MoveCmd(ed, dx, dy) {}

const char* LinkMoveCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    float dx, dy;
    GetMovement(dx, dy);
    if (dx == 0 && dy == 0) return _dist_script_buf.c_str();

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    Transformer delta;
    delta.translate(dx, dy);

    std::ostringstream sbuf, transbuf;
    boolean any = false;
    uint32_t owner_key = 0;
    Iterator it;

    /* one trans() per relayable comp instead of a replayed move(dx,dy) --
       each comp's own resulting position is idempotent, the shared delta
       is not (see class comment). */
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (!grid || !(grid->selected() == LinkSelection::LocallySelected ||
                       grid->unlocked()))
            continue;

        Graphic* gr = comp->GetGraphic();
        if (!gr) continue;
        Transformer result;
        Transformer* cur = gr->GetTransformer();
        if (cur) result = *cur;
        result.postmultiply(delta);

        float a00, a01, a10, a11, a20, a21;
        result.matrix(a00, a01, a10, a11, a20, a21);

        char gidstr[9];
        snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());

        if (!any) {
            sbuf << "s=select();select(grid(\"" << gidstr << "\")";
            any = true;
            if (grid->selected() == LinkSelection::LocallySelected) {
                owner_key = drawserv->sessionidkey();
                uuid_copy(_dist_owner_sid, drawserv->sessionid());
            } else {
                owner_key = grid->selectorkey();
                uuid_copy(_dist_owner_sid, grid->selector());
            }
        } else {
            sbuf << ",grid(\"" << gidstr << "\")";
        }

        transbuf << ";trans(grid(\"" << gidstr << "\") "
                  << a00 << "," << a01 << "," << a10 << ","
                  << a11 << "," << a20 << "," << a21 << ")";
    }

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
        sbuf << " :unlock \"" << keystr << "\")";
        sbuf << transbuf.str();
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkMoveCmd::Copy() {
    float dx, dy;
    GetMovement(dx, dy);
    LinkMoveCmd* copy = new LinkMoveCmd(CopyControlInfo(), dx, dy);
    InitCopy(copy);
    return copy;
}

ClassId LinkMoveCmd::GetClassId() { return LINK_MOVE_CMD; }
boolean LinkMoveCmd::IsA(ClassId id) { return id == LINK_MOVE_CMD || MoveCmd::IsA(id); }

/*****************************************************************************/

/* shared by LinkScaleCmd::dist_script() and LinkRotateCmd::dist_script():
   both run AFTER Execute() has already applied the scale/rotate to each
   comp's own Graphic (see their class comments -- unlike LinkMoveCmd's
   uniform delta, a scale or rotation's resulting transform depends on a
   per-comp alignment/center point that Graphic::Scale()/Rotate() derive
   from the comp's own bounds and parent chain, so predicting it here
   would mean duplicating that geometry). So this walks the live
   selection like LinkMoveCmd, but simply reads back each relayable
   comp's now-current absolute transform instead of computing one. */
static boolean collect_relayable_selection_transforms(
    LinkSelection* sel, DrawServ* drawserv,
    std::ostringstream& sbuf, std::ostringstream& transbuf,
    uint32_t& owner_key, uuid_t owner_sid
) {
    boolean any = false;
    Iterator it;
    for (sel->First(it); !sel->Done(it); sel->Next(it)) {
        OverlayView* view = (OverlayView*)sel->GetView(it);
        OverlayComp* comp = view ? (OverlayComp*)view->GetSubject() : nil;
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (!grid || !(grid->selected() == LinkSelection::LocallySelected ||
                       grid->unlocked()))
            continue;

        Graphic* gr = comp->GetGraphic();
        if (!gr) continue;
        float a00 = 1, a01 = 0, a10 = 0, a11 = 1, a20 = 0, a21 = 0;
        Transformer* cur = gr->GetTransformer();
        if (cur) cur->matrix(a00, a01, a10, a11, a20, a21);

        char gidstr[9];
        snprintf(gidstr, sizeof(gidstr), "%08X", grid->idkey());

        if (!any) {
            sbuf << "s=select();select(grid(\"" << gidstr << "\")";
            any = true;
            if (grid->selected() == LinkSelection::LocallySelected) {
                owner_key = drawserv->sessionidkey();
                uuid_copy(owner_sid, drawserv->sessionid());
            } else {
                owner_key = grid->selectorkey();
                uuid_copy(owner_sid, grid->selector());
            }
        } else {
            sbuf << ",grid(\"" << gidstr << "\")";
        }

        transbuf << ";trans(grid(\"" << gidstr << "\") "
                  << a00 << "," << a01 << "," << a10 << ","
                  << a11 << "," << a20 << "," << a21 << ")";
    }
    return any;
}

LinkScaleCmd::LinkScaleCmd(ControlInfo* ci, float sx, float sy, Alignment a) : ScaleCmd(ci, sx, sy, a) {}
LinkScaleCmd::LinkScaleCmd(Editor* ed, float sx, float sy, Alignment a) : ScaleCmd(ed, sx, sy, a) {}

const char* LinkScaleCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf, transbuf;
    uint32_t owner_key = 0;
    boolean any = collect_relayable_selection_transforms(
        sel, drawserv, sbuf, transbuf, owner_key, _dist_owner_sid);

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
        sbuf << " :unlock \"" << keystr << "\")";
        sbuf << transbuf.str();
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkScaleCmd::Copy() {
    float sx, sy;
    GetScaling(sx, sy);
    LinkScaleCmd* copy = new LinkScaleCmd(CopyControlInfo(), sx, sy, GetAlignment());
    InitCopy(copy);
    return copy;
}

ClassId LinkScaleCmd::GetClassId() { return LINK_SCALE_CMD; }
boolean LinkScaleCmd::IsA(ClassId id) { return id == LINK_SCALE_CMD || ScaleCmd::IsA(id); }

/*****************************************************************************/

LinkRotateCmd::LinkRotateCmd(ControlInfo* ci, float angle) : RotateCmd(ci, angle) {}
LinkRotateCmd::LinkRotateCmd(Editor* ed, float angle) : RotateCmd(ed, angle) {}

const char* LinkRotateCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    Editor* ed = GetEditor();
    if (!ed) return _dist_script_buf.c_str();

    LinkSelection* sel = (LinkSelection*)ed->GetSelection();
    if (!sel) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::ostringstream sbuf, transbuf;
    uint32_t owner_key = 0;
    boolean any = collect_relayable_selection_transforms(
        sel, drawserv, sbuf, transbuf, owner_key, _dist_owner_sid);

    if (any) {
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
        sbuf << " :unlock \"" << keystr << "\")";
        sbuf << transbuf.str();
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkRotateCmd::Copy() {
    LinkRotateCmd* copy = new LinkRotateCmd(CopyControlInfo(), GetRotation());
    InitCopy(copy);
    return copy;
}

ClassId LinkRotateCmd::GetClassId() { return LINK_ROTATE_CMD; }
boolean LinkRotateCmd::IsA(ClassId id) { return id == LINK_ROTATE_CMD || RotateCmd::IsA(id); }

/*****************************************************************************/

LinkDupCmd::LinkDupCmd(ControlInfo* ci, Clipboard* cb) : GraphDupCmd(ci, cb) {}
LinkDupCmd::LinkDupCmd(Editor* ed, Clipboard* cb) : GraphDupCmd(ed, cb) {}

const char* LinkDupCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    Clipboard* cb = GetClipboard();
    if (!cb) return _dist_script_buf.c_str();

    std::ostringstream sbuf;
    boolean scripted = false;
    uuid_t grid, sid;

    Iterator it;
    for (cb->First(it); !cb->Done(it); cb->Next(it)) {
        OverlayComp* comp = (OverlayComp*)cb->GetComp(it);
        if (!comp) continue;

        /* add_grid() replaces the ids Copy() carried over at every depth;
           each duplicate needs its own cleared pair. */
        uuid_clear(grid);
        uuid_clear(sid);
        drawserv->add_grid(comp, grid, sid);

        std::ostringstream compbuf;
        if (drawserv->script_comp(comp, compbuf)) {
            if (scripted) sbuf << ';';
            else scripted = true;
            sbuf << compbuf.str();
        }
    }

    if (scripted) {
        uuid_copy(_dist_owner_sid, sid);
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkDupCmd::Copy() {
    LinkDupCmd* copy = new LinkDupCmd(CopyControlInfo(), GetClipboard());
    InitCopy(copy);
    return copy;
}

ClassId LinkDupCmd::GetClassId() { return LINK_DUP_CMD; }
boolean LinkDupCmd::IsA(ClassId id) { return id == LINK_DUP_CMD || GraphDupCmd::IsA(id); }

/*****************************************************************************/

/* held here whether or not it is still selected here; a child of a
   group is held through the group, not by its own id */
static boolean held_here(DrawServ* drawserv, GraphicId* grid, OverlayComp* comp) {
    if (grid->selected() == LinkSelection::LocallySelected) return true;
    return grid->selected() == LinkSelection::NotSelected &&
        !uuid_is_null(grid->selector()) &&
        uuid_compare(grid->selector(), drawserv->sessionid()) == 0 &&
        !drawserv->nested_grid(comp);
}

LinkDeleteCmd::LinkDeleteCmd(ControlInfo* ci, Clipboard* cb) : GraphDeleteCmd(ci, cb) {}
LinkDeleteCmd::LinkDeleteCmd(Editor* ed, Clipboard* cb) : GraphDeleteCmd(ed, cb) {}

void LinkDeleteCmd::capture_one(DrawServ* drawserv, OverlayComp* comp) {
    void* ptr = nil;
    if (comp) drawserv->compidtable()->find(ptr, comp);
    GraphicId* grid = (GraphicId*)ptr;
    if (!grid) return;   /* not distributed yet */

    DistTarget t;
    t.comp = comp;
    t.idstr = grid->idstr();
    uuid_copy(t.id, grid->id());
    t.locallyowned = held_here(drawserv, grid, comp);
    t.relayable = t.locallyowned || grid->unlocked();
    t.selectorkey = grid->selectorkey();
    uuid_copy(t.selector, grid->selector());
    _dist_targets.push_back(t);
}

void LinkDeleteCmd::capture_dist_state() {
    _dist_targets.clear();

    DrawServ* drawserv = (DrawServ*)unidraw;
    Clipboard* cb = GetClipboard();
    if (cb) {
        Iterator it;
        for (cb->First(it); !cb->Done(it); cb->Next(it))
            capture_one(drawserv, (OverlayComp*)cb->GetComp(it));
        return;
    }

    Editor* ed = GetEditor();
    Selection* s = ed ? ed->GetSelection() : nil;
    if (!s) return;
    Iterator it;
    for (s->First(it); !s->Done(it); s->Next(it)) {
        OverlayView* view = (OverlayView*)s->GetView(it);
        if (view) capture_one(drawserv, view->GetOverlayComp());
    }
}

void LinkDeleteCmd::Execute() {
    capture_dist_state();
    GraphDeleteCmd::Execute();

    DrawServ* drawserv = (DrawServ*)unidraw;
    for (size_t i = 0; i < _dist_targets.size(); i++)
        drawserv->remove_grid(_dist_targets[i].comp);
}

void LinkDeleteCmd::Unexecute() {
    GraphDeleteCmd::Unexecute();

    DrawServ* drawserv = (DrawServ*)unidraw;
    for (size_t i = 0; i < _dist_targets.size(); i++) {
        DistTarget& t = _dist_targets[i];

        /* a relayable delete purged the id on every node that saw it, so
           reviving it here makes this node the sole claimant. */
        /* a non-relayable delete never left this node, so the saved
           owner still holds its own copy. */
        uuid_t owner;
        uuid_copy(owner, t.relayable ? drawserv->sessionid() : t.selector);
        drawserv->restore_grid(t.comp, t.id, owner);
    }

    /* the base undo already selected these comps and ran Reserve() with
       no GraphicId yet to find, so it never claimed them -- restore_grid()
       just registered one, so Reserve() again picks up where it left off. */
    Editor* ed = GetEditor();
    LinkSelection* sel = ed ? (LinkSelection*)ed->GetSelection() : nil;
    if (sel) sel->Reserve();
}

const char* LinkDeleteCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    std::ostringstream sbuf, delbuf;
    boolean any = false;
    uint32_t owner_key = 0;

    /* delete() takes each target as its own explicit arg, unlike
       front()/back() which always act on the just-made selection, so
       each grid id goes into delbuf alongside the select() prefix in
       sbuf, same two-buffer shape as LinkMoveCmd's sbuf/transbuf. */
    for (size_t i = 0; i < _dist_targets.size(); i++) {
        const DistTarget& t = _dist_targets[i];
        if (!t.relayable) continue;

        if (!any) {
            sbuf << "s=select();select(grid(\"" << t.idstr << "\")";
            any = true;
            if (t.locallyowned) {
                owner_key = drawserv->sessionidkey();
                uuid_copy(_dist_owner_sid, drawserv->sessionid());
            } else {
                owner_key = t.selectorkey;
                uuid_copy(_dist_owner_sid, t.selector);
            }
            delbuf << "delete(grid(\"" << t.idstr << "\")";
        } else {
            sbuf << ",grid(\"" << t.idstr << "\")";
            delbuf << ",grid(\"" << t.idstr << "\")";
        }
    }

    if (any) {
        delbuf << ")";
        char keystr[9];
        snprintf(keystr, sizeof(keystr), "%08X", owner_key);
	sbuf << " :unlock \"" << keystr << "\")";
        sbuf << ";" << delbuf.str();
        sbuf << ";select(s :lock \"" << keystr << "\")";
        _dist_script_buf = sbuf.str();
    }

    return _dist_script_buf.c_str();
}

Command* LinkDeleteCmd::Copy() {
    Command* copy = new LinkDeleteCmd(CopyControlInfo());
    InitCopy(copy);
    ((OvDeleteCmd*)copy)->Reversable(Reversable());
    return copy;
}

ClassId LinkDeleteCmd::GetClassId() { return LINK_DELETE_CMD; }
boolean LinkDeleteCmd::IsA(ClassId id) { return id == LINK_DELETE_CMD || GraphDeleteCmd::IsA(id); }

/*****************************************************************************/

LinkSetAttrCmd::LinkSetAttrCmd(ControlInfo* c, AttributeList* al)
: SetAttrCmd(c, al), DrawServCmd() {
}

LinkSetAttrCmd::LinkSetAttrCmd(Editor* ed, AttributeList* al)
: SetAttrCmd(ed, al), DrawServCmd() {
}

const char* LinkSetAttrCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    /* a replace() carries the list the target ends up with, and setattr()
       only merges, so emitting it would leave a removed key behind on the
       far side rather than diverge visibly. */
    if (replace()) return _dist_script_buf.c_str();

    Clipboard* cb = GetClipboard();
    if (!cb || !attrlist()) return _dist_script_buf.c_str();

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    /* the change originated here unless it arrived over a link, in which
       case a session id reachable through that link excludes its sender
       from the relay while the change still flows onward. */
    DrawServHandler* handler = DrawServHandler::current();
    DrawLink* orglink = handler ? handler->drawlink() : nil;
    if (!orglink || !drawserv->linksid(orglink, _dist_owner_sid))
        uuid_copy(_dist_owner_sid, drawserv->sessionid());

    /* the peer parses this script, so it must stay re-parseable: elision is
       allowed by default and would drop elements past the cutoff out of an
       array attribute, leaving the far side a shortened value to read. */
    boolean save_elide = ComValue::elide();
    ComValue::elide(false);

    std::ostringstream sbuf;
    boolean any = false;
    Iterator it;
    for (cb->First(it); !cb->Done(it); cb->Next(it)) {
        OverlayComp* comp = (OverlayComp*)cb->GetComp(it);
        void* ptr = nil;
        if (comp) drawserv->compidtable()->find(ptr, comp);
        GraphicId* grid = (GraphicId*)ptr;
        if (!grid) continue;   /* not distributed yet */

        if (any) sbuf << ';';
        any = true;
        /* the attrlist serializes bare, as the ":key val" keywords the
           far side's setattr() reads back -- the call recreates itself. */
        sbuf << "setattr(grid(\"" << grid->idstr() << "\") "
             << *attrlist() << ")";
    }

    ComValue::elide(save_elide);

    if (any) _dist_script_buf = sbuf.str();
    return _dist_script_buf.c_str();
}

Command* LinkSetAttrCmd::Copy() {
    LinkSetAttrCmd* copy = new LinkSetAttrCmd(CopyControlInfo(),
					      new AttributeList(attrlist()));
    copy->replace() = replace();
    InitCopy(copy);
    return copy;
}

ClassId LinkSetAttrCmd::GetClassId() { return LINK_SETATTR_CMD; }
boolean LinkSetAttrCmd::IsA(ClassId id) {
    return id == LINK_SETATTR_CMD || SetAttrCmd::IsA(id);
}

/*****************************************************************************/

static GraphicId* struct_grid(DrawServ* drawserv, OverlayComp* comp) {
    void* ptr = nil;
    if (comp) drawserv->compidtable()->find(ptr, comp);
    return (GraphicId*)ptr;
}

/* the comps a group or ungroup acts on: its clipboard, or the live
   selection when a menu command leaves the clipboard nil */
static void struct_comps(Command* cmd, std::vector<OverlayComp*>& comps) {
    Iterator it;
    Clipboard* cb = cmd->GetClipboard();
    if (cb) {
        for (cb->First(it); !cb->Done(it); cb->Next(it))
            comps.push_back((OverlayComp*)cb->GetComp(it));
        return;
    }
    Editor* ed = cmd->GetEditor();
    Selection* s = ed ? ed->GetSelection() : nil;
    if (!s) return;
    for (s->First(it); !s->Done(it); s->Next(it)) {
        OverlayView* view = (OverlayView*)s->GetView(it);
        if (view) comps.push_back(view->GetOverlayComp());
    }
}

static void struct_target(DrawServ* drawserv, OverlayComp* comp, LinkStructTarget& t) {
    t.comp = comp;
    t.named = t.relayable = t.locallyowned = t.unlocked = false;
    t.selectorkey = 0;
    uuid_clear(t.id);
    uuid_clear(t.selector);
    GraphicId* grid = struct_grid(drawserv, comp);
    if (!grid) return;
    t.named = true;
    t.idstr = grid->idstr();
    uuid_copy(t.id, grid->id());
    t.locallyowned = held_here(drawserv, grid, comp);
    t.unlocked = grid->unlocked();
    t.relayable = t.locallyowned || t.unlocked;
    t.selectorkey = grid->selectorkey();
    uuid_copy(t.selector, grid->selector());
}

/* s=select();select(grid(...) :unlock key);<body>;select(s :lock key),
   keyed to the first target's owner */
static std::string struct_bracket(DrawServ* drawserv,
                                  const std::vector<const LinkStructTarget*>& targets,
                                  const std::string& body, uuid_t owner_sid) {
    const LinkStructTarget& first = *targets[0];
    uint32_t owner_key;
    if (first.locallyowned) {
        owner_key = drawserv->sessionidkey();
        uuid_copy(owner_sid, drawserv->sessionid());
    } else {
        owner_key = first.selectorkey;
        uuid_copy(owner_sid, first.selector);
    }
    char keystr[9];
    snprintf(keystr, sizeof(keystr), "%08X", owner_key);

    std::ostringstream sbuf;
    sbuf << "s=select();select(";
    for (size_t i = 0; i < targets.size(); i++) {
        if (i) sbuf << ",";
        sbuf << "grid(\"" << targets[i]->idstr << "\")";
    }
    sbuf << " :unlock \"" << keystr << "\");" << body
         << ";select(s :lock \"" << keystr << "\")";
    return sbuf.str();
}

LinkGroupCmd::LinkGroupCmd(ControlInfo* ci, OverlayComp* d) : FrameGroupCmd(ci, d) {}
LinkGroupCmd::LinkGroupCmd(Editor* ed, OverlayComp* d) : FrameGroupCmd(ed, d) {}

void LinkGroupCmd::Execute() {
    DrawServ* drawserv = (DrawServ*)unidraw;
    _members.clear();
    std::vector<OverlayComp*> comps;
    struct_comps(this, comps);
    boolean anynamed = false, unlocked = false;
    for (size_t i = 0; i < comps.size(); i++) {
        LinkStructTarget t;
        struct_target(drawserv, comps[i], t);
        anynamed = anynamed || t.named;
        unlocked = unlocked || t.unlocked;
        _members.push_back(t);
    }

    FrameGroupCmd::Execute();
    if (!_executed || !anynamed) return;

    /* a group arriving over a link carries its :grid and :sid; one made
       here is given a new id, owned and held here */
    OverlayComp* group = (OverlayComp*)GetGroup();
    uuid_t grid, sid;
    uuid_clear(grid);
    uuid_clear(sid);
    drawserv->add_grid(group, grid, sid);
    GraphicId* gid = struct_grid(drawserv, group);
    if (!gid) return;
    /* a group made inside a relayed bracket is relocked with its members */
    gid->unlocked(unlocked);

    /* a child's id is only a name: the group holds the lock */
    for (size_t i = 0; i < _members.size(); i++) {
        GraphicId* mid = struct_grid(drawserv, _members[i].comp);
        if (!mid) continue;
        mid->selected(LinkSelection::NotSelected);
        mid->selector(gid->selector());
    }
}

void LinkGroupCmd::Unexecute() {
    OverlayComp* group = (OverlayComp*)GetGroup();
    FrameGroupCmd::Unexecute();
    /* undoing the group moved every member back out, so this tombstones
       the group's own id and no member's */
    ((DrawServ*)unidraw)->remove_grid(group);
}

const char* LinkGroupCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!_executed || _members.empty()) return _dist_script_buf.c_str();
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();
    OverlayComp* group = (OverlayComp*)GetGroup();
    if (!struct_grid(drawserv, group)) return _dist_script_buf.c_str();

    /* the far node's group() keeps selection order, so the members are
       named in the group's own child order */
    std::vector<const LinkStructTarget*> targets;
    Iterator it;
    for (group->First(it); !group->Done(it); group->Next(it)) {
        OverlayComp* child = (OverlayComp*)group->GetComp(it);
        const LinkStructTarget* m = nil;
        for (size_t i = 0; i < _members.size() && !m; i++)
            if (_members[i].comp == child) m = &_members[i];
        if (!m || !m->named || !m->relayable) {
            fprintf(stderr, "group: a member %s, so the group stays on this node\n",
                    m && m->named ? "is held by another node" : "has no grid id");
            return _dist_script_buf.c_str();
        }
        targets.push_back(m);
    }

    std::ostringstream body;
    body << "group(";
    AttributeList* al = group->GetAttributeList();
    if (al && al->Number()) {
        /* the far side re-parses these, so no value may be elided */
        boolean save_elide = ComValue::elide();
        ComValue::elide(false);
        body << *al;
        ComValue::elide(save_elide);
    }
    body << ")";

    _dist_script_buf = struct_bracket(drawserv, targets, body.str(), _dist_owner_sid);
    return _dist_script_buf.c_str();
}

Command* LinkGroupCmd::Copy() {
    OverlayComp* dest = (_group == nil) ? nil : (OverlayComp*) _group->Copy();
    Command* copy = new LinkGroupCmd(CopyControlInfo(), dest);
    InitCopy(copy);
    return copy;
}

ClassId LinkGroupCmd::GetClassId() { return LINK_GROUP_CMD; }
boolean LinkGroupCmd::IsA(ClassId id) { return id == LINK_GROUP_CMD || FrameGroupCmd::IsA(id); }

/*****************************************************************************/

LinkUngroupCmd::LinkUngroupCmd(ControlInfo* ci) : FrameUngroupCmd(ci) {}
LinkUngroupCmd::LinkUngroupCmd(Editor* ed) : FrameUngroupCmd(ed) {}

void LinkUngroupCmd::Execute() {
    DrawServ* drawserv = (DrawServ*)unidraw;
    _groups.clear();
    std::vector<OverlayComp*> comps;
    struct_comps(this, comps);

    /* a group another node holds stays grouped everywhere; only a named
       argument can reach one, since the selection never holds it */
    Clipboard* cb = GetClipboard();
    Clipboard* kept = cb ? new Clipboard : nil;
    for (size_t i = 0; i < comps.size(); i++) {
        LinkStructTarget t;
        struct_target(drawserv, comps[i], t);
        /* the ungroup moves children into the frame, so only a group the
           frame holds directly can be ungrouped */
        if (t.named && drawserv->nested_grid(comps[i])) {
            fprintf(stderr, "ungroup: %s is inside another group, left grouped\n",
                    t.idstr.c_str());
            continue;
        }
        if (t.named && !t.relayable) {
            fprintf(stderr, "ungroup: %s is held by another node, left grouped\n",
                    t.idstr.c_str());
            continue;
        }
        if (kept) kept->Append(comps[i]);
        if (comps[i] && comps[i]->IsA(OVERLAYS_COMP)) {
            OverlaysComp* group = (OverlaysComp*)comps[i];
            Iterator it;
            for (group->First(it); !group->Done(it); group->Next(it))
                t.kids.push_back((OverlayComp*)group->GetComp(it));
        }
        _groups.push_back(t);
    }
    if (cb) {
        SetClipboard(kept);
        delete cb;
    }

    /* the children take the group's lock before the ungroup selects them,
       so the selection finds them already held, or unlocked in a relayed
       bracket */
    for (size_t i = 0; i < _groups.size(); i++) {
        LinkStructTarget& t = _groups[i];
        if (!t.named) continue;
        uuid_t owner;
        uuid_copy(owner, t.locallyowned ? drawserv->sessionid() : t.selector);
        for (size_t j = 0; j < t.kids.size(); j++) {
            GraphicId* kid = struct_grid(drawserv, t.kids[j]);
            if (!kid) continue;
            kid->selector(owner);
            kid->selected(LinkSelection::NotSelected);
            kid->unlocked(t.unlocked);
        }
    }

    FrameUngroupCmd::Execute();
    if (!_executed) return;

    /* an ungrouped group is empty, so this tombstones its own id only */
    for (size_t i = 0; i < _groups.size(); i++)
        if (_groups[i].named && !_groups[i].kids.empty())
            drawserv->remove_grid(_groups[i].comp);
}

void LinkUngroupCmd::Unexecute() {
    FrameUngroupCmd::Unexecute();

    /* the ungroup reached every node, so reviving a group here makes this
       node its sole claimant, as undoing a delete does */
    DrawServ* drawserv = (DrawServ*)unidraw;
    for (size_t i = 0; i < _groups.size(); i++) {
        LinkStructTarget& t = _groups[i];
        if (t.named && !t.kids.empty())
            drawserv->restore_grid(t.comp, t.id, drawserv->sessionid());
    }

    Editor* ed = GetEditor();
    LinkSelection* sel = ed ? (LinkSelection*)ed->GetSelection() : nil;
    if (sel) sel->Reserve();
}

const char* LinkUngroupCmd::dist_script() {
    _dist_script_buf = "";
    uuid_clear(_dist_owner_sid);

    DrawServ* drawserv = (DrawServ*)unidraw;
    if (!_executed) return _dist_script_buf.c_str();
    if (!drawserv->linklist() || drawserv->linklist()->Number() == 0)
        return _dist_script_buf.c_str();

    std::vector<const LinkStructTarget*> targets;
    for (size_t i = 0; i < _groups.size(); i++)
        if (_groups[i].named && _groups[i].relayable && !_groups[i].kids.empty())
            targets.push_back(&_groups[i]);
    if (targets.empty()) return _dist_script_buf.c_str();

    _dist_script_buf = struct_bracket(drawserv, targets, "ungroup()", _dist_owner_sid);
    return _dist_script_buf.c_str();
}

Command* LinkUngroupCmd::Copy() {
    Command* copy = new LinkUngroupCmd(CopyControlInfo());
    InitCopy(copy);
    return copy;
}

ClassId LinkUngroupCmd::GetClassId() { return LINK_UNGROUP_CMD; }
boolean LinkUngroupCmd::IsA(ClassId id) { return id == LINK_UNGROUP_CMD || FrameUngroupCmd::IsA(id); }
