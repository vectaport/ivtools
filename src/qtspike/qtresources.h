/*
 * Qt equivalents of InterViews' drawing resources, built from their public
 * API so qtcanvas.cpp needs nothing from the resource implementations.
 */

#ifndef qtspike_resources_h
#define qtspike_resources_h

#include <QColor>
#include <QFont>
#include <QPen>

class Brush;
class Color;
class Font;

QColor qt_color(const Color*);
QPen qt_pen(const Color*, const Brush*, float points_per_pixel);
QFont qt_font(const Font*, float points_per_pixel);

#endif
