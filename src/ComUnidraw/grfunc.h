/*
 * Copyright (c) 2001-2007 Scott E. Johnston
 * Copyright (c) 2000 IET Inc.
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

#if !defined(_grfunc_h)
#define _grfunc_h

#include <leakchecker.h>

#include <ComUnidraw/unifunc.h>

#include <vector>

class OverlayComp;
class OverlaySelection;
class Graphic;
class RasterOvComp;
class Transformer;
class Clipboard;

//: base class for graphic construction func's
class CreateGraphicFunc : public UnidrawFunc {
public:
    CreateGraphicFunc(ComTerp*,Editor*);
    Transformer* get_transformer(AttributeList*);
    void set_graphic_gs(AttributeList*, Graphic*);
    // reads gs keywords (:brush/:fgcolor/:bgcolor/:pattern/etc.) off the
    // list and applies them to the graphic, so export round-trips via MinGS.
    void set_comp_attrs(AttributeList*, OverlayComp*);
    // give the component its attribute list, :annotation taken off it and
    // set as the component's annotation.
    void get_arrows(AttributeList*, boolean& head, boolean& tail, float& arrow_scale);
    // take :head, :tail and :arrowscale off the list, leaving the value
    // passed in for any that is absent.
protected:
    static std::vector<OverlayComp*>* _made;
    // when set, collects each component as its create command builds it.
};

/* the keywords the shared CreateGraphicFunc helpers take off a creation
   command's argument list, so every command that builds a graphic honors
   them whatever its own positional arguments are */
#define CREATEGRAPHIC_DOCKEYS \
	    ":transform a00,a01,a10,a11,a20,a21   explicit 6-element transform, overriding the screen-derived default", \
	    ":annotation text       attach text to the new component as its annotation", \
	    ":brush linepat,width   set line pattern/width for this graphic", \
	    ":nonebr                draw this graphic with no brush, and so no outline", \
	    ":fgcolor name,r,g,b    set foreground color by name, the rgb intensities (0..1) used when the name doesn't resolve", \
	    ":bgcolor name,r,g,b    set background color by name, the rgb intensities (0..1) used when the name doesn't resolve", \
	    ":fillbg flag           fill the background with the background color when flag is non-zero", \
	    ":pattern bits...       set the fill pattern from 1, 8 or 16 rows of bits", \
	    ":graypat level         set the fill pattern to a gray level, 0 to 1", \
	    ":nonepat               draw this graphic with no pattern, and so unfilled", \
	    ":font name|name,printfont,printsize   set this graphic's font by X name, or by [name,printfont,printsize]"

/* the arrowhead keywords CreateGraphicFunc::get_arrows takes off the list */
#define CREATEGRAPHIC_ARROW_DOCKEYS \
	    ":head                  draw an arrowhead at the last point", \
	    ":tail                  draw an arrowhead at the first point", \
	    ":arrowscale float      scale the arrowheads, the viewer's magnification by default"

//: rectangle drawing command for comdraw.
// compview=rect(x0,y0,x1,y1) -- create a rectangle <br>
// compview=rectangle(x0,y0,x1,y1) -- same as rect
class CreateRectFunc : public CreateGraphicFunc {
public:
    CreateRectFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "compview=%s(x0,y0,x1,y1 :brush linepat,width) -- create a rectangle"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: line drawing command for comdraw.
// compview=line(x0,y0,x1,y1) -- create a line <br>
// compview=arrowline(x0,y0,x1,y1) -- same as line
class CreateLineFunc : public CreateGraphicFunc {
public:
    CreateLineFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(x0,y0,x1,y1 :head :tail :arrowscale float) -- create a line"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_ARROW_DOCKEYS,
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: ellipse drawing command for comdraw.
// compview=ellipse(x0,y0,r1,r2) -- create an ellipse
class CreateEllipseFunc : public CreateGraphicFunc {
public:
    CreateEllipseFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(x0,y0,r1,r2) -- create an ellipse"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: text drawing command for comdraw.
// compview=text(x0,y0 textstr) -- create a text string
class CreateTextFunc : public CreateGraphicFunc {
public:
    CreateTextFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "compview=%s(x0,y0 textstr :font name|name,printfont,printsize) -- create a text string"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: multiline drawing command for comdraw.
// compview=multiline(x0,y0[,x1,y1,...]) -- create a multiline <br>
// compview=arrowmultiline(x0,y0[,x1,y1,...]) -- same as multiline
class CreateMultiLineFunc : public CreateGraphicFunc {
public:
    CreateMultiLineFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "compview=%s(x0,y0[,x1,y1,...] :brush linepat,width :head :tail :arrowscale float) -- create a multiline"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_ARROW_DOCKEYS,
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: open spline drawing command for comdraw.
// compview=openspline(x0,y0[,x1,y1,...]) -- create an open spline <br>
// compview=arrowspline(x0,y0[,x1,y1,...]) -- same as openspline
class CreateOpenSplineFunc : public CreateGraphicFunc {
public:
    CreateOpenSplineFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(x0,y0[,x1,y1,...] :head :tail :arrowscale float) -- create an open spline"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_ARROW_DOCKEYS,
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: polygon drawing command for comdraw.
// compview=polygon(x0,y0[,x1,y1,...]) -- create a polygon
class CreatePolygonFunc : public CreateGraphicFunc {
public:
    CreatePolygonFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(x0,y0[,x1,y1,...]) -- create a polygon"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: closed spline drawing command for comdraw.
// compview=closedspline(x0,y0[,x1,y1,...]) -- create a closed spline
class CreateClosedSplineFunc : public CreateGraphicFunc {
public:
    CreateClosedSplineFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(x0,y0[,x1,y1,...]) -- create a closed spline"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

//: raster creation command for comdraw.
// compview=raster(x0,y0,x1,y1) -- create an empty raster
class CreateRasterFunc : public CreateGraphicFunc {
public:
    CreateRasterFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "compview=%s([xbeg,ybeg,xend,yend] :rgb w,h,pixels :transform a00,a01,a10,a11,a20,a21) -- create a raster spanning inclusive pixel corners xbeg,ybeg to xend,yend; pixels is w*h flat r,g,b values, w*h nested (r,g,b) triples, w*h packed 0xRRGGBB ints, or a packed string(w*h UIntType) of 0xRRGGBB chunks"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
    RasterOvComp* create_from_rgb(
        ComValue& rgbv, AttributeList* al, boolean has_coords = false,
        float xbeg = 0., float ybeg = 0.
    );
};

//: command for setting font state variable in comdraw.
// font(fontnum|fontname) -- set current font from menu order or by X name
class FontFunc : public UnidrawFunc {
public:
    FontFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "%s([fontnum|fontname]) -- set current font from menu order or by X name; return current font by X name if no args"; }
};

//: command for setting font state variable by  font name in comdraw.
// fontbyname(fontname) -- set current font by name
class FontByNameFunc : public UnidrawFunc {
 public:
  FontByNameFunc(ComTerp*,Editor*);
  virtual void execute();
  virtual const char* docstring() {
    return "%s([fontname]) -- set current font by X font name; return current font by X name if no args"; }
};

//: command for setting brush state variable in comdraw.
// brush(brushnum) -- set current brush from menu order
class BrushFunc : public UnidrawFunc {
public:
    BrushFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s([brushnum|:none|linepat,width]) -- set current brush from menu order, none brush, or by pattern/width; return current brush as linepat,width (or attrlist (:none true)) if no args"; }
};

//: command for setting pattern state variable in comdraw.
// pattern(patternnum) -- set current pattern from menu order
class PatternFunc : public UnidrawFunc {
public:
    PatternFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s([patternnum]) -- set current pattern from menu order; return current patternnum if no args"; }
    virtual const char** dockeys() {
      static const char* keys[] = {
	"1  None",
	"2  Black (Foreground)",
	"3  White (Background)",
	"4  Light Hatch",
	"5  Medium Hatch",
	"6  Dark Hatch",
	"7  Back Slash",
	"8  Forward Slash",
	"9  Horizontal",
	"10 Vertical",
        "11 Grid",
        "12 Light CrosshHatch",
        "13 Medium Crosshatch",
        "14 Dark Crosshatch",
	nil
      };
      return keys;
    }
};

//: command for setting pattern state variable in comdraw.
// patternmask(int|list) -- set current pattern from a 16 bit int (4x4)  or a list of 16 ints (16x16).
class PatternMaskFunc : public UnidrawFunc {
public:
    PatternMaskFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
      return "%s(int|list) -- set current pattern from a 16 bit int (4x4) or a list of 16 ints (16x16)"; }
};

//: command for setting color state variables in comdraw.
// colors(fgcolornum bgcolornum) -- set current colors from menu order
class ColorFunc : public UnidrawFunc {
public:
    ColorFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s([fgcolornum bgcolornum | fgcolorname bgcolorname]) -- set current colors from menu order or by RGB name; return current colors as fgname,bgname if no args"; }
    virtual const char** dockeys() {
      static const char* keys[] = {
	"1  Black",
	"2  Brown",
	"3  Red",
	"4  Orange",
	"5  Yellow",
	"6  Green",
	"7  Blue",
	"8  Indigo",
	"9  Violet",
	"10 White",
        "11 Light Gray",
        "12 Dark Gray",
	nil
      };
      return keys;
    }
};

//:comand for setting color state variables by RGB name in comdraw.
// colorsrgb(fgcolorname bgcolorname). The colorname format is "#RRGGBB"
class ColorRgbFunc : public UnidrawFunc {
 public:
  ColorRgbFunc(ComTerp*,Editor*);
  virtual void execute();
  virtual const char* docstring() {
    return "%s([fgcolorname bgcolorname]) -- set current colors by RGB name; return current colors as fgname,bgname if no args.\nThe colorname format is \"#RGB\" for 4 bits, \"#RRGGBB\" for 8 bits,\n\"#RRRGGGBBB\" for 12 bits,\"#RRRRGGGGBBBB\" for 16 bits"; }
};

//: command to list the graphics inside a composite in comdraw.
// children([parent]) -- component views inside a composite, default what
// frame() returns for the current frame.  the counterpart of parent(): that
// climbs, this descends.  read-only -- it walks the view tree without
// selecting anything, so it neither claims a graphic nor needs a link to be
// up, and it reports every graphic present whatever state that graphic is in.
// there is no compview for the document as a whole, so a frame is as wide as
// this reaches.
class ChildrenFunc : public UnidrawFunc {
public:
    ChildrenFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "list=%s([parent]) -- component views inside a composite (dflt current frame), without selecting them"; }
};

//: command to select graphics in comdraw.
// select([compview ...] :all :clear) -- make these graphics the current selection, 
// default returns current selection.
class SelectFunc : public UnidrawFunc {
public:
    SelectFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual void resolve_requests(OverlaySelection* sel) {}
    // wait for an async answer before the list is built; a no-op
    // below DrawServ
    virtual const char* docstring() { 
	return "%s([compview ... | compview,compview[,... compview]] :all :clear) -- make these graphics the current selection (dflt is current)"; }
    virtual const char** dockeys() {
      static const char* keys[] = {
	":all       select all graphics",
	":clear     clear current selection",
	nil
      };
      return keys;
    }
};

//: command to delete graphics or attributes in comdraw.
// delete(compview|attribute [compview|attribute ...]) -- delete graphic(s)
// and/or remove attribute(s) from their owning attribute list, returning
// each removed attribute's value (nil for a compview, or a list when
// more than one target results, including from an array argument).
class GrDeleteFunc : public UnidrawFunc {
public:
    GrDeleteFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
	return "val=%s([compview|attribute|array ...]) -- delete graphic(s) and/or remove attribute(s)"; }

protected:
    void delete_target(AttributeValue&, Clipboard*, AttributeValueList*, ComValue&);
    // remove one compview or attribute target, appending its removed
    // value to 'removed' (list form) or storing it in 'removedval'
    // (single-value form, when 'removed' is nil).
};

//: command to move current selection in comdraw
// move(dx dy :abs) -- move current selection
class MoveFunc : public UnidrawFunc {
public:
    MoveFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(dx dy) -- move current selection"; }
};

//: command to scale current selection in comdraw
// scale(xflt yflt) -- scale current selection
class ScaleFunc : public UnidrawFunc {
public:
    ScaleFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(xflt yflt) -- scale current selection"; }
};

//: command to rotate current selection in comdraw
// rotate(degflt) -- rotate current selection
class RotateFunc : public UnidrawFunc {
public:
    RotateFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(degflt) -- rotate current selection"; }
};

//: command to pan viewer in comdraw.
// pan(px py) -- pan viewer
class PanFunc : public UnidrawFunc {
public:
    PanFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(px py) -- pan viewer"; }
};

//: command to pan viewer upward a small fixed amount in comdraw.
// smallpanup() -- small pan up
class PanUpSmallFunc : public UnidrawFunc {
public:
    PanUpSmallFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- small pan up"; }
};

//: command to pan viewer downward a small fixed amount in comdraw.
// smallpandown() -- small pan down
class PanDownSmallFunc : public UnidrawFunc {
public:
    PanDownSmallFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- small pan down"; }
};

//: command to pan viewer to the left a small fixed amount in comdraw.
// smallpanleft() -- small pan left
class PanLeftSmallFunc : public UnidrawFunc {
public:
    PanLeftSmallFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- small pan left"; }
};

//: command to pan viewer to the right a small fixed amount in comdraw.
// smallpanright() -- small pan right
class PanRightSmallFunc : public UnidrawFunc {
public:
    PanRightSmallFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- small pan right"; }
};

//: command to pan viewer upward a large fixed amount in comdraw.
// largepanup() -- large pan up
class PanUpLargeFunc : public UnidrawFunc {
public:
    PanUpLargeFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- large pan up"; }
};

//: command to pan viewer downward a large fixed amount in comdraw.
// largepandown() -- large pan down
class PanDownLargeFunc : public UnidrawFunc {
public:
    PanDownLargeFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- large pan down"; }
};

//: command to pan viewer to the left a large fixed amount in comdraw.
// largepanleft() -- large pan left
class PanLeftLargeFunc : public UnidrawFunc {
public:
    PanLeftLargeFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- large pan left"; }
};

//: command to pan viewer to the right a large fixed amount in comdraw.
// largepanright() -- large pan right
class PanRightLargeFunc : public UnidrawFunc {
public:
    PanRightLargeFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- large pan right"; }
};

//: command to zoom viewer in comdraw.
// zoom(zoomflt) -- zoom by factor
class ZoomFunc : public UnidrawFunc {
public:
    ZoomFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(zoomflt) -- zoom by factor"; }
};

//: command to zoom-in by 2 in comdraw.
// zoomin() -- zoom-in by 2.
class ZoomInFunc : public UnidrawFunc {
public:
    ZoomInFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- zoom-in by 2"; }
};

//: command to zoom-out by 2 in comdraw.
// zoomout() -- zoom-out by 2.
class ZoomOutFunc : public UnidrawFunc {
public:
    ZoomOutFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- zoom-out by 2"; }
};

//: command to generate an internally tiled PGM/PPM file for drawtool or comdraw.
// tilefile(inpath outpath [xsize] [ysiz]) -- tile pgm or ppm image file
class TileFileFunc : public UnidrawFunc {
public:
    TileFileFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s(inpath outpath [xsize] [ysiz]) -- tile pgm or ppm image file"; }
};

//: command to access a graphic's transformer, or the viewer's own current transform
// a00,a01,a10,a11,a20,a21=trans(compview [a00,a01,a10,a11,a20,a21]) -- set/get transformer associated with a graphic <br>
// a00,a01,a10,a11,a20,a21=trans() -- the window-to-drawing transform a click-drawn graphic gets
class TransformerFunc : public UnidrawFunc {
public:
    TransformerFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() {
      return "[compview|a00,a01,a10,a11,a20,a21]=trans([compview] [a00,a01,a10,a11,a20,a21] :set :apply) -- set/get transformer associated with a graphic; return the window-to-drawing transform a click-drawn graphic gets if no args"; }
    virtual const char** dockeys() {
      static const char* keys[] = {
        ":set      impose the matrix, backing out the current transform (default)",
        ":apply    compose the matrix on top of the current transform",
        nil
      };
      return keys;
    }
};


//: command to access a graphic's parent
class GrParentFunc : public ComFunc {
public:
    GrParentFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
      return "compview=parent(compview) -- get parent of graphic"; }
};

#ifdef LEAKCHECK
//: command to return current number of OverlayComp's
// compleak() -- current number of OverlayComp's
class CompLeakFunc : public ComFunc {
public:
    CompLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of OverlayComp's"; }
};

//: command to return current number of OverlayView's
// viewleak() -- current number of OverlayView's
class ViewLeakFunc : public ComFunc {
public:
    ViewLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of OverlayView's"; }
};

//: command to return current number of AttributeValueList's
// alistleak() -- current number of AttributeValueList's
class AlistLeakFunc : public ComFunc {
public:
    AlistLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of AttributeValueList's"; }
};

//: command to return current number of AttributeValue's
// attrvleak() -- current number of AttributeValue's
class AttrvLeakFunc : public ComFunc {
public:
    AttrvLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of AttributeValue's"; }
};

//: command to return current number of MultiLineObj's
// attrvleak() -- current number of MultiLineObj's
class MlineLeakFunc : public ComFunc {
public:
    MlineLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of MultiLineObj's"; }
};

//: command to return current number of Graphic's
// attrvleak() -- current number of Graphic's
class GraphicLeakFunc : public ComFunc {
public:
    GraphicLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of Graphic's"; }
};

//: command to return current number of Command's
// attrvleak() -- current number of Command's
class CommandLeakFunc : public ComFunc {
public:
    CommandLeakFunc(ComTerp*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- current number of Command's"; }
};

#endif

//: command to hide graphic
// compview=hide(compview) -- hide graphic component
class HideCompFunc : public UnidrawFunc {
public:
    HideCompFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(compview) -- hide graphic component by setting its :hidden attribute"; }

};

//: command to show hidden graphic
// compview=show(compview) -- show hidden graphic component
class ShowCompFunc : public UnidrawFunc {
public:
    ShowCompFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(compview) -- show hidden graphic component by clearing its :hidden attribute"; }

};

//: command to desensitize graphic
// compview=desensitize(compview) -- desensitize graphic component
class DesensitizeCompFunc : public UnidrawFunc {
public:
    DesensitizeCompFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(compview) -- desensitize graphic component"; }

};

//: command to sensitize graphic
// compview=sensitize(compview) -- sensitize graphic component
class SensitizeCompFunc : public UnidrawFunc {
public:
    SensitizeCompFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "compview=%s(compview) -- sensitize graphic component"; }

};

//: command to horizontally flip current selection in comdraw
// fliph() -- horizontally flip current selection
class FlipHorizontalFunc : public UnidrawFunc {
public:
    FlipHorizontalFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- horizontally flip current selection"; }
};

//: command to vertically flip current selection in comdraw
// flipv() -- vertically flip current selection
class FlipVerticalFunc : public UnidrawFunc {
public:
    FlipVerticalFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual const char* docstring() { 
	return "%s() -- vertically flip current selection"; }
};

//: command to build a group graphic out of child graphics
// compview=picture([compview ...] :transform a00,a01,a10,a11,a20,a21) -- create a group
class CreatePictureFunc : public CreateGraphicFunc {
public:
    CreatePictureFunc(ComTerp*,Editor*);
    virtual void execute();
    virtual boolean post_eval() { return true; }
    // children are evaluated with paste mode held off
    virtual const char* docstring() {
	return "compview=%s([compview ...] :transform a00,a01,a10,a11,a20,a21) -- create a group graphic from unparented graphics, the form a group exports as"; }
    virtual const char** dockeys() {
	static const char* keys[] = {
	    CREATEGRAPHIC_DOCKEYS,
	    nil
	};
	return keys;
    }
};

#endif /* !defined(_grfunc_h) */
