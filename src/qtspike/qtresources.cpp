/*
 * Color, Brush and Font for the Qt spike: the counterparts of
 * IV-X11/xcolor.c, xbrush.c and xfont.c, holding only what a Qt backend
 * needs and no per-display reps.
 */

/* before InterViews, which defines Style and Font as macros */
#include <QFont>
#include <QFontInfo>
#include <QFontMetricsF>

#include <InterViews/brush.h>
#include <InterViews/color.h>
#include <InterViews/font.h>
#include <InterViews/pattern.h>
#include <InterViews/psfont.h>
#include <OS/string.h>

#include <cstring>
#include <QString>
#include <QStringList>
#include <string>
#include <vector>

#include "qtpatternrep.h"
#include "qtresources.h"

/* Color */

class ColorImpl {
public:
    ColorIntensity red, green, blue;
    float alpha;
    ColorOp op;
    const Pattern* pattern = nil;
};

Color::Color(
    ColorIntensity r, ColorIntensity g, ColorIntensity b, float alpha, ColorOp op
) {
    impl_ = new ColorImpl{r, g, b, alpha, op};
}

Color::Color(const Color& c, float alpha, ColorOp op) {
    impl_ = new ColorImpl{c.impl_->red, c.impl_->green, c.impl_->blue, alpha, op};
}

Color::Color(int ir, int ig, int ib) {
    impl_ = new ColorImpl{
        float(ir) / float(0xffff), float(ig) / float(0xffff),
        float(ib) / float(0xffff), 1.0f, Color::Copy
    };
}

Color::Color(const Color& c, const Pattern& p) {
    impl_ = new ColorImpl{
        c.impl_->red, c.impl_->green, c.impl_->blue, 1.0f, Color::Copy, &p
    };
    Resource::ref(&p);
}

Color::~Color() {
    Resource::unref(impl_->pattern);
    delete impl_;
}

const Pattern* Color::pattern() const { return impl_->pattern; }

static QString to_qstring(const String& s) {
    return QString::fromUtf8(s.string(), s.length());
}

boolean Color::find(
    const Display*, const char* name,
    ColorIntensity& r, ColorIntensity& g, ColorIntensity& b
) {
    QColor q = QColor::fromString(QString::fromUtf8(name));
    if (!q.isValid()) return false;
    r = q.redF();
    g = q.greenF();
    b = q.blueF();
    return true;
}

boolean Color::find(
    const Display* d, const String& name,
    ColorIntensity& r, ColorIntensity& g, ColorIntensity& b
) {
    return find(d, to_qstring(name).toUtf8().constData(), r, g, b);
}

const Color* Color::lookup(Display* d, const char* name) {
    ColorIntensity r, g, b;
    return find(d, name, r, g, b) ? new Color(r, g, b) : nil;
}

const Color* Color::lookup(Display* d, const String& name) {
    return lookup(d, to_qstring(name).toUtf8().constData());
}

boolean Color::distinguished(Display*, const Color* c) const {
    return distinguished(c);
}

boolean Color::distinguished(const Color* c) const {
    const ColorImpl& a = *impl_;
    const ColorImpl& b = *c->impl_;
    return a.red != b.red || a.green != b.green || a.blue != b.blue
        || a.alpha != b.alpha;
}

void Color::intensities(
    Display*, ColorIntensity& r, ColorIntensity& g, ColorIntensity& b
) const {
    intensities(r, g, b);
}

void Color::intensities(
    ColorIntensity& r, ColorIntensity& g, ColorIntensity& b
) const {
    r = impl_->red;
    g = impl_->green;
    b = impl_->blue;
}

float Color::alpha() const { return impl_->alpha; }
ColorOp Color::op() const { return impl_->op; }

const Color* Color::brightness(float adjust) const {
    ColorIntensity r, g, b;
    intensities(r, g, b);
    if (adjust >= 0) {
        r += (1 - r) * adjust;
        g += (1 - g) * adjust;
        b += (1 - b) * adjust;
    } else {
        float f = adjust + 1.0f;
        r *= f;
        g *= f;
        b *= f;
    }
    return new Color(r, g, b);
}

ColorRep* Color::rep(WindowVisual*) const { return nil; }

void Color::Intensities(int& ir, int& ig, int& ib) const {
    ir = int(float(0xffff) * impl_->red + 0.5f);
    ig = int(float(0xffff) * impl_->green + 0.5f);
    ib = int(float(0xffff) * impl_->blue + 0.5f);
}

int Color::PixelValue() const {
    int r, g, b;
    Intensities(r, g, b);
    return ((r >> 8) << 16) | ((g >> 8) << 8) | (b >> 8);
}

QColor qt_color(const Color* c) {
    if (c == nil) return QColor(Qt::black);
    ColorIntensity r, g, b;
    c->intensities(r, g, b);
    return QColor::fromRgbF(r, g, b, c->alpha());
}

QBrush qt_brush(const Color* c) {
    QColor q = qt_color(c);
    const Pattern* p = c != nil ? c->pattern() : nil;
    if (p == nil || p->rep()->solid()) return QBrush(q);
    return QBrush(p->rep()->stipple(q, QColor(), false));
}

/* Brush */

class BrushImpl {
public:
    Coord width;
    std::vector<int> dashes;
};

Brush::Brush(Coord w) { init(nil, 0, w); }

Brush::Brush(int pat, Coord w) {
    int dash[16];
    int count;
    calc_dashes(pat, dash, count);
    init(dash, count, w);
}

Brush::Brush(const int* pattern, int count, Coord w) { init(pattern, count, w); }

Brush::~Brush() { delete impl_; }

void Brush::calc_dashes(int pat, int* dash, int& count) {
    unsigned int p = pat & 0xffff;

    if (p == 0 || p == 0xffff) {
        count = 0;
    } else {
        const unsigned int MSB = 1 << 15;
        while ((p & MSB) == 0) {
            p <<= 1;
        }

        if (p == 0x5555 || p == 0xaaaa) {
            dash[0] = 1;
            dash[1] = 3;
            count = 2;
        } else if (p == 0xcccc) {
            dash[0] = 2;
            dash[1] = 2;
            count = 2;
        } else if (p == 0xeeee) {
            dash[0] = 3;
            dash[1] = 1;
            count = 2;
        } else {
            unsigned int m = MSB;
            int index = 0;
            while (m != 0) {
                int length = 0;
                while (m != 0 && (p & m) != 0) {
                    ++length;
                    m >>= 1;
                }
                dash[index++] = length;

                length = 0;
                while (m != 0 && (p & m) == 0) {
                    ++length;
                    m >>= 1;
                }
                if (length > 0) {
                    dash[index++] = length;
                }
            }
            count = index;
        }
    }
}

void Brush::init(const int* pattern, int count, Coord w) {
    impl_ = new BrushImpl;
    impl_->width = w;
    for (int i = 0; i < count; ++i) {
        impl_->dashes.push_back(pattern[i]);
    }
}

Coord Brush::width() const { return impl_->width; }
int Brush::dash_count() const { return int(impl_->dashes.size()); }
int Brush::dash_list(int index) const { return impl_->dashes[index]; }
boolean Brush::dashed() { return !impl_->dashes.empty(); }
BrushRep* Brush::rep(Display*) const { return nil; }
unsigned int Brush::Width() const { return (unsigned int)(impl_->width + 0.5f); }

QPen qt_pen(const Color* c, const Brush* b, float points_per_pixel) {
    QPen pen;
    pen.setBrush(qt_brush(c));
    if (b == nil) return pen;
    qreal w = b->width() / points_per_pixel;
    pen.setWidthF(w);
    int n = b->dash_count();
    if (n > 0 && w > 0) {
        QList<qreal> pattern;
        for (int i = 0; i < n; ++i) {
            pattern.append(b->dash_list(i) / w);   /* QPen dashes are in pen widths */
        }
        pen.setDashPattern(pattern);
    }
    return pen;
}

/* Font */

class FontImpl {
public:
    std::string name;
    QString family;
    Coord size;
    float scale;
};

struct FontStyle {
    bool bold = false;
    bool italic = false;
};

/*
 * Accepts an X logical font description ("-*-helvetica-medium-r-normal--12-*"),
 * "Family size", or a PostScript name ("Helvetica-BoldOblique"), which gives
 * no size; anything else is a 12-point Helvetica.
 */
static FontStyle parse_font_name(const char* name, QString& family, Coord& size) {
    FontStyle style;
    family = "Helvetica";
    size = 12;
    QString s = QString::fromUtf8(name);
    if (s.startsWith("*-")) s.prepend('-');       /* the * is the foundry */
    if (s.startsWith('-')) {
        QStringList f = s.split('-');
        if (f.size() > 2 && f[2] != "*") family = f[2];
        if (f.size() > 4) {
            style.bold = f[3].contains("bold");
            style.italic = f[4] == "i" || f[4] == "o";
        }
        if (f.size() > 8 && f[8] != "*" && f[8].toInt() > 0) {
            size = f[8].toInt() / 10.0f;          /* decipoints */
        } else if (f.size() > 7 && f[7] != "*" && f[7].toInt() > 0) {
            size = f[7].toInt();                  /* pixels */
        }
    } else if (!s.isEmpty()) {
        int sp = s.lastIndexOf(' ');
        bool ok = false;
        float n = sp > 0 ? s.mid(sp + 1).toFloat(&ok) : 0;
        if (ok && n > 0) {
            family = s.left(sp);
            size = n;
        } else {
            family = s.section('-', 0, 0);
            QString rest = s.section('-', 1);
            style.bold = rest.contains("Bold");
            style.italic = rest.contains("Italic") || rest.contains("Oblique");
        }
    }
    return style;
}

static FontImpl* make_font_impl(const char* name, float scale) {
    FontImpl* f = new FontImpl;
    f->name = name;
    f->scale = scale;
    parse_font_name(name, f->family, f->size);
    f->size *= scale;
    return f;
}

Font::Font(const String& name, float scale) {
    impl_ = make_font_impl(to_qstring(name).toUtf8().constData(), scale);
}

Font::Font(const char* name, float scale) { impl_ = make_font_impl(name, scale); }
Font::Font(FontImpl* f) { impl_ = f; }
Font::~Font() { delete impl_; }
void Font::cleanup() { }

const Font* Font::lookup(const char* name) { return new Font(name); }
const Font* Font::lookup(const String& name) { return new Font(name); }
boolean Font::exists(Display*, const char*) { return true; }
boolean Font::exists(Display*, const String&) { return true; }

const char* Font::name() const { return impl_->name.c_str(); }
const char* Font::encoding() const { return "ISO8859-1"; }
const char* Font::print_name() const { return nil; }
Coord Font::size() const { return impl_->size; }

QFont qt_font(const Font* f, float points_per_pixel) {
    QString family;
    Coord unscaled;
    FontStyle style = parse_font_name(f->name(), family, unscaled);
    QFont q(family);
    q.setBold(style.bold);
    q.setItalic(style.italic);
    q.setPixelSize(int(f->size() / points_per_pixel + 0.5f));
    return q;
}

static QFontMetricsF metrics(const Font* f) {
    return QFontMetricsF(qt_font(f, 1.0f));
}

void Font::font_bbox(FontBoundingBox& b) const {
    QFontMetricsF m = metrics(this);
    b.left_bearing_ = 0;
    b.right_bearing_ = m.maxWidth();
    b.width_ = m.maxWidth();
    b.ascent_ = m.ascent();
    b.descent_ = m.descent();
    b.font_ascent_ = m.ascent();
    b.font_descent_ = m.descent();
}

void Font::char_bbox(long c, FontBoundingBox& b) const {
    QFontMetricsF m = metrics(this);
    qreal w = m.horizontalAdvance(QChar(char32_t(c)));
    b.left_bearing_ = 0;
    b.right_bearing_ = w;
    b.width_ = w;
    b.ascent_ = m.ascent();
    b.descent_ = m.descent();
    b.font_ascent_ = m.ascent();
    b.font_descent_ = m.descent();
}

void Font::string_bbox(const char* s, int len, FontBoundingBox& b) const {
    QFontMetricsF m = metrics(this);
    qreal w = m.horizontalAdvance(QString::fromLatin1(s, len));
    b.left_bearing_ = 0;
    b.right_bearing_ = w;
    b.width_ = w;
    b.ascent_ = m.ascent();
    b.descent_ = m.descent();
    b.font_ascent_ = m.ascent();
    b.font_descent_ = m.descent();
}

Coord Font::width(long c) const {
    return metrics(this).horizontalAdvance(QChar(char32_t(c)));
}

Coord Font::width(const char* s, int len) const {
    return metrics(this).horizontalAdvance(QString::fromLatin1(s, len));
}

int Font::index(const char* s, int len, float offset, boolean between) const {
    if (offset < 0) return 0;
    Coord x = 0;
    for (int i = 0; i < len; ++i) {
        Coord w = width((unsigned char)s[i]);
        if (offset < x + (between ? w / 2 : w)) return i;
        x += w;
    }
    return len;
}

FontRep* Font::rep(Display*) const { return nil; }

int Font::Baseline() const {
    return int(metrics(this).descent() + 0.5) - 1;
}

boolean Font::FixedWidth() const {
    return QFontInfo(qt_font(this, 1.0f)).fixedPitch();
}

int Font::Height() const { return int(metrics(this).height() + 0.5); }

int Font::Index(const char* s, int offset, boolean between) const {
    return index(s, int(strlen(s)), float(offset), between);
}

int Font::Index(const char* s, int n, int offset, boolean between) const {
    return index(s, n, float(offset), between);
}

int Font::Width(const char* s) const { return int(width(s, int(strlen(s))) + 0.5f); }
int Font::Width(const char* s, int n) const { return int(width(s, n) + 0.5f); }

/* PSFont31: its name is the PostScript one, which qt_font() reads */

class PSFontImpl {
public:
    std::string name;
    Coord size;
};

PSFont31::PSFont31(
    const char* psname, Coord size, const char* name, float scale
) : Font(name, scale) {
    impl_ = new PSFontImpl{psname, size};
}

PSFont31::~PSFont31() { delete impl_; }

/* Qt finds a stand-in for a font it lacks, as fontconfig does */
boolean PSFont31::exists(const char*) { return true; }

const char* PSFont31::name() const { return impl_->name.c_str(); }
const char* PSFont31::encoding() const { return Font::encoding(); }
Coord PSFont31::size() const { return impl_->size; }
Coord PSFont31::width(long c) const { return Font::width(c); }
Coord PSFont31::width(const char* s, int n) const { return Font::width(s, n); }

/* FontFamily: the spike resolves sizes directly through Font's name parsing */

FontFamily::FontFamily(const char*) { impl_ = nil; }
FontFamily::~FontFamily() { }

boolean FontFamily::font(int, const char*&, float&) const { return false; }

boolean FontFamily::font(int, const char*, const char*&, float&) const {
    return false;
}
