/*
 * Display and the Window hierarchy on QWidget: the Qt counterpart of
 * IV-X11/xwindow.c.  Everything a window hears -- input, resizes, exposure,
 * the close box -- is queued on the Display as an Event, so Session's own
 * loop (InterViews/session.c, compiled unmodified) reads and dispatches it.
 */

#include <Dispatch/dispatcher.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/cursor.h>
#include <InterViews/display.h>
#include <InterViews/event.h>
#include <InterViews/glyph.h>
#include <InterViews/handler.h>
#include <InterViews/hit.h>
#include <InterViews/selection.h>
#include <InterViews/session.h>
#include <InterViews/style.h>
#include <InterViews/window.h>
#include <OS/string.h>

#include "qtguiapp.h"
#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QKeySequence>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <typeinfo>
#include <fcntl.h>
#include <unistd.h>

#include "qtcanvasrep.h"
#include "qtcursorrep.h"
#include "qtdispatcher.h"
#include "qtrasterrep.h"
#include "qtresources.h"
#include "qtwindowrep.h"

/* Display */

void DisplayRep::post(const Event& e) {
    qt_event_post(e);
    char c = 0;
    if (pipe_[1] >= 0 && write(pipe_[1], &c, 1) < 0) { }
    QtDispatcher::wake();
}

Display::Display(DisplayRep* r) {
    rep_ = r;
    pixel_ = 1.0;   /* one point per logical pixel, as the spike's Canvas */
    point_ = 1.0;
}

Display* Display::open(const String& name) {
    std::string s(name.string(), name.length());
    return open(s.c_str());
}

Display* Display::open() { return open(""); }

/* Qt deletes the objects still waiting to be deleted as a program ends, when
 * globals that a widget's destructor uses may be gone.  The process is about
 * to free them anyway, so they are left alone. */
static void forget_deferred() {
    if (QCoreApplication::instance() != nullptr) {
        QCoreApplication::removePostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

Display* Display::open(const char*) {
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char name[] = "ivtools";
        static char* argv[] = { name, nullptr };
        new QApplication(argc, argv);
    }
    qt_touch_install();
    /* Session's loop runs the Dispatcher, so it must be Qt's guest: this one,
     * or one the program has already installed */
    static bool guest = false;
    if (!guest) {
        Dispatcher& installed = Dispatcher::instance();
        if (typeid(installed) == typeid(Dispatcher)) {
            Dispatcher::instance(new QtDispatcher);
        }
        guest = true;
        atexit(forget_deferred);
    }
    DisplayRep* r = new DisplayRep;
    if (pipe(r->pipe_) == 0) {
        fcntl(r->pipe_[0], F_SETFL, O_NONBLOCK);
        fcntl(r->pipe_[1], F_SETFL, O_NONBLOCK);
    }
    ++qt_displays_open;
    return new Display(r);
}

void Display::close() {
    DisplayRep& d = *rep_;
    if (d.pipe_[0] >= 0) {
        ::close(d.pipe_[0]);
        ::close(d.pipe_[1]);
        d.pipe_[0] = d.pipe_[1] = -1;
        --qt_displays_open;
    }
}

Display::~Display() {
    close();
    for (SelectionManager* s : rep_->selections_) Resource::unref(s);
    Resource::unref(rep_->style_);
    delete rep_;
}

int Display::fd() const { return rep_->pipe_[0]; }

static QScreen* screen() { return QGuiApplication::primaryScreen(); }

Coord Display::width() const { return to_coord(pwidth()); }
Coord Display::height() const { return to_coord(pheight()); }
PixelCoord Display::pwidth() const { return screen() ? screen()->geometry().width() : 1024; }
PixelCoord Display::pheight() const { return screen() ? screen()->geometry().height() : 768; }

Coord Display::a_width() const {
    return screen() ? Coord(screen()->physicalSize().width() * 72.0 / 25.4) : width();
}

Coord Display::a_height() const {
    return screen() ? Coord(screen()->physicalSize().height() * 72.0 / 25.4) : height();
}

/* no X resource manager string */
boolean Display::defaults(String&) const { return false; }

void Display::style(Style* s) {
    Resource::ref(s);
    Resource::unref(rep_->style_);
    rep_->style_ = s;
}

Style* Display::style() const { return rep_->style_; }

void Display::set_screen(int) { }

void Display::repair() {
    std::vector<Window*> list;
    list.swap(rep_->damaged_);
    for (Window* w : list) w->repair();
}

void Display::flush() { }
void Display::sync() { }

boolean Display::get(Event& e) {
    DisplayRep& d = *rep_;
    if (!d.damaged_.empty()) repair();
    if (!qt_event_take(e)) {
        char buf[64];
        while (d.pipe_[0] >= 0 && read(d.pipe_[0], buf, sizeof(buf)) > 0) { }
        return false;
    }
    e.rep()->display_ = this;
    if (e.rep()->window_ != nil) e.rep()->window_->receive(e);
    return true;
}

void Display::put(const Event& e) {
    Event copy(e);
    copy.unread();
    char c = 0;
    if (rep_->pipe_[1] >= 0 && write(rep_->pipe_[1], &c, 1) < 0) { }
}

boolean Display::closed() { return false; }

/* one grabber per process, which is Event's */
void Display::grab(Window*, Handler* h) { Event e; e.grab(h); }
void Display::ungrab(Handler* h, boolean) {
    Event e;
    e.ungrab(h);
    qt_event_forget(h);
}
Handler* Display::grabber() const { Event e; return e.grabber(); }
boolean Display::is_grabbing(Handler* h) const { Event e; return e.is_grabbing(h); }

/* there is no colormap to write */
unsigned long Display::find_pixel(
    ColorIntensity red, ColorIntensity green, ColorIntensity blue
) const {
    return raster_pixel(red, green, blue);
}

boolean Display::alloc_cells(int, unsigned long*) { return false; }
void Display::store_cell(unsigned long, unsigned short, unsigned short, unsigned short) { }

void Display::ring_bell(int) { QApplication::beep(); }
void Display::set_key_click(int) { }
void Display::set_auto_repeat(boolean) { }
void Display::set_pointer_feedback(int, int) { }

void Display::move_pointer(Coord x, Coord y) {
    QCursor::setPos(to_pixels(x), pheight() - to_pixels(y));
}


/* WindowWidget */

WindowWidget::WindowWidget(Window* w, QWidget* parent)
    : QWidget(parent), window_(w)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

WindowWidget::~WindowWidget() { detach(); }

WindowWidget* WindowWidget::inside_ = nullptr;
WindowWidget* WindowWidget::pressed_ = nullptr;
QPoint WindowWidget::last_;

void WindowWidget::detach() {
    window_ = nullptr;
    if (inside_ == this) inside_ = nullptr;
    if (pressed_ == this) pressed_ = nullptr;
}

Handler* WindowWidget::target(const Event& e) {
    return window_ != nullptr ? window_->target(e) : nil;
}

void WindowWidget::post(EventRep::Kind k, Handler* h) {
    if (window_ == nullptr) return;
    WindowRep& w = *window_->rep();
    Event e;
    EventRep& r = *e.rep();
    r.kind_ = k;
    r.handler_ = h;
    r.window_ = window_;
    r.display_ = w.display_;
    r.target_ = this;
    r.px_ = width();
    r.py_ = height();
    w.display_->rep()->post(e);
}

/* queue e as this window's, located in it */
void WindowWidget::deliver(const Event& e) {
    Event copy(e);
    EventRep& r = *copy.rep();
    QPoint p = mapFromGlobal(QPoint(r.root_px_, r.root_py_));
    r.px_ = p.x();
    r.py_ = p.y();
    r.pheight_ = height();
    r.has_location_ = true;
    r.target_ = this;
    r.window_ = window_;
    r.display_ = window_->rep()->display_;
    r.display_->rep()->post(copy);
}

WindowWidget* WindowWidget::outer() const {
    WindowWidget* w = dynamic_cast<WindowWidget*>(parentWidget());
    return w != nullptr && w->window_ != nullptr ? w : nullptr;
}

/* this window or the nearest one around it that selects events of kind k */
WindowWidget* WindowWidget::selecting(EventRep::Kind k) {
    unsigned long m = 0;
    switch (k) {
    case EventRep::motion: m = qt_PointerMotionMask; break;
    case EventRep::down: m = qt_ButtonPressMask; break;
    case EventRep::up: m = qt_ButtonReleaseMask; break;
    case EventRep::key: m = qt_KeyPressMask; break;
    case EventRep::key_release: m = qt_KeyReleaseMask; break;
    default: break;
    }
    WindowWidget* w = this;
    while (w != nullptr && (w->window_->rep()->event_mask_ & m) == 0) w = w->outer();
    return w;
}

WindowWidget* WindowWidget::at(const QPoint& global) {
    WindowWidget* w = dynamic_cast<WindowWidget*>(QApplication::widgetAt(global));
    return w != nullptr && w->window_ != nullptr ? w : nullptr;
}

/* Move the pointer from its window to another: a leave for each one it is no
 * longer in, innermost first, then an enter for each it is newly in. */
void WindowWidget::cross(WindowWidget* to, const Event& e) {
    WindowWidget* from = inside_;
    if (from == to) return;
    inside_ = to;
    std::vector<WindowWidget*> into;
    for (WindowWidget* w = to; w != nullptr; w = w->outer()) into.insert(into.begin(), w);
    Event c(e);
    c.rep()->button_ = 0;
    c.rep()->kind_ = EventRep::leave;
    for (WindowWidget* w = from; w != nullptr; w = w->outer()) {
        auto shared = std::find(into.begin(), into.end(), w);
        if (shared != into.end()) {
            into.erase(into.begin(), shared + 1);
            break;
        }
        if (w->window_->rep()->event_mask_ & qt_LeaveWindowMask) w->deliver(c);
    }
    c.rep()->kind_ = EventRep::enter;
    for (WindowWidget* w : into) {
        if (w->window_->rep()->event_mask_ & qt_EnterWindowMask) w->deliver(c);
    }
}

/* a motion, press or release Qt gave this widget */
void WindowWidget::pointer(const Event& e) {
    const EventRep& r = *e.rep();
    last_ = QPoint(r.root_px_, r.root_py_);
    bool held = pressed_ != nullptr || QWidget::mouseGrabber() != nullptr;
    WindowWidget* in = held ? at(last_) : this;
    cross(in, e);
    WindowWidget* w = in != nullptr ? in->selecting(r.kind_) : nullptr;
    if (w == nullptr && held) {
        w = pressed_ != nullptr ? pressed_ : this;
        if (w->selecting(r.kind_) != w) w = nullptr;
    }
    if (r.kind_ == EventRep::down && pressed_ == nullptr) pressed_ = w;
    if (r.kind_ == EventRep::up && QGuiApplication::mouseButtons() == Qt::NoButton) pressed_ = nullptr;
    if (w != nullptr) w->deliver(e);
}

/* Keys go to the pointer's window within this top-level one, or to the
 * top-level window when the pointer is elsewhere. */
void WindowWidget::key(const Event& e) {
    WindowWidget* top = this;
    while (top->outer() != nullptr) top = top->outer();
    QWidget* child = top->childAt(top->mapFromGlobal(last_));
    WindowWidget* w = dynamic_cast<WindowWidget*>(child);
    if (w == nullptr || w->window_ == nullptr) w = top;
    w = w->selecting(e.rep()->kind_);
    if (w == nullptr) return;
    Event copy(e);
    copy.rep()->root_px_ = last_.x();
    copy.rep()->root_py_ = last_.y();
    w->deliver(copy);
}

bool WindowWidget::event(QEvent* qe) {
    if (window_ == nullptr) return QWidget::event(qe);
    if (qe->type() == QEvent::Show) {
        post(EventRep::configure);
        post(EventRep::expose);
        return QWidget::event(qe);
    }
    Event e;
    if (!qt_event_from(e, qe, this, 0, 0)) return QWidget::event(qe);
    EventRep& r = *e.rep();
    switch (r.kind_) {
    case EventRep::key:
    case EventRep::key_release:
        key(e);
        break;
    case EventRep::enter:
        last_ = QPoint(r.root_px_, r.root_py_);
        if (pressed_ == nullptr) cross(this, e);
        break;
    case EventRep::leave:
        r.root_px_ = last_.x();
        r.root_py_ = last_.y();
        for (WindowWidget* w = inside_; pressed_ == nullptr && w != nullptr; w = w->outer()) {
            if (w == this) {
                cross(outer(), e);
                break;
            }
        }
        break;
    default:
        pointer(e);
        break;
    }
    return true;
}

void WindowWidget::resizeEvent(QResizeEvent*) {
    post(EventRep::configure);
    post(EventRep::expose);
}

void WindowWidget::closeEvent(QCloseEvent* qe) {
    qe->ignore();
    post(EventRep::wm_delete);
}

void WindowWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    if (window_ == nullptr) return;
    CanvasRep& c = *window_->rep()->canvas_->rep();
    if (c.shown().isNull()) {
        p.fillRect(rect(), Qt::white);
    } else {
        p.drawImage(0, 0, c.shown());
    }
}

/* WindowRep */

/* Keeps its one child, the canvas, inside its contents rect, which for a
 * top-level widget excludes the screen's safe-area margins. */
class SafeAreaHost : public QWidget {
protected:
    void resizeEvent(QResizeEvent*) override {
        for (QObject* o : children()) {
            QWidget* c = qobject_cast<QWidget*>(o);
            if (c != nullptr) c->setGeometry(contentsRect());
        }
    }
};

QWidget* WindowRep::top() const {
    return host_ != nullptr ? host_ : widget_;
}

/* On iOS a top-level window gets the whole screen, status bar and all, so
 * the canvas goes in a SafeAreaHost. */
void WindowRep::do_bind(Window* w, QWidget* parent, int x, int y) {
    if (parent == nullptr && QGuiApplication::platformName() == "ios") {
        host_ = new SafeAreaHost;
        widget_ = new WindowWidget(w, host_);
    } else {
        widget_ = new WindowWidget(w, parent);
        if (parent == nullptr) widget_->setWindowFlags(flags_);
    }
    CanvasRep& c = *canvas_->rep();
    c.widget_ = widget_;
    c.window_ = w;
    c.buffered_ = true;
    Display* d = display_;
    c.on_damage_ = [d, w]() {
        std::vector<Window*>& list = d->rep()->damaged_;
        if (std::find(list.begin(), list.end(), w) == list.end()) list.push_back(w);
    };
    c.fit_image();
    if (host_ == nullptr) widget_->setGeometry(x, y, canvas_->pwidth(), canvas_->pheight());
}

void WindowRep::unbind() {
    qt_event_forget(window_, widget_);
    if (widget_ == nullptr) return;
    CanvasRep& c = *canvas_->rep();
    c.widget_ = nullptr;
    c.on_damage_ = nullptr;
    std::vector<Window*>& list = display_->rep()->damaged_;
    list.erase(std::remove(list.begin(), list.end(), window_), list.end());
    c.damaged_ = false;
    QWidget* t = top();
    widget_->detach();
    widget_ = nullptr;
    host_ = nullptr;
    mapped_ = false;
    sized_ = false;
    /* unbound by now, so that subwindows inside the glyph unbind too */
    if (toplevel_ == window_) glyph_->undraw();
    t->hide();
    t->deleteLater();
}

/* as X's WindowRep::resize: the glyph at the requisition's alignment */
void WindowRep::resize(Window*, int pw, int ph) {
    canvas_->psize(pw, ph);
    canvas_->rep()->fit_image();
    float ax = shape_.x_requirement().alignment();
    float ay = shape_.y_requirement().alignment();
    allocation_ = Allocation();
    allocation_.allot_x(Allotment(ax * canvas_->width(), canvas_->width(), ax));
    allocation_.allot_y(Allotment(ay * canvas_->height(), canvas_->height(), ay));
    Extension ext;
    glyph_->allocate(canvas_, allocation_, ext);
    sized_ = true;
    canvas_->damage_all();
}

/* Window */

Window::Window(Glyph* g) {
    rep_ = new WindowRep;
    WindowRep& w = *rep_;
    w.window_ = this;
    w.glyph_ = g;
    Resource::ref(g);
    w.canvas_ = new Canvas;
    w.canvas_->rep()->window_ = this;
    w.toplevel_ = this;
}

Window::Window(WindowRep* r) {
    rep_ = r;
    r->window_ = this;
}

Window::~Window() {
    WindowRep& w = *rep_;
    w.unbind();
    Resource::unref_deferred(w.glyph_);
    Resource::unref_deferred(w.style_);
    Resource::unref_deferred(w.focus_in_);
    Resource::unref_deferred(w.focus_out_);
    Resource::unref_deferred(w.wm_delete_);
    delete w.canvas_;
    delete rep_;
}

Glyph* Window::glyph() const { return rep_->glyph_; }

void Window::style(Style* s) {
    Resource::ref(s);
    Resource::unref(rep_->style_);
    rep_->style_ = s;
}

Style* Window::style() const { return rep_->style_; }
void Window::display(Display* d) { rep_->display_ = d; }
Display* Window::display() const { return rep_->display_; }
Canvas* Window::canvas() const { return rep_->canvas_; }

void Window::cursor(Cursor* c) {
    WindowRep& w = *rep_;
    w.cursor_ = c;
    if (w.widget_ != nullptr) {
        if (c != nil) w.widget_->setCursor(c->rep()->cursor());
        else w.widget_->unsetCursor();
    }
}
Cursor* Window::cursor() const { return rep_->cursor_; }
void Window::push_cursor() { rep_->cursor_stack_.push_back(rep_->cursor_); }

void Window::pop_cursor() {
    WindowRep& w = *rep_;
    if (!w.cursor_stack_.empty()) {
        Cursor* c = w.cursor_stack_.back();
        w.cursor_stack_.pop_back();
        cursor(c);
    }
}

void Window::place(Coord left, Coord bottom) {
    rep_->left_ = left;
    rep_->bottom_ = bottom;
    rep_->placed_ = true;
}

void Window::pplace(IntCoord left, IntCoord bottom) {
    Display* d = rep_->display_ != nil ? rep_->display_ : Session::instance()->default_display();
    place(d->to_coord(left), d->to_coord(bottom));
}

void Window::align(float x, float y) {
    rep_->xalign_ = x;
    rep_->yalign_ = y;
    rep_->aligned_ = true;
}

Coord Window::left() const {
    WindowRep& w = *rep_;
    if (w.widget_ == nullptr || w.display_ == nil) return w.left_;
    return w.display_->to_coord(w.widget_->mapToGlobal(QPoint(0, 0)).x());
}

Coord Window::bottom() const {
    WindowRep& w = *rep_;
    if (w.widget_ == nullptr || w.display_ == nil) return w.bottom_;
    int y = w.widget_->mapToGlobal(QPoint(0, w.widget_->height())).y();
    return w.display_->to_coord(w.display_->pheight() - y);
}

Coord Window::width() const { return rep_->canvas_->width(); }
Coord Window::height() const { return rep_->canvas_->height(); }

void Window::map() {
    if (is_mapped()) return;
    if (!bound()) bind();
    do_map();
}

void Window::unmap() {
    WindowRep& w = *rep_;
    if (w.widget_ == nullptr || !w.mapped_) return;
    w.glyph_->undraw();
    w.top()->hide();
    qt_event_forget(this, w.widget_);
    std::vector<Window*>& list = w.display_->rep()->damaged_;
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
    w.canvas_->rep()->damaged_ = false;
    w.mapped_ = false;
    w.sized_ = false;                 /* undrawn, so allocate again when mapped */
}

boolean Window::is_mapped() const { return rep_->mapped_; }

void Window::bind() {
    WindowRep& w = *rep_;
    if (w.widget_ != nullptr) return;
    if (w.display_ == nil) w.display_ = Session::instance()->default_display();
    if (w.style_ == nil) style(new Style(w.display_->style()));
    configure();
    default_geometry();
    compute_geometry();
    set_attributes();
    w.do_bind(this, nullptr, w.xpos_, w.ypos_);
    set_props();
}

void Window::unbind() { rep_->unbind(); }
boolean Window::bound() const { return rep_->widget_ != nullptr; }

void Window::raise() { if (rep_->widget_) rep_->top()->raise(); }
void Window::lower() { if (rep_->widget_) rep_->top()->lower(); }

void Window::move(Coord left, Coord bottom) {
    place(left, bottom);
    WindowRep& w = *rep_;
    if (w.widget_ != nullptr) {
        default_geometry();
        w.top()->move(w.xpos_, w.ypos_);
    }
}

void Window::resize() {
    WindowRep& w = *rep_;
    if (w.widget_ != nullptr && w.host_ == nullptr) {
        w.widget_->resize(w.canvas_->pwidth(), w.canvas_->pheight());
    }
}

void Window::receive(const Event& e) {
    WindowRep& w = *rep_;
    EventRep& r = *e.rep();
    Handler* handler = nil;
    switch (r.kind_) {
    case EventRep::configure:
        if (!w.sized_ || r.px_ != int(w.canvas_->pwidth()) || r.py_ != int(w.canvas_->pheight())) {
            w.resize(this, r.px_, r.py_);
        }
        break;
    case EventRep::expose:
        w.canvas_->damage_all();
        break;
    case EventRep::wm_delete:
        handler = w.wm_delete_;
        if (handler == nil) Session::instance()->quit();
        break;
    default:
        break;
    }
    if (handler != nil) {
        Event writable_e(e);
        handler->event(writable_e);
    }
}

Handler* Window::target(const Event& e) const {
    EventRep& r = *e.rep();
    if (r.kind_ == EventRep::leave || !r.has_location_) return nil;
    WindowRep& w = *rep_;
    Hit hit(&e);
    w.glyph_->pick(w.canvas_, w.allocation_, 0, hit);
    Handler* h = hit.handler();
    if (h != nil && (e.grabber() == nil || e.type() == Event::key || e.is_grabbing(h))) {
        return h;
    }
    return nil;
}

void Window::grab_pointer(Cursor*) const { if (rep_->widget_) rep_->widget_->grabMouse(); }
void Window::ungrab_pointer() const { if (rep_->widget_) rep_->widget_->releaseMouse(); }

static QColor background_of(WindowRep& w) {
    String v;
    if (w.style_ != nil &&
        (w.style_->find_attribute("background", v) || w.style_->find_attribute("Background", v))) {
        const Color* c = Color::lookup(w.display_, v);
        if (c != nil) return qt_color(c);
    }
    return Qt::white;
}

/* IVQT_GRAB=file: save the first repaired top-level window's pixels to file,
 * with its 2.6 subwindows composited, and exit -- a headless check for
 * programs whose own main() has no grab mode.  IVQT_GRAB_MS waits that long
 * first, for programs that draw on a timer. */
/* IVQT_KEYS=text: once the first top-level window shows, move the pointer
 * to its middle and type text into it after IVQT_KEYS_MS, as a user would
 * -- a headless input check. */
static void type_if_asked(Window* w) {
    static const char* text = getenv("IVQT_KEYS");
    static bool done = false;
    if (text == nullptr || done || w->rep()->toplevel_ != w) return;
    done = true;
    static const char* delay = getenv("IVQT_KEYS_MS");
    QTimer::singleShot(delay != nullptr ? atoi(delay) : 0, [w]() {
        for (const char* c = text; *c != '\0'; ++c) {
            WindowWidget* wid = w->rep()->widget_;
            if (wid == nullptr) return;
            QPoint mid(wid->width() / 2, wid->height() / 2);
            QWidget* under = wid->childAt(mid);
            QWidget* to = under != nullptr ? under : wid;
            QPoint at = to->mapFrom(wid, mid);
            QMouseEvent move(QEvent::MouseMove, at, to->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(to, &move);
            QString s(QChar::fromLatin1(*c));
            QKeyEvent press(QEvent::KeyPress, QKeySequence(s)[0].key(), Qt::NoModifier, s);
            QCoreApplication::sendEvent(to, &press);
            QKeyEvent release(QEvent::KeyRelease, QKeySequence(s)[0].key(), Qt::NoModifier, s);
            QCoreApplication::sendEvent(to, &release);
        }
    });
}

static void grab_if_asked(Window* w) {
    static const char* file = getenv("IVQT_GRAB");
    if (file == nullptr || w->rep()->toplevel_ != w) return;
    static const char* delay = getenv("IVQT_GRAB_MS");
    QTimer::singleShot(delay != nullptr ? atoi(delay) : 0, [w]() {
        WindowWidget* wid = w->rep()->widget_;
        if (wid == nullptr) return;
        QImage img(wid->size() * wid->devicePixelRatioF(), QImage::Format_ARGB32);
        img.setDevicePixelRatio(wid->devicePixelRatioF());
        wid->render(&img);
        exit(img.save(file) ? 0 : 1);
    });
}

void Window::repair() {
    WindowRep& w = *rep_;
    CanvasRep& c = *w.canvas_->rep();
    if (w.widget_ == nullptr || !w.canvas_->start_repair()) return;
    c.painter_->fillRect(QRectF(0, 0, c.pwidth_, c.pheight_), background_of(w));
    w.glyph_->draw(w.canvas_, w.allocation_);
    w.canvas_->finish_repair();
    grab_if_asked(this);
}

void Window::offset_from_toplevel(PixelCoord& dx, PixelCoord& dy) {
    WindowRep& w = *rep_;
    dx = dy = 0;
    if (w.widget_ == nullptr) return;
    QWidget* wid = w.widget_;
    QPoint p = wid->mapTo(wid->window(), QPoint(0, 0));
    dx = p.x();
    dy = p.y();
}

void Window::pposition(IntCoord& left, IntCoord& top) const {
    left = top = 0;
    if (rep_->widget_ == nullptr) return;
    QPoint p = rep_->widget_->mapToGlobal(QPoint(0, 0));
    left = p.x();
    top = p.y();
}

boolean Window::dump(const char* path) const {
    return rep_->widget_ != nullptr && rep_->widget_->grab().save(path, "PNG");
}

void Window::configure() { }

/* as X: the canvas takes the glyph's natural size; the position follows
 * place() and align() */
void Window::default_geometry() {
    WindowRep& w = *rep_;
    const Display& d = *w.display_;
    w.glyph_->request(w.shape_);
    Coord width = w.shape_.requirement(Dimension_X).natural();
    Coord height = w.shape_.requirement(Dimension_Y).natural();
    w.canvas_->size(width, height);
    w.xpos_ = d.to_pixels(w.left_);
    w.ypos_ = d.pheight() - d.to_pixels(w.bottom_) - w.canvas_->pheight();
    if (w.aligned_) {
        w.xpos_ -= d.to_pixels(w.xalign_ * width);
        w.ypos_ += d.to_pixels(w.yalign_ * height);
    }
}

void Window::compute_geometry() { }

void Window::set_attributes() { }
void Window::set_props() { }

void Window::do_map() {
    WindowRep& w = *rep_;
    if (w.host_ != nullptr) {
        w.host_->showMaximized();
    } else {
        if (w.placed_) w.widget_->move(w.xpos_, w.ypos_);
        w.widget_->show();
    }
    w.top()->raise();
    w.mapped_ = true;
    type_if_asked(this);
}

/* ManagedWindow */

class ManagedWindowRep {
public:
    ManagedWindow* icon_ = nullptr;
    Bitmap* icon_bitmap_ = nullptr;
    Bitmap* icon_mask_ = nullptr;
    Window* group_leader_ = nullptr;
    Window* transient_for_ = nullptr;
};

ManagedWindow::ManagedWindow(Glyph* g) : Window(g) { rep_ = new ManagedWindowRep; }
ManagedWindow::~ManagedWindow() { delete rep_; }

void ManagedWindow::icon(ManagedWindow* i) { rep_->icon_ = i; }
ManagedWindow* ManagedWindow::icon() const { return rep_->icon_; }
void ManagedWindow::icon_bitmap(Bitmap* b) { rep_->icon_bitmap_ = b; }
Bitmap* ManagedWindow::icon_bitmap() const { return rep_->icon_bitmap_; }
void ManagedWindow::icon_mask(Bitmap* b) { rep_->icon_mask_ = b; }
Bitmap* ManagedWindow::icon_mask() const { return rep_->icon_mask_; }

void ManagedWindow::iconify() {
    QWidget* wid = Window::rep()->widget_ != nullptr ? Window::rep()->top() : nullptr;
    if (wid != nullptr) wid->showMinimized();
}

void ManagedWindow::deiconify() {
    QWidget* wid = Window::rep()->widget_ != nullptr ? Window::rep()->top() : nullptr;
    if (wid != nullptr) wid->showNormal();
}

static void set_handler(Handler*& slot, Handler* h) {
    Resource::ref(h);
    Resource::unref(slot);
    slot = h;
}

void ManagedWindow::focus_event(Handler* in, Handler* out) {
    set_handler(Window::rep()->focus_in_, in);
    set_handler(Window::rep()->focus_out_, out);
}

void ManagedWindow::wm_delete(Handler* h) { set_handler(Window::rep()->wm_delete_, h); }

void ManagedWindow::resize() {
    default_geometry();
    Window::resize();
}

/* as X: an unsized window gets an inch each way */
void ManagedWindow::compute_geometry() {
    WindowRep& w = *Window::rep();
    Canvas* c = w.canvas_;
    if (c->pwidth() <= 0) c->psize(w.display_->to_pixels(72), c->pheight());
    if (c->pheight() <= 0) c->psize(c->pwidth(), w.display_->to_pixels(72));
}

/* X's XParseGeometry for "WxH+X+Y": the parts given, as X's spec bits */
enum { geom_x = 1, geom_y = 2, geom_w = 4, geom_h = 8, geom_xneg = 16, geom_yneg = 32 };

static unsigned parse_geometry(const char* g, int& x, int& y, int& w, int& h) {
    unsigned spec = 0;
    char* end;
    if (*g == '=') ++g;
    if (*g != '+' && *g != '-' && *g != 'x') {
        w = int(strtol(g, &end, 10));
        if (end != g) { spec |= geom_w; g = end; }
    }
    if (*g == 'x' || *g == 'X') {
        ++g;
        h = int(strtol(g, &end, 10));
        if (end != g) { spec |= geom_h; g = end; }
    }
    if (*g == '+' || *g == '-') {
        bool neg = *g++ == '-';
        x = int(strtol(g, &end, 10));
        if (neg) x = -x;
        if (end != g) { spec |= geom_x | (neg ? geom_xneg : 0); g = end; }
        if (*g == '+' || *g == '-') {
            neg = *g++ == '-';
            y = int(strtol(g, &end, 10));
            if (neg) y = -y;
            if (end != g) spec |= geom_y | (neg ? geom_yneg : 0);
        }
    }
    return spec;
}

/* the title, from the style's "title" or "name", else the session's name */
void ManagedWindow::set_props() {
    WindowRep& w = *Window::rep();
    String v;
    QString title;
    if (w.style_ != nil && (w.style_->find_attribute("title", v) || w.style_->find_attribute("name", v))) {
        title = QString::fromUtf8(v.string(), v.length());
    } else {
        title = QString::fromUtf8(Session::instance()->name());
    }
    if (w.widget_ == nullptr) return;
    QWidget* t = w.top();
    t->setWindowTitle(title);
    Window* over = rep_->transient_for_;
    if (over != nil && over != this && over->bound()) {
        t->winId();                   /* makes the QWindow */
        t->windowHandle()->setTransientParent(over->rep()->top()->window()->windowHandle());
    }
}

ApplicationWindow::ApplicationWindow(Glyph* g) : ManagedWindow(g) { _otherdisplay = nil; }

ApplicationWindow::ApplicationWindow(Glyph* g, const char* display) : ManagedWindow(g) {
    _otherdisplay = display;
}

ApplicationWindow::~ApplicationWindow() { }
/* as X: the "geometry" attribute sizes and places the window */
void ApplicationWindow::compute_geometry() {
    WindowRep& wr = *Window::rep();
    Canvas* c = wr.canvas_;
    Display& d = *wr.display_;
    String v;
    if (wr.style_ != nil && wr.style_->find_attribute("geometry", v)) {
        std::string g(v.string(), v.length());
        int x = 0, y = 0, w = 0, h = 0;
        unsigned spec = parse_geometry(g.c_str(), x, y, w, h);
        if ((spec & (geom_x | geom_y)) == (geom_x | geom_y)) {
            wr.placed_ = true;
            wr.xpos_ = x;
            wr.ypos_ = y;
        }
        if (spec & geom_w) c->psize(w, c->pheight());
        if (spec & geom_h) c->psize(c->pwidth(), h);
        if ((spec & geom_x) && (spec & geom_xneg)) wr.xpos_ = d.pwidth() + x - c->pwidth();
        if ((spec & geom_y) && (spec & geom_yneg)) wr.ypos_ = d.pheight() + y - c->pheight();
    }
    ManagedWindow::compute_geometry();
}
void ApplicationWindow::set_props() { ManagedWindow::set_props(); }
void ApplicationWindow::set_attributes() { }

TopLevelWindow::TopLevelWindow(Glyph* g) : ManagedWindow(g) { }
TopLevelWindow::~TopLevelWindow() { }
void TopLevelWindow::group_leader(Window* w) { ManagedWindow::rep()->group_leader_ = w; }
Window* TopLevelWindow::group_leader() const { return ManagedWindow::rep()->group_leader_; }
void TopLevelWindow::set_props() { ManagedWindow::set_props(); }

TransientWindow::TransientWindow(Glyph* g) : TopLevelWindow(g) { }
TransientWindow::~TransientWindow() { }
void TransientWindow::transient_for(Window* w) { ManagedWindow::rep()->transient_for_ = w; }
Window* TransientWindow::transient_for() const { return ManagedWindow::rep()->transient_for_; }
void TransientWindow::configure() { Window::configure(); }
void TransientWindow::set_attributes() { Window::rep()->flags_ = Qt::Dialog; }

PopupWindow::PopupWindow(Glyph* g) : Window(g) { }
PopupWindow::~PopupWindow() { }
/* ToolTip is Qt's override-redirect window.  Its Popup type would take the
 * pointer, and close itself on a press elsewhere. */
void PopupWindow::set_attributes() { Window::rep()->flags_ = Qt::ToolTip; }

IconWindow::IconWindow(Glyph* g) : ManagedWindow(g) { }
IconWindow::~IconWindow() { }
void IconWindow::do_map() { }
