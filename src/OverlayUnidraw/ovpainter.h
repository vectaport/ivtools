/*
 * Copyright (c) 1994-1995,1999 Vectaport Inc.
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
 * OverlayPainter -- painter extended to support OverlayUnidraw
 *             
 */

#ifndef ovpainter_h
#define ovpainter_h

#include <InterViews/painter.h>

class OverlayRaster;
class OverlayRasterRect;

//: specialized Painter for use with OverlayUnidraw.
class OverlayPainter : public Painter {
public:
#ifdef RasterRect
#undef RasterRect
    virtual void RasterRect(Canvas*, Coord x, Coord y, Raster*);
    virtual void RasterRect(Canvas*, Coord x, Coord y, OverlayRasterRect*);
#define RasterRect _lib_iv(RasterRect)
#else
    virtual void RasterRect(Canvas*, Coord x, Coord y, Raster*);
    virtual void RasterRect(Canvas*, Coord x, Coord y, OverlayRasterRect*);
#endif /* RasterRect */
    void MapRoundUp(Canvas*c, IntCoord x, IntCoord y, IntCoord& mx, IntCoord& my);
    static void Uncache(Raster*);
    static void FreeCache();

protected:
    virtual void DoRasterRect(
        Canvas*, Coord x, Coord y, OverlayRaster*, OverlayRasterRect*
    );
};

#endif


