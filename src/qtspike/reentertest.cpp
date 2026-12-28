// Reenters the Qt bridge from inside its own callbacks: handlers that pump a
// nested Dispatcher::dispatch(), as update() does, and that tear down fds,
// timers, the dispatcher or the window while a caller is still on the stack.
// Meant to run under AddressSanitizer; a pass line only says the scenario
// finished, ASan says whether it did so without touching freed memory.

#include "qtdispatcher.h"
#include "glyphwidget.h"

#include <Dispatch/iohandler.h>
#include <InterViews/canvas.h>
#include <InterViews/event.h>
#include <InterViews/glyph.h>
#include <InterViews/handler.h>
#include <InterViews/hit.h>

#include "qtguiapp.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>

#include <stdio.h>
#include <unistd.h>

// Test classes stay file-local; dispatchtest.cpp has its own Reader and Ticker.
namespace {

static int failures = 0;

static void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

/* update()-style nested pump: returns once any IOHandler runs or ms pass */
static void pump(long ms) {
    long sec = 0, usec = ms * 1000;
    Dispatcher::instance().dispatch(sec, usec);
}

static void spin(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, ms);
}

static void flush_deletes() {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

static bool put(int fd) { return ::write(fd, "x", 1) == 1; }

static void take(int fd) {
    char c;
    if (::read(fd, &c, 1) != 1) perror("read");
}

/* Reads a byte, then pumps; the pump can call it again for the next byte. */
class Nester : public IOHandler {
public:
    Nester(int limit) : limit_(limit), depth(0), deepest(0), calls(0) { }
    virtual int inputReady(int fd) {
        take(fd);
        ++calls;
        ++depth;
        if (depth > deepest) deepest = depth;
        if (depth < limit_) pump(200);
        --depth;
        return 0;
    }
    int limit_, depth, deepest, calls;
};

/* Signals a second pipe, pumps until that pipe's handler runs, and
 * optionally pumps again afterward. */
class Caller : public IOHandler {
public:
    Caller(int signal_fd, bool pump_after)
        : signal_fd_(signal_fd), pump_after_(pump_after), calls(0) { }
    virtual int inputReady(int fd) {
        take(fd);
        ++calls;
        if (!put(signal_fd_)) return 0;
        pump(200);
        if (pump_after_) pump(30);
        return 0;
    }
    int signal_fd_;
    bool pump_after_;
    int calls;
};

/* Unlinks another handler's fd and detaches itself, mid-dispatch. */
class Killer : public IOHandler {
public:
    Killer(int victim_fd, bool flush) : victim_fd_(victim_fd), flush_(flush), calls(0) { }
    virtual int inputReady(int fd) {
        take(fd);
        ++calls;
        Dispatcher::instance().unlink(victim_fd_);
        if (flush_) flush_deletes();
        return -1;
    }
    int victim_fd_;
    bool flush_;
    int calls;
};

static bool fd_teardown(bool flush) {
    int a[2], b[2];
    if (pipe(a) != 0 || pipe(b) != 0) return false;
    Caller caller(b[1], flush);
    Killer killer(a[0], flush);
    Dispatcher& d = Dispatcher::instance();
    d.link(a[0], Dispatcher::ReadMask, &caller);
    d.link(b[0], Dispatcher::ReadMask, &killer);
    put(a[1]);
    spin(100);
    put(a[1]);
    put(b[1]);
    spin(60);
    bool ok = caller.calls == 1 && killer.calls == 1 &&
        d.handler(a[0], Dispatcher::ReadMask) == nil &&
        d.handler(b[0], Dispatcher::ReadMask) == nil;
    close(a[0]); close(a[1]); close(b[0]); close(b[1]);
    return ok;
}

/* One handler for two fds: the first call pumps until the other fd's. */
class Pair : public IOHandler {
public:
    Pair() : calls(0), pump_ms(0) { }
    virtual int inputReady(int fd) {
        take(fd);
        if (++calls > 1) return 0;
        QElapsedTimer t;
        t.start();
        while (calls < 2 && t.elapsed() < 400) pump(400 - t.elapsed());
        pump_ms = int(t.elapsed());
        return 0;
    }
    int calls, pump_ms;
};

/* One handler for two fds: the first call reads both. */
class Thief : public IOHandler {
public:
    Thief(int a, int b) : a_(a), b_(b), calls(0) { }
    virtual int inputReady(int) {
        if (++calls > 1) return -1;
        take(a_);
        take(b_);
        return 0;
    }
    int a_, b_, calls;
};

static bool both_ready(bool steal) {
    int a[2], b[2];
    if (pipe(a) != 0 || pipe(b) != 0) return false;
    Pair pair;
    Thief thief(a[0], b[0]);
    IOHandler* h = steal ? (IOHandler*)&thief : &pair;
    Dispatcher& d = Dispatcher::instance();
    put(a[1]);
    put(b[1]);
    d.link(a[0], Dispatcher::ReadMask, h);
    d.link(b[0], Dispatcher::ReadMask, h);
    spin(200);
    bool ok = steal ? thief.calls == 1 : pair.calls == 2 && pair.pump_ms < 200;
    d.unlink(a[0]);
    d.unlink(b[0]);
    close(a[0]); close(a[1]); close(b[0]); close(b[1]);
    return ok;
}

/* Pumps from its own timer callback until another timer runs. */
class SlowTimer : public IOHandler {
public:
    SlowTimer() : fired(0) { }
    virtual void timerExpired(long, long) {
        ++fired;
        if (fired == 1) pump(300);
    }
    int fired;
};

/* Cancels the slow handler's remaining timer and rearms itself. */
class Canceller : public IOHandler {
public:
    Canceller(IOHandler* victim) : victim_(victim), fired(0) { }
    virtual void timerExpired(long, long) {
        ++fired;
        Dispatcher::instance().stopTimer(victim_);
        if (fired == 1) Dispatcher::instance().startTimer(0, 20000, this);
        flush_deletes();
    }
    IOHandler* victim_;
    int fired;
};

static bool timer_teardown() {
    Dispatcher& d = Dispatcher::instance();
    SlowTimer slow;
    Canceller cancel(&slow);
    d.startTimer(0, 10000, &slow);
    d.startTimer(0, 150000, &slow);
    d.startTimer(0, 40000, &cancel);
    spin(300);
    return slow.fired == 1 && cancel.fired == 2;
}

class Counter : public IOHandler {
public:
    Counter() : calls(0) { }
    virtual int inputReady(int fd) { take(fd); ++calls; return 0; }
    virtual void timerExpired(long, long) { ++calls; }
    int calls;
};

/* A dispatcher deleted with a ready fd and a timer still pending. */
static bool dispatcher_teardown() {
    Dispatcher* outer = &Dispatcher::instance();
    int p[2];
    if (pipe(p) != 0) return false;
    Counter c;
    QtDispatcher* gone = new QtDispatcher;
    Dispatcher::instance(gone);
    gone->link(p[0], Dispatcher::ReadMask, &c);
    put(p[1]);
    gone->setReady(p[0], Dispatcher::ReadMask);
    gone->startTimer(0, 10000, &c);
    Dispatcher::instance(outer);
    delete gone;
    spin(60);
    close(p[0]); close(p[1]);
    return c.calls == 0;
}

/* Picks itself and hands every event to its handler. */
class Pad : public Glyph {
public:
    Pad(Handler* h) : handler_(h) { Resource::ref(handler_); }
    virtual ~Pad() { Resource::unref(handler_); }
    virtual void request(Requisition& r) const {
        r.require_x(Requirement(100, 0, 0, 0));
        r.require_y(Requirement(100, 0, 0, 0));
    }
    virtual void pick(Canvas*, const Allocation&, int depth, Hit& h) {
        h.target(depth, this, 0, handler_);
    }
private:
    Handler* handler_;
};

static QPointer<GlyphWidget> window_;

static void post_mouse(QEvent::Type t, Qt::MouseButton b, Qt::MouseButtons held) {
    if (window_.isNull()) return;
    QPointF local(50, 50);
    QCoreApplication::postEvent(window_, new QMouseEvent(
        t, local, window_->mapToGlobal(local), b, held, Qt::NoModifier));
}

/* Closes the window from a timer while a press handler is pumping. */
class Closer : public IOHandler {
public:
    Closer() : fired(0) { }
    virtual void timerExpired(long, long) {
        ++fired;
        post_mouse(QEvent::MouseMove, Qt::NoButton, Qt::LeftButton);
        if (!window_.isNull()) {
            window_->close();
            window_->deleteLater();
        }
        post_mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton);
    }
    int fired;
};

/* On a press, pumps as update() would and outlives the window it is in. */
class Presser : public Handler {
public:
    Presser(IOHandler* closer) : closer_(closer), presses(0), others(0),
        window_gone_after_pump(false) { }
    virtual boolean event(Event& e) {
        if (e.type() != Event::down) {
            ++others;
            return true;
        }
        ++presses;
        Dispatcher::instance().startTimer(0, 20000, closer_);
        pump(300);
        pump(50);
        window_gone_after_pump = window_.isNull();
        return true;
    }
    IOHandler* closer_;
    int presses, others;
    bool window_gone_after_pump;
};

static bool window_teardown() {
    Closer closer;
    Presser* presser = new Presser(&closer);
    Resource::ref(presser);
    GlyphWidget* w = new GlyphWidget(new Pad(presser));
    window_ = w;
    w->resize(100, 100);
    w->show();
    spin(100);
    post_mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton);
    spin(500);
    bool ok = presser->presses == 1 && closer.fired == 1 && window_.isNull();
    printf("  window closed during the press: gone during its handler %s, "
           "%d later events reached the handler\n",
           presser->window_gone_after_pump ? "yes" : "no", presser->others);
    Resource::unref(presser);
    return ok;
}

/* A drag loop reading Events while a timer handler pumps a nested dispatch. */
class Ticker : public IOHandler {
public:
    Ticker() : fired(0), pump_ms(0) { }
    virtual void timerExpired(long, long) {
        ++fired;
        QElapsedTimer t;
        t.start();
        post_mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton);
        pump(150);
        pump_ms = int(t.elapsed());
    }
    int fired, pump_ms;
};

class Reader : public Handler {
public:
    Reader(IOHandler* ticker) : ticker_(ticker), ended(false), read_ms(0) { }
    virtual boolean event(Event& e) {
        if (e.type() != Event::down) return true;
        QElapsedTimer t;
        t.start();
        Dispatcher::instance().startTimer(0, 20000, ticker_);
        Event r;
        do r.read(); while (r.type() != Event::up);
        ended = true;
        read_ms = int(t.elapsed());
        return true;
    }
    IOHandler* ticker_;
    bool ended;
    int read_ms;
};

static bool read_under_pump() {
    Ticker ticker;
    Reader* reader = new Reader(&ticker);
    Resource::ref(reader);
    GlyphWidget* w = new GlyphWidget(new Pad(reader));
    window_ = w;
    w->resize(100, 100);
    w->show();
    spin(100);
    post_mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton);
    spin(400);
    bool ok = reader->ended && ticker.fired == 1 && reader->read_ms < 100;
    printf("  release posted from inside a nested dispatch: the timer's pump ran "
           "%d ms, the drag loop ended after %d ms\n", ticker.pump_ms, reader->read_ms);
    delete w;
    Resource::unref(reader);
    return ok;
}

} // namespace

int reenter_test() {
    setvbuf(stdout, nil, _IOLBF, 0);
    QtDispatcher* qd = new QtDispatcher;
    Dispatcher::instance(qd);

    {
        int p[2];
        if (pipe(p) != 0) { perror("pipe"); return 1; }
        Nester n(4);
        Dispatcher::instance().link(p[0], Dispatcher::ReadMask, &n);
        for (int i = 0; i < 4; ++i) put(p[1]);
        spin(300);
        Dispatcher::instance().unlink(p[0]);
        printf("  same fd under its own handler's pump: depth %d, %d calls\n",
               n.deepest, n.calls);
        check(n.calls == 4 && n.depth == 0,
              "a handler pumping a nested dispatch sees its own fd again");
        close(p[0]); close(p[1]);
    }
    check(fd_teardown(false),
          "a handler unlinked from inside a nested dispatch it started");
    check(fd_teardown(true),
          "the same, with deferred deletes forced and a pump after");
    check(both_ready(false),
          "of two fds ready together, the first handler's pump reaches the second");
    check(both_ready(true),
          "an fd whose input another handler took is not called for it");
    check(timer_teardown(),
          "timers cancelled and rearmed from inside a timer's nested dispatch");
    check(dispatcher_teardown(),
          "a QtDispatcher deleted with a ready fd and a timer pending");
    check(window_teardown(),
          "the window closed and deleted while its press handler pumps");
    check(read_under_pump(),
          "input ends a nested dispatch, so a drag loop under a pumping timer ends promptly");

    printf("%s\n", failures == 0 ? "all reentrancy checks passed" : "reentrancy checks FAILED");
    return failures == 0 ? 0 : 1;
}
