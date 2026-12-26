/*
 * Raster on a QImage: the Qt counterpart of IV-X11/xraster.c.  The image is
 * the only copy of the pixels, so there is nothing to flush.
 */

#include <InterViews/raster.h>

#include "qtrasterrep.h"

Raster::Raster(unsigned long w, unsigned long h) {
    rep_ = new RasterRep;
    rep_->image_ = QImage(int(w), int(h), QImage::Format_RGB32);
    rep_->image_.fill(Qt::black);
    rep_->right_ = Coord(w);
    rep_->top_ = Coord(h);
}

Raster::Raster(const Raster& r) { rep_ = new RasterRep(*r.rep_); }
Raster::Raster(RasterRep* r) { rep_ = r; }
Raster::~Raster() { delete rep_; }
boolean Raster::init_shared_memory() { return false; }

Coord Raster::width() const { return rep()->image_.width(); }
Coord Raster::height() const { return rep()->image_.height(); }
unsigned long Raster::pwidth() const { return rep()->image_.width(); }
unsigned long Raster::pheight() const { return rep()->image_.height(); }

Coord Raster::left_bearing() const { return -rep()->left_; }
Coord Raster::right_bearing() const { return rep()->right_; }
Coord Raster::ascent() const { return rep()->top_; }
Coord Raster::descent() const { return -rep()->bottom_; }

void Raster::peek(
    unsigned long x, unsigned long y,
    ColorIntensity& red, ColorIntensity& green, ColorIntensity& blue,
    float& alpha
) const {
    const QImage& m = rep()->image_;
    int row = m.height() - 1 - int(y);
    QRgb p = m.valid(int(x), row) ? m.pixel(int(x), row) : 0;
    red = qRed(p) / 255.0f;
    green = qGreen(p) / 255.0f;
    blue = qBlue(p) / 255.0f;
    alpha = 1.0;
}

static int level(ColorIntensity i) { return qBound(0, int(i * 255 + 0.5f), 255); }

void Raster::poke(
    unsigned long x, unsigned long y,
    ColorIntensity red, ColorIntensity green, ColorIntensity blue, float
) {
    QImage& m = rep()->image_;
    int row = m.height() - 1 - int(y);
    if (m.valid(int(x), row)) {
        m.setPixel(int(x), row, qRgb(level(red), level(green), level(blue)));
    }
}

void Raster::flush() const { }
void Raster::flushrect(IntCoord, IntCoord, IntCoord, IntCoord) const { }
