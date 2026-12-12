/*
 * CanvasRep for the Qt spike: the state Canvas's methods need while a
 * QPainter is active.  InterViews coordinates are points with a bottom-left
 * origin; the rep maps them to the widget's top-left pixel space.
 */

#ifndef qtspike_canvasrep_h
#define qtspike_canvasrep_h

#include <InterViews/transformer.h>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>
#include <vector>

class CanvasRep {
public:
    QWidget* widget_ = nullptr;
    QPainter* painter_ = nullptr;     /* valid only inside paintEvent() */
    int pwidth_ = 0;
    int pheight_ = 0;
    float points_per_pixel_ = 1.0f;   /* spike: one point per logical pixel */

    std::vector<Transformer> transformers_;
    QPainterPath path_;
    struct Clip { bool on; QPainterPath path; };
    std::vector<Clip> clips_;

    CanvasRep() { transformers_.push_back(Transformer()); clips_.push_back(Clip{false, QPainterPath()}); }

    void apply_clip();

    /* point coordinates -> widget pixels, through the current transformer */
    QPointF map(float x, float y) const;
};

#endif
