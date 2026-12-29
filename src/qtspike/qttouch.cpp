/*
 * A touch screen as a mouse: one finger is the left button, and a tap with
 * two is a click of the right one.
 */

#include <InterViews/event.h>
#include <InterViews/window.h>

#include "qtguiapp.h"
#include <QApplication>
#include <QPointer>
#include <QPointingDevice>
#include <QTimer>
#include <QTouchEvent>
#include <QWindow>

#include "qtwindowrep.h"

QT_BEGIN_NAMESPACE
/* Qt's own way in for QTest's mouse, which keeps its button state right */
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow*, const QPointF& local, const QPointF& global,
    Qt::MouseButtons, Qt::MouseButton, QEvent::Type, Qt::KeyboardModifiers, int timestamp);
QT_END_NAMESPACE

/* Two fingers never land at once, so a first one that stays put waits this
 * long (ms) for a second before it presses the left button. */
static const int PAIR_DELAY = 100;

/* two fingers down longer than this (ms) aren't a tap */
static const unsigned long PAIR_TAP = 500;

/* how far (pixels) a finger may move and still be tapping */
static const int WANDER = 10;

class Touch : public QObject {
public:
    Touch() {
        timer_.setSingleShot(true);
        timer_.setInterval(PAIR_DELAY);
        connect(&timer_, &QTimer::timeout, this, [this]() { if (state_ == waiting) press(); });
    }
protected:
    virtual bool eventFilter(QObject*, QEvent*);
private:
    enum State {
        idle,
        waiting,        /* one finger, which may yet be joined */
        pointing,       /* one finger, holding the left button */
        paired,         /* two, so far tapping */
        spent           /* nothing more until all are up */
    };

    void touch(const QTouchEvent&);
    void press();
    void mouse(QEvent::Type, Qt::MouseButton);
    void between(const QTouchEvent&);
    void locate(const QEventPoint& p) { local_ = p.position(); global_ = p.globalPosition(); }
    static bool wandered(const QEventPoint& p) {
        return p.state() != QEventPoint::Stationary && (p.globalPosition() - p.globalPressPosition()).manhattanLength() > WANDER;
    }

    State state_ = idle;
    QTimer timer_;
    QPointer<QWindow> window_;
    int finger_ = 0;            /* the first one down */
    QPointF local_, global_;    /* where it is, or the middle of two */
    unsigned long began_ = 0, now_ = 0;
};

/* Only touches that begin on an InterViews window; Qt's dialogs keep theirs. */
bool Touch::eventFilter(QObject* o, QEvent* e) {
    switch (e->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
        break;
    default:
        return false;
    }
    QWindow* w = qobject_cast<QWindow*>(o);
    QTouchEvent* t = static_cast<QTouchEvent*>(e);
    if (w == nullptr || t->pointingDevice()->type() != QInputDevice::DeviceType::TouchScreen) {
        return false;
    }
    if (state_ == idle) {
        if (t->type() != QEvent::TouchBegin || t->points().isEmpty()
            || !WindowWidget::over(t->points().first().globalPosition().toPoint())) return false;
        window_ = w;
    }
    touch(*t);
    t->accept();
    return true;
}

void Touch::touch(const QTouchEvent& t) {
    now_ = (unsigned long)t.timestamp();
    if (t.type() == QEvent::TouchCancel) {
        State was = state_;
        state_ = idle;
        timer_.stop();
        if (was == pointing) mouse(QEvent::MouseButtonRelease, Qt::LeftButton);
        return;
    }

    if (state_ == idle) {
        state_ = waiting;
        finger_ = t.points().first().id();
        locate(t.points().first());
        began_ = now_;
        timer_.start();
    }

    int down = 0;
    bool strayed = false;
    const QEventPoint* first = nullptr;
    for (const QEventPoint& p : t.points()) {
        if (p.state() != QEventPoint::Released) ++down;
        if (wandered(p)) strayed = true;
        if (p.id() == finger_) first = &p;
    }

    if (state_ == waiting) {
        if (down > 1) {
            timer_.stop();
            state_ = paired;
            between(t);
        } else if (down == 0 || strayed) {
            press();
        }
    }
    if (state_ == paired && (down > 2 || strayed || now_ - began_ > PAIR_TAP)) state_ = spent;

    if (state_ == pointing) {
        QPointF was = global_;
        /* QTest gives a stationary point no position */
        if (first != nullptr && first->state() != QEventPoint::Stationary) locate(*first);
        if (down == 0 || (first != nullptr && first->state() == QEventPoint::Released)) {
            state_ = spent;
            mouse(QEvent::MouseButtonRelease, Qt::LeftButton);
        } else if (global_ != was) {
            mouse(QEvent::MouseMove, Qt::NoButton);
        }
    }

    if (down == 0) {
        bool tapped = state_ == paired;
        state_ = idle;
        if (tapped) {
            mouse(QEvent::MouseButtonPress, Qt::RightButton);
            mouse(QEvent::MouseButtonRelease, Qt::RightButton);
        }
    }
}

/* aim between two fingers, which Qt may list in either order */
void Touch::between(const QTouchEvent& t) {
    const QEventPoint& a = t.points()[0];
    const QEventPoint& b = t.points()[1];
    local_ = (a.pressPosition() + b.pressPosition()) / 2;
    global_ = (a.globalPressPosition() + b.globalPressPosition()) / 2;
}

/* the left button goes down where the finger did, though later */
void Touch::press() {
    timer_.stop();
    state_ = pointing;
    unsigned long t = now_;
    now_ = began_;
    mouse(QEvent::MouseButtonPress, Qt::LeftButton);
    now_ = t;
}

void Touch::mouse(QEvent::Type type, Qt::MouseButton b) {
    if (window_.isNull()) return;
    Qt::MouseButtons held = type == QEvent::MouseButtonPress ? b
        : type == QEvent::MouseMove ? Qt::LeftButton : Qt::NoButton;
    qt_handleMouseEvent(window_, local_, global_, held, b, type,
        QGuiApplication::keyboardModifiers(), int(now_));
}

void qt_touch_install() {
    static bool installed = false;
    if (installed) return;
    installed = true;
    Touch* t = new Touch;
    t->setParent(qApp);
    qApp->installEventFilter(t);
}
