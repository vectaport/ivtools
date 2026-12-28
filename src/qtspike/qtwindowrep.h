/*
 * WindowRep and DisplayRep for the Qt spike: the state InterViews' Window and
 * Display keep, with a QWidget where IV-X11/xwindow.c keeps an X window.
 */

#ifndef qtspike_windowrep_h
#define qtspike_windowrep_h

#include <InterViews/geometry.h>
#include <QWidget>
#include <vector>

#include "qteventrep.h"

class Canvas;
class Cursor;
class Display;
class Glyph;
class Handler;
class SelectionManager;
class Style;
class Window;

/* The widget behind a bound Window.  Input, resizes, exposure and the close
 * box all become Events queued on the Display, as an X server's would.
 *
 * Input is routed by X's rules rather than Qt's, since 2.6 controls and menus
 * are written to them.  An event goes to the deepest window under the pointer
 * that selects it, looking outward from the one the pointer is in.  While a
 * button is down, windows other than the pressed one still get motion and
 * crossings, and the pressed one gets what lands on none of ours. */
/* makes touches into mouse events */
void qt_touch_install();

class WindowWidget : public QWidget, public QtEventTarget {
public:
    WindowWidget(Window*, QWidget* parent);
    virtual ~WindowWidget();

    virtual Handler* target(const Event&);
    virtual QWidget* widget() { return this; }

    Window* window() const { return window_; }
    void detach();
    static bool over(const QPoint& global) { return at(global) != nullptr; }

    /* tell h that text it asked a selection for has arrived */
    void notify_selection(Handler* h) { post(EventRep::selection, h); }
protected:
    virtual bool event(QEvent*);
    virtual void paintEvent(QPaintEvent*);
    virtual void resizeEvent(QResizeEvent*);
    virtual void closeEvent(QCloseEvent*);
private:
    void post(EventRep::Kind, Handler* = nullptr);
    void deliver(const Event&);
    WindowWidget* outer() const;
    WindowWidget* selecting(EventRep::Kind);
    static WindowWidget* at(const QPoint& global);
    static void cross(WindowWidget* to, const Event&);
    void pointer(const Event&);
    void key(const Event&);

    Window* window_;

    static WindowWidget* inside_;     /* the pointer's window */
    static WindowWidget* pressed_;    /* the one a held button went down in */
    static QPoint last_;              /* the pointer, in global pixels */
};

class WindowRep {
public:
    Window* window_ = nullptr;
    Glyph* glyph_ = nullptr;
    Style* style_ = nullptr;
    Display* display_ = nullptr;
    Canvas* canvas_ = nullptr;
    Requisition shape_;
    Allocation allocation_;
    Cursor* cursor_ = nullptr;
    std::vector<Cursor*> cursor_stack_;

    Coord left_ = 0, bottom_ = 0;
    float xalign_ = 0, yalign_ = 0;
    bool placed_ = false, aligned_ = false;

    /* pixel position within the parent widget, for a 2.6 subwindow */
    int xpos_ = 0, ypos_ = 0;
    Window* toplevel_ = nullptr;

    WindowWidget* widget_ = nullptr;
    QWidget* host_ = nullptr;         /* holds widget_ inside the safe area */
    Qt::WindowFlags flags_ = Qt::Window;
    unsigned long event_mask_ = ~0UL; /* the events it selects, in X's bits */

    /* the widget the window system sees: host_ if any, else widget_ */
    QWidget* top() const;
    bool mapped_ = false;
    bool sized_ = false;

    Handler* focus_in_ = nullptr;
    Handler* focus_out_ = nullptr;
    Handler* wm_delete_ = nullptr;

    /* create the widget, under parent when nested in another window */
    void do_bind(Window*, QWidget* parent, int x, int y);
    void unbind();

    /* canvas to pw x ph, the glyph reallocated to it, all of it damaged */
    void resize(Window*, int pw, int ph);
};

class DisplayRep {
public:
    Style* style_ = nullptr;
    std::vector<Window*> damaged_;
    std::vector<SelectionManager*> selections_;
    int pipe_[2] = { -1, -1 };
    int pending_bytes_ = 0;

    /* queue e and make the display's fd readable */
    void post(const Event& e);
};

#endif
