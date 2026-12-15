/*
 * The InterViews 2.6 view of an Event: the Qt counterpart of
 * IV-2_6/xevent2_6.c.  The masks keep X's values, since Sensor code
 * combines and compares them.
 */

#include <InterViews/display.h>
#include <InterViews/event.h>
#include <IV-2_6/InterViews/sensor.h>
#include <IV-2_6/InterViews/world.h>
#include <string.h>

#include "qteventrep.h"

unsigned long motionmask = 1L << 6;            /* PointerMotionMask */
unsigned long keymask = 1L << 0;               /* KeyPressMask */
unsigned long entermask = 1L << 4;             /* EnterWindowMask */
unsigned long leavemask = 1L << 5;             /* LeaveWindowMask */
unsigned long focusmask = 1L << 21;            /* FocusChangeMask */
unsigned long substructmask = 1L << 20;        /* SubstructureRedirectMask */
unsigned long upmask = (1L << 3) | (1L << 24); /* ButtonReleaseMask|OwnerGrabButtonMask */
unsigned long downmask = (1L << 2) | (1L << 24);
unsigned long initmask = 1L << 7;              /* PointerMotionHintMask */

boolean Sensor::Caught(const Event& e) const {
    switch (e.rep()->kind_) {
    case EventRep::motion:
        return (mask & motionmask) != 0;
    case EventRep::key:
    case EventRep::down:
        return ButtonIsSet(down, e.button);
    case EventRep::up:
        return ButtonIsSet(up, e.button);
    case EventRep::enter:
        return (mask & entermask) != 0;
    case EventRep::leave:
        return (mask & leavemask) != 0;
    default:
        return false;
    }
}

void Event::GetInfo() {
    EventRep& e = *rep();
    w = World::current();
    y = 0;
    switch (e.kind_) {
    case EventRep::motion:
        GetMotionInfo();
        break;
    case EventRep::key:
        GetKeyInfo();
        break;
    case EventRep::down:
        GetButtonInfo(DownEvent);
        break;
    case EventRep::up:
        GetButtonInfo(UpEvent);
        break;
    case EventRep::enter:
        GetCrossingInfo(EnterEvent);
        break;
    case EventRep::leave:
        GetCrossingInfo(LeaveEvent);
        break;
    default:
        break;
    }
}

/* the fields every input event carries, in X's top-left window pixels */
#define get_location() \
    timestamp = rep()->time_; \
    x = rep()->px_; \
    y = rep()->py_; \
    wx = rep()->root_px_; \
    wy = rep()->root_py_

void Event::GetMotionInfo() {
    eventType = MotionEvent;
    get_location();
    GetKeyState(rep()->state_);
}

void Event::GetButtonInfo(EventType t) {
    EventRep& e = *rep();
    eventType = t;
    get_location();
    button = int(e.button_) - int(Event::left);    /* LEFTMOUSE is 0 */
    len = 0;
    GetKeyState(e.state_ | (qt_Button1Mask << button));
}

void Event::GetKeyInfo() {
    eventType = KeyEvent;
    get_location();
    button = rep()->keycode_;
    char buf[4096];
    len = mapkey(buf, sizeof(buf));
    if (len != 0) {
        if (len < sizeof(keydata)) {
            keystring = keydata;
        } else {
            keystring = new char[len + 1];
        }
        strncpy(keystring, buf, len);
        keystring[len] = '\0';
    } else {
        keystring = keydata;
        keydata[0] = '\0';
    }
    GetKeyState(rep()->state_);
}

void Event::GetKeyState(unsigned state) {
    shift = (state & qt_ShiftMask) != 0;
    control = (state & qt_ControlMask) != 0;
    meta = (state & qt_Mod1Mask) != 0;
    shiftlock = (state & qt_LockMask) != 0;
    leftmouse = (state & qt_Button1Mask) != 0;
    middlemouse = (state & qt_Button2Mask) != 0;
    rightmouse = (state & qt_Button3Mask) != 0;
}

void Event::GetCrossingInfo(EventType t) {
    eventType = t;
    get_location();
    GetKeyState(rep()->state_);
}

void Event::GetAbsolute(_lib_iv2_6(Coord)& absx, _lib_iv2_6(Coord)& absy) {
    absx = wx;
    absy = rep()->display_->pheight() - wy;
}

void Event::GetAbsolute(World*& wd, _lib_iv2_6(Coord)& absx, _lib_iv2_6(Coord)& absy) {
    wd = w;
    absx = wx;
    absy = rep()->display_->pheight() - wy;
}
