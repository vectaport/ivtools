/*
 * Cursor on Qt::CursorShape: the Qt counterpart of IV-X11/xcursor.c.
 * Bitmap and glyph cursors take the arrow until Bitmap has a Qt backend.
 */

#include <InterViews/cursor.h>

#include "qtcursorrep.h"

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

Cursor::Cursor(short, short, const int*, const int*, const Color*, const Color*) {
    rep_ = make_rep(Qt::ArrowCursor);
}

Cursor::Cursor(const Bitmap*, const Bitmap*, const Color*, const Color*) {
    rep_ = make_rep(Qt::ArrowCursor);
}

Cursor::Cursor(const Font*, int, int, const Color*, const Color*) {
    rep_ = make_rep(Qt::ArrowCursor);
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
}

Cursor::~Cursor() { delete rep_; }

void Cursor::init() {
    if (arrow != nil) return;
    arrow = new Cursor(0);
    crosshairs = new Cursor(34);
    ltextCursor = new Cursor(152);
    rtextCursor = new Cursor(152);
    hourglass = new Cursor(150);
    upperleft = new Cursor(0);
    upperright = new Cursor(0);
    lowerleft = new Cursor(0);
    lowerright = new Cursor(0);
    noCursor = new Cursor(0);
    noCursor->rep()->shape_ = Qt::BlankCursor;
    defaultCursor = arrow;
}
