// Checks Canvas's buffer and damage interface: drawing outside paintEvent(),
// holding it back while buffering, presenting a rectangle, and confining a
// repair to the damage.

#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/geometry.h>
#include <IV-2_6/InterViews/painter.h>

#include <QApplication>
#include <QPaintEvent>
#include <QWidget>

#include <stdio.h>

#include "qtcanvasrep.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

/* Records what it was asked to repaint. */
class Host : public QWidget {
public:
    QRegion painted;
    QRegion take() {
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
        QRegion r = painted;
        painted = QRegion();
        return r;
    }
protected:
    void paintEvent(QPaintEvent* e) override { painted += e->region(); }
};

const int W = 200, H = 100;

QRgb at(Canvas& c, int x, int y) {
    const QImage& i = c.rep()->image_;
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
        c.present(30, 10, 39, 19);
        check(host.take() == QRegion(30, H - 20, 10, 10),
              "present() shows exactly its inclusive rectangle");
        c.present(39, 10, 30, 19);
        check(host.take().isEmpty(), "present() of an empty rectangle shows nothing");
        c.present();
        check(host.take() == QRegion(0, 0, W, H), "present() shows the whole canvas");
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
    host.take();
    c.finish_repair();
    check(!c.any_damage() && host.take() == QRegion(100, H - 50, 30, 30),
          "finish_repair() shows the damage and clears it");

    c.redraw(10, 10, 20, 20);
    check(!c.any_damage() && host.take() == QRegion(10, H - 20, 10, 10),
          "redraw() of undamaged pixels only shows them");

    rep.widget_ = nullptr;
    Resource::unref(red);
    Resource::unref(white);
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
