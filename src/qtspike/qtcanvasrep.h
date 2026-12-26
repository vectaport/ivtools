/*
 * CanvasRep for the Qt spike: the state Canvas's methods need while a
 * QPainter is active.  InterViews coordinates are points with a bottom-left
 * origin; the rep maps them to the widget's top-left pixel space.
 */

#ifndef qtspike_canvasrep_h
#define qtspike_canvasrep_h

#include <InterViews/transformer.h>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>
#include <functional>
#include <vector>

class Window;

class CanvasRep {
public:
    QWidget* widget_ = nullptr;
    QPainter* painter_ = nullptr;     /* active while a draw or repair runs */
    Window* window_ = nullptr;

    /* A buffered canvas keeps its pixels in image_, so drawing can happen
     * outside paintEvent(), as on an X drawable; the widget only copies it. */
    QImage image_;
    QImage shown_;                    /* image_ as last presented, while buffering */
    bool buffered_ = false;
    bool damaged_ = false;
    bool buffering_ = false;          /* drawing waits for present() */
    bool repairing_ = false;
    float damage_l_ = 0, damage_b_ = 0, damage_r_ = 0, damage_t_ = 0;
    QPainter repair_;                 /* painter_ between start and finish_repair() */
    std::function<void()> on_damage_;
    int pwidth_ = 0;
    int pheight_ = 0;
    float points_per_pixel_ = 1.0f;   /* spike: one point per logical pixel */

    std::vector<Transformer> transformers_;
    QPainterPath path_;
    struct Clip { bool on; QPainterPath path; };
    std::vector<Clip> clips_;

    CanvasRep() { transformers_.push_back(Transformer()); clips_.push_back(Clip{false, QPainterPath()}); }

    /* the current clip, within the damage while repairing */
    void apply_clip();

    /* the damage in widget pixels */
    QRect damage_rect() const;

    /* have the widget copy image_, or part of it, unless buffering */
    void show();
    void show(const QRect&);

    /* what the widget copies: image_, or while buffering, the pixels as last
     * presented */
    const QImage& shown() const;

    /* size image_ to the canvas at the widget's device pixel ratio */
    void fit_image();

    /* point coordinates -> widget pixels, through the current transformer */
    QPointF map(float x, float y) const;
};

#endif
