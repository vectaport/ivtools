/*
 * Event on Qt input events, in place of IV-X11/xevent.c.
 */

#include "qtdispatcher.h"
#include "qteventrep.h"

#include <InterViews/handler.h>
#include <InterViews/resource.h>
#include <InterViews/session.h>
#include <InterViews/window.h>
#include <keysyms.h>

#include "qtguiapp.h"
#include <QCoreApplication>
#include <QCursor>
#include <QEnterEvent>
#include <QEventLoop>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QTimer>
#include <QWidget>

#include <deque>
#include <vector>
#include <string.h>

/* modifier keysyms between XK_Shift_L and XK_Hyper_R, X's numbering */
static const unsigned long ks_Control_L = 0xffe3;
static const unsigned long ks_Caps_Lock = 0xffe5;
static const unsigned long ks_Alt_L = 0xffe9;
static const unsigned long ks_Super_L = 0xffeb;
static const unsigned long ks_VoidSymbol = 0xffffff;

event_tracker_ptr Event::_event_tracker = nil;

static Handler* grabber_ = nil;
static std::deque<Event> queue_;
static int reading_ = 0;
static Handler* handling_ = nil;

Event::Event() {
    if (sizeof(EventRep) <= sizeof(free_store_)) {
        rep_ = (EventRep*)free_store_;
    } else {
        rep_ = new EventRep;
    }
    memset(rep_, 0, sizeof(EventRep));
    rep_->keysym_[0] = rep_->keysym_[1] = ks_VoidSymbol;
    target = nil;
    timestamp = 0;
    eventType = undefined;
    x = 0;
    y = 0;
    control = meta = shift = shiftlock = false;
    leftmouse = middlemouse = rightmouse = false;
    button = 0;
    len = 0;
    keystring = keydata;
    w = nil;
    wx = 0;
    wy = 0;
}

Event::Event(const Event& e) {
    if (sizeof(EventRep) <= sizeof(free_store_)) {
        rep_ = (EventRep*)free_store_;
    } else {
        rep_ = new EventRep;
    }
    *this = e;
}

Event::~Event() {
    if (rep_ != (EventRep*)free_store_) delete rep_;
}

Event& Event::operator =(const Event& e) {
    copy_rep(e);
    target = e.target;
    timestamp = e.timestamp;
    eventType = e.eventType;
    x = e.x;
    y = e.y;
    control = e.control;
    meta = e.meta;
    shift = e.shift;
    shiftlock = e.shiftlock;
    leftmouse = e.leftmouse;
    middlemouse = e.middlemouse;
    rightmouse = e.rightmouse;
    button = e.button;
    len = e.len;
    if (e.keystring == e.keydata) {
        keystring = keydata;
        strncpy(keydata, e.keydata, e.len);
    } else {
        keystring = e.keystring;
    }
    w = e.w;
    wx = e.wx;
    wy = e.wy;
    return *this;
}

void Event::copy_rep(const Event& e) { *rep_ = *e.rep_; }

void Event::display(Display* d) { rep()->display_ = d; }
Display* Event::display() const { return rep()->display_; }
void Event::window(Window* w) { rep()->window_ = w; }
Window* Event::window() const { return rep()->window_; }

/* A synchronous read runs a nested QEventLoop until the host queues an
 * event, the shape of a Unidraw manipulator's drag loop.  The poster quits
 * the innermost waiting loop. */
static std::vector<QEventLoop*> waiting_;

static bool wait_for_event(long long limit_ms) {
    if (!queue_.empty()) return true;
    QEventLoop loop;
    if (limit_ms >= 0) QTimer::singleShot(int(limit_ms), &loop, &QEventLoop::quit);
    waiting_.push_back(&loop);
    ++reading_;
    loop.exec();
    --reading_;
    waiting_.pop_back();
    return !queue_.empty();
}

boolean Event::pending() const { return !queue_.empty(); }

int qt_displays_open = 0;

void Event::read() {
    if (qt_displays_open > 0) {
        Session::instance()->read(*this);
        return;
    }
    while (!wait_for_event(-1)) { }
    *this = queue_.front();
    queue_.pop_front();
}

boolean Event::read(long sec, long usec) {
    if (qt_displays_open > 0) return Session::instance()->read(sec, usec, *this);
    if (!wait_for_event(sec * 1000LL + (usec + 999) / 1000)) return false;
    *this = queue_.front();
    queue_.pop_front();
    return true;
}

void Event::unread() { queue_.push_front(*this); }

/* Qt's idea of the pointer moves only as Qt handles its input */
void Event::poll() {
    QtDispatcher::pump();
    EventRep& r = *rep();
    if (r.display_ == nil) {
        if (r.window_ != nil) {
            r.display_ = r.window_->display();
        } else if (Session::instance() != nil) {
            r.display_ = Session::instance()->default_display();
        }
    }
    r.kind_ = EventRep::motion;
    r.state_ = 0;
    Qt::MouseButtons b = QGuiApplication::mouseButtons();
    if (b & Qt::LeftButton) r.state_ |= qt_Button1Mask;
    if (b & Qt::MiddleButton) r.state_ |= qt_Button2Mask;
    if (b & Qt::RightButton) r.state_ |= qt_Button3Mask;
    QPoint g = QCursor::pos();
    r.root_px_ = g.x();
    r.root_py_ = g.y();
    if (r.target_ != nil) {
        QWidget* wid = r.target_->widget();
        QPoint p = wid->mapFromGlobal(g);
        r.px_ = p.x();
        r.py_ = p.y();
        r.pheight_ = wid->height();
        r.has_location_ = true;
    }
}

Handler* Event::handler() const {
    return rep()->target_ != nil ? rep()->target_->target(*this) : nil;
}

void Event::handle() {
    if (event_tracker()) (*event_tracker())(*this);
    Handler* h = nil;
    if (rep()->handler_ != nil) h = rep()->handler_;
    else if (rep()->kind_ != EventRep::key) h = grabber();
    if (h == nil) h = handler();
    if (h != nil) {
        boolean b = Resource::defer(true);
        Handler* outer = handling_;
        handling_ = h;
        h->ref();
        h->event(*this);
        h->unref();
        handling_ = outer;
        Resource::flush();
        Resource::defer(b);
    }
}

/* one display, so one grabber */
void Event::grab(Handler* h) const { grabber_ = h; }
void Event::ungrab(Handler* h) const { if (grabber_ == h) grabber_ = nil; }
Handler* Event::grabber() const { return grabber_; }
boolean Event::is_grabbing(Handler* h) const { return grabber_ == h; }

EventType Event::type() const {
    switch (rep()->kind_) {
    case EventRep::motion:
    case EventRep::enter:
    case EventRep::leave:
        return motion;
    case EventRep::down: return down;
    case EventRep::up: return up;
    case EventRep::key: return key;
    case EventRep::selection: return selection_notify;
    default: return other_event;
    }
}

const char* Event::typestr() const {
    switch (rep()->kind_) {
    case EventRep::motion: return "MotionNotify";
    case EventRep::down: return "ButtonPress";
    case EventRep::up: return "ButtonRelease";
    case EventRep::key: return "KeyPress";
    case EventRep::selection: return "SelectionNotify";
    case EventRep::key_release: return "KeyRelease";
    case EventRep::enter: return "EnterNotify";
    case EventRep::leave: return "LeaveNotify";
    case EventRep::expose: return "Expose";
    case EventRep::configure: return "ConfigureNotify";
    case EventRep::wm_delete: return "ClientMessage";
    default: return "LASTEvent";
    }
}

unsigned long Event::time() const { return rep()->time_; }

/* one point per logical pixel, as the Canvas has it */
Coord Event::pointer_x() const { return Coord(rep()->px_); }
Coord Event::pointer_y() const { return Coord(rep()->pheight_ - rep()->py_); }
Coord Event::pointer_root_x() const { return Coord(rep()->root_px_); }

Coord Event::pointer_root_y() const {
    QScreen* s = QGuiApplication::primaryScreen();
    int h = s != nil ? s->geometry().height() : 0;
    return Coord(h - rep()->root_py_);
}

EventButton Event::pointer_button() const {
    EventRep& r = *rep();
    if (r.kind_ != EventRep::down && r.kind_ != EventRep::up) return none;
    return r.button_;
}

unsigned int Event::keymask() const { return rep()->state_; }

static boolean check_key(const Event* e, unsigned long mask) {
    return (e->keymask() & mask) != 0;
}

boolean Event::control_is_down() const { return check_key(this, qt_ControlMask); }
boolean Event::meta_is_down() const { return check_key(this, qt_Mod1Mask); }
boolean Event::shift_is_down() const { return check_key(this, qt_ShiftMask); }
boolean Event::capslock_is_down() const { return check_key(this, qt_LockMask); }
boolean Event::left_is_down() const { return check_key(this, qt_Button1Mask); }
boolean Event::middle_is_down() const { return check_key(this, qt_Button2Mask); }
boolean Event::right_is_down() const { return check_key(this, qt_Button3Mask); }

unsigned char Event::keycode() const {
    return rep()->kind_ == EventRep::key ? rep()->keycode_ : 0;
}

unsigned long Event::keysym() const {
    if (rep()->kind_ != EventRep::key) return ks_VoidSymbol;
    return rep()->keysym_[shift_is_down() ? 1 : 0];
}

unsigned long Event::base_keysym() const {
    if (rep()->kind_ != EventRep::key) return ks_VoidSymbol;
    return rep()->keysym_[0];
}

boolean Event::pointer_pixel(PixelCoord& x, PixelCoord& y) const {
    if (!rep()->has_location_) return false;
    x = rep()->px_;
    y = rep()->py_;
    return true;
}

boolean Event::is_configure() const { return rep()->kind_ == EventRep::configure; }

unsigned int Event::mapkey(char* buf, unsigned int len) const {
    EventRep& r = *rep();
    if (r.kind_ != EventRep::key) return 0;
    unsigned int n = r.textlen_ < len ? r.textlen_ : len;
    memcpy(buf, r.text_, n);
    if (meta_is_down()) {
        for (unsigned int i = 0; i < n; i++) buf[i] |= 0200;
    }
    return n;
}

/** Qt -> EventRep **/

static unsigned int qt_state(Qt::KeyboardModifiers m) {
    unsigned int s = 0;
    if (m & Qt::ShiftModifier) s |= qt_ShiftMask;
    if (m & Qt::AltModifier) s |= qt_Mod1Mask;
#ifdef Q_OS_MACOS
    /* Qt's Control is the Command key and its Meta the Control key.  Both
     * type control characters, so ^S is saving by either. */
    if (m & Qt::ControlModifier) s |= qt_ControlMask | qt_Mod4Mask;
    if (m & Qt::MetaModifier) s |= qt_ControlMask;
#else
    if (m & Qt::ControlModifier) s |= qt_ControlMask;
    if (m & Qt::MetaModifier) s |= qt_Mod4Mask;
#endif
    return s;
}

static unsigned int qt_buttons(Qt::MouseButtons b) {
    unsigned int s = 0;
    if (b & Qt::LeftButton) s |= qt_Button1Mask;
    if (b & Qt::MiddleButton) s |= qt_Button2Mask;
    if (b & Qt::RightButton) s |= qt_Button3Mask;
    return s;
}

static unsigned long special_keysym(int k, bool keypad) {
    if (k >= Qt::Key_F1 && k <= Qt::Key_F12) return XK_F1 + (k - Qt::Key_F1);
    switch (k) {
    case Qt::Key_Backspace: return XK_BackSpace;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return XK_Tab;
    case Qt::Key_Return: return XK_Return;
    case Qt::Key_Enter: return keypad ? XK_KP_Enter : XK_Return;
    case Qt::Key_Escape: return XK_Escape;
    case Qt::Key_Delete: return XK_Delete;
    case Qt::Key_Insert: return XK_Insert;
    case Qt::Key_Home: return XK_Home;
    case Qt::Key_End: return XK_End;
    case Qt::Key_Left: return XK_Left;
    case Qt::Key_Up: return XK_Up;
    case Qt::Key_Right: return XK_Right;
    case Qt::Key_Down: return XK_Down;
    case Qt::Key_PageUp: return XK_Prior;
    case Qt::Key_PageDown: return XK_Next;
    case Qt::Key_Shift: return XK_Shift_L;
    case Qt::Key_Control: return ks_Control_L;
    case Qt::Key_CapsLock: return ks_Caps_Lock;
    case Qt::Key_Alt: return ks_Alt_L;
    case Qt::Key_Meta:
    case Qt::Key_Super_L: return ks_Super_L;
    default: return 0;
    }
}

static void set_key(EventRep& r, const QKeyEvent* ke) {
    int k = ke->key();
    bool keypad = (ke->modifiers() & Qt::KeypadModifier) != 0;
    unsigned long special = special_keysym(k, keypad);
    if (special != 0) {
        r.keysym_[0] = r.keysym_[1] = special;
    } else if (k >= Qt::Key_A && k <= Qt::Key_Z) {
        /* Qt names a letter key by its capital; X's index 0 is the lowercase */
        r.keysym_[0] = XK_a + (k - Qt::Key_A);
        r.keysym_[1] = XK_A + (k - Qt::Key_A);
    } else if (k >= 0x20 && k <= 0xff) {
        /* Latin-1 keysyms are the code points.  Qt reports only the symbol
         * produced, so the other shift level is unknown. */
        r.keysym_[0] = r.keysym_[1] = (unsigned long)k;
    }
    /* X keycodes start at 8, below which 2.6 Sensors keep the mouse buttons */
    r.keycode_ = (unsigned char)((ke->nativeScanCode() + 8) & 0xff);
    QByteArray t = ke->text().toLatin1();
    r.textlen_ = (unsigned int)(t.size() < (int)sizeof(r.text_) ? t.size() : sizeof(r.text_));
    memcpy(r.text_, t.constData(), r.textlen_);
    /* X's XLookupString gives a control character for Ctrl+letter */
    if ((r.state_ & qt_ControlMask) && k >= Qt::Key_A && k <= Qt::Key_Z) {
        r.text_[0] = char((k - Qt::Key_A) + 1);
        r.textlen_ = 1;
    }
}

bool qt_event_from(Event& e, const QEvent* qe, QtEventTarget* t, int last_px, int last_py) {
    EventRep& r = *e.rep();
    memset(&r, 0, sizeof(r));
    r.keysym_[0] = r.keysym_[1] = ks_VoidSymbol;
    r.target_ = t;
    QWidget* wid = t->widget();
    r.pheight_ = wid->height();
    const QInputEvent* ie = static_cast<const QInputEvent*>(qe);

    switch (qe->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:    /* sent in place of a quick second press */
    case QEvent::MouseButtonRelease: {
        const QMouseEvent* me = static_cast<const QMouseEvent*>(qe);
        r.kind_ = qe->type() == QEvent::MouseMove ? EventRep::motion
            : qe->type() == QEvent::MouseButtonRelease ? EventRep::up : EventRep::down;
        r.px_ = int(me->position().x());
        r.py_ = int(me->position().y());
        r.root_px_ = int(me->globalPosition().x());
        r.root_py_ = int(me->globalPosition().y());
        r.has_location_ = true;
        /* X reports the button state from before the event: a press does
         * not yet include its button, a release still does. */
        unsigned int b = qt_buttons(me->buttons());
        unsigned int changed = qt_buttons(me->button());
        if (r.kind_ == EventRep::down) b &= ~changed;
        if (r.kind_ == EventRep::up) b |= changed;
        r.state_ = qt_state(me->modifiers()) | b;
        switch (me->button()) {
        case Qt::LeftButton: r.button_ = Event::left; break;
        case Qt::MiddleButton: r.button_ = Event::middle; break;
        case Qt::RightButton: r.button_ = Event::right; break;
        default: r.button_ = Event::other_button; break;
        }
        break;
    }
    case QEvent::Enter: {
        const QEnterEvent* ee = static_cast<const QEnterEvent*>(qe);
        r.kind_ = EventRep::enter;
        r.px_ = int(ee->position().x());
        r.py_ = int(ee->position().y());
        r.root_px_ = int(ee->globalPosition().x());
        r.root_py_ = int(ee->globalPosition().y());
        r.has_location_ = true;
        break;
    }
    case QEvent::Leave:
        r.kind_ = EventRep::leave;
        return true;
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const QKeyEvent* ke = static_cast<const QKeyEvent*>(qe);
        r.kind_ = qe->type() == QEvent::KeyPress ? EventRep::key : EventRep::key_release;
        /* X delivers a key with the pointer's location in the window */
        r.px_ = last_px;
        r.py_ = last_py;
        QPoint g = wid->mapToGlobal(QPoint(last_px, last_py));
        r.root_px_ = g.x();
        r.root_py_ = g.y();
        r.has_location_ = true;
        r.state_ = qt_state(ke->modifiers()) | qt_buttons(QGuiApplication::mouseButtons());
        set_key(r, ke);
        break;
    }
    default:
        return false;
    }
    r.time_ = (unsigned long)ie->timestamp();
    return true;
}

Handler* qt_event_handling() { return handling_; }

bool qt_event_reading() { return reading_ > 0; }

void qt_event_post(const Event& e) {
    queue_.push_back(e);
    if (!waiting_.empty()) waiting_.back()->quit();
}

bool qt_event_take(Event& e) {
    if (queue_.empty()) return false;
    e = queue_.front();
    queue_.pop_front();
    return true;
}

void qt_event_forget(Window* w, QtEventTarget* t) {
    for (auto i = queue_.begin(); i != queue_.end(); ) {
        EventRep& r = *i->rep();
        if ((w != nil && r.window_ == w) || (t != nullptr && r.target_ == t)) {
            i = queue_.erase(i);
        } else {
            ++i;
        }
    }
}

void qt_event_forget(Handler* h) {
    if (h == nil) return;
    for (auto i = queue_.begin(); i != queue_.end(); ) {
        if (i->rep()->handler_ == h) i = queue_.erase(i);
        else ++i;
    }
}
