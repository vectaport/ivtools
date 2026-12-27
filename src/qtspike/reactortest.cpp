// Checks the ACE-lite reactor waiting in Qt's event loop: its handlers and
// timers run while Qt's own events keep flowing, waits nest, handlers can be
// torn down from inside one, and an AceDispatcher over it works as the
// Dispatcher.

#include <ACE-lite/Reactor.h>
#include <AceDispatch/ace_dispatcher.h>
#include <Dispatch/iohandler.h>

#include "qtdispatcher.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>

#include <fcntl.h>
#include <functional>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

static int failures = 0;

static void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

class Hook : public ACE_Event_Handler {
public:
    Hook(int fd = -1) : fd_(fd), reads(0), writes(0), timeouts(0), closes(0) { }
    virtual ACE_HANDLE get_handle() const { return fd_; }
    virtual int handle_input(ACE_HANDLE fd) {
        char c;
        if (::read(fd, &c, 1) == 1) ++reads;
        return on_input ? on_input() : 0;
    }
    virtual int handle_output(ACE_HANDLE) { ++writes; return -1; }
    virtual int handle_timeout(const ACE_Time_Value&, const void*) {
        ++timeouts;
        return 0;
    }
    virtual int handle_close(ACE_HANDLE, ACE_Reactor_Mask) { ++closes; return 0; }

    int fd_, reads, writes, timeouts, closes;
    std::function<int()> on_input;
};

class Alarm : public IOHandler {
public:
    Alarm() : fired(0), read(0) { }
    virtual void timerExpired(long, long) { ++fired; }
    virtual int inputReady(int fd) {
        char c;
        if (::read(fd, &c, 1) == 1) ++read;
        return 0;
    }
    int fired, read;
};

static void put(int fd) { if (::write(fd, "x", 1) != 1) perror("write"); }

// A signal, since the loop a Qt timer needs may be what is stuck.
static void out_of_time(int) {
    static const char msg[] = "FAIL: the check after the last one above never finished\n";
    ssize_t n = ::write(STDOUT_FILENO, msg, sizeof(msg) - 1);
    (void)n;
    _exit(1);
}

int reactor_test() {
    setvbuf(stdout, nullptr, _IOLBF, 0);    // keep the checks printed before a timeout
    signal(SIGALRM, out_of_time);
    ::alarm(20);
    ACE_Reactor* reactor = new ACE_Reactor;    // the AceDispatcher deletes it
    int p[2], q[2];
    if (pipe(p) != 0 || pipe(q) != 0) return 1;
    QElapsedTimer clock;
    int qt_ticks = 0;
    QTimer ticker;
    QObject::connect(&ticker, &QTimer::timeout, [&]() { ++qt_ticks; });
    ticker.start(10);
    while (qt_ticks < 3) QCoreApplication::processEvents();    // Qt's startup is over

    Hook a(p[0]), b(q[0]);
    reactor->register_handler(&a, ACE_Event_Handler::READ_MASK);

    qt_ticks = 0;
    QTimer::singleShot(150, [&]() { put(p[1]); });
    reactor->handle_events();
    check(a.reads == 1 && qt_ticks > 3, "an untimed wait ran its handler and Qt's timer");

    qt_ticks = 0;
    clock.start();
    ACE_Time_Value limit(0, 150000);
    int n = reactor->handle_events(limit);
    check(n == 0 && clock.elapsed() >= 145 && clock.elapsed() < 1000 && qt_ticks > 3,
          "a timed wait lasted its time with Qt's timer running");
    check(limit == ACE_Time_Value::zero, "it used up the caller's time");

    bool posted = false;
    QTimer::singleShot(0, [&]() { posted = true; });
    ACE_Time_Value none(0, 0);
    reactor->handle_events(&none);
    check(posted, "a zero wait delivered Qt's events");

    clock.start();
    QTimer::singleShot(50, []() { QtDispatcher::wake(); });
    ACE_Time_Value longer(5, 0);
    reactor->handle_events(&longer);
    check(clock.elapsed() < 1000, "wake() ended a wait");

    clock.start();
    Hook t;
    reactor->schedule_timer(&t, nullptr, ACE_Time_Value(0, 80000));
    while (t.timeouts == 0) reactor->handle_events();
    check(clock.elapsed() >= 75 && clock.elapsed() < 1000, "the reactor's timer fired on time");

    Hook w(q[1]);
    reactor->register_handler(&w, ACE_Event_Handler::WRITE_MASK);
    reactor->handle_events(&longer);
    check(w.writes == 1 && w.closes == 1, "an output handler ran, and retired itself");

    int file = open("/dev/null", O_RDONLY);
    Hook f(file);
    f.on_input = []() { return -1; };
    reactor->register_handler(&f, ACE_Event_Handler::READ_MASK);
    clock.start();
    ACE_Time_Value second(1, 0);
    reactor->handle_events(&second);
    check(f.closes == 1 && clock.elapsed() < 900, "a device file at its end was read");
    close(file);

    // a handler that waits for another one, with its own input still coming
    reactor->register_handler(&b, ACE_Event_Handler::READ_MASK);
    a.reads = 0;
    int depth = 0, deepest = 0;
    a.on_input = [&]() {
        deepest = std::max(deepest, ++depth);
        if (depth == 1) {
            put(p[1]);
            QTimer::singleShot(30, [&]() { put(q[1]); });
            while (b.reads == 0) reactor->handle_events();
        }
        --depth;
        return 0;
    };
    put(p[1]);
    reactor->handle_events();
    check(a.reads == 2 && b.reads == 1 && deepest == 2, "a handler waited for another handler");
    a.on_input = nullptr;

    // Qt code called during a wait starts its own, and takes the outer's input
    a.reads = 0;
    int inner = 0;
    QTimer::singleShot(20, [&]() {
        QTimer::singleShot(20, [&]() { put(p[1]); });
        inner = reactor->handle_events();
    });
    clock.start();
    ACE_Time_Value outer(5, 0);
    n = reactor->handle_events(&outer);
    check(inner == 1 && n == 0 && a.reads == 1 && clock.elapsed() < 1000,
          "a wait inside a wait took the input once, and ended the outer one");

    // ... or closes what the outer one is watching
    int r[2];
    if (pipe(r) != 0) return 1;
    Hook doomed(r[0]);
    reactor->register_handler(&doomed, ACE_Event_Handler::READ_MASK);
    QTimer::singleShot(20, [&]() {
        reactor->remove_handler(&doomed, ACE_Event_Handler::READ_MASK);
        close(r[0]);
        close(r[1]);
        put(p[1]);
        reactor->handle_events();
    });
    ACE_Time_Value again(5, 0);
    clock.start();
    reactor->handle_events(&again);
    a.reads = 0;
    put(p[1]);
    reactor->handle_events(&again);
    check(a.reads == 1 && doomed.reads == 0 && clock.elapsed() < 1000,
          "a wait inside a wait closed an fd, and the reactor carried on");

    reactor->remove_handler(&a, ACE_Event_Handler::READ_MASK);
    reactor->remove_handler(&b, ACE_Event_Handler::READ_MASK);

    AceDispatcher d(reactor);
    Alarm alarm;
    d.link(p[0], Dispatcher::ReadMask, &alarm);
    d.startTimer(0, 60000, &alarm);
    QTimer::singleShot(20, [&]() { put(p[1]); });
    qt_ticks = 0;
    clock.start();
    while (alarm.fired == 0 || alarm.read == 0) d.dispatch();
    check(clock.elapsed() < 1000 && qt_ticks > 1, "AceDispatcher ran an IOHandler's input and timer");
    long sec = 0, usec = 100000;
    clock.start();
    while (sec > 0 || usec > 0) d.dispatch(sec, usec);
    check(clock.elapsed() >= 95 && clock.elapsed() < 1000, "its timed dispatch counted down");
    d.startTimer(0, 20000, &alarm);
    d.stopTimer(&alarm);
    usec = 60000;
    while (sec > 0 || usec > 0) d.dispatch(sec, usec);
    check(alarm.fired == 1, "it stopped a timer");
    d.unlink(p[0]);

    for (int fd : { p[0], p[1], q[0], q[1] }) close(fd);
    ::alarm(0);
    printf("%s\n", failures ? "reactor test FAILED" : "reactor test passed");
    return failures ? 1 : 0;
}
