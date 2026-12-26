/*
 * EventRep for the Qt spike: a Qt input event reduced to what Event's
 * methods answer.  Plain data, since Event copies its rep by assignment.
 * Modifier and button bits keep X's numbering, as keysyms do.
 */

#ifndef qtspike_eventrep_h
#define qtspike_eventrep_h

#include <InterViews/coord.h>
#include <InterViews/event.h>

class QEvent;
class QWidget;

/* what InterViews' Window::target does, for a widget hosting a Glyph tree */
class QtEventTarget {
public:
    virtual ~QtEventTarget() { }
    virtual Handler* target(const Event&) = 0;
    virtual QWidget* widget() = 0;
};

enum {
    qt_ShiftMask = 1 << 0, qt_LockMask = 1 << 1, qt_ControlMask = 1 << 2,
    qt_Mod1Mask = 1 << 3, qt_Mod4Mask = 1 << 6,
    qt_Button1Mask = 1 << 8, qt_Button2Mask = 1 << 9, qt_Button3Mask = 1 << 10
};

/* X's event mask bits, which a Sensor's masks are built from */
enum {
    qt_KeyPressMask = 1 << 0, qt_KeyReleaseMask = 1 << 1,
    qt_ButtonPressMask = 1 << 2, qt_ButtonReleaseMask = 1 << 3,
    qt_EnterWindowMask = 1 << 4, qt_LeaveWindowMask = 1 << 5,
    qt_PointerMotionMask = 1 << 6
};

class EventRep {
public:
    enum Kind {
        none, motion, down, up, key, key_release, enter, leave,
        selection, expose, configure, wm_delete    /* window events, for Window::receive */
    };

    Kind kind_;
    unsigned long time_;
    Display* display_;
    Window* window_;
    QtEventTarget* target_;
    Handler* handler_;          /* who gets the event, whatever is grabbed */
    bool has_location_;
    int px_, py_;               /* widget pixels, top-left origin */
    int root_px_, root_py_;
    int pheight_;
    unsigned int state_;
    EventButton button_;
    unsigned char keycode_;
    unsigned long keysym_[2];   /* unshifted, shifted */
    char text_[8];
    unsigned int textlen_;
};

/* fill e from a Qt input event delivered to t's widget; false if not input */
bool qt_event_from(Event& e, const QEvent* qe, QtEventTarget* t, int last_px, int last_py);

/* the queue Event::read() takes from; a host feeds it while a reader waits */
bool qt_event_reading();
void qt_event_post(const Event&);
bool qt_event_take(Event&);
/* the handler now being given an event, if any */
Handler* qt_event_handling();
/* drops queued events bound for a window or target about to go away */
void qt_event_forget(Window*, QtEventTarget*);
/* drops queued events addressed to a handler about to go away */
void qt_event_forget(Handler*);

/* Once a Display is open, Event::read() goes through the Session, as on X. */
extern int qt_displays_open;

#endif
