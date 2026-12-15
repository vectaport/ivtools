/*
 * A QWidget hosting a Glyph tree: allocates and draws it as InterViews'
 * Window does, and turns Qt input into Events picked against the tree.
 */

#ifndef qtspike_glyphwidget_h
#define qtspike_glyphwidget_h

#include <InterViews/geometry.h>
#include <QWidget>

#include "qteventrep.h"

class Canvas;
class Glyph;

class GlyphWidget : public QWidget, public QtEventTarget {
public:
    GlyphWidget(Glyph*);
    virtual ~GlyphWidget();

    virtual Handler* target(const Event&);
    virtual QWidget* widget() { return this; }

    Canvas* canvas() const { return canvas_; }
    int paints() const { return paints_; }
protected:
    virtual bool event(QEvent*);
    virtual void paintEvent(QPaintEvent*);
private:
    void allocate();

    Glyph* glyph_;
    Canvas* canvas_;
    Allocation allocation_;
    int allocated_w_, allocated_h_;
    int last_px_, last_py_;
    int paints_;
};

#endif
