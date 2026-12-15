/*
 * Canvas implemented on QPainter: the Qt counterpart of IV-X11/xcanvas.c,
 * selected at link time in place of it.
 */

#include <InterViews/brush.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/font.h>
#include <InterViews/geometry.h>
#include <InterViews/transformer.h>
#include <InterViews/window.h>

#include "qtcanvasrep.h"
#include "qtresources.h"

QPointF CanvasRep::map(float x, float y) const {
    float tx, ty;
    transformers_.back().transform(x, y, tx, ty);
    return QPointF(tx / points_per_pixel_, pheight_ - ty / points_per_pixel_);
}

void CanvasRep::apply_clip() {
    if (painter_ == nullptr) return;
    const Clip& c = clips_.back();
    if (c.on) {
        painter_->setClipPath(c.path);
    } else {
        painter_->setClipping(false);
    }
}

Canvas::Canvas() { rep_ = new CanvasRep; }
Canvas::~Canvas() { delete rep_; }

void CanvasRep::fit_image() {
    qreal dpr = widget_ != nullptr ? widget_->devicePixelRatioF() : 1.0;
    QSize size(int(pwidth_ * dpr + 0.5), int(pheight_ * dpr + 0.5));
    if (image_.size() == size && image_.devicePixelRatio() == dpr) return;
    QImage old = image_;
    image_ = QImage(size, QImage::Format_ARGB32_Premultiplied);
    image_.setDevicePixelRatio(dpr);
    image_.fill(Qt::white);
    if (!old.isNull()) {
        QPainter p(&image_);
        p.drawImage(0, 0, old);
    }
}

Window* Canvas::window() const { return rep_->window_; }

void Canvas::size(Coord width, Coord height) {
    psize(to_pixels(width), to_pixels(height));
}

void Canvas::psize(PixelCoord width, PixelCoord height) {
    rep_->pwidth_ = width;
    rep_->pheight_ = height;
}

Coord Canvas::width() const { return to_coord(rep_->pwidth_); }
Coord Canvas::height() const { return to_coord(rep_->pheight_); }
PixelCoord Canvas::pwidth() const { return rep_->pwidth_; }
PixelCoord Canvas::pheight() const { return rep_->pheight_; }

PixelCoord Canvas::to_pixels(Coord c) const {
    return PixelCoord(c / rep_->points_per_pixel_ + 0.5f);
}
Coord Canvas::to_coord(PixelCoord p) const {
    return Coord(p) * rep_->points_per_pixel_;
}
Coord Canvas::to_pixels_coord(Coord c) const {
    return to_coord(to_pixels(c));
}

void Canvas::new_path() { rep_->path_ = QPainterPath(); }
void Canvas::move_to(Coord x, Coord y) { rep_->path_.moveTo(rep_->map(x, y)); }
void Canvas::line_to(Coord x, Coord y) { rep_->path_.lineTo(rep_->map(x, y)); }

void Canvas::curve_to(
    Coord x, Coord y, Coord x1, Coord y1, Coord x2, Coord y2
) {
    rep_->path_.cubicTo(rep_->map(x1, y1), rep_->map(x2, y2), rep_->map(x, y));
}

void Canvas::close_path() { rep_->path_.closeSubpath(); }

void Canvas::stroke(const Color* c, const Brush* b) {
    if (rep_->painter_ == nullptr) return;
    rep_->painter_->strokePath(rep_->path_, qt_pen(c, b, rep_->points_per_pixel_));
}

void Canvas::line(
    Coord x1, Coord y1, Coord x2, Coord y2, const Color* c, const Brush* b
) {
    new_path();
    move_to(x1, y1);
    line_to(x2, y2);
    stroke(c, b);
}

void Canvas::rect(
    Coord l, Coord b, Coord r, Coord t, const Color* c, const Brush* br
) {
    new_path();
    move_to(l, b);
    line_to(l, t);
    line_to(r, t);
    line_to(r, b);
    close_path();
    stroke(c, br);
}

void Canvas::fill(const Color* c) {
    if (rep_->painter_ == nullptr) return;
    rep_->painter_->fillPath(rep_->path_, qt_color(c));
}

void Canvas::fill_rect(Coord l, Coord b, Coord r, Coord t, const Color* c) {
    new_path();
    move_to(l, b);
    line_to(l, t);
    line_to(r, t);
    line_to(r, b);
    close_path();
    fill(c);
}

void Canvas::character(
    const Font* f, long ch, Coord, const Color* c, Coord x, Coord y
) {
    QPainter* p = rep_->painter_;
    if (p == nullptr || f == nil) return;
    p->setFont(qt_font(f, rep_->points_per_pixel_));
    p->setPen(qt_color(c));
    p->drawText(rep_->map(x, y), QString(QChar(char32_t(ch))));
}

/* rasters and bitmaps are outside the spike's first step */
void Canvas::stencil(const Bitmap*, const Color*, Coord, Coord) { }
void Canvas::image(const Raster*, Coord, Coord) { }

void Canvas::push_transform() {
    rep_->transformers_.push_back(rep_->transformers_.back());
}

void Canvas::transform(const Transformer& t) {
    rep_->transformers_.back().premultiply(t);
}

void Canvas::pop_transform() {
    if (rep_->transformers_.size() > 1) rep_->transformers_.pop_back();
}

void Canvas::transformer(const Transformer& t) {
    rep_->transformers_.back() = t;
}

const Transformer& Canvas::transformer() const {
    return rep_->transformers_.back();
}

void Canvas::push_clipping() {
    rep_->clips_.push_back(rep_->clips_.back());
}

void Canvas::clip() {
    CanvasRep::Clip& c = rep_->clips_.back();
    c.path = c.on ? c.path.intersected(rep_->path_) : rep_->path_;
    c.on = true;
    rep_->apply_clip();
}

void Canvas::clip_rect(Coord l, Coord b, Coord r, Coord t) {
    new_path();
    move_to(l, b);
    line_to(l, t);
    line_to(r, t);
    line_to(r, b);
    close_path();
    clip();
}

void Canvas::pop_clipping() {
    if (rep_->clips_.size() > 1) rep_->clips_.pop_back();
    rep_->apply_clip();
}

/* Qt double-buffers every widget, so there is no front/back choice to make */
void Canvas::front_buffer() { }
void Canvas::back_buffer() { }

/* damage: the spike redraws the whole canvas on any damage */
void Canvas::damage(const Extension&) { damage_all(); }
void Canvas::damage(Coord, Coord, Coord, Coord) { damage_all(); }
boolean Canvas::damaged(const Extension&) const { return true; }
boolean Canvas::damaged(Coord, Coord, Coord, Coord) const { return true; }

void Canvas::damage_area(Extension& ext) {
    ext.set_xy(nil, 0, 0, width(), height());
}

void Canvas::damage_all() {
    if (rep_->buffered_) {
        bool first = !rep_->damaged_;
        rep_->damaged_ = true;
        if (first && rep_->on_damage_) rep_->on_damage_();
    } else if (rep_->widget_ != nullptr) {
        rep_->widget_->update();
    }
}

boolean Canvas::any_damage() const { return rep_->damaged_; }
void Canvas::restrict_damage(const Extension&) { }
void Canvas::restrict_damage(Coord, Coord, Coord, Coord) { }
void Canvas::redraw(Coord, Coord, Coord, Coord) { damage_all(); }
void Canvas::repair() {
    if (rep_->window_ != nullptr && rep_->damaged_) rep_->window_->repair();
}

CanvasLocation Canvas::status() const { return Canvas::mapped; }
unsigned int Canvas::Width() const { return rep_->pwidth_; }
unsigned int Canvas::Height() const { return rep_->pheight_; }
void Canvas::SetBackground(const Color*) { }
