/*
 * Cursor on Qt::CursorShape: the Qt counterpart of IV-X11/xcursor.c.
 * X's cursor-font angles have no Qt shape and are drawn here.
 */

#include <InterViews/bitmap.h>
#include <InterViews/color.h>
#include <InterViews/cursor.h>
#include <OS/math.h>

#include <cmath>

#include "qtcursorrep.h"
#include "qtrasterrep.h"
#include "qtresources.h"

Cursor* defaultCursor;
Cursor* arrow;
Cursor* crosshairs;
Cursor* ltextCursor;
Cursor* rtextCursor;
Cursor* hourglass;
Cursor* upperleft;
Cursor* upperright;
Cursor* lowerleft;
Cursor* lowerright;
Cursor* noCursor;

static CursorRep* make_rep(Qt::CursorShape s) {
    CursorRep* r = new CursorRep;
    r->shape_ = s;
    return r;
}

/* pat's bits in fg over the rest of mask in bg, black on white by default */
template <class Bit>
static QImage draw(int w, int h, Bit pat, Bit mask, const Color* fg, const Color* bg) {
    QRgb on = qt_color(fg).rgb();
    QRgb off = bg != nil ? qt_color(bg).rgb() : qRgb(255, 255, 255);
    QImage img(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            img.setPixel(x, y, !mask(x, y) ? 0 : pat(x, y) ? on : off);
        }
    }
    return img;
}

/* 16 scanlines from the top, most significant of 16 bits leftmost; the hot
 * spot counts up from the bottom */
Cursor::Cursor(
    short xoff, short yoff, const int* pat, const int* mask, const Color* fg, const Color* bg
) {
    struct Bit {
        const int* rows;
        bool operator()(int x, int y) const { return (rows[y] >> (cursorWidth - 1 - x)) & 1; }
    };
    rep_ = make_rep(Qt::ArrowCursor);
    rep_->image_ = draw(cursorWidth, cursorHeight, Bit{pat}, Bit{mask}, fg, bg);
    rep_->hot_x_ = xoff;
    rep_->hot_y_ = cursorHeight - 1 - yoff;
}

static void from_bitmaps(
    CursorRep& c, const BitmapRep& pat, const BitmapRep& mask, const Color* fg, const Color* bg
) {
    struct Bit {
        const BitmapRep* b;
        bool operator()(int x, int y) const { return b->set(x, y); }
    };
    int h = pat.mask_.height();
    c.image_ = draw(pat.mask_.width(), h, Bit{&pat}, Bit{&mask}, fg, bg);
    c.hot_x_ = int(std::lround(-pat.left_));
    c.hot_y_ = int(std::lround(h - 1 + pat.bottom_));
}

Cursor::Cursor(const Bitmap* pat, const Bitmap* mask, const Color* fg, const Color* bg) {
    rep_ = make_rep(Qt::ArrowCursor);
    from_bitmaps(*rep_, *pat->rep(), *mask->rep(), fg, bg);
}

/* glyph cursors index X cursor fonts, which Qt has no font for */
Cursor::Cursor(const Font*, int, int, const Color*, const Color*) {
    rep_ = make_rep(Qt::ArrowCursor);
}

/* a corner's angle: two bars meeting at the hot spot, edged in white */
static void angle(CursorRep& c, bool right, bool bottom) {
    const int n = 16;
    QImage img(n, n, QImage::Format_ARGB32);
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            int u = right ? n - 1 - x : x, v = bottom ? n - 1 - y : y;
            int d = Math::min(u, v);
            bool far = Math::max(u, v) == n - 1;
            img.setPixel(x, y, d > 3 ? 0 : (d == 0 || d == 3 || far) ? 0xffffffff : 0xff000000);
        }
    }
    c.image_ = img;
    c.hot_x_ = right ? n - 2 : 1;
    c.hot_y_ = bottom ? n - 2 : 1;
}

/* X cursor-font indices, from X11/cursorfont.h, for the shapes Qt has */
Cursor::Cursor(int n, const Color*, const Color*) {
    Qt::CursorShape s = Qt::ArrowCursor;
    switch (n) {
    case 34: s = Qt::CrossCursor; break;          /* XC_crosshair */
    case 150: s = Qt::WaitCursor; break;          /* XC_watch */
    case 152: s = Qt::IBeamCursor; break;         /* XC_xterm */
    case 60: s = Qt::PointingHandCursor; break;   /* XC_hand2 */
    case 52: s = Qt::SizeAllCursor; break;        /* XC_fleur */
    }
    rep_ = make_rep(s);
    switch (n) {
    case 144: angle(*rep_, false, false); break;  /* XC_ul_angle */
    case 148: angle(*rep_, true, false); break;   /* XC_ur_angle */
    case 76: angle(*rep_, false, true); break;    /* XC_ll_angle */
    case 78: angle(*rep_, true, true); break;     /* XC_lr_angle */
    }
}

Cursor::~Cursor() { delete rep_; }

void Cursor::init() {
    if (arrow != nil) return;
    arrow = new Cursor(0);
    crosshairs = new Cursor(34);
    ltextCursor = new Cursor(152);
    rtextCursor = new Cursor(152);
    hourglass = new Cursor(150);
    upperleft = new Cursor(144);
    upperright = new Cursor(148);
    lowerleft = new Cursor(76);
    lowerright = new Cursor(78);
    noCursor = new Cursor(0);
    noCursor->rep()->shape_ = Qt::BlankCursor;
    defaultCursor = arrow;
}
