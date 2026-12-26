// Checks Canvas's buffer and damage interface: drawing outside paintEvent(),
// holding it back while buffering, presenting a rectangle, and confining a
// repair to the damage.  Also checks a color painted through a pattern.

#include <InterViews/brush.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/geometry.h>
#include <InterViews/pattern.h>
#include <InterViews/bitmap.h>
#include <InterViews/raster.h>
#include <InterViews/transformer.h>
#include <IV-2_6/InterViews/painter.h>

#include "qtguiapp.h"
#include <QApplication>
#include <QPaintEvent>
#include <QPainter>
#include <QWidget>

#include <stdio.h>
#include <string>

#include "qtcanvasrep.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

/* Copies the canvas as WindowWidget does, and records what it was asked to
 * repaint. */
class Host : public QWidget {
public:
    CanvasRep* rep = nullptr;
    QRegion painted;
    QRegion take() {
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
        QRegion r = painted;
        painted = QRegion();
        return r;
    }
protected:
    void paintEvent(QPaintEvent* e) override {
        painted += e->region();
        QPainter p(this);
        if (rep != nullptr) p.drawImage(0, 0, rep->shown());
    }
};

/* what OverlayRaster uses of Raster: pixels got later, and a change of size */
class LateRaster : public Raster {
public:
    LateRaster(unsigned long w, unsigned long h) : Raster(w, h, false) { }
    using Raster::allocate;
    using Raster::reset;
};

const int W = 200, H = 100;

QRgb at(Canvas& c, int x, int y) {
    const QImage& i = c.rep()->image_;
    qreal d = i.devicePixelRatio();
    return i.pixel(int((x + 0.5) * d), int((H - 1 - y + 0.5) * d));
}

/* the pixel a repaint of the widget shows now, whoever asked for it */
QRgb seen(Host& h, int x, int y) {
    QImage i = h.grab().toImage();
    qreal d = i.devicePixelRatio();
    return i.pixel(int((x + 0.5) * d), int((H - 1 - y + 0.5) * d));
}

} // namespace

int canvas_test() {
    Host host;
    host.setAttribute(Qt::WA_OpaquePaintEvent);
    host.resize(W, H);
    host.show();

    Canvas c;
    CanvasRep& rep = *c.rep();
    int notified = 0;
    rep.widget_ = &host;
    host.rep = &rep;
    rep.buffered_ = true;
    rep.on_damage_ = [&notified]() { ++notified; };
    c.psize(W, H);
    c.double_buffer();
    host.take();

    Color* red = new Color(ColorIntensity(1), ColorIntensity(0), ColorIntensity(0));
    Color* white = new Color(ColorIntensity(1), ColorIntensity(1), ColorIntensity(1));
    Resource::ref(red);
    Resource::ref(white);
    const QRgb RED = qRgb(255, 0, 0), WHITE = qRgb(255, 255, 255);
    {
        Painter p;
        p.SetColors(red, white);

        p.FillRect(&c, 10, 10, 19, 19);
        check(at(c, 15, 15) == RED, "a Painter draws outside paintEvent()");
        check(!host.take().isEmpty(), "unbuffered drawing is shown without present()");

        c.start_buffering();
        p.FillRect(&c, 30, 10, 39, 19);
        check(at(c, 35, 15) == RED, "buffered drawing reaches the buffer");
        check(host.take().isEmpty(), "buffered drawing is not shown");
        check(seen(host, 35, 15) == WHITE && seen(host, 15, 15) == RED,
              "a repaint while buffering shows the last presented pixels");
        p.FillRect(&c, 70, 10, 79, 19);
        host.take();
        c.present(30, 10, 39, 19);
        check(host.take() == QRegion(30, H - 20, 10, 10),
              "present() shows exactly its inclusive rectangle");
        check(seen(host, 35, 15) == RED && seen(host, 75, 15) == WHITE,
              "present() of a rectangle leaves the rest held back");
        host.take();
        c.present(39, 10, 30, 19);
        check(host.take().isEmpty(), "present() of an empty rectangle shows nothing");
        c.present();
        check(host.take() == QRegion(0, 0, W, H), "present() shows the whole canvas");
        check(seen(host, 75, 15) == RED, "present() leaves nothing held back");
        host.take();
        c.finish_buffering();
        p.FillRect(&c, 50, 10, 59, 19);
        check(!host.take().isEmpty(), "drawing is shown again after finish_buffering()");
    }

    check(!c.any_damage() && !c.start_repair(), "no repair without damage");
    c.damage(100, 20, 110, 30);
    c.damage(120.5, 40.5, 129.5, 49.5);
    Extension e;
    c.damage_area(e);
    check(e.left() == 100 && e.bottom() == 20 && e.right() == 130 && e.top() == 50,
          "damage merges into one rectangle of whole pixels");
    check(notified == 1, "a repair is asked for once");
    check(c.damaged(90, 10, 101, 21) && !c.damaged(0, 0, 100, 20),
          "damaged() tests overlap with the damage");

    check(c.start_repair(), "start_repair() with damage");
    c.fill_rect(0, 0, W, H, red);
    check(at(c, 105, 25) == RED && at(c, 129, 49) == RED, "a repair draws in the damage");
    check(at(c, 99, 25) == WHITE && at(c, 130, 25) == WHITE &&
          at(c, 105, 19) == WHITE && at(c, 105, 50) == WHITE,
          "a repair leaves its neighbors alone");
    c.push_clipping();
    c.clip_rect(0, 0, 110, H);
    c.fill_rect(0, 0, W, H, white);
    c.pop_clipping();
    check(at(c, 105, 25) == WHITE && at(c, 115, 25) == RED,
          "a clip narrows the repair");
    c.fill_rect(0, 0, W, H, white);
    check(at(c, 115, 25) == WHITE && at(c, 15, 15) == RED,
          "popping it returns to the damage, not the canvas");
    {
        Painter p;
        p.SetColors(red, white);
        p.FillRect(&c, 90, 0, 199, 99);
        check(at(c, 105, 25) == RED && at(c, 129, 49) == RED,
              "a Painter draws in the damage");
        check(at(c, 99, 25) == WHITE && at(c, 130, 25) == WHITE &&
              at(c, 105, 19) == WHITE && at(c, 105, 50) == WHITE,
              "a Painter leaves the damage's neighbors alone");
        p.SetColors(white, red);
        p.Clip(&c, 0, 0, 109, 99);
        p.FillRect(&c, 90, 0, 199, 99);
        check(at(c, 105, 25) == WHITE && at(c, 99, 25) == WHITE &&
              at(c, 115, 25) == RED,
              "a Painter's own clip narrows the damage");
    }
    check(host.take().isEmpty(), "drawing during a repair is not shown yet");
    c.finish_repair();
    check(!c.any_damage() && host.take() == QRegion(100, H - 50, 30, 30),
          "finish_repair() shows the damage and clears it");

    c.redraw(10, 10, 20, 20);
    check(!c.any_damage() && host.take() == QRegion(10, H - 20, 10, 10),
          "redraw() of undamaged pixels only shows them");

    {
        /* rows from the top, least significant bit leftmost, tiled from the
         * canvas's top-left, as an X stipple */
        const char bits[] = {0x1, 0x0, 0x6, 0x0};
        Pattern* pat = new Pattern(bits, 4, 4);
        Pattern* solid = new Pattern(int(Pattern::solid));
        Resource::ref(pat);
        Resource::ref(solid);
        Color* dotted = new Color(*red, *pat);
        Color* full = new Color(*red, *solid);
        Color* plain = new Color(*dotted);
        Resource::ref(dotted);
        Resource::ref(full);
        Resource::ref(plain);
        check(dotted->pattern() == pat && plain->pattern() == nil &&
              red->pattern() == nil, "a color knows its pattern; a copy is plain");
        Resource::unref(pat);

        auto painted = [&](int l, int b, auto on) {
            for (int y = b; y < b + 12; ++y) {
                for (int x = l; x < l + 12; ++x) {
                    if (at(c, x, y) != (on(x, H - 1 - y) ? RED : WHITE)) return false;
                }
            }
            return true;
        };
        auto tile = [&](int x, int row) { return ((bits[row % 4] >> (x % 4)) & 1) != 0; };
        auto all = [](int, int) { return true; };
        c.damage_all();
        c.start_repair();
        c.fill_rect(0, 0, W, H, white);
        c.fill_rect(20, 20, 32, 32, dotted);
        check(painted(20, 20, tile), "a patterned fill paints only the pattern's bits");
        c.fill_rect(40, 20, 52, 32, full);
        check(painted(40, 20, all), "a solid pattern fills solidly");
        c.fill_rect(60, 20, 72, 32, plain);
        check(painted(60, 20, all), "a copy of a patterned color fills solidly");
        Brush* wide = new Brush(12);
        Resource::ref(wide);
        c.line(80, 26, 92, 26, dotted, wide);
        check(painted(80, 20, tile), "a patterned stroke paints only the pattern's bits");
        c.finish_repair();
        Resource::unref(wide);
        Resource::unref(dotted);
        Resource::unref(full);
        Resource::unref(plain);
        Resource::unref(solid);
    }

    {
        /* three across, two up: red along the bottom and at the top left */
        Raster* r = new Raster(3, 2);
        Resource::ref(r);
        for (int x = 0; x < 3; ++x) {
            r->poke(x, 0, 1, 0, 0, 1);
            r->poke(x, 1, 1, x == 0 ? 0 : 1, x == 0 ? 0 : 1, 1);
        }
        const char bits[] = {0x1, 0x3};
        Bitmap* b = new Bitmap(bits, 2, 2);
        Resource::ref(b);
        auto dots = [&](int l, int y, int w, int h) {
            std::string s;
            for (int v = y + h - 1; v >= y; --v) {
                for (int x = l; x < l + w; ++x) s += at(c, x, v) == RED ? '#' : '.';
                s += '/';
            }
            return s;
        };
        c.damage_all();
        c.start_repair();
        c.fill_rect(0, 0, W, H, white);
        c.image(r, 10, 10);
        check(dots(9, 9, 5, 4) == "...../.#.../.###./...../", "a raster draws upright at its origin");
        c.stencil(b, red, 20 + b->left_bearing(), 10 + b->descent());
        check(dots(20, 10, 2, 2).find("#./##/") == 0, "a bitmap paints only its set bits");
        Transformer quarter;
        quarter.rotate(90);
        quarter.translate(60, 10);
        c.push_transform();
        c.transform(quarter);
        c.image(r, 0, 0);
        c.pop_transform();
        check(dots(58, 10, 2, 3) == ".#/.#/##/", "a rotated raster turns with the canvas");
        c.finish_repair();

        /* a 6 by 6 raster, its canvas position and clips counted from the top */
        Raster* sq = new Raster(6, 6);
        Resource::ref(sq);
        for (int x = 0; x < 6; ++x) for (int y = 0; y < 6; ++y) sq->poke(x, y, 1, 0, 0, 1);
        sq->freeze();
        check(!sq->modified() && sq->peek_pixel(5, 5) == 0xffff0000ul, "a frozen raster can still be read");
        Painter* p = new Painter;
        Resource::ref(p);
        IntCoord ax[] = {100, 106, 106, 100}, ay[] = {50, 50, 56, 56};
        IntCoord tx[] = {100, 104, 100}, ty[] = {50, 50, 54};
        IntCoord bl, bt, bw, bh;
        const int row = H - 1 - 50;
        auto clear = [&]() { c.damage_all(); c.start_repair(); c.fill_rect(0, 0, W, H, white); c.finish_repair(); };
        p->RasterBounds(&c, ax, ay, 4, bl, bt, bw, bh);
        check(bl == 100 && bt == 50 && bw == 6 && bh == 6, "a polygon's bounds are its pixels'");
        clear();
        p->RasterCopy(&c, sq, 100, 50, 1, ax, ay, 4);
        check(dots(99, row - 6, 8, 8) ==
            "......../.######./.######./.######./.######./.######./.######./......../",
            "a raster copies to its place from the top");
        clear();
        p->RasterCopy(&c, sq, 100, 50, 1, ax, ay, 4, tx, ty, 3);
        check(dots(100, row - 3, 5, 4) == "####./###../##.../#..../", "a second polygon clips it");
        p->Clip(&c, 102, row - 2, 103, row);
        p->RasterBounds(&c, ax, ay, 4, bl, bt, bw, bh);
        check(bl == 102 && bt == 50 && bw == 2 && bh == 3, "the clip rectangle limits the bounds");
        clear();
        p->RasterCopy(&c, sq, 100, 50, 1, ax, ay, 4);
        check(dots(101, row - 3, 4, 4) == ".##./.##./.##./..../", "and the copy");
        p->NoClip();
        clear();
        p->RasterCopy(&c, sq, 100, 50, 0.5, ax, ay, 4);
        QRgb half = at(c, 102, row - 2);
        check(qRed(half) == 255 && qAbs(qGreen(half) - 128) <= 1 && qGreen(half) == qBlue(half),
            "alpha blends a raster with the canvas");
        clear();
        p->RasterCopy(&c, sq, -50, 50, 0.5, ax, ay, 4);
        check(dots(0, 0, W, H).find('#') == std::string::npos, "a raster off the canvas draws nothing");
        Resource::unref(p);
        Resource::unref(sq);
        Resource::unref(b);
        Resource::unref(r);

        LateRaster* late = new LateRaster(4, 3);
        Resource::ref(late);
        check(!late->allocated() && late->pwidth() == 4 && late->height() == 3,
            "an unallocated raster knows its size");
        Raster* empty = new Raster(*late);
        check(!empty->allocated() && empty->pheight() == 3, "and copies as one");
        empty->flush();
        Raster* again = new Raster(*empty);
        again->flush();
        check(!empty->modified() && !again->modified() && !again->allocated(),
            "which flushes and copies again with nothing to send");
        delete again;
        delete empty;
        late->allocate();
        late->poke(1, 2, 1, 0.5, 0, 1);
        check(late->allocated() && late->modified(), "poking marks a raster modified");
        late->flush();
        check(!late->modified(), "and flushing clears that");
        ColorIntensity pr, pg, pb;
        float pa;
        late->poke_pixel(3, 0, 0xff336699ul);
        late->peek(3, 0, pr, pg, pb, pa);
        check(pr == 0.2f && pg == 0.4f && pb == 0.6f, "a pixel value reads back as its color");
        late->reset(2, 5);
        check(!late->allocated() && !late->modified() && late->pheight() == 5,
            "a reset raster has a new size and no pixels");
        Resource::unref(late);
    }

    rep.widget_ = nullptr;
    host.rep = nullptr;
    Resource::unref(red);
    Resource::unref(white);
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
