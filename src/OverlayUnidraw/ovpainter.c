/*
 * Copyright (c) 1994-1995 Vectaport Inc.
 * Copyright (c) 1990, 1991 Stanford University
 * Copyright (c) 1996, 1999 R.B. Kissh & Associates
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


#define NDEBUG

#include <OverlayUnidraw/ovpainter.h>

#include <OverlayUnidraw/ovimport.h>
#include <OverlayUnidraw/ovraster.h>
#include <OverlayUnidraw/ovrestimage.h>

#include <Unidraw/Graphic/rasterrect.h>

#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/display.h>
#include <InterViews/raster.h>
#include <InterViews/transformer.h>
#include <InterViews/session.h>

#include <OS/table.h>
#include <OS/table2.h>
#include <OS/math.h>

#include <assert.h>
#include <iostream.h>
#include <vector>

#undef RasterRect

static inline int pround(float x) {
    return (x > 0. ? int(x + 0.5) : -int(-x + 0.499));
}


// ---------------------------------------------------------------------------

class Mapper {
public:
    Mapper(
        IntCoord coff_x, IntCoord coff_y, IntCoord goff_x, IntCoord goff_y
    );
    void Transform(
        const Transformer&, IntCoord x, IntCoord y, IntCoord& tx, IntCoord& ty
    ) const;
    void Transform(
        const Transformer&, float x, float y, float& tx, float& ty
    ) const;
    void Transform(
        const Transformer&, float& x, float& y
    ) const;

    void InverseTransform(
        const Transformer&, IntCoord x, IntCoord y, IntCoord& tx, IntCoord& ty
    ) const;
    void InverseTransform(
        const Transformer&, float x, float y, float& tx, float& ty
    ) const;
    void InverseTransform(
        const Transformer&, float& x, float& y
    ) const;

protected:
    float _coff_x;
    float _coff_y;

    float _goff_x;
    float _goff_y;
};

Mapper::Mapper(
    IntCoord coff_x, IntCoord coff_y, IntCoord goff_x, IntCoord goff_y
) 
    : _coff_x(float(coff_x)), _coff_y(float(coff_y)), _goff_x(float(goff_x)), 
      _goff_y(float(goff_y))
{
}

inline void Mapper::Transform(
    const Transformer& t, float x, float y, float& tx, float& ty
) const {
    x += _goff_x;
    y += _goff_y;

    t.transform(x, y, tx, ty);

    tx += _coff_x;
    ty += _coff_y;
}

inline void Mapper::Transform(
    const Transformer& t, IntCoord x, IntCoord y, IntCoord& tx, IntCoord& ty
) const {
    float ftx, fty;
    Transform(t, float(x), float(y), ftx, fty);
    tx = pround(ftx);
    ty = pround(fty);
}

inline void Mapper::Transform(
    const Transformer& t, float& x, float& y
) const {
    Transform(t, x, y, x, y);
}

inline void Mapper::InverseTransform(
    const Transformer& t, float x, float y, float& tx, float& ty
) const {
    x -= _coff_x;
    y -= _coff_y;

    t.inverse_transform(x, y, tx, ty);

    tx -= _goff_x;
    ty -= _goff_y;
}

inline void Mapper::InverseTransform(
    const Transformer& t, IntCoord x, IntCoord y, IntCoord& tx, IntCoord& ty
) const {
    float ftx, fty;
    InverseTransform(t, float(x), float(y), ftx, fty);
    tx = pround(ftx);
    ty = pround(fty);
}

inline void Mapper::InverseTransform(
    const Transformer& t, float& x, float& y
) const {
    InverseTransform(t, x, y, x, y);
}

// --------------------------------------------------------------------------


static void TransformedInfo(
    const Mapper* mpr, IntCoord swidth, IntCoord sheight, 
    const Transformer& t, IntCoord* dxmin, IntCoord* dxmax = nil, 
    IntCoord* dymin = nil, IntCoord* dymax = nil, IntCoord* pwidth = nil, 
    IntCoord* pheight = nil, boolean* rotated = nil
) {
    float x1 = 0;
    float y1 = 0;
    float x2 = 0;
    float y2 = sheight;
    float x3 = swidth;
    float y3 = sheight;
    float x4 = swidth;
    float y4 = 0;

    if (mpr) {
        mpr->Transform(t, x1, y1);
        mpr->Transform(t, x2, y2);
        mpr->Transform(t, x3, y3);
        mpr->Transform(t, x4, y4);
    } else {
        t.transform(x1, y1);
        t.transform(x2, y2);
        t.transform(x3, y3);
        t.transform(x4, y4);
    }

    IntCoord xmin, ymin, xmax, ymax;
    xmin = pround(Math::min(x1, x2, x3, x4));
    xmax = pround(Math::max(x1, x2, x3, x4)) - 1;
    ymin = pround(Math::min(y1, y2, y3, y4));
    ymax = pround(Math::max(y1, y2, y3, y4)) - 1;
 
    if (dxmin) {
        *dxmin = xmin;
    }
    if (dxmax) {
        *dxmax = xmax;
    }
    if (dymin) {
        *dymin = ymin;
    }
    if (dymax) {
        *dymax = ymax;
    }
    if (pwidth) {
        *pwidth = xmax - xmin + 1;
    }
    if (pheight) {
        *pheight = ymax - ymin + 1;
    }
    if (rotated) {
        *rotated = !(
            (pround(x1)==pround(x2) || pround(y1)==pround(y2)) && 
            (pround(x1)==pround(x4) || pround(y1)==pround(y4))
        );
    }
}


//: in-memory image object for large-image handling.
class OvMemoryImage : public OvRestrictedImage {
public:
    OvMemoryImage(const Raster*);
    virtual ~OvMemoryImage();

    virtual unsigned long Peek(IntCoord x, IntCoord y);

    virtual int Width() const;
    virtual int Height() const;
protected:
    const Raster* _raster;
};

OvMemoryImage::OvMemoryImage(const Raster* r) : _raster(r) {
}

OvMemoryImage::~OvMemoryImage() {
}

int OvMemoryImage::Width() const {
    return _raster->pwidth();
}

int OvMemoryImage::Height() const {
    return _raster->pheight();
}

unsigned long OvMemoryImage::Peek(IntCoord x, IntCoord y) {
    return _raster->peek_pixel(x, Height() - 1 - y);
}

/* set a pixel counted down from the top, if it is on the raster */
static inline void PutPixel(
    Raster* d, int width, int height, int x, int y, unsigned long pixel
) {
    if (x >= 0 && x < width && y >= 0 && y < height) {
        d->poke_pixel(x, height - 1 - y, pixel);
    }
}

static inline int div_up(long a, long b) { // b > 0
    return int(a > 0 ? (a + b - 1) / b : -(-a / b));
}

/* Fill a convex quadrilateral by X's rule: a pixel is in if its point is
 * inside, or on a left or top edge. */
static void FillQuad(
    Raster* d, int width, int height, const int x[4], const int y[4],
    unsigned long pixel
) {
    int ymin = Math::max(0, Math::min(y[0], y[1], y[2], y[3]));
    int ymax = Math::min(height, Math::max(y[0], y[1], y[2], y[3]));
    for (int yy = ymin; yy < ymax; ++yy) {
        int left = width, right = 0;
        for (int i = 0; i < 4; ++i) {
            int a = i, b = (i + 1) % 4;
            if (y[a] > y[b]) {
                a = b; b = i;
            }
            if (yy >= y[a] && yy < y[b]) {
                int xx = x[a] + div_up(
                    long(yy - y[a]) * (x[b] - x[a]), y[b] - y[a]
                );
                left = Math::min(left, xx);
                right = Math::max(right, xx);
            }
        }
        for (int xx = left; xx < right; ++xx) {
            PutPixel(d, width, height, xx, yy, pixel);
        }
    }
}

/* Draw the pixels of s in rows ymin to ymax and columns xmin to xmax, each
 * run of one value as a transformed rectangle; bg stands for any pixel that
 * is off s. */
static void DrawSourceTransformedImage (
    const Raster* s, Raster* d, int dx0, int dy0, unsigned long bg,
    const Transformer* matrix, int xmin, int ymin, int xmax, int ymax
) {
    int swidth = s->pwidth();
    int sheight = s->pheight();
    int width = d->pwidth();
    int height = d->pheight();

    for (int xx = xmin; xx <= xmax; ++xx) {
        float lx, ly;
        float rx, ry;
        float tx, ty;
        matrix->Transform(float(xx), float(ymin), lx, ly);
        matrix->Transform(float(xx + 1), float(ymin), rx, ry);
        matrix->Transform(float(xx), float(ymax+1), tx, ty);
        float dx = (tx - lx) / float(ymax - ymin + 1);
        float dy = (ty - ly) / float(ymax - ymin + 1);
        int ilx = 0, ily = 0;
        int irx = 0, iry = 0;
        boolean lastmask = false, mask;
        unsigned long lastpixel = bg, pixel;
        for (int yy = ymin; yy <= ymax+1; ++yy) {
            mask = yy <= ymax;
            if (yy<0 || yy>=sheight || xx<0 || xx>=swidth) {
                pixel = bg;
            } else {
                pixel = s->peek_pixel(xx, yy);
            }
            if (mask != lastmask || lastmask && pixel != lastpixel) {
                int iilx = pround(lx), iily = pround(ly);
                int iirx = pround(rx), iiry = pround(ry);
                if (lastmask) {
                    if (
                        (ilx==iilx || ily==iily) && (irx==ilx || iry==ily)
                    ) {
                        int l = Math::max(0, Math::min(ilx, iirx) - dx0);
                        int r = Math::min(width, Math::max(ilx, iirx) - dx0);
                        int t = Math::max(
                            0, height - (Math::max(ily, iiry) - dy0)
                        );
                        int b = Math::min(
                            height, height - (Math::min(ily, iiry) - dy0)
                        );
                        for (int v = t; v < b; ++v) {
                            for (int u = l; u < r; ++u) {
                                PutPixel(d, width, height, u, v, lastpixel);
                            }
                        }
                    } else {
                        int vx[4] = {
                            ilx-dx0, iilx-dx0, iirx-dx0, irx-dx0
                        };
                        int vy[4] = {
                            height - (ily-dy0), height - (iily-dy0),
                            height - (iiry-dy0), height - (iry-dy0)
                        };
                        FillQuad(d, width, height, vx, vy, lastpixel);
                    }
                }
                ilx = iilx; ily = iily;
                irx = iirx; iry = iiry;
                lastpixel = pixel;
                lastmask = mask;
            }
            lx += dx; ly += dy;
            rx += dx; ry += dy;
        }
    }
}


// ---------------------------------------------------------------------------

// a rectangle of the canvas, y counted up from the bottom
struct PixelBox {
    IntCoord x, y, width, height;
};


static inline void check_dim(IntCoord& w, IntCoord& h) {
   if (w <= 0) {
        w = 1;
    }

    if (h <= 0) {
       h = 1;
    }
}


static Raster* CreateSourceClippedRaster(
    const Mapper& mpr, unsigned long bg, const Raster* source,
    const Transformer& tx, const PixelBox* bb, IntCoord& dwidth,
    IntCoord& dheight
) {
    float llx, lux, rlx, rux;
    float lly, luy, rly, ruy;

    mpr.InverseTransform(tx, float(bb->x), float(bb->y), llx, lly);
    mpr.InverseTransform(
        tx, float(bb->x), float(bb->y + bb->height), lux, luy
    );
    mpr.InverseTransform(
        tx, float(bb->x + bb->width), float(bb->y), rlx, rly
    );
    mpr.InverseTransform(
        tx, float(bb->x + bb->width), float(bb->y + bb->height), rux, ruy
    );

    IntCoord xmin, ymin, xmax, ymax;
    xmin = pround(Math::min(llx, lux, rlx, rux));
    xmax = pround(Math::max(llx, lux, rlx, rux)) - 1;
    ymin = pround(Math::min(lly, luy, rly, ruy));
    ymax = pround(Math::max(lly, luy, rly, ruy)) - 1;

    dwidth = bb->width;
    dheight = bb->height;

    check_dim(dwidth, dheight);

    Raster* dmap = new Raster(dwidth, dheight);

    DrawSourceTransformedImage(
        source, dmap, bb->x, bb->y, bg, &tx,
        xmin - 1, ymin - 1, xmax + 1, ymax + 1  // out of range is ok
    );

    dmap->freeze();
    return dmap;
}


static Raster* CreateSourceRaster(
    const Mapper& mpr, unsigned long bg, const Raster* source,
    IntCoord swidth, IntCoord sheight, const Transformer& tx,
    IntCoord& xmin, IntCoord& ymin, IntCoord& dwidth, IntCoord& dheight
) {
    Transformer v(tx);

    IntCoord dxmin, dymin;
    TransformedInfo(
        &mpr, swidth, sheight, tx, &dxmin, nil, &dymin, nil, &dwidth, &dheight
    );

    xmin = dxmin;
    ymin = dymin;

    check_dim(dwidth, dheight);

    Raster* dmap = new Raster(dwidth, dheight);

    DrawSourceTransformedImage(
        source, dmap, dxmin, dymin, bg, &v, 0, 0, swidth - 1, sheight - 1
    );

    dmap->freeze();
    return dmap;
}


static Raster* DrawDestTransformedImage(
    OvRestrictedImage& img, const Transformer& tx,
    IntCoord dwidth, IntCoord dheight, IntCoord dx0, IntCoord dy0
) {
    Raster* map = new Raster(dwidth, dheight);

    int sx0 = 0;
    int sy0 = 0;

    for (int dy = dheight - 1; dy >= 0; --dy) {
        float tx1, ty1, tx2, ty2;
        tx.inverse_transform(- dx0, dy - dy0, tx1, ty1);
        tx.inverse_transform(dwidth - dx0, dy - dy0, tx2, ty2);
        float delta_x = (tx2 - tx1) / dwidth;
        float delta_y = (ty2 - ty1) / dwidth;
        int sx, sy;
        for (int dx = 0; dx < dwidth; ++dx) {
            sx = int(tx1) + sx0;
            sy = int(ty1) + sy0;
            if (
                sx >= 0 && sx < img.Width() &&
                sy >= 0 && sy < img.Height()
            ) {
                map->poke_pixel(dx, dy, img.Peek(sx, img.Height() - 1 - sy));
            }
            tx1 = tx1 + delta_x;
            ty1 = ty1 + delta_y;
        }
    }

    map->freeze();
    return map;
}


static Raster* CreateDestClippedRaster(
    const Mapper& mpr, OvRestrictedImage& img,
    const Transformer& tx, const PixelBox* bb, IntCoord& dwidth, IntCoord& dheight
) {
    Transformer v(tx);

    float xt, yt; 
    mpr.InverseTransform(v, (float)bb->x, (float)bb->y, xt, yt);

    float x0, y0;
    v.transform(0, 0, x0, y0);
    v.translate(-x0, -y0);

    v.transform(xt, yt, xt, yt);

    int xorig = -pround(xt);
    int yorig = -pround(yt);

    dwidth = bb->width;
    dheight = bb->height;

    check_dim(dwidth, dheight);

    return DrawDestTransformedImage(
        img, v, dwidth, dheight, xorig, yorig
    );
}


static Raster* CreateDestRaster(
    const Mapper& mpr, OvRestrictedImage& img,
    const Transformer& tx, IntCoord& xmin, IntCoord& ymin, IntCoord& dwidth, 
    IntCoord& dheight
) {
    TransformedInfo(
       &mpr, img.Width(), img.Height(), tx, &xmin, nil, &ymin, nil, nil, nil
    );

    Transformer v(tx);

    float x0, y0;
    v.transform(0, 0, x0, y0);
    v.translate(-x0, -y0);

    IntCoord dxmin, dymin;
    TransformedInfo(
       &mpr, img.Width(), img.Height(), v, &dxmin, nil, &dymin, nil, &dwidth, 
       &dheight
    );

    check_dim(dwidth, dheight);

    int dx0 = -dxmin;
    int dy0 = -dymin;

    return DrawDestTransformedImage(img, v, dwidth, dheight, dx0, dy0);
}

static void TransformFromSource(
    IntCoord swidth, IntCoord sheight, const Transformer& tx, 
    boolean& fromsource, boolean& overlimit
) {
    boolean rotated;
    IntCoord dwidth, dheight;

    TransformedInfo(
        nil, swidth, sheight, tx, nil, nil, nil, nil, &dwidth, &dheight, 
        &rotated
    );

    // this doesn't consider non-uniform scaling
    boolean zoomed_out = dwidth * dheight < swidth * sheight;

    fromsource = !(rotated || zoomed_out);

    overlimit = (dwidth * dheight) > 1000000;
}

static inline signed char _ovtxkey (int i) {
    if (i >= 0) {
        return (
            i<32 ? i : i<160 ? 24 + (i>>2) : i<672 ? 54 + (i>>4) : 127
        );
    } else {
        return (
            i>-32 ? i : i>-160 ? -24 - (i>>2) : i>-672 ? -54 - (i>>4) : -127
        );
    }
}

static int ovtx_key(const Transformer& tx, float x, float y) {
    float x1, y1, x2, y2, x3, y3;
    tx.transform(0, 0, x1, y1);
    tx.transform(0, y, x2, y2);
    tx.transform(x, 0, x3, y3);
    int k1 = _ovtxkey(int(x2 - x1)) & 0xff;
    int k2 = _ovtxkey(int(y2 - y1 - y)) & 0xff;
    int k3 = _ovtxkey(int(x3 - x1 - x)) & 0xff;
    int k4 = _ovtxkey(int(y3 - y1)) & 0xff;
    return (k1 << 24) + (k2 << 16) + (k3 << 8) + k4;
}

// -------------------------------------------------------------------------

class RasterKey {
public:
   RasterKey();
   RasterKey(const Transformer&, float width, float height);
   operator long() const; // hash
   boolean operator ==(const RasterKey&) const;

protected:
    Transformer _tx;
    float _width;
    float _height;
};

RasterKey::RasterKey(const Transformer& t, float w, float h) 
    : _tx(t), _width(w), _height(h)
{ 
    float x, y;
    _tx.transform(0., 0., x, y);
    _tx.translate(-x, -y);
}

RasterKey::RasterKey()
{ 
}

RasterKey::operator long() const { // hash
    return (long)ovtx_key(_tx, _width, _height);
}

static inline boolean eq_tol(float a, float b) {
    static float tol = 1e-6;
    float diff = a - b;
    return ((diff >= -tol) && (diff <= tol));
}

boolean RasterKey::operator ==(const RasterKey& r) const {
    float m00, m01, m10, m11, m20, m21;
    _tx.GetEntries(m00, m01, m10, m11, m20, m21);

    Transformer ct(r._tx);
    float x, y;
    ct.transform(0., 0., x, y);
    ct.translate(-x, -y);
    
    float tm00, tm01, tm10, tm11, tm20, tm21;
    ct.GetEntries(tm00, tm01, tm10, tm11, tm20, tm21);
    return(
        eq_tol(m00, tm00) && eq_tol(m01, tm01) && eq_tol(m10, tm10) &&
        eq_tol(m11, tm11) && eq_tol(m20, tm20) && eq_tol(m21, tm21)
    );
}

// -------------------------------------------------------------------------

declareTable2(OvPixmapTableBase,const Raster*,RasterKey,Raster*)
implementTable2(OvPixmapTableBase,const Raster*,RasterKey,Raster*)

class OvPixmapTable : public OvPixmapTableBase {
public:
    OvPixmapTable(int size);
    void remove(const Raster*);
};

OvPixmapTable::OvPixmapTable(int size) : OvPixmapTableBase(size) {
}

// having only one key we are forced to delete by iterating through the entire
// table
void OvPixmapTable::remove(const Raster* r) {
    OvPixmapTableBase_Entry** a;
    OvPixmapTableBase_Entry* e;

    for (a = first_; a <= last_; a++) {
        e = *a;
        while (e != nil) {
            if (e->key1_ == r) {
                *a = e->chain_;
                Resource::unref(e->value_);
                delete e;
                e = *a;
            } else {
                OvPixmapTableBase_Entry* prev;
                do {
                    prev = e;
                    e = e->chain_;
                } while (e != nil && (e->key1_ != r));
                if (e != nil) {
                    prev->chain_ = e->chain_;
                    Resource::unref(e->value_);
                    delete e;
                    e = prev->chain_;
                }
            }
        }
    }
}

static OvPixmapTable* tx_pixmaps_;

// -------------------------------------------------------------------------

class SourceRep {
public:
    SourceRep(const Raster*, float hs, float vs, IntCoord w, IntCoord h);
    ~SourceRep();

    const Raster* map_;
    float hscale_;
    float vscale_;
    IntCoord pwidth_;
    IntCoord pheight_;
};

SourceRep::SourceRep(const Raster* pm, float hs, float vs, IntCoord w, IntCoord h)
    : map_(pm), hscale_(hs), vscale_(vs), pwidth_(w), pheight_(h)
{
}

SourceRep::~SourceRep() {
}

declareTable(OvSourceTable,const Raster*,SourceRep*)
implementTable(OvSourceTable,const Raster*,SourceRep*)
static OvSourceTable* source_table_;

// swidth and sheight are always set
// if dpm is set then use that else either sri or spm will be set
// if spm or sri is set then hscale, vscale will be set

static void ImageSetup(
    const OverlayRaster* o_r, OverlayRasterRect* r_r, const Transformer& tx,
    OvFileImage*& sri, const Raster*& spm, IntCoord& swidth, IntCoord& sheight,
    float& hscale, float& vscale, const Raster*& dpm
) {
    const OverlayRaster* r = o_r ? o_r : r_r->GetOriginal();
    Display* d = Session::instance()->default_display();
    sri = nil;
    spm = dpm = nil;

    if (!(tx.Rotated() || tx.Scaled())) {
        if (!r->allocated()) {
            r_r->load_image();
        }
        dpm = r;
        swidth = r->pwidth();
        sheight = r->pheight();

    } else {  // rotated or scaled

        RasterKey rkey(tx, r->width(), r->height());
        Raster* cached;
        if (!tx_pixmaps_->find(cached, r, rkey)) {
            if (r->allocated()) {
                spm = r;
                swidth = r->pwidth();
                sheight = r->pheight();
                hscale = vscale = 1.;
            } else {
                if (tx.Rotated()) {
                    r_r->load_image();
                    spm = r;
                    swidth = r->pwidth();
                    sheight = r->pheight();
                    hscale = vscale = 1.;
                } else {
                    // -- scaled only

                    float m00, m01, m10, m11, m20, m21;
                    tx.GetEntries(hscale, m01, m10, vscale, m20, m21);

                    SourceRep* srep;
                    if (!source_table_->find(srep, r)) {
                        if ((hscale < 1.) && (vscale < 1.)) {
                            // need to store this later in source_table
                            sri = OvFileImage::create(d, r_r);
                            assert(sri);
                            swidth = sri->Width(); 
                            sheight = sri->Height();
                        } else {
                            r_r->load_image();
                            spm = r;
                            swidth = r->pwidth();
                            sheight = r->pheight();
                            hscale = vscale = 1.;
                        }
                    } else {
                        assert( srep->hscale_ < 1. );
                        // -- ensure that the cached image has more detail
                        if (
                            (srep->hscale_ > hscale) && 
                            (srep->vscale_ > vscale) 
                        ) {
                            spm = srep->map_;
                            swidth = srep->pwidth_;
                            sheight = srep->pheight_;
                            hscale = srep->hscale_;
                            vscale = srep->vscale_;
                        } else if ((hscale < 1.) && (vscale < 1.)) {
                            // TODO: pick a heuristic res and cache it
                            // in source_table
                            sri = OvFileImage::create(d, r_r);
                            assert(sri);
                            swidth = sri->Width(); 
                            sheight = sri->Height();
                        } else {  // normal or zoomed in scale
                            r_r->load_image();
                            spm = r;
                            swidth = r->pwidth();
                            sheight = r->pheight();
                            hscale = vscale = 1.;
                        }
                    }
                }
            }
        } else {
            dpm = cached;
            swidth = r->pwidth();
            sheight = r->pheight();
        }
    }
}


// free_raster says whether the result is the caller's to delete, or cached
static const Raster* DetermineImage(
    const Mapper& mpr, unsigned long bg,
    const OverlayRaster* o_r, OverlayRasterRect* r_r, 
    const Transformer& tx, const PixelBox* bb,
    boolean& free_raster, IntCoord& xmin, IntCoord& ymin, IntCoord& dwidth,
    IntCoord& dheight
) {
    const OverlayRaster* r = o_r ? o_r : r_r->GetOriginal();

    const Raster* spm = nil;
    const Raster* dpm = nil;
    IntCoord swidth, sheight;
    float hscale, vscale;
    OvFileImage* sri = nil;

    ImageSetup(
        r, r_r, tx, sri, spm, swidth, sheight, hscale, vscale, dpm
    );

    boolean from_source, over_maxpixels;
    TransformFromSource(swidth, sheight, tx, from_source, over_maxpixels);

    Raster* map;
    if (dpm) {
        free_raster = false;

        TransformedInfo(
            &mpr, swidth, sheight, tx, &xmin, nil, &ymin, nil, &dwidth, 
            &dheight
        );
        return dpm;
    } else if (sri) { // not rotated, hscale && vscale < 1

        if (over_maxpixels) {  // just do visable area
            free_raster = true;
            map = CreateDestClippedRaster(
                mpr, *sri, tx, bb, dwidth, dheight
            );

            xmin = bb->x;
            ymin = bb->y;
        } else {
            free_raster = false;
            map = CreateDestRaster(
                mpr, *sri, tx, xmin, ymin, dwidth, dheight
            );

            SourceRep* srep;
            if (source_table_->find(srep, r)) {
                source_table_->remove(r);
                delete srep;
            }

            srep = new SourceRep(
                map, hscale, vscale, dwidth, dheight
            );
            source_table_->insert(r,srep);

            RasterKey rkey(tx, r->width(), r->height());
            Resource::ref(map);
            tx_pixmaps_->insert(r, rkey, map);
        }

        delete sri;

    } else {  // spm is set

        if (r->allocated()) {  // this raster has no need for source_table
            SourceRep* srep;
            if (source_table_->find(srep, r)) {
                source_table_->remove(r);
                delete srep;
            }
        }

        float m00, m01, m10, m11, m20, m21;
        tx.GetEntries(m00, m01, m10, m11, m20, m21);
        Transformer stx(m00/hscale, m01, m10, m11/vscale, m20, m21);

        if (over_maxpixels) {  // just do visable area
            free_raster = true;
            if (from_source) {
                map = CreateSourceClippedRaster(
                    mpr, bg, spm, stx, bb, dwidth, dheight
                );
            } else {
                OvMemoryImage mem(spm);
                map = CreateDestClippedRaster(
                    mpr, mem, stx, bb, dwidth, dheight
                );
            }

            xmin = bb->x;
            ymin = bb->y;

        } else {  // full image

            free_raster = false;

            if (from_source) {
               map = CreateSourceRaster(
                   mpr, bg, spm, swidth, sheight, stx, xmin, ymin,
                   dwidth, dheight
               );
            } else {  // from destination
                OvMemoryImage mem(spm);
                map = CreateDestRaster(
                    mpr, mem, stx, xmin, ymin, dwidth, dheight
                );
            }

            RasterKey rkey(tx, r->width(), r->height());
            Resource::ref(map);
            tx_pixmaps_->insert(r, rkey, map);
        }
    }

    return map;
}

void OverlayPainter::RasterRect(
    Canvas* c, IntCoord x, IntCoord y, Raster* r
) {
    DoRasterRect(c, x, y, (OverlayRaster*)r, nil);
}

void OverlayPainter::RasterRect(
    Canvas* c, IntCoord x, IntCoord y, OverlayRasterRect* r_r
) {
    DoRasterRect(c, x, y, nil, r_r);
}

void OverlayPainter::DoRasterRect(
    Canvas* c, IntCoord x, IntCoord y, OverlayRaster* o_r, OverlayRasterRect* r_r
) {
    if (c == nil || r_r == nil) {
	return;
    }

    r_r->load_image();

    const OverlayRaster* r = o_r ? o_r : r_r->GetOriginal();
    r_r->damage_flush();  // was r->flush()

    if (!source_table_) {
        source_table_ = new OvSourceTable(1024);
    }

    if (!tx_pixmaps_) {
        tx_pixmaps_ = new OvPixmapTable(1024);
    }

    // -- transform the corners of the image
   
    IntCoord rw = (unsigned int)r->pwidth();
    IntCoord rh = (unsigned int)r->pheight();

    IntCoord rx[4], ry[4];
    MapRoundUp(c, x, y, rx[0], ry[0]);
    MapRoundUp(c, x, y + rh, rx[1], ry[1]);
    MapRoundUp(c, x + rw, y + rh, rx[2], ry[2]);
    MapRoundUp(c, x + rw, y, rx[3], ry[3]);

    static const Transformer tt;
    const Transformer* tmatrix = GetTransformer() ? GetTransformer() : &tt;

    PixelBox bb;
    IntCoord top;
    RasterBounds(c, rx, ry, 4, bb.x, top, bb.width, bb.height);
    bb.y = c->pheight() - 1 - (top + bb.height);

    std::vector<IntCoord> clipx, clipy;
    if (r_r->clippts()) {
      MultiLineObj* mlo = r_r->clippts();
      clipx.resize(mlo->count());
      clipy.resize(mlo->count());
      for (int i=0; i<mlo->count(); i++) {
	MapRoundUp(c, mlo->x()[i], mlo->y()[i], clipx[i], clipy[i]);
      }
    }

    boolean free_raster;
    IntCoord xmin, ymin;

    IntCoord pwidth, pheight;
    IntCoord cx, cy;
    GetOrigin(cx, cy);
    Mapper mapper(cx, cy, x, y);

    const Raster* dest = DetermineImage(
        mapper, GetBgColor()->PixelValue(), o_r, r_r, *tmatrix, &bb,
        free_raster, xmin, ymin, pwidth, pheight
    );

    RasterCopy(
        c, dest, xmin, c->pheight() - 1 - (ymin + pheight), r_r->alphaval(),
        rx, ry, 4, clipx.data(), clipy.data(), clipx.size()
    );

    if (free_raster) {
        delete dest;
    }
}


void OverlayPainter::MapRoundUp(
    Canvas* c, IntCoord x, IntCoord y, IntCoord& mx, IntCoord& my
) {
    Transformer* matrix = GetTransformer();
    int xoff, yoff;

    if (matrix == nil) {
	mx = x; my = y;
    } else {
        float fx, fy;
        matrix->Transform(float(x), float(y), fx, fy);
        mx = pround(fx);
        my = pround(fy);
    }
    GetOrigin(xoff, yoff);
    mx += xoff;
    my = c->pheight() - 1 - (my + yoff);
}

// ---------------------------------------------------------------------------

/* static */ void OverlayPainter::Uncache(Raster* r) {
    // tx_pixmaps_ is a superset of source_table_

    if (tx_pixmaps_) {
        tx_pixmaps_->remove(r);  // frees raster
    }

    if (source_table_) {
        SourceRep* dum;
        while(source_table_->find_and_remove(dum, r));
    }
}


/* static */ void OverlayPainter::FreeCache() {
    // tx_pixmaps_ is a superset of source_table_
        
    if (tx_pixmaps_) {
        Table2Iterator(OvPixmapTableBase) i(*tx_pixmaps_);
        
        for (; i.more(); i.next()) {
            Resource::unref(i.cur_value());
        }
        delete tx_pixmaps_;
        tx_pixmaps_ = nil;
    }

    delete source_table_;
    source_table_ = nil;
}











