/* PatternRep for the Qt spike: a stipple's bits, null when solid. */

#ifndef qtspike_patternrep_h
#define qtspike_patternrep_h

#include <QColor>
#include <QImage>

class PatternRep {
public:
    QImage mask_;    /* Format_Mono, index 1 where the stipple paints */

    bool solid() const { return mask_.isNull(); }

    /* the stipple as a brush texture: fg on its bits, bg (or nothing) off */
    QImage stipple(QColor fg, QColor bg, bool opaque) const;
};

#endif
