/*
 * Raster on a QImage: the Qt counterpart of IV-X11/xraster.c.  The image is
 * the only copy of the pixels, so flushing only marks them unmodified.
 */

#include <InterViews/raster.h>

#include "qtrasterrep.h"

Raster::Raster(unsigned long w, unsigned long h) {
    rep_ = new RasterRep;
    reset(w, h);
    allocate();
}

Raster::Raster(unsigned long w, unsigned long h, boolean alloc) {
    rep_ = new RasterRep;
    reset(w, h);
    if (alloc) allocate();
}

void Raster::reset(unsigned long w, unsigned long h) {
    *rep_ = RasterRep();
    rep_->pwidth_ = int(w);
    rep_->pheight_ = int(h);
    rep_->right_ = Coord(w);
    rep_->top_ = Coord(h);
}

void Raster::allocate() {
    if (allocated()) return;
    rep_->image_ = QImage(rep_->pwidth_, rep_->pheight_, QImage::Format_RGB32);
    rep_->image_.fill(Qt::black);
}

boolean Raster::allocated() const { return !rep()->image_.isNull(); }
boolean Raster::modified() const { return rep()->modified_; }
void Raster::modified(boolean m) { rep()->modified_ = m; }

Raster::Raster(const Raster& r) {
    r.flush();
    rep_ = new RasterRep(*r.rep_);
    rep_->modified_ = r.allocated();
}

Raster::Raster(RasterRep* r) { rep_ = r; }
Raster::~Raster() { delete rep_; }
boolean Raster::init_shared_memory() { return false; }

Coord Raster::width() const { return rep()->pwidth_; }
Coord Raster::height() const { return rep()->pheight_; }
unsigned long Raster::pwidth() const { return rep()->pwidth_; }
unsigned long Raster::pheight() const { return rep()->pheight_; }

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

void Raster::poke(
    unsigned long x, unsigned long y,
    ColorIntensity red, ColorIntensity green, ColorIntensity blue, float
) {
    poke_pixel(x, y, raster_pixel(red, green, blue));
}

void Raster::poke_pixel(unsigned long x, unsigned long y, unsigned long pixel) {
    QImage& m = rep()->image_;
    int row = m.height() - 1 - int(y);
    if (m.valid(int(x), row)) {
        m.setPixel(int(x), row, QRgb(pixel));
    }
    rep()->modified_ = true;
}

unsigned long Raster::peek_pixel(unsigned long x, unsigned long y) const {
    const QImage& m = rep()->image_;
    int row = m.height() - 1 - int(y);
    return m.valid(int(x), row) ? m.pixel(int(x), row) : 0;
}

void Raster::freeze() { flush(); }
void Raster::flush() const { rep()->modified_ = false; }
void Raster::flushrect(IntCoord, IntCoord, IntCoord, IntCoord) const {
    rep()->modified_ = false;
}
