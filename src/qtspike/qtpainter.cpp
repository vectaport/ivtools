/*
 * The InterViews 2.6 Painter on a buffered Canvas: the Qt counterpart of
 * IV-2_6/xpainter.c.  It keeps X's pixel rules -- integer coordinates,
 * bottom-left origin flipped per canvas, no antialiasing, opaque stipples --
 * so 2.6 code that relies on them (erasing by redrawing in the background
 * color, xor rubberbands) gets the same pixels.
 */

#include <InterViews/bitmap.h>
#include <InterViews/brush.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/font.h>
#include <InterViews/pattern.h>
#include <InterViews/raster.h>
#include <InterViews/transformer.h>
#include <IV-2_6/InterViews/painter.h>
#include <OS/math.h>

#include <QPainter>
#include <QPolygon>
#include <vector>

#include "qtcanvasrep.h"
#include "qtpatternrep.h"
#include "qtrasterrep.h"
#include "qtresources.h"

class PainterRep {
public:
    bool fillbg = true;
    bool overwrite = false;
    bool x_or = false;
    bool clipped = false;
    QRect clip;
};

/* A QPainter on the canvas's pixels for one drawing call: the active one
 * during a repair, confined to the damage and shown by finish_repair(), else
 * a fresh one on the back buffer, shown at once or, while buffering, when it
 * is presented. */
class Surface {
public:
    Surface(Canvas* c, const PainterRep* r) : rep_(c != nil ? c->rep() : nullptr) {
        if (rep_ == nullptr || !rep_->buffered_ || rep_->image_.isNull()) return;
        if (rep_->painter_ != nullptr) {
            p_ = rep_->painter_;
            p_->save();
            p_->resetTransform();
        } else {
            own_.begin(&rep_->image_);
            p_ = &own_;
        }
        p_->setRenderHint(QPainter::Antialiasing, false);
        if (rep_->repairing_) {
            p_->setClipRect(rep_->damage_rect());
            if (r->clipped) p_->setClipRect(r->clip, Qt::IntersectClip);
        } else if (r->clipped) {
            p_->setClipRect(r->clip);
        }
        if (r->x_or) p_->setCompositionMode(QPainter::RasterOp_SourceXorDestination);
    }
    ~Surface() {
        if (p_ == nullptr) return;
        if (p_ == &own_) {
            own_.end();
            rep_->show();
        } else {
            p_->restore();
        }
    }
    QPainter* operator->() { return p_; }
    bool ok() const { return p_ != nullptr; }
private:
    CanvasRep* rep_;
    QPainter own_;
    QPainter* p_ = nullptr;
};

/* the xor pixel: what turns the background into the foreground and back */
static QColor xor_color(const Color* fg, const Color* bg) {
    QRgb f = qt_color(fg).rgb(), b = qt_color(bg).rgb();
    return QColor::fromRgb((f ^ b) | 0xff000000);
}

Painter::Painter() {
    rep = new PainterRep;
    Init();
}

Painter::Painter(Painter* copy) {
    rep = new PainterRep;
    rep->fillbg = copy->rep->fillbg;
    rep->overwrite = copy->rep->overwrite;
    Copy(copy);
    rep->x_or = copy->rep->x_or;
}

Painter::~Painter() {
    Resource::unref(matrix);
    Resource::unref(font);
    Resource::unref(br);
    Resource::unref(foreground);
    Resource::unref(background);
    Resource::unref(pattern);
    delete rep;
}

void Painter::FillBg(boolean b) { rep->fillbg = b; }
boolean Painter::BgFilled() const { return rep->fillbg; }

void Painter::SetColors(const Color* f, const Color* b) {
    if (foreground != f) Resource::ref(f);
    if (background != b) Resource::ref(b);
    if (f != nil && foreground != f) {
        Resource::unref(foreground);
        foreground = f;
    }
    if (b != nil && background != b) {
        Resource::unref(background);
        background = b;
    }
}

void Painter::SetPattern(const Pattern* pat) {
    if (pattern != pat) {
        Resource::ref(pat);
        Resource::unref(pattern);
        pattern = pat;
    }
}

void Painter::SetBrush(const Brush* b) {
    if (br != b) {
        Resource::ref(b);
        Resource::unref(br);
        br = b;
    }
}

void Painter::SetFont(const Font* f) {
    if (font != f) {
        Resource::ref(f);
        Resource::unref(font);
        font = f;
    }
}

void Painter::Clip(Canvas* c, IntCoord left, IntCoord bottom, IntCoord right, IntCoord top) {
    int x, y, w, h;
    if (left > right) { x = right; w = left - right + 1; } else { x = left; w = right - left + 1; }
    if (bottom > top) { y = bottom; h = bottom - top + 1; } else { y = top; h = top - bottom + 1; }
    int ry = c->pheight() - 1 - y;
    if (x == 0 && ry == 0 && w == int(c->pwidth()) && h == int(c->pheight())) {
        NoClip();
    } else {
        rep->clipped = true;
        rep->clip = QRect(x, ry, w, h);
    }
}

void Painter::NoClip() { rep->clipped = false; }
void Painter::SetOverwrite(boolean children) { rep->overwrite = children; }
void Painter::SetPlaneMask(int) { }

void Painter::Map(Canvas* c, IntCoord x, IntCoord y, IntCoord& mx, IntCoord& my) {
    if (matrix == nil) {
        mx = x; my = y;
    } else {
        matrix->Transform(x, y, mx, my);
    }
    mx += xoff;
    my = c->pheight() - 1 - (my + yoff);
}

void Painter::MapList(Canvas* c, IntCoord x[], IntCoord y[], int n, IntCoord mx[], IntCoord my[]) {
    for (int i = 0; i < n; ++i) Map(c, x[i], y[i], mx[i], my[i]);
}

void Painter::MapList(Canvas* c, float x[], float y[], int n, IntCoord mx[], IntCoord my[]) {
    for (int i = 0; i < n; ++i) {
        float tx = x[i], ty = y[i];
        if (matrix != nil) matrix->Transform(x[i], y[i], tx, ty);
        mx[i] = Math::round(tx + xoff);
        my[i] = Math::round(c->pheight() - 1 - (ty + yoff));
    }
}

void Painter::Begin_xor() { rep->x_or = true; }
void Painter::End_xor() { rep->x_or = false; }

/* the pen X's dash GC draws with: width 0 is X's thin line */
static QPen dash_pen(const Brush* br, QColor c) {
    QPen pen(c);
    pen.setCapStyle(Qt::FlatCap);
    pen.setJoinStyle(Qt::MiterJoin);
    int w = br != nil ? int(br->Width()) : 0;
    pen.setWidth(w);
    if (br != nil && br->dash_count() > 0) {
        QList<qreal> dashes;
        for (int i = 0; i < br->dash_count(); ++i) {
            dashes << qreal(br->dash_list(i)) / (w > 0 ? w : 1);
        }
        pen.setDashPattern(dashes);
    }
    return pen;
}

/* the brush X's fill GC fills with: solid, or the pattern's stipple */
static QBrush fill_brush(const Pattern* pat, const Color* fg, const Color* bg, const PainterRep* r) {
    if (r->x_or) return QBrush(xor_color(fg, bg));
    if (pat == nil || pat->rep()->solid()) return QBrush(qt_color(fg));
    return QBrush(pat->rep()->stipple(qt_color(fg), qt_color(bg), r->fillbg));
}

/* whether t does more than translate something x by y pixels */
static bool transforms(const Transformer* t, int x, int y) {
    if (t == nil) return false;
    float a00, a01, a10, a11, a20, a21;
    t->matrix(a00, a01, a10, a11, a20, a21);
    return int((a00 - 1) * x) != 0 || int(a01 * y) != 0 ||
        int(a10 * x) != 0 || int((a11 - 1) * y) != 0;
}

/* The transform taking pixels right of and below (x, y) to device pixels,
 * for a canvas of height h. */
static QTransform device(const Transformer* t, float x, float y, int xoff, int yoff, int h) {
    float a00 = 1, a01 = 0, a10 = 0, a11 = 1, a20 = 0, a21 = 0;
    if (t != nil) t->matrix(a00, a01, a10, a11, a20, a21);
    float ox = x * a00 + y * a10 + a20 + xoff;
    float oy = x * a01 + y * a11 + a21 + yoff;
    return QTransform(a00, -a01, -a10, a11, ox, h - oy);
}

void Painter::Text(Canvas* c, const char* s, int len, IntCoord x, IntCoord y) {
    if (c == nil || s == nil || len == 0 || font == nil) return;
    Surface p(c, rep);
    if (!p.ok()) return;
    const Color* fg = foreground;
    const Color* bg = background;
    if (style & Reversed) { const Color* t = fg; fg = bg; bg = t; }
    IntCoord ybase = y + font->Baseline() + 1;
    IntCoord x0, y0;
    Map(c, x, ybase - 1, x0, y0);
    QFont qf = qt_font(font, 1.0f);
    QFontMetrics m(qf);
    QString str = QString::fromLatin1(s, len);
    if (transforms(matrix, font->Width(s, len), font->Height())) {
        p->setTransform(device(matrix, x, ybase, xoff, yoff, c->pheight()));
        x0 = y0 = 0;
    }
    if (rep->fillbg) {
        p->fillRect(QRect(x0, y0 - m.ascent(), m.horizontalAdvance(str), m.height()), qt_color(bg));
    }
    p->setFont(qf);
    p->setPen(rep->x_or ? xor_color(fg, bg) : qt_color(fg));
    p->drawText(x0, y0, str);
    if (style & Boldface) p->drawText(x0 - 1, y0, str);
    if (style & Underlined) p->drawLine(x0, y0 - 1, x0 + font->Width(s, len) - 1, y0 - 1);
}

/* No mask paints the background where bitmap is clear; bitmap as its own mask
 * leaves that alone; any other mask confines both colors. */
void Painter::Stencil(Canvas* c, IntCoord x, IntCoord y, Bitmap* bitmap, Bitmap* mask) {
    if (c == nil || bitmap == nil) return;
    rep->x_or = false;
    Surface p(c, rep);
    if (!p.ok()) return;
    const BitmapRep& b = *bitmap->rep();
    QColor fg = qt_color(foreground), bg = qt_color(background);
    QImage img = b.colored(fg, mask == bitmap ? QColor(Qt::transparent) : bg);
    float left = x + b.left_, top = y + b.top_;
    if (mask != nil && mask != bitmap) {
        const BitmapRep& m = *mask->rep();
        int dx = Math::round(m.left_ - b.left_), dy = Math::round(b.top_ - m.top_);
        QImage masked(m.mask_.size(), QImage::Format_ARGB32_Premultiplied);
        for (int v = 0; v < masked.height(); ++v) {
            for (int u = 0; u < masked.width(); ++u) {
                masked.setPixelColor(
                    u, v, !m.set(u, v) ? QColor(Qt::transparent) : b.set(u + dx, v + dy) ? fg : bg
                );
            }
        }
        img = masked;
        left = x + m.left_;
        top = y + m.top_;
    }
    p->setTransform(device(matrix, left, top, xoff, yoff, c->pheight()));
    p->drawImage(0, 0, img);
}

/* as X's, one row above where the raster's bottom left would put it */
void Painter::RasterRect(Canvas* c, IntCoord x, IntCoord y, Raster* r) {
    if (c == nil || r == nil) return;
    Surface p(c, rep);
    if (!p.ok()) return;
    const QImage& img = r->rep()->image_;
    p->setTransform(device(matrix, x, y + img.height(), xoff, yoff, c->pheight() - 1));
    p->drawImage(0, 0, img);
}

void Painter::Point(Canvas* c, IntCoord x, IntCoord y) {
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord mx, my;
    Map(c, x, y, mx, my);
    p->setPen(QPen(fill_brush(nil, foreground, background, rep).color(), 0));
    p->drawPoint(mx, my);
}

void Painter::MultiPoint(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (n == 0) return;
    Surface p(c, rep);
    if (!p.ok()) return;
    QPolygon v(n);
    for (int i = 0; i < n; ++i) {
        IntCoord mx, my;
        Map(c, x[i], y[i], mx, my);
        v.setPoint(i, mx, my);
    }
    p->setPen(QPen(fill_brush(nil, foreground, background, rep).color(), 0));
    p->drawPoints(v);
}

static QColor line_color(const Color* fg, const Color* bg, const PainterRep* r) {
    return r->x_or ? xor_color(fg, bg) : qt_color(fg);
}

void Painter::Line(Canvas* c, IntCoord x1, IntCoord y1, IntCoord x2, IntCoord y2) {
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord mx1, my1, mx2, my2;
    Map(c, x1, y1, mx1, my1);
    Map(c, x2, y2, mx2, my2);
    p->setPen(dash_pen(br, line_color(foreground, background, rep)));
    p->drawLine(mx1, my1, mx2, my2);
}

void Painter::Rect(Canvas* c, IntCoord x1, IntCoord y1, IntCoord x2, IntCoord y2) {
    if (matrix != nil && matrix->Rotated() && !matrix->Rotated90()) {
        IntCoord x[4] = { x1, x2, x2, x1 }, y[4] = { y1, y1, y2, y2 };
        Polygon(c, x, y, 4);
        return;
    }
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord left, bottom, right, top;
    Map(c, x1, y1, left, bottom);
    Map(c, x2, y2, right, top);
    if (left > right) { IntCoord t = left; left = right; right = t; }
    if (top > bottom) { IntCoord t = bottom; bottom = top; top = t; }
    p->setPen(dash_pen(br, line_color(foreground, background, rep)));
    p->setBrush(Qt::NoBrush);
    p->drawRect(left, top, right - left, bottom - top);
}

/* the pixels X's XFillRectangle covers: both corners inclusive */
static void fill_rect(Surface& p, int left, int top, int right, int bottom, const QBrush& b) {
    p->fillRect(QRect(QPoint(left, top), QPoint(right, bottom)), b);
}

void Painter::FillRect(Canvas* c, IntCoord x1, IntCoord y1, IntCoord x2, IntCoord y2) {
    if (matrix != nil && matrix->Rotated() && !matrix->Rotated90()) {
        IntCoord x[4] = { x1, x2, x2, x1 }, y[4] = { y1, y1, y2, y2 };
        FillPolygon(c, x, y, 4);
        return;
    }
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord left, bottom, right, top;
    Map(c, x1, y1, left, bottom);
    Map(c, x2, y2, right, top);
    if (left > right) { IntCoord t = left; left = right; right = t; }
    if (top > bottom) { IntCoord t = bottom; bottom = top; top = t; }
    fill_rect(p, left, top, right, bottom, fill_brush(pattern, foreground, background, rep));
}

void Painter::ClearRect(Canvas* c, IntCoord x1, IntCoord y1, IntCoord x2, IntCoord y2) {
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord left, bottom, right, top;
    Map(c, x1, y1, left, bottom);
    Map(c, x2, y2, right, top);
    if (left > right) { IntCoord t = left; left = right; right = t; }
    if (top > bottom) { IntCoord t = bottom; bottom = top; top = t; }
    fill_rect(p, left, top, right, bottom, QBrush(qt_color(background)));
}

void Painter::Circle(Canvas* c, IntCoord x, IntCoord y, int r) {
    if (r == 0) return;
    if (matrix != nil && (matrix->Stretched() || matrix->Rotated())) {
        Ellipse(c, x, y, r, r);
        return;
    }
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord left, top, right, bottom;
    Map(c, x - r, y + r, left, top);
    Map(c, x + r, y - r, right, bottom);
    if (left > right) { IntCoord t = left; left = right; right = t; }
    if (top > bottom) { IntCoord t = bottom; bottom = top; top = t; }
    p->setPen(dash_pen(br, line_color(foreground, background, rep)));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(left, top, right - left, bottom - top);
}

void Painter::FillCircle(Canvas* c, IntCoord x, IntCoord y, int r) {
    if (r == 0) return;
    if (matrix != nil && (matrix->Stretched() || matrix->Rotated())) {
        FillEllipse(c, x, y, r, r);
        return;
    }
    Surface p(c, rep);
    if (!p.ok()) return;
    IntCoord left, top, right, bottom;
    Map(c, x - r, y + r, left, top);
    Map(c, x + r, y - r, right, bottom);
    if (left > right) { IntCoord t = left; left = right; right = t; }
    if (top > bottom) { IntCoord t = bottom; bottom = top; top = t; }
    p->setPen(Qt::NoPen);
    p->setBrush(fill_brush(pattern, foreground, background, rep));
    p->drawEllipse(left, top, right - left, bottom - top);
}

static QPolygon polygon(int n, IntCoord x[], IntCoord y[]) {
    QPolygon v(n);
    for (int i = 0; i < n; ++i) v.setPoint(i, x[i], y[i]);
    return v;
}

void Painter::MultiLine(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (c == nil || n == 0) return;
    std::vector<IntCoord> mx(n), my(n);
    MapList(c, x, y, n, mx.data(), my.data());
    MultiLineNoMap(c, mx.data(), my.data(), n);
}

void Painter::MultiLineNoMap(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (n == 0) return;
    Surface p(c, rep);
    if (!p.ok()) return;
    p->setPen(dash_pen(br, line_color(foreground, background, rep)));
    p->drawPolyline(polygon(n, x, y));
}

void Painter::Polygon(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (c == nil || n == 0) return;
    std::vector<IntCoord> mx(n + 1), my(n + 1);
    MapList(c, x, y, n, mx.data(), my.data());
    int m = n;
    if (x[n - 1] != x[0] || y[n - 1] != y[0]) {
        mx[n] = mx[0];
        my[n] = my[0];
        ++m;
    }
    MultiLineNoMap(c, mx.data(), my.data(), m);
}

void Painter::FillPolygonNoMap(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (n == 0) return;
    Surface p(c, rep);
    if (!p.ok()) return;
    p->setPen(Qt::NoPen);
    p->setBrush(fill_brush(pattern, foreground, background, rep));
    /* half a pixel right brings Qt's aliased fill onto the pixels X fills */
    p->drawPolygon(QPolygonF(polygon(n, x, y)).translated(0.5, 0));
}

void Painter::FillPolygon(Canvas* c, IntCoord x[], IntCoord y[], int n) {
    if (c == nil || n == 0) return;
    std::vector<IntCoord> mx(n), my(n);
    MapList(c, x, y, n, mx.data(), my.data());
    FillPolygonNoMap(c, mx.data(), my.data(), n);
}

/* a copy between buffered canvases, in the shape the matrix gives the
 * source rectangle */
void Painter::Copy(
    Canvas* src, IntCoord x1, IntCoord y1, IntCoord x2, IntCoord y2,
    Canvas* dst, IntCoord x0, IntCoord y0
) {
    if (src == nil || dst == nil || src->rep()->image_.isNull()) return;
    IntCoord cx[4] = { x1, x1, x2, x2 }, cy[4] = { y1, y2, y2, y1 };
    IntCoord dx1 = x0, dy1 = y0;
    if (matrix != nil) {
        for (int i = 0; i < 4; ++i) matrix->Transform(cx[i], cy[i], cx[i], cy[i]);
        matrix->Transform(x0, y0, dx1, dy1);
    }
    int sx1 = cx[0], sy1 = cy[0];
    int minx = Math::min(cx[0], cx[1], cx[2], cx[3]), maxx = Math::max(cx[0], cx[1], cx[2], cx[3]);
    int miny = Math::min(cy[0], cy[1], cy[2], cy[3]), maxy = Math::max(cy[0], cy[1], cy[2], cy[3]);
    bool upright = (cx[0] == cx[1] || cy[0] == cy[1]) && (cx[0] == cx[3] || cy[0] == cy[3]);
    int w = maxx - minx + 1, h = maxy - miny + 1;
    int sx = minx + xoff;
    int sy = src->pheight() - 1 - (maxy + yoff);
    int dx = dx1 - (sx1 - minx) + xoff;
    int dy = dst->pheight() - 1 - (dy1 - (sy1 - maxy) + yoff);
    QImage from = src->rep()->image_.copy(QRect(
        QPoint(int(sx * src->rep()->image_.devicePixelRatio()), int(sy * src->rep()->image_.devicePixelRatio())),
        QSize(int(w * src->rep()->image_.devicePixelRatio()), int(h * src->rep()->image_.devicePixelRatio()))
    ));
    from.setDevicePixelRatio(src->rep()->image_.devicePixelRatio());
    Surface p(dst, rep);
    if (!p.ok()) return;
    if (!upright) {
        QPolygon shape;
        for (int i = 0; i < 4; ++i) shape << QPoint(dx + cx[i] - minx, dy + maxy - cy[i]);
        p->setClipRegion(QRegion(shape), Qt::IntersectClip);
    }
    p->drawImage(dx, dy, from);
}

/* QRegion fills a polygon by X's region code, so both backends clip a raster
 * to the same pixels */
static QRegion polygon_region(Canvas* c, const PainterRep* r, IntCoord x[], IntCoord y[], int n) {
    QRect clip = r->clipped ? r->clip : QRect(0, 0, c->pwidth(), c->pheight());
    return QRegion(polygon(n, x, y), Qt::OddEvenFill).intersected(clip);
}

void Painter::RasterBounds(
    Canvas* c, IntCoord x[], IntCoord y[], int n,
    IntCoord& left, IntCoord& top, IntCoord& width, IntCoord& height
) {
    QRect box = polygon_region(c, rep, x, y, n).boundingRect();
    left = box.x();
    top = box.y();
    width = box.width();
    height = box.height();
}

void Painter::RasterCopy(
    Canvas* c, const Raster* r, IntCoord left, IntCoord top, float alpha,
    IntCoord x[], IntCoord y[], int n,
    IntCoord clipx[], IntCoord clipy[], int clipn
) {
    if (c == nil || r == nil) return;
    QRegion area = polygon_region(c, rep, x, y, n);
    if (clipn > 0) area &= polygon_region(c, rep, clipx, clipy, clipn);
    Surface p(c, rep);
    if (!p.ok() || area.isEmpty()) return;
    p->setClipRegion(area, Qt::IntersectClip);
    p->setOpacity(alpha);
    p->drawImage(left, top, r->rep()->image_);
}
