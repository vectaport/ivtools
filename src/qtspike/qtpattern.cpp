/*
 * Pattern as a stipple bitmap: the Qt counterpart of IV-2_6/xpattern.c.
 * The bits keep X's bitmap layout -- rows padded to a byte, least
 * significant bit leftmost -- so every constructor builds the same image.
 */

#include <InterViews/pattern.h>

#include "qtpatternrep.h"

static bool is_solid(const unsigned char* pat, unsigned int width, unsigned int height) {
    unsigned int row = (width + 7) / 8;
    for (unsigned int y = 0; y < height; ++y) {
        for (unsigned int x = 0; x < width; ++x) {
            if ((pat[y * row + x / 8] & (1 << (x % 8))) == 0) return false;
        }
    }
    return true;
}

Pattern::Pattern() { init(nil, 0, 0); }

Pattern::Pattern(const char* pattern, unsigned int w, unsigned int h) { init(pattern, w, h); }

Pattern::Pattern(int pattern) {
    char p[4];
    p[0] = (pattern & 0xf000) >> 12;
    p[1] = (pattern & 0x0f00) >> 8;
    p[2] = (pattern & 0x00f0) >> 4;
    p[3] = (pattern & 0x000f);
    init(p, 4, 4);
}

Pattern::Pattern(const int* pattern) {
    char p[32];
    char* pp = p;
    for (int i = 0; i < 16; i++) {
        int scanline = pattern[i];
        *pp++ = (scanline & 0xff00) >> 8;
        *pp++ = scanline & 0x00ff;
    }
    init(p, 16, 16);
}

void Pattern::init(const char* pattern, unsigned int width, unsigned int height) {
    rep_ = new PatternRep;
    const unsigned char* bits = (const unsigned char*)pattern;
    if (bits == nil || is_solid(bits, width, height)) return;
    QImage& m = rep_->mask_;
    m = QImage(width, height, QImage::Format_Mono);
    unsigned int row = (width + 7) / 8;
    for (unsigned int y = 0; y < height; ++y) {
        for (unsigned int x = 0; x < width; ++x) {
            m.setPixel(x, y, (bits[y * row + x / 8] >> (x % 8)) & 1);
        }
    }
}

Pattern::~Pattern() { delete rep_; }

QImage PatternRep::stipple(QColor fg, QColor bg, bool opaque) const {
    QImage img(mask_.size(), QImage::Format_ARGB32);
    QRgb on = fg.rgba();
    QRgb off = opaque ? bg.rgba() : 0;
    for (int y = 0; y < mask_.height(); ++y) {
        for (int x = 0; x < mask_.width(); ++x) {
            img.setPixel(x, y, mask_.pixelIndex(x, y) ? on : off);
        }
    }
    return img;
}
