#include "glyphwidget.h"

#include <InterViews/canvas.h>
#include <InterViews/event.h>
#include <InterViews/glyph.h>
#include <InterViews/hit.h>
#include <InterViews/resource.h>

#include <QPainter>

#include "qtcanvasrep.h"
#include "qtdispatcher.h"

GlyphWidget::GlyphWidget(Glyph* g)
    : glyph_(g), allocated_w_(-1), allocated_h_(-1), last_px_(0), last_py_(0), paints_(0)
{
    Resource::ref(glyph_);
    canvas_ = new Canvas;
    canvas_->rep()->widget_ = this;
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    Requisition req;
    glyph_->request(req);
    resize(
        int(req.x_requirement().natural() + 0.5f),
        int(req.y_requirement().natural() + 0.5f)
    );
}

GlyphWidget::~GlyphWidget() {
    Resource::unref(glyph_);
    delete canvas_;
}

/* as InterViews' Window does: origin at the requisition's alignment */
void GlyphWidget::allocate() {
    if (allocated_w_ == width() && allocated_h_ == height()) return;
    canvas_->psize(width(), height());
    Requisition req;
    glyph_->request(req);
    float ax = req.x_requirement().alignment();
    float ay = req.y_requirement().alignment();
    allocation_ = Allocation();
    allocation_.allot_x(Allotment(ax * canvas_->width(), canvas_->width(), ax));
    allocation_.allot_y(Allotment(ay * canvas_->height(), canvas_->height(), ay));
    Extension ext;
    glyph_->allocate(canvas_, allocation_, ext);
    allocated_w_ = width();
    allocated_h_ = height();
}

void GlyphWidget::paintEvent(QPaintEvent*) {
    ++paints_;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    CanvasRep* rep = canvas_->rep();
    rep->painter_ = &p;
    allocate();
    glyph_->draw(canvas_, allocation_);
    rep->painter_ = nullptr;
}

/* Window::target: pick at the pointer, deferring to a grab for non-keys */
Handler* GlyphWidget::target(const Event& e) {
    EventRep& r = *e.rep();
    if (r.kind_ == EventRep::leave || !r.has_location_) return nil;
    allocate();
    Hit hit(&e);
    glyph_->pick(canvas_, allocation_, 0, hit);
    Handler* h = hit.handler();
    if (h != nil && (e.grabber() == nil || e.type() == Event::key || e.is_grabbing(h))) {
        return h;
    }
    return nil;
}

/* While an Event::read() is waiting, input goes to its queue instead of
 * being handled here.  The handler can delete this widget from a nested
 * pump, so nothing after handle() touches a member. */
bool GlyphWidget::event(QEvent* qe) {
    Event e;
    if (!qt_event_from(e, qe, this, last_px_, last_py_)) return QWidget::event(qe);
    if (e.rep()->has_location_ && e.rep()->kind_ != EventRep::key &&
        e.rep()->kind_ != EventRep::key_release) {
        last_px_ = e.rep()->px_;
        last_py_ = e.rep()->py_;
    }
    if (qt_event_reading()) {
        qt_event_post(e);
    } else {
        e.handle();
    }
    QtDispatcher::wake();
    return true;
}
