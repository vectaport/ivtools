// Checks that input reaches 2.6 Interactors by X's rules: bubbling to the
// nearest window that selects an event, crossings and motion while a button
// is held, and keys going to the pointer's window.  Also a selection's text.

#include <Dispatch/dispatcher.h>
#include <Dispatch/iohandler.h>
#include <InterViews/display.h>
#include <InterViews/event.h>
#include <InterViews/selection.h>
#include <InterViews/window.h>
#include <OS/string.h>
#include <InterViews/box.h>
#include <InterViews/input.h>
#include <InterViews/interactor.h>
#include <InterViews/style.h>
#include <InterViews/glyph.h>
#include <InterViews/hit.h>
#include <InterViews/scene.h>
#include <InterViews/sensor.h>
#include <InterViews/shape.h>
#include <InterViews/world.h>

#include "qtguiapp.h"
#include <QElapsedTimer>
#include <QTest>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <stdio.h>
#include <string>

#include "qtwindowrep.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

/* the events handled, as "name:event" words */
std::string seen;
IntCoord seen_x;        /* where the last one was */

void record(const char* who, const Event& e) {
    const char* what = e.eventType == DownEvent ? "down" : e.eventType == UpEvent ? "up"
        : e.eventType == MotionEvent ? "motion" : e.eventType == EnterEvent ? "enter"
        : e.eventType == LeaveEvent ? "leave" : e.eventType == KeyEvent ? "key" : "other";
    seen_x = e.x;
    if (!seen.empty()) seen += " ";
    bool right = (e.eventType == DownEvent || e.eventType == UpEvent) && e.button == RIGHTMOUSE;
    seen += std::string(who) + ":" + (right ? "right-" : "") + what;
}

/* a 60x40 window of its own, listening through the sensor it is given */
class Pad : public Interactor {
public:
    Pad(const char* name, Sensor* s) : name_(name) { input_ = s; }
    virtual void Handle(Event& e) { record(name_, e); }
    QWidget* widget() { return GetCanvas()->window()->rep()->widget_; }
protected:
    virtual void Reconfig() { shape->Rect(60, 40); shape->Rigid(); }
private:
    const char* name_;
};

/* a window around others */
class Around : public MonoScene {
public:
    Around(Interactor* i, Sensor* s) { Insert(i); input_ = s; }
    virtual void Handle(Event& e) { record("around", e); }
};

Sensor* sensor(bool crossings, bool keys) {
    Sensor* s = new Sensor;
    s->Catch(DownEvent);
    s->Catch(UpEvent);
    s->Catch(MotionEvent);
    if (crossings) {
        s->Catch(EnterEvent);
        s->Catch(LeaveEvent);
    }
    if (keys) s->Catch(KeyEvent);
    return s;
}

World* world;
Around* around;
Pad *deaf, *left, *right;

/* what has arrived since the last call; QTest pumps, so the Session hands
 * events to Handle() as they come */
std::string take() {
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
    std::string got;
    got.swap(seen);
    return got;
}

void expect(const std::string& want, const char* what) {
    std::string got = take();
    check(got == want, what);
    if (got != want) printf("      expected \"%s\", got \"%s\"\n", want.c_str(), got.c_str());
}

/* on a press, polls the pointer until the button is up, as a text field's
 * selection does */
class Poller : public Pad {
public:
    Poller() : Pad("poller", sensor(false, false)) { }
    virtual void Handle(Event& e) {
        if (e.eventType != DownEvent) return;
        QElapsedTimer t;
        t.start();
        do Poll(e); while (e.leftmouse && t.elapsed() < 5000);
        released = !e.leftmouse;
        ran_during = ran;
    }
    bool released = false, ran_during = false;
    static bool ran;
};

bool Poller::ran = false;

class Alarm : public IOHandler {
public:
    virtual void timerExpired(long, long) { Poller::ran = true; }
};

/* a 60x40 area that takes the pointer */
class Area : public Glyph {
public:
    virtual void request(Requisition& r) const {
        r.require(Dimension_X, Requirement(60));
        r.require(Dimension_Y, Requirement(40));
    }
    virtual void allocate(Canvas* c, const Allocation& a, Extension& ext) { ext.merge(c, a); }
    virtual void pick(Canvas*, const Allocation& a, int depth, Hit& h) {
        if (h.left() < a.right() && h.right() >= a.left()
            && h.bottom() < a.top() && h.top() >= a.bottom()) h.target(depth, this, 0);
    }
};

/* asks for the selection when pressed, as a text field does */
class Asker : public InputHandler {
public:
    Asker(Glyph* g, Style* s) : InputHandler(g, s) { }
    virtual void press(const Event& e) {
        world->display()->primary_selection()->request_text(canvas()->window(), e);
    }
    virtual void selection_notify(const Event&) { ++notified; }
    int notified = 0;
};

class Convert : public SelectionHandler {
public:
    virtual void handle(SelectionManager* s) { s->put_value("selected", 8); }
};

}

int input_test() {
    static char name[] = "inputtest";
    static char* argv[] = { name, nullptr };
    int argc = 1;
    world = new World("inputtest", argc, argv);
    deaf = new Pad("deaf", nil);
    left = new Pad("left", sensor(true, false));
    right = new Pad("right", sensor(true, true));
    Poller* poller = new Poller;
    around = new Around(new HBox(deaf, left, right, poller), sensor(false, true));
    world->InsertApplication(around);
    take();

    QWidget* top = left->widget()->window();
    QWindow* w = top->windowHandle();
    auto in = [&](Pad* p) { return p->widget()->mapTo(top, QPoint(30, 20)); };
    auto move = [&](const QPoint& p) { QTest::mouseMove(w, p); };

    move(in(deaf));
    take();
    QTest::mousePress(w, Qt::LeftButton, {}, in(deaf));
    QTest::mouseRelease(w, Qt::LeftButton, {}, in(deaf));
    expect("around:down around:up", "a window that listens for nothing passes a click outward");

    move(in(left));
    expect("left:enter left:motion", "the pointer enters a window that listens for it");
    QTest::mousePress(w, Qt::LeftButton, {}, in(left));
    expect("left:down", "a press stops at the window that selects it");
    move(in(right));
    expect("left:leave right:enter right:motion", "crossings and motion follow a held pointer");
    QTest::keyClick(w, Qt::Key_A);
    expect("right:key", "a key goes to the pointer's window");
    move(in(right) + QPoint(1000, 1000));
    expect("right:leave left:motion", "outside every window, a held pointer is the pressed one's");
    move(in(left));
    expect("left:enter left:motion", "a held pointer comes back in");
    QTest::mouseRelease(w, Qt::LeftButton, {}, in(left));
    expect("left:up", "the release goes to the window it is over");
    QTest::mouseDClick(w, Qt::LeftButton, {}, in(left));
    expect("left:down left:up left:down left:up", "a double click is two presses");
    QTest::keyClick(w, Qt::Key_A);
    expect("around:key", "a key the pointer's window doesn't select goes outward");

    QPointingDevice* screen = QTest::createTouchDevice();
    auto put = [&](int id, const QPoint& p) { QTest::touchEvent(w, screen).press(id, p); };
    auto lift = [&](int id, const QPoint& p) { QTest::touchEvent(w, screen).release(id, p); };
    QPoint l = in(left), near = l + QPoint(20, 0);
    put(0, l);
    expect("", "a finger waits for another");
    lift(0, l);
    expect("left:down left:up", "a tap is a left click");
    put(0, l);
    QTest::qWait(150);
    expect("left:down", "a finger that stays presses the button");
    QTest::touchEvent(w, screen).move(0, near);
    lift(0, near);
    expect("left:motion left:up", "a finger drags");
    put(0, l);
    QTest::touchEvent(w, screen).stationary(0).press(1, near);
    QTest::touchEvent(w, screen).stationary(1).release(0, l);
    expect("", "two fingers wait to lift");
    lift(1, near);
    expect("left:motion left:right-down left:right-up", "a tap with two fingers is a right click");
    check(seen_x == 40, "it lands midway between them");
    put(0, l);
    QTest::touchEvent(w, screen).stationary(0).press(1, near);
    QTest::touchEvent(w, screen).move(0, near).move(1, l);
    QTest::touchEvent(w, screen).release(0, near).release(1, l);
    expect("", "a drag with two fingers is nothing");

    move(in(poller));
    take();
    Alarm alarm;
    Dispatcher::instance().startTimer(0, 20000, &alarm);
    QTimer::singleShot(100, [&]() { QTest::mouseRelease(w, Qt::LeftButton, {}, in(poller)); });
    QTest::mousePress(w, Qt::LeftButton, {}, in(poller));
    take();
    check(poller->released, "polling sees the button released");
    QTest::qWait(50);
    check(!poller->ran_during && Poller::ran, "a Dispatcher timer waits until polling is over");

    SelectionManager* s = world->display()->primary_selection();
    s->own(new Convert);
    CopyString text;
    Event e;
    s->request_text(left->GetCanvas()->window(), e);
    bool notified = false;
    e.display(world->display());
    while (!notified && world->read(0, 20000, e)) notified = e.type() == Event::selection_notify;
    check(notified && s->requested_text(left->GetCanvas()->window(), text) && text == "selected",
          "a selection's owner supplies its text");

    Asker* asker = new Asker(new Area, world->style());
    Window* aw = new ApplicationWindow(asker);
    aw->map();
    take();
    QWidget* a = aw->rep()->widget_;
    QPoint mid = a->rect().center();
    auto click = [&]() {
        QMouseEvent down(QEvent::MouseButtonPress, mid, a->mapToGlobal(mid),
            Qt::MiddleButton, Qt::MiddleButton, {});
        QMouseEvent up(QEvent::MouseButtonRelease, mid, a->mapToGlobal(mid),
            Qt::MiddleButton, Qt::NoButton, {});
        QCoreApplication::sendEvent(a, &down);
        QCoreApplication::sendEvent(a, &up);
    };
    click();
    while (world->read(0, 20000, e)) e.handle();
    check(asker->notified == 1, "a selection reaches its asker after a quick click's release");
    click();
    world->read(0, 20000, e);
    e.handle();
    asker->undraw();
    while (world->read(0, 20000, e)) e.handle();
    check(asker->notified == 1, "a selection isn't delivered to an asker that has gone");
    delete aw;

    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    fflush(stdout);
    return failures == 0 ? 0 : 1;
}
