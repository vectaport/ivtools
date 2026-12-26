// Checks Qt input as InterViews Events: picking a Handler from the Glyph
// tree, X's button-state and keysym conventions, a grab, and a Unidraw-style
// drag loop that reads its events synchronously while the window repaints.

#include <InterViews/background.h>
#include <InterViews/canvas.h>
#include <InterViews/color.h>
#include <InterViews/event.h>
#include <InterViews/glyph.h>
#include <InterViews/handler.h>
#include <InterViews/hit.h>
#include <InterViews/layout.h>
#include <InterViews/polyglyph.h>
#include <keysyms.h>

#include "qtguiapp.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QEventLoop>
#include <QTimer>

#include <stdio.h>
#include <string>
#include <vector>

#include "glyphwidget.h"

static int failures = 0;

static void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

struct Seen {
    EventType type;
    Coord x, y;
    EventButton button;
    bool left_down, shift, control;
    unsigned long keysym;
    std::string text;
};

static Seen seen_of(const Event& e) {
    Seen s;
    s.type = e.type();
    s.x = e.pointer_x();
    s.y = e.pointer_y();
    s.button = e.pointer_button();
    s.left_down = e.left_is_down();
    s.shift = e.shift_is_down();
    s.control = e.control_is_down();
    s.keysym = e.keysym();
    char buf[8];
    unsigned int n = e.mapkey(buf, sizeof(buf));
    s.text.assign(buf, n);
    return s;
}

static GlyphWidget* widget_ = nil;

/* A fixed-size box that picks itself, so it receives events. */
class PickBox : public Glyph {
public:
    PickBox(Handler* h, const Color* c) : handler_(h), color_(c) {
        Resource::ref(handler_);
        Resource::ref(color_);
    }
    virtual void request(Requisition& r) const {
        r.require_x(Requirement(80, 0, 0, 0));
        r.require_y(Requirement(40, 0, 0, 0));
    }
    virtual void allocate(Canvas*, const Allocation& a, Extension& ext) {
        alloc = a;
        ext.merge(nil, a);
    }
    virtual void draw(Canvas* c, const Allocation& a) const {
        c->fill_rect(a.left(), a.bottom(), a.right(), a.top(), color_);
    }
    virtual void pick(Canvas*, const Allocation& a, int depth, Hit& h) {
        Coord x = h.left(), y = h.bottom();
        if (x >= a.left() && x < a.right() && y >= a.bottom() && y < a.top()) {
            h.target(depth, this, 0, handler_);
        }
    }
    /* widget pixel at the box's center */
    int cx() const { return int((alloc.left() + alloc.right()) / 2); }
    int cy() const { return widget_->height() - int((alloc.bottom() + alloc.top()) / 2); }

    Allocation alloc;
private:
    Handler* handler_;
    const Color* color_;
};

/* Records what it gets; grabs the pointer from press to release. */
class Recorder : public Handler {
public:
    virtual boolean event(Event& e) {
        seen.push_back(seen_of(e));
        if (e.type() == Event::down) e.grab(this);
        if (e.type() == Event::up) e.ungrab(this);
        return true;
    }
    std::vector<Seen> seen;
};

/* A manipulator's drag loop: on press, read events until the release,
 * damaging the canvas on every motion as a rubberband would. */
class Dragger : public Handler {
public:
    Dragger() : presses(0), motions(0), paints_during(0), end_x(0), end_y(0) { }
    virtual boolean event(Event& e) {
        if (e.type() != Event::down) return true;
        ++presses;
        int before = widget_->paints();
        Event r;
        do {
            r.read();
            if (r.type() == Event::motion) {
                ++motions;
                widget_->canvas()->damage(0, 0, widget_->width(), widget_->height());
            }
        } while (r.type() != Event::up);
        paints_during = widget_->paints() - before;
        end_x = r.pointer_x();
        end_y = r.pointer_y();
        return true;
    }
    int presses, motions, paints_during;
    Coord end_x, end_y;
};

static void mouse(QEvent::Type t, int px, int py, Qt::MouseButton b, Qt::MouseButtons held) {
    QPointF local(px, py);
    QPointF global = widget_->mapToGlobal(local);
    QCoreApplication::postEvent(widget_, new QMouseEvent(t, local, global, b, held, Qt::NoModifier));
}

static void key(int k, Qt::KeyboardModifiers m, const QString& text) {
    QCoreApplication::postEvent(widget_, new QKeyEvent(QEvent::KeyPress, k, m, text));
    QCoreApplication::postEvent(widget_, new QKeyEvent(QEvent::KeyRelease, k, m, text));
}

static void settle() {
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
}

static bool near(Coord a, int b) { return a > b - 1.5f && a < b + 1.5f; }

int event_test() {
    setvbuf(stdout, nil, _IOLBF, 0);
    LayoutKit& layout = *LayoutKit::instance();
    Recorder* rec = new Recorder;
    Dragger* drag = new Dragger;
    PickBox* left = new PickBox(rec, new Color(0.8f, 0.2f, 0.2f));
    PickBox* right = new PickBox(drag, new Color(0.2f, 0.2f, 0.8f));
    PolyGlyph* row = layout.hbox(left, layout.hglue(40, 0, 0), right);
    Glyph* root = new Background(layout.margin(row, 10), new Color(1.0f, 1.0f, 1.0f));

    GlyphWidget w(root);
    widget_ = &w;
    w.show();
    w.repaint();
    settle();
    int lx = left->cx(), ly = left->cy(), rx = right->cx(), ry = right->cy();
    printf("      widget %dx%d, left box at (%d,%d), right box at (%d,%d)\n",
           w.width(), w.height(), lx, ly, rx, ry);

    {   // a click picks the box under the pointer
        rec->seen.clear();
        mouse(QEvent::MouseButtonPress, lx, ly, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, lx, ly, Qt::LeftButton, Qt::NoButton);
        settle();
        bool ok = rec->seen.size() == 2 && rec->seen[0].type == Event::down &&
            rec->seen[1].type == Event::up;
        check(ok, "press and release on the left box reached its Handler");
        if (ok) {
            check(near(rec->seen[0].x, lx) && near(rec->seen[0].y, w.height() - ly),
                  "pointer_x/y are points from the bottom-left");
            check(rec->seen[0].button == Event::left, "pointer_button() is left");
            check(!rec->seen[0].left_down && rec->seen[1].left_down,
                  "left_is_down() is X's before-the-event state: false on press, true on release");
        }
    }

    {   // nothing picked, nothing handled
        rec->seen.clear();
        int gx = (lx + rx) / 2;
        mouse(QEvent::MouseButtonPress, gx, ly, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, gx, ly, Qt::LeftButton, Qt::NoButton);
        settle();
        check(rec->seen.empty() && drag->presses == 0, "a click on the glue between reached no Handler");
    }

    {   // a grab keeps motion and the release after leaving the box
        rec->seen.clear();
        mouse(QEvent::MouseButtonPress, lx, ly, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, rx, ry, Qt::NoButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, rx, ry, Qt::LeftButton, Qt::NoButton);
        settle();
        check(rec->seen.size() == 3 && rec->seen[1].type == Event::motion &&
              rec->seen[2].type == Event::up && drag->presses == 0,
              "grab on press kept motion and release over the other box");
    }

    {   // a synchronous drag loop, with repaints delivered inside it
        // spaced 30ms apart, as a hand would; posted together, the release
        // would arrive before the repaint the first motion asked for
        mouse(QEvent::MouseButtonPress, rx - 20, ry, Qt::LeftButton, Qt::LeftButton);
        for (int i = 0; i < 3; ++i) {
            int mx = rx - 10 + 10 * i;
            QTimer::singleShot(30 * (i + 1), [=]() {
                mouse(QEvent::MouseMove, mx, ry, Qt::NoButton, Qt::LeftButton);
            });
        }
        QTimer::singleShot(120, [=]() {
            mouse(QEvent::MouseButtonRelease, rx + 20, ry + 5, Qt::LeftButton, Qt::NoButton);
        });
        QEventLoop until;
        QTimer::singleShot(400, &until, &QEventLoop::quit);
        until.exec();
        settle();
        check(drag->presses == 1 && drag->motions == 3, "drag loop read 3 motions by Event::read()");
        check(near(drag->end_x, rx + 20) && near(drag->end_y, w.height() - (ry + 5)),
              "drag loop's release carries the release point");
        check(drag->paints_during > 0, "the widget repainted inside the drag loop");
        printf("      %d paints during the drag\n", drag->paints_during);
    }

    {   // keys go to the Handler under the pointer, in X's keysyms
        mouse(QEvent::MouseMove, lx, ly, Qt::NoButton, Qt::NoButton);
        settle();
        rec->seen.clear();
        key(Qt::Key_A, Qt::NoModifier, "a");
        key(Qt::Key_A, Qt::ShiftModifier, "A");
        key(Qt::Key_A, Qt::ControlModifier, "");
        key(Qt::Key_Return, Qt::NoModifier, "\r");
        key(Qt::Key_Enter, Qt::KeypadModifier, "\r");
        key(Qt::Key_F5, Qt::NoModifier, "");
        key(Qt::Key_Left, Qt::NoModifier, "");
        key(Qt::Key_Exclam, Qt::ShiftModifier, "!");
        key(Qt::Key_Shift, Qt::ShiftModifier, "");
        settle();
        std::vector<Seen> keys;
        for (auto& s : rec->seen) if (s.type == Event::key) keys.push_back(s);
        check(keys.size() == 9, "9 key presses reached the Handler under the pointer, releases not as keys");
        if (keys.size() == 9) {
            check(keys[0].keysym == XK_a && keys[0].text == "a", "a: XK_a, mapkey \"a\"");
            check(keys[1].keysym == XK_A && keys[1].shift && keys[1].text == "A", "Shift+a: XK_A, shift_is_down, \"A\"");
            check(keys[2].keysym == XK_a && keys[2].control && keys[2].text == "\x01",
                  "Ctrl+a: XK_a, control_is_down, mapkey ^A");
            check(keys[3].keysym == XK_Return, "Return: XK_Return");
            check(keys[4].keysym == XK_KP_Enter, "keypad Enter: XK_KP_Enter");
            check(keys[5].keysym == XK_F5, "F5: XK_F5");
            check(keys[6].keysym == XK_Left, "Left: XK_Left");
            check(keys[7].keysym == 0x21 && keys[7].text == "!", "Shift+1: 0x21 (exclam)");
            check(keys[8].keysym >= XK_Shift_L && keys[8].keysym <= XK_Hyper_R,
                  "Shift itself: a keysym in XK_Shift_L..XK_Hyper_R, as comeditor.c tests");
        }
    }

    printf("%s\n", failures ? "event test FAILED" : "event test passed");
    return failures ? 1 : 0;
}

/** --event-demo: the same pieces in a window to try by hand **/

#include <InterViews/brush.h>
#include <InterViews/font.h>

static void demo_text(Canvas* c, const Font* f, const Color* ink, Coord x, Coord y, const std::string& s) {
    for (char ch : s) {
        Coord w = f->width((long)(unsigned char)ch);
        c->character(f, (long)(unsigned char)ch, w, ink, x, y);
        x += w;
    }
}

/* Click to toggle its color; keys typed over it are shown inside it. */
class ToggleBox : public Glyph, public Handler {
public:
    ToggleBox() : on_(false) {
        font_ = new Font("Helvetica 12");
        ink_ = new Color(0.0f, 0.0f, 0.0f);
        off_ = new Color(0.85f, 0.3f, 0.3f);
        lit_ = new Color(0.3f, 0.75f, 0.35f);
        Resource::ref(font_); Resource::ref(ink_); Resource::ref(off_); Resource::ref(lit_);
        last_ = "click me, or type with the pointer here";
        /* Event::handle() refs and unrefs its Handler around each event */
        static_cast<Handler*>(this)->ref();
    }
    virtual void request(Requisition& r) const {
        r.require_x(Requirement(320, 0, 0, 0));
        r.require_y(Requirement(60, 0, 0, 0));
    }
    virtual void allocate(Canvas*, const Allocation& a, Extension& ext) { ext.merge(nil, a); }
    virtual void draw(Canvas* c, const Allocation& a) const {
        c->fill_rect(a.left(), a.bottom(), a.right(), a.top(), on_ ? lit_ : off_);
        demo_text(c, font_, ink_, a.left() + 8, a.bottom() + 24, last_);
    }
    virtual void pick(Canvas*, const Allocation& a, int depth, Hit& h) {
        Coord x = h.left(), y = h.bottom();
        if (x >= a.left() && x < a.right() && y >= a.bottom() && y < a.top()) {
            h.target(depth, this, 0, this);
        }
    }
    virtual boolean event(Event& e) {
        if (e.type() == Event::down) {
            on_ = !on_;
            char buf[80];
            snprintf(buf, sizeof(buf), "%s at (%.0f, %.0f) points",
                     e.pointer_button() == Event::left ? "left press" :
                     e.pointer_button() == Event::middle ? "middle press" : "right press",
                     e.pointer_x(), e.pointer_y());
            last_ = buf;
        } else if (e.type() == Event::key) {
            char text[8];
            unsigned int n = e.mapkey(text, sizeof(text));
            char buf[80];
            snprintf(buf, sizeof(buf), "keysym 0x%lx%s%s%s%s", e.keysym(),
                     e.shift_is_down() ? " shift" : "", e.control_is_down() ? " control" : "",
                     e.meta_is_down() ? " meta" : "",
                     (n == 1 && text[0] >= 0x20 && text[0] < 0x7f) ? (std::string("  '") + text[0] + "'").c_str() : "");
            last_ = buf;
        } else {
            return true;
        }
        printf("%s\n", last_.c_str());
        widget_->canvas()->damage(0, 0, widget_->width(), widget_->height());
        return true;
    }
private:
    bool on_;
    std::string last_;
    const Font* font_;
    const Color* ink_;
    const Color* off_;
    const Color* lit_;
};

/* Press and drag to rubberband a line; it stays on release.  The drag is a
 * synchronous Event::read() loop, as in Unidraw's manipulators. */
class SketchBox : public Glyph, public Handler {
public:
    SketchBox() : dragging_(false) {
        paper_ = new Color(0.97f, 0.97f, 0.92f);
        ink_ = new Color(0.1f, 0.1f, 0.5f);
        rubber_ = new Color(0.8f, 0.4f, 0.0f);
        brush_ = new Brush(2.0);
        dashed_ = new Brush(0xf0f0, 1.0);
        Resource::ref(paper_); Resource::ref(ink_); Resource::ref(rubber_);
        Resource::ref(brush_); Resource::ref(dashed_);
        static_cast<Handler*>(this)->ref();
    }
    virtual void request(Requisition& r) const {
        r.require_x(Requirement(320, 0, 0, 0));
        r.require_y(Requirement(200, 0, 0, 0));
    }
    virtual void allocate(Canvas*, const Allocation& a, Extension& ext) { ext.merge(nil, a); }
    virtual void draw(Canvas* c, const Allocation& a) const {
        c->fill_rect(a.left(), a.bottom(), a.right(), a.top(), paper_);
        for (auto& l : lines_) c->line(l[0], l[1], l[2], l[3], ink_, brush_);
        if (dragging_) c->line(x0_, y0_, x1_, y1_, rubber_, dashed_);
    }
    virtual void pick(Canvas*, const Allocation& a, int depth, Hit& h) {
        Coord x = h.left(), y = h.bottom();
        if (x >= a.left() && x < a.right() && y >= a.bottom() && y < a.top()) {
            h.target(depth, this, 0, this);
        }
    }
    virtual boolean event(Event& e) {
        if (e.type() != Event::down) return true;
        x0_ = x1_ = e.pointer_x();
        y0_ = y1_ = e.pointer_y();
        dragging_ = true;
        int motions = 0;
        Event r;
        do {
            r.read();
            x1_ = r.pointer_x();
            y1_ = r.pointer_y();
            if (r.type() == Event::motion) ++motions;
            widget_->canvas()->damage(0, 0, widget_->width(), widget_->height());
        } while (r.type() != Event::up);
        dragging_ = false;
        lines_.push_back({x0_, y0_, x1_, y1_});
        printf("line (%.0f,%.0f)-(%.0f,%.0f) after %d motions read in the drag loop\n",
               x0_, y0_, x1_, y1_, motions);
        widget_->canvas()->damage(0, 0, widget_->width(), widget_->height());
        return true;
    }
private:
    bool dragging_;
    Coord x0_, y0_, x1_, y1_;
    std::vector<std::vector<Coord> > lines_;
    const Color* paper_;
    const Color* ink_;
    const Color* rubber_;
    const Brush* brush_;
    const Brush* dashed_;
};

int event_demo(const char* grab) {
    setvbuf(stdout, nil, _IOLBF, 0);
    LayoutKit& layout = *LayoutKit::instance();
    Glyph* root = new Background(
        layout.margin(layout.vbox(new ToggleBox, layout.vglue(10, 0, 0), new SketchBox), 10),
        new Color(1.0f, 1.0f, 1.0f));
    GlyphWidget* w = new GlyphWidget(root);
    widget_ = w;
    w->setWindowTitle("qtspike: InterViews Events from Qt input");
    if (grab != nil) {
        /* headless smoke run: a click, a key and a drag, then the picture */
        w->show();
        w->repaint();
        int h = w->height();
        auto at = [&](QEvent::Type t, int x, int y, Qt::MouseButton b, Qt::MouseButtons held) {
            QPointF p(x, y);
            QCoreApplication::postEvent(w, new QMouseEvent(t, p, w->mapToGlobal(p), b, held, Qt::NoModifier));
        };
        at(QEvent::MouseButtonPress, 60, 40, Qt::LeftButton, Qt::LeftButton);
        at(QEvent::MouseButtonRelease, 60, 40, Qt::LeftButton, Qt::NoButton);
        at(QEvent::MouseMove, 60, 40, Qt::NoButton, Qt::NoButton);
        QCoreApplication::postEvent(w, new QKeyEvent(QEvent::KeyPress, Qt::Key_Q, Qt::ShiftModifier, "Q"));
        at(QEvent::MouseButtonPress, 60, h - 40, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i) {
            QTimer::singleShot(30 * i, [=]() { at(QEvent::MouseMove, 60 + 50 * i, h - 40 - 30 * i, Qt::NoButton, Qt::LeftButton); });
        }
        QTimer::singleShot(150, [=]() { at(QEvent::MouseButtonRelease, 260, h - 160, Qt::LeftButton, Qt::NoButton); });
        QEventLoop until;
        QTimer::singleShot(400, &until, &QEventLoop::quit);
        until.exec();
        return w->grab().save(grab) ? 0 : 1;
    }
    w->show();
    return qApp->exec();
}
