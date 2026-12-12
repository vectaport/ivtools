/*
 * Qt spike, step 1: a Qt-owned window whose one widget draws an InterViews
 * Glyph tree through the Qt-backed Canvas.
 */

#include <InterViews/background.h>
#include <InterViews/brush.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/font.h>
#include <InterViews/geometry.h>
#include <InterViews/glyph.h>
#include <InterViews/label.h>
#include <InterViews/layout.h>
#include <InterViews/polyglyph.h>
#include <InterViews/transformer.h>

#include <QApplication>
#include <QPainter>
#include <QWidget>

#include "qtcanvasrep.h"

/* Paths, strokes, fills, dashes, a curve and a rotated transform. */
class Shapes : public Glyph {
public:
    Shapes() {
        brush_ = new Brush(2.0);
        dashed_ = new Brush(0xcccc, 1.0);
        red_ = new Color(0.8f, 0.1f, 0.1f);
        blue_ = new Color(0.1f, 0.2f, 0.8f, 0.6f);
        black_ = new Color(0.0f, 0.0f, 0.0f);
        Resource::ref(brush_);
        Resource::ref(dashed_);
        Resource::ref(red_);
        Resource::ref(blue_);
        Resource::ref(black_);
    }

    virtual void request(Requisition& r) const {
        r.require_x(Requirement(260, 0, 0, 0));
        r.require_y(Requirement(140, 0, 0, 0));
    }

    virtual void draw(Canvas* c, const Allocation& a) const {
        Coord l = a.left(), b = a.bottom();
        c->rect(l + 10, b + 10, l + 90, b + 70, black_, brush_);
        c->fill_rect(l + 20, b + 20, l + 80, b + 60, red_);

        /* a circle from four Bezier quarters, filled translucent */
        Coord cx = l + 150, cy = b + 60, r = 40, k = 0.5523f * r;
        c->new_path();
        c->move_to(cx + r, cy);
        c->curve_to(cx, cy + r, cx + r, cy + k, cx + k, cy + r);
        c->curve_to(cx - r, cy, cx - k, cy + r, cx - r, cy + k);
        c->curve_to(cx, cy - r, cx - r, cy - k, cx - k, cy - r);
        c->curve_to(cx + r, cy, cx + k, cy - r, cx + r, cy - k);
        c->close_path();
        c->fill(blue_);

        c->line(l + 10, b + 120, l + 250, b + 120, black_, dashed_);

        /* the same square, rotated 30 degrees about its corner */
        Transformer t;
        t.rotate(30);
        t.translate(l + 220, b + 20);
        c->push_transform();
        c->transform(t);
        c->rect(0, 0, 30, 30, black_, brush_);
        c->pop_transform();
    }

private:
    Brush* brush_;
    Brush* dashed_;
    Color* red_;
    Color* blue_;
    Color* black_;
};

static Glyph* make_tree() {
    LayoutKit& layout = *LayoutKit::instance();
    const Font* title = new Font("Helvetica 20");
    const Font* body = new Font("-*-times-medium-r-normal--14-*");
    const Color* ink = new Color(0.1f, 0.1f, 0.1f);
    const Color* paper = new Color(0.97f, 0.95f, 0.88f);

    PolyGlyph* column = layout.vbox(6);
    column->append(layout.vglue(10));
    column->append(new Label("InterViews on Qt", title, ink));
    column->append(layout.vglue(10));
    column->append(new Label("A Glyph tree drawn through a QPainter Canvas.", body, ink));
    column->append(layout.vglue(10));
    column->append(new Shapes);

    PolyGlyph* row = layout.hbox(3);
    row->append(layout.hglue(20));
    row->append(column);
    row->append(layout.hglue(20));

    return new Background(row, paper);
}

class GlyphWidget : public QWidget {
public:
    GlyphWidget(Glyph* g) : glyph_(g) {
        Resource::ref(glyph_);
        canvas_ = new Canvas;
        canvas_->rep()->widget_ = this;
        Requisition req;
        glyph_->request(req);
        resize(
            int(req.x_requirement().natural() + 0.5f),
            int(req.y_requirement().natural() + 0.5f)
        );
    }

protected:
    virtual void paintEvent(QPaintEvent*) {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        CanvasRep* rep = canvas_->rep();
        rep->painter_ = &p;
        canvas_->psize(width(), height());

        /* as InterViews' Window does: origin at the requisition's alignment */
        Requisition req;
        glyph_->request(req);
        float ax = req.x_requirement().alignment();
        float ay = req.y_requirement().alignment();
        Allocation a;
        a.allot_x(Allotment(ax * canvas_->width(), canvas_->width(), ax));
        a.allot_y(Allotment(ay * canvas_->height(), canvas_->height(), ay));
        Extension ext;
        glyph_->allocate(canvas_, a, ext);
        glyph_->draw(canvas_, a);

        rep->painter_ = nullptr;
    }

private:
    Glyph* glyph_;
    Canvas* canvas_;
};

int dispatch_test();

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    /* --dispatch-test checks QtDispatcher and exits */
    if (argc > 1 && QString(argv[1]) == "--dispatch-test") {
        return dispatch_test();
    }
    GlyphWidget w(make_tree());
    w.setWindowTitle("qtspike");
    /* --grab file.png renders once and saves it, for checking without a window */
    if (argc > 2 && QString(argv[1]) == "--grab") {
        return w.grab().save(argv[2]) ? 0 : 1;
    }
    w.show();
    return app.exec();
}
