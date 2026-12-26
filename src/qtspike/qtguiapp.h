/*
 * QGuiApplication for sources that have included InterViews' headers.  On
 * Linux its header declares X's Display, a name InterViews defines as a
 * macro.  Include this ahead of any other Qt header that may bring it in.
 */

#ifndef qtspike_guiapp_h
#define qtspike_guiapp_h

#pragma push_macro("Display")
#undef Display
#include <QGuiApplication>
#pragma pop_macro("Display")

#endif
