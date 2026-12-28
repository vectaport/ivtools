#include "qtdispatcher.h"

#include <Dispatch/iohandler.h>

#include <QCoreApplication>
#include <QEventLoop>
#include <QSocketNotifier>
#include <QTimer>

#include <sys/select.h>
#include <sys/time.h>
#include <memory>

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
// decides when.  It records the fd and leaves the handler to a posted drain:
// while Qt's Cocoa plugin initializes NSApplication it delivers notifiers but
// holds back timers and posted events, quit() included, so a handler run from
// the signal then could never end a nested dispatch.
void QtDispatcher::attach(int fd, DispatcherMask mask, IOHandler* h) {
    Dispatcher::attach(fd, mask, h);
    auto& table = notifiers_[mask];
    if (table.count(fd)) return;
    QSocketNotifier* n = new QSocketNotifier(fd, notifier_type(mask));
    QObject::connect(n, &QSocketNotifier::activated, [this, fd, mask]() {
        record(fd, mask, false);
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
    record(fd, mask, true);
    return true;
}

void QtDispatcher::record(int fd, DispatcherMask mask, bool asked) {
    enable(fd, mask, false);
    ready_[std::make_pair(fd, mask)] |= asked;
    post_drain();
}

// Whether select() reports fd now; an error counts, for the handler to find.
static bool still_ready(int fd, Dispatcher::DispatcherMask mask) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    timeval now = {0, 0};
    return ::select(fd + 1,
                    mask == Dispatcher::ReadMask ? &set : nullptr,
                    mask == Dispatcher::WriteMask ? &set : nullptr,
                    mask == Dispatcher::ExceptMask ? &set : nullptr, &now) != 0;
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
    // Fds stay in ready_ until their turn, so a handler's nested dispatch
    // reaches the rest.
    const std::map<std::pair<int, DispatcherMask>, bool> now = ready_;
    for (auto& r : now) {
        auto it = ready_.find(r.first);
        if (it == ready_.end()) continue;
        bool asked = it->second;
        ready_.erase(it);
        if (!ready_.empty()) post_drain();
        int fd = r.first.first;
        DispatcherMask mask = r.first.second;
        // on during the call, so a nested dispatch sees this fd again
        enable(fd, mask, true);
        // another handler may have read the input since it was recorded
        if (asked || still_ready(fd, mask)) fire(fd, mask);
    }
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

static long long milliseconds(const timeval* t) {
    return t == nullptr ? -1 : t->tv_sec * 1000LL + (t->tv_usec + 999) / 1000;
}

// A nested dispatch runs a QEventLoop until some IOHandler runs or the
// timeout passes; Qt's own events are delivered meanwhile.  dispatch() and
// dispatch(sec, usec) in the base class both arrive here.
boolean QtDispatcher::dispatch(timeval* howlong) {
    unsigned long start = activity_;
    if (anyReady()) {
        drain_ready();
        if (activity_ != start) return true;
    }
    long long limit = milliseconds(howlong);
    if (limit == 0) {
        QCoreApplication::processEvents();
        if (anyReady()) drain_ready();
        return activity_ != start;
    }
    QEventLoop loop;
    wait(loop, limit);
    return activity_ != start;
}

// Run loop until wake() or the limit, in milliseconds; a negative one is none.
void QtDispatcher::wait(QEventLoop& loop, long long limit) {
    QTimer deadline;
    deadline.setSingleShot(true);
    deadline.setTimerType(Qt::PreciseTimer);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    if (limit > 0) deadline.start(int(limit));
    waiting_.push_back(&loop);
    loop.exec();
    waiting_.pop_back();
}

typedef std::vector<std::unique_ptr<QSocketNotifier> > Notifiers;

// The notifiers of the innermost waiting select().  A nested select() takes
// the input an outer one waits for, and what runs next may close its fds.  So
// an outer one's are dropped when another starts, and it returns once that
// one has, to be called again with the fds of the moment.
static Notifiers* selecting = nullptr;

int QtDispatcher::select(int nfds, fd_set* r, fd_set* w, fd_set* e, timeval* howlong) {
    if (QCoreApplication::instance() == nullptr) return ::select(nfds, r, w, e, howlong);
    Notifiers* outer = selecting;
    if (outer != nullptr) outer->clear();
    long long limit = milliseconds(howlong);
    timeval now = {0, 0};
    // Files are always ready to select(), but Qt's notifiers may not take them.
    fd_set ready[3];
    fd_set* sets[] = { r, w, e };
    fd_set* copies[3];
    for (int m = 0; m < 3; ++m) {
        if (sets[m] != nullptr) ready[m] = *sets[m];
        copies[m] = sets[m] != nullptr ? &ready[m] : nullptr;
    }
    if (::select(nfds, copies[0], copies[1], copies[2], &now) != 0) limit = 0;
    if (limit == 0) {
        QCoreApplication::processEvents(QEventLoop::ExcludeSocketNotifiers);
    } else {
        Notifiers mine;
        selecting = &mine;
        QEventLoop loop;
        const Dispatcher::DispatcherMask masks[] = { ReadMask, WriteMask, ExceptMask };
        for (int m = 0; m < 3; ++m) {
            for (int fd = 0; sets[m] != nullptr && fd < nfds; ++fd) {
                if (!FD_ISSET(fd, sets[m])) continue;
                mine.emplace_back(new QSocketNotifier(fd, notifier_type(masks[m])));
                QObject::connect(
                    mine.back().get(), &QSocketNotifier::activated, &loop, &QEventLoop::quit
                );
            }
        }
        wait(loop, limit);
        selecting = outer;
    }
    if (outer != nullptr) wake();
    now.tv_sec = now.tv_usec = 0;
    return ::select(nfds, r, w, e, &now);
}
