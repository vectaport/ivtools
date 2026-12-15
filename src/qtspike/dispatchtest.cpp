// Checks QtDispatcher against the behavior of the select() Dispatcher:
// handlers run from QApplication::exec(), timers fire and cancel like
// TimerQueue, handler return codes keep their meaning, and a nested
// Dispatcher::dispatch() keeps Qt's own events flowing.

#include "qtdispatcher.h"

#include <Dispatch/iohandler.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>

#include <stdio.h>
#include <unistd.h>
#include <vector>

static int failures = 0;

static void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++failures;
}

// Reads one byte per call; the return code is scripted per call.
class Reader : public IOHandler {
public:
    Reader(std::vector<int> codes = {}) : codes_(codes), calls(0), bytes(0) { }
    virtual int inputReady(int fd) {
        char c;
        if (::read(fd, &c, 1) == 1) ++bytes;
        int code = calls < (int)codes_.size() ? codes_[calls] : 0;
        ++calls;
        return code;
    }
    std::vector<int> codes_;
    int calls;
    int bytes;
};

// Writes a byte to fd each time it expires, rearming itself n times.
class Ticker : public IOHandler {
public:
    Ticker(int fd, int n, long usec) : fd_(fd), left_(n), usec_(usec), fired(0) { }
    void start() { Dispatcher::instance().startTimer(0, usec_, this); }
    virtual void timerExpired(long, long) {
        ++fired;
        if (fd_ >= 0 && ::write(fd_, "x", 1) != 1) return;
        if (--left_ > 0) start();
    }
    int fd_;
    int left_;
    long usec_;
    int fired;
};

class Marker : public IOHandler {
public:
    Marker() : fired(0) { }
    virtual void timerExpired(long, long) { ++fired; }
    int fired;
};

static void run_loop_for(int ms) {
    QTimer::singleShot(ms, qApp, &QCoreApplication::quit);
    qApp->exec();
}

int dispatch_test() {
    setvbuf(stdout, nil, _IOLBF, 0);
    QtDispatcher* qd = new QtDispatcher;
    Dispatcher::instance(qd);
    Dispatcher& d = Dispatcher::instance();

    int p[2];
    if (pipe(p) != 0) { perror("pipe"); return 1; }

    {   // guest: fd and timer handlers run from exec(), beside Qt's timers
        Reader r;
        Ticker t(p[1], 5, 20000);
        int qt_ticks = 0;
        QTimer qt_timer;
        QObject::connect(&qt_timer, &QTimer::timeout, [&]() { ++qt_ticks; });
        qt_timer.start(10);
        d.link(p[0], Dispatcher::ReadMask, &r);
        t.start();
        run_loop_for(400);
        qt_timer.stop();
        d.unlink(p[0]);
        check(t.fired == 5 && r.bytes == 5, "pipe reader saw 5 bytes from 5 timer ticks under exec()");
        check(qt_ticks > 10, "Qt's own timer kept running beside them");
    }

    {   // stopTimer cancels only the earliest timer for a handler
        Marker m;
        d.startTimer(0, 100000, &m);
        d.startTimer(0, 50000, &m);
        d.stopTimer(&m);
        run_loop_for(200);
        check(m.fired == 1, "stopTimer removed one of two timers");
    }

    {   // >0 means call again without waiting on the fd
        Reader r({1, 1, 0});
        d.link(p[0], Dispatcher::ReadMask, &r);
        if (::write(p[1], "abc", 3) != 3) return 1;
        run_loop_for(100);
        d.unlink(p[0]);
        check(r.calls == 3 && r.bytes == 3, "inputReady returning 1 was re-called until it returned 0");
    }

    {   // <0 unlinks the fd
        Reader r({-1});
        d.link(p[0], Dispatcher::ReadMask, &r);
        if (::write(p[1], "ab", 2) != 2) return 1;
        run_loop_for(100);
        check(r.calls == 1 && d.handler(p[0], Dispatcher::ReadMask) == nil,
              "inputReady returning -1 unlinked the fd");
        char junk[8];
        (void)!::read(p[0], junk, sizeof(junk));
    }

    {   // nested timed dispatch with nothing pending runs out its timeout
        int qt_ticks = 0;
        QTimer qt_timer;
        QObject::connect(&qt_timer, &QTimer::timeout, [&]() { ++qt_ticks; });
        bool got = true;
        long sec = 0, usec = 0;
        qint64 took = 0;
        QTimer::singleShot(0, [&]() {
            qt_timer.start(10);
            sec = 0; usec = 200000;
            QElapsedTimer c; c.start();
            got = d.dispatch(sec, usec);
            took = c.elapsed();
            qt_timer.stop();
            qApp->quit();
        });
        qApp->exec();
        check(!got && took >= 195 && took < 300 && sec == 0 && usec == 0,
              "nested dispatch(0, 200000) with nothing pending timed out after ~200ms");
        check(qt_ticks > 10, "Qt's timer ran during the nested dispatch");
        printf("      took %lldms, %d Qt ticks\n", took, qt_ticks);
    }

    {   // nested timed dispatch returns when a handler runs, with time left
        Reader r;
        Ticker t(p[1], 1, 50000);
        d.link(p[0], Dispatcher::ReadMask, &r);
        bool got = false;
        long sec = 0, usec = 0;
        QTimer::singleShot(0, [&]() {
            t.start();
            sec = 0; usec = 500000;
            // the ticker's expiry counts as a handler run, then the read
            while (r.bytes == 0 && d.dispatch(sec, usec)) { }
            got = r.bytes == 1;
            qApp->quit();
        });
        qApp->exec();
        d.unlink(p[0]);
        check(got && usec > 300000, "nested dispatch(0, 500000) returned on input with time left");
        printf("      %ldus left\n", usec);
    }

    {   // untimed nested dispatch, as Session::read loops on it
        Reader r;
        Ticker t(p[1], 1, 100000);
        d.link(p[0], Dispatcher::ReadMask, &r);
        int qt_ticks = 0;
        QTimer qt_timer;
        QObject::connect(&qt_timer, &QTimer::timeout, [&]() { ++qt_ticks; });
        QTimer::singleShot(0, [&]() {
            qt_timer.start(10);
            t.start();
            while (r.bytes == 0) d.dispatch();
            qt_timer.stop();
            qApp->quit();
        });
        qApp->exec();
        d.unlink(p[0]);
        check(r.bytes == 1 && qt_ticks > 5, "blocking dispatch() loop got its byte while Qt's timer ran");
    }

    close(p[0]);
    close(p[1]);
    printf("%s\n", failures ? "dispatch test FAILED" : "dispatch test passed");
    return failures ? 1 : 0;
}
