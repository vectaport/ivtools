// A Dispatcher that is a guest of Qt's event loop: file descriptors wait on
// QSocketNotifiers and timers on QTimers, so IOHandlers run from
// QApplication::exec() with no select() of their own.

#ifndef qtdispatcher_h
#define qtdispatcher_h

#include <Dispatch/dispatcher.h>
#include <sys/select.h>
#include <map>
#include <utility>
#include <vector>

class QEventLoop;
class QObject;
class QSocketNotifier;
class QTimer;

class QtDispatcher : public Dispatcher {
public:
    QtDispatcher();
    virtual ~QtDispatcher();

    virtual void startTimer(long sec, long usec, IOHandler*);
    virtual void stopTimer(IOHandler*);
    virtual boolean setReady(int fd, DispatcherMask);

    // count of IOHandler callbacks made, from any loop
    unsigned long handled() const { return handled_; }

    // Window input counts as activity, as X's display fd does: it ends the
    // innermost nested dispatch.
    static void wake();

    // Collect Qt's window input and repaint, running no IOHandler: for a
    // caller polling the pointer, which on X is only a server round trip.
    static void pump();

    // select() for a loop that isn't this dispatcher's, with Qt's events
    // delivered during the wait.  Window input ends it early, with whatever
    // is ready then, perhaps nothing.
    static int select(int nfds, fd_set* r, fd_set* w, fd_set* e, timeval*);
protected:
    virtual void attach(int fd, DispatcherMask, IOHandler*);
    virtual void detach(int fd);
    virtual boolean dispatch(timeval*);
    virtual boolean anyReady() const;
private:
    void fire(int fd, DispatcherMask);
    void record(int fd, DispatcherMask, bool asked);
    void drain_ready();
    void post_drain();
    void expire(QTimer*);
    void enable(int fd, DispatcherMask, bool);
    void ran();

    std::map<int, QSocketNotifier*> notifiers_[3];
    std::multimap<IOHandler*, QTimer*> timers_;
    // fds whose handlers are due; true if a handler asked for the call itself
    std::map<std::pair<int, DispatcherMask>, bool> ready_;
    unsigned long handled_;
    bool drain_posted_;
    QObject* context_;

    static void wait(QEventLoop&, long long limit);

    // Nested loops are per thread, not per dispatcher.
    static std::vector<QEventLoop*> waiting_;
    static unsigned long activity_;
    static bool pumping_;
};

#endif
