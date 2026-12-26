/*
 * Bitmap on a monochrome QImage: the Qt counterpart of IV-X11/xbitmap.c and
 * IV-2_6/xbitmap2_6.c.
 */

#include <InterViews/bitmap.h>
#include <InterViews/font.h>
#include <InterViews/transformer.h>
#include <OS/math.h>

#include <QFile>
#include <QFontMetricsF>
#include <QPainter>
#include <QRegularExpression>
#include <cmath>

#include "qtrasterrep.h"
#include "qtresources.h"

static QImage blank(int w, int h) {
    QImage m(w, h, QImage::Format_Mono);
    m.setColorTable({ qRgb(255, 255, 255), qRgb(0, 0, 0) });
    m.fill(0);
    return m;
}

QImage BitmapRep::colored(QColor on, QColor off) const {
    QImage img(mask_.size(), QImage::Format_ARGB32_Premultiplied);
    QRgb a = qPremultiply(on.rgba()), b = qPremultiply(off.rgba());
    for (int y = 0; y < mask_.height(); ++y) {
        QRgb* line = (QRgb*)img.scanLine(y);
        for (int x = 0; x < mask_.width(); ++x) line[x] = set(x, y) ? a : b;
    }
    return img;
}

/* the hot spot, given from the top left, is the origin; -1,-1 is none */
static void set_bounds(BitmapRep& b, int x0, int y0) {
    int w = b.mask_.width(), h = b.mask_.height();
    if (x0 == -1 && y0 == -1) {
        x0 = 0;
        y0 = h;
    }
    b.left_ = -x0;
    b.right_ = w - x0;
    b.bottom_ = y0 - h;
    b.top_ = y0;
}

Bitmap::Bitmap() { rep_ = nil; }

Bitmap* Bitmap::open(const char* filename) {
    QImage img;
    if (!img.load(QString::fromUtf8(filename), "XBM")) return nil;
    int hot[2] = { -1, -1 };
    QFile f(QString::fromUtf8(filename));
    if (f.open(QIODevice::ReadOnly)) {
        QString text = QString::fromLatin1(f.readAll());
        for (int i = 0; i < 2; ++i) {
            QRegularExpression re(QString("#define\\s+\\S*%1_hot\\s+(-?\\d+)").arg(i == 0 ? "x" : "y"));
            QRegularExpressionMatch m = re.match(text);
            if (m.hasMatch()) hot[i] = m.captured(1).toInt();
        }
    }
    Bitmap* bm = new Bitmap;
    bm->rep_ = new BitmapRep;
    QImage& mask = bm->rep_->mask_;
    mask = blank(img.width(), img.height());
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            mask.setPixel(x, y, qGray(img.pixel(x, y)) < 128);
        }
    }
    set_bounds(*bm->rep_, hot[0], hot[1]);
    return bm;
}

Bitmap::Bitmap(const void* data, unsigned int w, unsigned int h, int x0, int y0) {
    rep_ = new BitmapRep;
    QImage& mask = rep_->mask_;
    mask = blank(w, h);
    const unsigned char* bits = (const unsigned char*)data;
    unsigned int row = (w + 7) / 8;
    for (unsigned int y = 0; bits != nil && y < h; ++y) {
        for (unsigned int x = 0; x < w; ++x) {
            mask.setPixel(x, y, (bits[y * row + x / 8] >> (x % 8)) & 1);
        }
    }
    set_bounds(*rep_, x0, y0);
}

Bitmap::Bitmap(const Font* f, long c, float scale) {
    rep_ = new BitmapRep;
    QFont qf = qt_font(f, 1.0f);
    qf.setStyleStrategy(QFont::NoAntialias);
    QString s(QChar(char32_t((unsigned char)c)));
    QRect ink = QFontMetrics(qf).boundingRect(s);    /* y down from the baseline */
    int w = Math::max(1, ink.width()), h = Math::max(1, ink.height());
    int pw = Math::max(1, int(w * scale)), ph = Math::max(1, int(h * scale));
    QImage gray(pw, ph, QImage::Format_RGB32);
    gray.fill(Qt::white);
    QPainter p(&gray);
    p.scale(scale, scale);
    p.setFont(qf);
    p.drawText(-ink.left(), -ink.top(), s);
    p.end();
    rep_->mask_ = blank(pw, ph);
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < pw; ++x) {
            rep_->mask_.setPixel(x, y, qGray(gray.pixel(x, y)) < 128);
        }
    }
    rep_->left_ = ink.left() * scale;
    rep_->right_ = (ink.left() + w) * scale;
    rep_->top_ = -ink.top() * scale;
    rep_->bottom_ = (-ink.top() - h) * scale;
}

Bitmap::Bitmap(const Bitmap& b) { rep_ = new BitmapRep(*b.rep_); }
Bitmap::~Bitmap() { delete rep_; }

Coord Bitmap::width() const { return rep()->mask_.width(); }
Coord Bitmap::height() const { return rep()->mask_.height(); }
unsigned int Bitmap::pwidth() const { return rep()->mask_.width(); }
unsigned int Bitmap::pheight() const { return rep()->mask_.height(); }

Coord Bitmap::left_bearing() const { return -rep()->left_; }
Coord Bitmap::right_bearing() const { return rep()->right_; }
Coord Bitmap::ascent() const { return rep()->top_; }
Coord Bitmap::descent() const { return -rep()->bottom_; }

void Bitmap::poke(boolean set, int x, int y) {
    QImage& m = rep()->mask_;
    int row = m.height() - 1 - y;
    if (m.valid(x, row)) m.setPixel(x, row, set ? 1 : 0);
}

boolean Bitmap::peek(int x, int y) const {
    return rep()->set(x, rep()->mask_.height() - 1 - y);
}

void Bitmap::flush() const { }

/* 2.6 */

int Bitmap::Left() const { return int(std::lround(left_bearing())); }
int Bitmap::Right() const { return int(std::lround(right_bearing())); }
int Bitmap::Bottom() const { return int(std::lround(descent())); }
int Bitmap::Top() const { return int(std::lround(ascent())); }

/* as X: each new pixel takes the old one its center comes from */
void Bitmap::Transform(const Transformer* t) {
    BitmapRep& b = *rep_;
    Coord x[4], y[4];
    t->transform(b.left_, b.bottom_, x[0], y[0]);
    t->transform(b.left_, b.top_, x[1], y[1]);
    t->transform(b.right_, b.top_, x[2], y[2]);
    t->transform(b.right_, b.bottom_, x[3], y[3]);
    BitmapRep* n = new BitmapRep;
    n->left_ = Math::min(x[0], x[1], x[2], x[3]);
    n->right_ = Math::max(x[0], x[1], x[2], x[3]);
    n->bottom_ = Math::min(y[0], y[1], y[2], y[3]);
    n->top_ = Math::max(y[0], y[1], y[2], y[3]);
    int l = int(std::lround(n->left_)), top = int(std::lround(n->top_));
    int w = Math::max(1, int(std::lround(n->right_)) - l);
    int h = Math::max(1, top - int(std::lround(n->bottom_)));
    n->mask_ = blank(w, h);
    if (t->invertible()) {
        Transformer inverse(*t);
        inverse.invert();
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                float sx, sy;
                inverse.transform(l + col + 0.5f, top - row - 0.5f, sx, sy);
                if (b.set(int(std::floor(sx - b.left_)), int(std::floor(b.top_ - sy)))) {
                    n->mask_.setPixel(col, row, 1);
                }
            }
        }
    }
    delete rep_;
    rep_ = n;
}

void Bitmap::Scale(float sx, float sy) {
    Transformer t;
    t.scale(sx, sy);
    Transform(&t);
}

void Bitmap::Rotate(float angle) {
    Transformer t;
    t.rotate(angle);
    Transform(&t);
}

/* as X's reps, which ignore flips and quarter turns */
void Bitmap::FlipHorizontal() { }
void Bitmap::FlipVertical() { }
void Bitmap::Rotate90() { }
void Bitmap::Rotate180() { }
void Bitmap::Rotate270() { }

void Bitmap::Invert() {
    QImage& m = rep()->mask_;
    for (int y = 0; y < m.height(); ++y) {
        for (int x = 0; x < m.width(); ++x) m.setPixel(x, y, !m.pixelIndex(x, y));
    }
}
