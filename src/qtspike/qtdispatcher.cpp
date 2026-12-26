#include "qtdispatcher.h"

#include <Dispatch/iohandler.h>

#include <QCoreApplication>
#include <QEventLoop>
#include <QSocketNotifier>
#include <QTimer>

#include <sys/time.h>

static QSocketNotifier::Type notifier_type(Dispatcher::DispatcherMask mask) {
    switch (mask) {
    case Dispatcher::WriteMask:  return QSocketNotifier::Write;
    case Dispatcher::ExceptMask: return QSocketNotifier::Exception;
    default:                     return QSocketNotifier::Read;
    }
}

std::vector<QEventLoop*> QtDispatcher::waiting_;
unsigned long QtDispatcher::activity_ = 0;
bool QtDispatcher::pumping_ = false;

// Posted work is tied to context_, so deleting the dispatcher cancels it.
QtDispatcher::QtDispatcher() : handled_(0), drain_posted_(false), context_(new QObject) { }

QtDispatcher::~QtDispatcher() {
    for (int m = 0; m < 3; ++m) {
        for (auto& p : notifiers_[m]) delete p.second;
    }
    for (auto& p : timers_) delete p.second;
    delete context_;
}

// The base tables stay the record of who handles what; the notifier only
// decides when.
void QtDispatcher::attach(int fd, DispatcherMask mask, IOHandler* h) {
    Dispatcher::attach(fd, mask, h);
    auto& table = notifiers_[mask];
    if (table.count(fd)) return;
    QSocketNotifier* n = new QSocketNotifier(fd, notifier_type(mask));
    QObject::connect(n, &QSocketNotifier::activated, [this, fd, mask]() {
        fire(fd, mask);
    });
    table[fd] = n;
}

// Deferred delete: detach can run inside the notifier's own activated signal.
void QtDispatcher::detach(int fd) {
    Dispatcher::detach(fd);
    for (int m = 0; m < 3; ++m) {
        auto it = notifiers_[m].find(fd);
        if (it == notifiers_[m].end()) continue;
        it->second->setEnabled(false);
        it->second->deleteLater();
        notifiers_[m].erase(it);
    }
    for (int m = 0; m < 3; ++m) ready_.erase(std::make_pair(fd, DispatcherMask(m)));
}

void QtDispatcher::fire(int fd, DispatcherMask mask) {
    IOHandler* h = handler(fd, mask);
    if (h == nil) return;
    int status;
    switch (mask) {
    case WriteMask:  status = h->outputReady(fd); break;
    case ExceptMask: status = h->exceptionRaised(fd); break;
    default:         status = h->inputReady(fd); break;
    }
    ran();
    if (status < 0) {
        detach(fd);
    } else if (status > 0) {
        setReady(fd, mask);
    } else {
        enable(fd, mask, true);
    }
}

void QtDispatcher::enable(int fd, DispatcherMask mask, bool on) {
    auto it = notifiers_[mask].find(fd);
    if (it != notifiers_[mask].end()) it->second->setEnabled(on);
}

// A ready fd is called again without waiting on it, and its notifier stays
// off meanwhile so the fd is not polled while the handler has data buffered.
boolean QtDispatcher::setReady(int fd, DispatcherMask mask) {
    if (handler(fd, mask) == nil) return false;
    enable(fd, mask, false);
    ready_.insert(std::make_pair(fd, mask));
    post_drain();
    return true;
}

boolean QtDispatcher::anyReady() const { return !ready_.empty(); }

void QtDispatcher::post_drain() {
    if (drain_posted_) return;
    drain_posted_ = true;
    QTimer::singleShot(pumping_ ? 1 : 0, context_, [this]() { drain_ready(); });
}

void QtDispatcher::drain_ready() {
    drain_posted_ = false;
    if (pumping_) {
        post_drain();
        return;
    }
    std::set<std::pair<int, DispatcherMask> > now;
    now.swap(ready_);
    for (auto& r : now) fire(r.first, r.second);
}

void QtDispatcher::startTimer(long sec, long usec, IOHandler* h) {
    QTimer* t = new QTimer;
    t->setSingleShot(true);
    t->setTimerType(Qt::PreciseTimer);
    QObject::connect(t, &QTimer::timeout, [this, t]() { expire(t); });
    timers_.insert(std::make_pair(h, t));
    t->start(int(sec * 1000 + (usec + 999) / 1000));
}

// Like TimerQueue::remove, cancels only the handler's earliest timer.
void QtDispatcher::stopTimer(IOHandler* h) {
    auto range = timers_.equal_range(h);
    auto earliest = timers_.end();
    for (auto it = range.first; it != range.second; ++it) {
        if (earliest == timers_.end() ||
            it->second->remainingTime() < earliest->second->remainingTime()) {
            earliest = it;
        }
    }
    if (earliest == timers_.end()) return;
    delete earliest->second;
    timers_.erase(earliest);
}

// A timer due during pump() stays due.
void QtDispatcher::expire(QTimer* t) {
    if (pumping_) {
        t->start(1);
        return;
    }
    IOHandler* h = nil;
    for (auto it = timers_.begin(); it != timers_.end(); ++it) {
        if (it->second == t) {
            h = it->first;
            timers_.erase(it);
            break;
        }
    }
    t->deleteLater();
    if (h == nil) return;
    timeval now;
    gettimeofday(&now, nil);
    ran();
    h->timerExpired(now.tv_sec, now.tv_usec);
}

// A handler run ends the innermost nested dispatch.
void QtDispatcher::ran() {
    ++handled_;
    wake();
}

void QtDispatcher::wake() {
    ++activity_;
    if (!waiting_.empty()) waiting_.back()->quit();
}

void QtDispatcher::pump() {
    bool outer = pumping_;
    pumping_ = true;
    QCoreApplication::processEvents(QEventLoop::ExcludeSocketNotifiers, 10);
    pumping_ = outer;
}

// A nested dispatch runs a QEventLoop until some IOHandler runs or the
// timeout passes; Qt's own events are delivered meanwhile.  dispatch() and
// dispatch(sec, usec) in the base class both arrive here.
boolean QtDispatcher::dispatch(timeval* howlong) {
    unsigned long start = activity_;
    if (anyReady()) {
        drain_ready();
        return true;
    }
    long long limit = -1;
    if (howlong != nil) {
        limit = howlong->tv_sec * 1000LL + (howlong->tv_usec + 999) / 1000;
    }
    if (limit == 0) {
        QCoreApplication::processEvents();
        return activity_ != start;
    }
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    deadline.setTimerType(Qt::PreciseTimer);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    if (limit > 0) deadline.start(int(limit));
    waiting_.push_back(&loop);
    loop.exec();
    waiting_.pop_back();
    return activity_ != start;
}
