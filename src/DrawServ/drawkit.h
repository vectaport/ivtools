/*
 * Copyright (c) 2004 Scott E. Johnston
 * Copyright (c) 1994-1997,1999 Vectaport Inc.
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
 * 
 */

/*
 * DrawKit - object to construct objects for an ComEditor
 */

#ifndef draw_kit_h
#define draw_kit_h

#include <FrameUnidraw/framekit.h>
#include <DrawServ/linkcmd.h>

#include <InterViews/_enter.h>

class FieldEditor;
class NodeDialog;

//: specialized FrameKit for use with drawserv.
class DrawKit : public FrameKit {
public:
    DrawKit();

    virtual void Init(OverlayComp*, const char* name);
    virtual MenuItem *MakeFileMenu();
    virtual MenuItem *MakeEditMenu();
    virtual Glyph* MakeToolbar();
    virtual MenuItem* MakeFrameMenu();
    virtual MenuItem* MakeToolsMenu();
    virtual MenuItem* MakeViewersMenu();
    virtual Glyph* MakeStates();
    virtual BrushCmd* make_brush_cmd(ControlInfo*, PSBrush*);
    // override to create LinkBrushCmd for distributed brush changes
    virtual BrushCmd* make_brush_cmd(Editor*, PSBrush*);
    // override to create LinkBrushCmd for distributed brush changes
    virtual ColorCmd* make_color_cmd(ControlInfo*, PSColor* fg, PSColor* bg, int fgnum=0, int bgnum=0);
    // override to create LinkColorCmd for distributed color changes
    virtual ColorCmd* make_color_cmd(Editor*, PSColor* fg, PSColor* bg, int fgnum=0, int bgnum=0);
    virtual PatternCmd* make_pattern_cmd(ControlInfo*, PSPattern*, int patnum=0, const char* maskargs=nil);
    virtual PatternCmd* make_pattern_cmd(Editor*, PSPattern*, int patnum=0, const char* maskargs=nil);
    virtual FontCmd* make_font_cmd(ControlInfo*, PSFont*, int fontnum=0, const char* fontname=nil);
    virtual FontCmd* make_font_cmd(Editor*, PSFont*, int fontnum=0, const char* fontname=nil);
    virtual TransformCmd* make_transform_cmd(Editor*, Transformer*);
    // override to create LinkColorCmd for distributed color changes
    virtual FrontCmd* make_front_cmd(ControlInfo*);
    // override to create LinkFrontCmd for distributed z-order changes
    virtual FrontCmd* make_front_cmd(Editor* = nil);
    virtual BackCmd* make_back_cmd(ControlInfo*);
    // override to create LinkBackCmd for distributed z-order changes
    virtual BackCmd* make_back_cmd(Editor* = nil);
    virtual DupCmd* make_dup_cmd(ControlInfo*);
    // override to create LinkDupCmd for distributed duplication
    virtual DupCmd* make_dup_cmd(Editor* = nil);
    virtual DeleteCmd* make_delete_cmd(ControlInfo*);
    // override to create LinkDeleteCmd for distributed deletion
    virtual DeleteCmd* make_delete_cmd(Editor* = nil, Clipboard* = nil);
    virtual MoveCmd* make_move_cmd(Editor* = nil, float = 0, float = 0);
    // override to create LinkMoveCmd for distributed moves
    virtual ScaleCmd* make_scale_cmd(Editor* = nil, float = 1, float = 1, Alignment = 4);
    // 4 is Center (IV-2_6/InterViews/alignment.h) spelled as a literal --
    // the bare name collides with the "current" IV library's own Center
    // under this translation unit's naming mode at this point in the file.
    // override to create LinkScaleCmd for distributed scale/stretch changes
    virtual RotateCmd* make_rotate_cmd(Editor* = nil, float = 0);
    virtual SetAttrCmd* make_setattr_cmd(Editor* = nil, AttributeList* = nil,
					 Clipboard* = nil);
    // override to create LinkRotateCmd for distributed rotations

    static DrawKit* Instance();

    virtual OvGroupCmd* make_group_cmd(ControlInfo*);
    // override to create LinkGroupCmd for distributed grouping
    virtual OvGroupCmd* make_group_cmd(Editor* = nil);
    virtual UngroupCmd* make_ungroup_cmd(ControlInfo*);
    // override to create LinkUngroupCmd for distributed ungrouping
    virtual UngroupCmd* make_ungroup_cmd(Editor* = nil);

    virtual OverlaySelection* MakeSelection(Selection* sel = nil);
    // make Selection of the proper derivation.
protected:
    void toolbar0();
    void toolbar1();
    void launch_drawtool();
    void launch_flipbook();
    void launch_graphdraw();

protected:
    static DrawKit* _comkit;
};

#include <InterViews/_leave.h>

#endif
