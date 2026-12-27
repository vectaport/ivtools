/* The ACE-lite reactor's wait on Qt: with it, an AceDispatcher, or code that
 * calls the reactor itself, keeps Qt's events flowing while it waits. */

#include <ACE-lite/Reactor.h>

#include "qtdispatcher.h"

int ACE_Reactor::wait(int nfds, fd_set* r, fd_set* w, fd_set* e, timeval* howlong) {
    return QtDispatcher::select(nfds, r, w, e, howlong);
}
