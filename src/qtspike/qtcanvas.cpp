/*
 * Canvas implemented on QPainter: the Qt counterpart of IV-X11/xcanvas.c,
 * selected at link time in place of it.
 */

#include <InterViews/bitmap.h>
#include <InterViews/brush.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/font.h>
#include <InterViews/geometry.h>
#include <InterViews/raster.h>
#include <InterViews/transformer.h>
#include <InterViews/window.h>

#include "qtcanvasrep.h"
#include "qtrasterrep.h"
#include "qtresources.h"

#include <algorithm>
#include <cmath>

QPointF CanvasRep::map(float x, float y) const {
    float tx, ty;
    transformers_.back().transform(x, y, tx, ty);
    return QPointF(tx / points_per_pixel_, pheight_ - ty / points_per_pixel_);
}

void CanvasRep::apply_clip() {
    if (painter_ == nullptr) return;
    const Clip& c = clips_.back();
    if (repairing_) {
        painter_->setClipRect(damage_rect());
        if (c.on) painter_->setClipPath(c.path, Qt::IntersectClip);
    } else if (c.on) {
        painter_->setClipPath(c.path);
    } else {
        painter_->setClipping(false);
    }
}

QRect CanvasRep::damage_rect() const {
    int l = int(std::lround(damage_l_ / points_per_pixel_));
    int b = int(std::lround(damage_b_ / points_per_pixel_));
    int r = int(std::lround(damage_r_ / points_per_pixel_));
    int t = int(std::lround(damage_t_ / points_per_pixel_));
    return QRect(l, pheight_ - t, r - l, t - b) & QRect(0, 0, pwidth_, pheight_);
}

void CanvasRep::show() {
    if (widget_ != nullptr && !buffering_) widget_->update();
}

void CanvasRep::show(const QRect& r) {
    if (widget_ != nullptr && !buffering_) widget_->update(r);
}

const QImage& CanvasRep::shown() const { return buffering_ ? shown_ : image_; }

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
    rep_->painter_->fillPath(rep_->path_, qt_brush(c));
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
    p->setPen(QPen(qt_brush(c), 1));
    p->drawText(rep_->map(x, y), QString(QChar(char32_t(ch))));
}

/* img with its top left at x, y in the current coordinates */
static void draw_image(CanvasRep& c, const QImage& img, Coord x, Coord y) {
    if (c.painter_ == nullptr) return;
    QPointF o = c.map(x, y), u = c.map(x + 1, y) - o, v = c.map(x, y - 1) - o;
    c.painter_->save();
    c.painter_->setTransform(QTransform(u.x(), u.y(), v.x(), v.y(), o.x(), o.y()), true);
    c.painter_->drawImage(0, 0, img);
    c.painter_->restore();
}

void Canvas::stencil(const Bitmap* mask, const Color* color, Coord x, Coord y) {
    const BitmapRep& b = *mask->rep();
    draw_image(*rep_, b.colored(qt_color(color), Qt::transparent), x + b.left_, y + b.top_);
}

void Canvas::image(const Raster* image, Coord x, Coord y) {
    const RasterRep& r = *image->rep();
    draw_image(*rep_, r.image_, x + r.left_, y + r.top_);
}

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

/* Damage is in untransformed canvas coordinates, one rectangle around all of
 * it, widened to whole pixels.  An unbuffered canvas keeps none: its widget
 * redraws everything in paintEvent(). */
void Canvas::damage(const Extension& e) {
    damage(e.left(), e.bottom(), e.right(), e.top());
}

void Canvas::damage(Coord l, Coord b, Coord r, Coord t) {
    CanvasRep& c = *rep_;
    if (!c.buffered_) {
        if (c.widget_ != nullptr) c.widget_->update();
        return;
    }
    float ppp = c.points_per_pixel_;
    l = std::floor(l / ppp) * ppp;
    b = std::floor(b / ppp) * ppp;
    r = std::ceil(r / ppp) * ppp;
    t = std::ceil(t / ppp) * ppp;
    bool first = !c.damaged_;
    c.damage_l_ = first ? l : std::min(c.damage_l_, l);
    c.damage_b_ = first ? b : std::min(c.damage_b_, b);
    c.damage_r_ = first ? r : std::max(c.damage_r_, r);
    c.damage_t_ = first ? t : std::max(c.damage_t_, t);
    c.damaged_ = true;
    if (first && c.on_damage_) c.on_damage_();
}

boolean Canvas::damaged(const Extension& e) const {
    return damaged(e.left(), e.bottom(), e.right(), e.top());
}

boolean Canvas::damaged(Coord l, Coord b, Coord r, Coord t) const {
    CanvasRep& c = *rep_;
    return !c.buffered_ || (
        c.damaged_ && l < c.damage_r_ && r > c.damage_l_ &&
        b < c.damage_t_ && t > c.damage_b_
    );
}

void Canvas::damage_area(Extension& ext) {
    CanvasRep& c = *rep_;
    if (c.buffered_) {
        ext.set_xy(nil, c.damage_l_, c.damage_b_, c.damage_r_, c.damage_t_);
    } else {
        ext.set_xy(nil, 0, 0, width(), height());
    }
}

void Canvas::damage_all() { damage(0, 0, width(), height()); }

boolean Canvas::any_damage() const { return rep_->damaged_; }

void Canvas::restrict_damage(const Extension& e) {
    restrict_damage(e.left(), e.bottom(), e.right(), e.top());
}

void Canvas::restrict_damage(Coord l, Coord b, Coord r, Coord t) {
    if (!rep_->buffered_) return;
    rep_->damaged_ = false;
    damage(l, b, r, t);
    if (rep_->repairing_) rep_->apply_clip();
}

/* the image already holds undamaged pixels, so showing them is enough */
void Canvas::redraw(Coord l, Coord b, Coord r, Coord t) {
    if (rep_->buffered_ && !rep_->damaged_) {
        present(to_pixels(l), to_pixels(b), to_pixels(r) - 1, to_pixels(t) - 1);
    } else {
        damage(l, b, r, t);
    }
}

void Canvas::repair() {
    if (rep_->window_ != nullptr && rep_->damaged_) rep_->window_->repair();
}

/* Drawing always goes to image_.  While buffering, the widget copies shown_
 * instead, so a repaint Qt delivers in between shows nothing unfinished. */
void Canvas::double_buffer() { rep_->fit_image(); }

void Canvas::start_buffering() {
    if (rep_->buffering_) return;
    rep_->shown_ = rep_->image_;
    rep_->buffering_ = true;
}

void Canvas::finish_buffering() {
    rep_->buffering_ = false;
    rep_->shown_ = QImage();
}

void Canvas::present() {
    if (rep_->buffering_) rep_->shown_ = rep_->image_;
    if (rep_->widget_ != nullptr) rep_->widget_->update();
}

void Canvas::present(PixelCoord l, PixelCoord b, PixelCoord r, PixelCoord t) {
    CanvasRep& c = *rep_;
    if (r < l || t < b) return;
    QRect area(l, c.pheight_ - t - 1, r - l + 1, t - b + 1);
    if (c.buffering_) {
        if (c.shown_.size() != c.image_.size()) {   /* resized since */
            present();
            return;
        }
        QPainter p(&c.shown_);
        p.setClipRect(area);
        p.drawImage(0, 0, c.image_);
    }
    if (c.widget_ != nullptr) c.widget_->update(area);
}

boolean Canvas::start_repair() {
    CanvasRep& c = *rep_;
    if (!c.damaged_) return false;
    c.fit_image();
    if (!c.repair_.isActive()) c.repair_.begin(&c.image_);
    c.repair_.setRenderHint(QPainter::Antialiasing);
    c.painter_ = &c.repair_;
    c.repairing_ = true;
    c.apply_clip();
    return true;
}

void Canvas::finish_repair() {
    CanvasRep& c = *rep_;
    if (!c.repairing_) return;
    c.painter_ = nullptr;
    c.repair_.end();
    c.repairing_ = false;
    c.damaged_ = false;
    c.show(c.damage_rect());
}

CanvasLocation Canvas::status() const { return Canvas::mapped; }
unsigned int Canvas::Width() const { return rep_->pwidth_; }
unsigned int Canvas::Height() const { return rep_->pheight_; }
void Canvas::SetBackground(const Color*) { }
