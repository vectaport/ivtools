/* RasterRep and BitmapRep for the Qt spike: the pixels in a QImage, rows
 * from the top, and the bounds InterViews asks for.  A point is a pixel. */

#ifndef qtspike_rasterrep_h
#define qtspike_rasterrep_h

#include <InterViews/coord.h>
#include <QColor>
#include <QImage>

class RasterRep {
public:
    QImage image_;                    /* Format_RGB32 */
    Coord left_ = 0, bottom_ = 0, right_ = 0, top_ = 0;
};

class BitmapRep {
public:
    QImage mask_;                     /* Format_Mono, index 1 where set */
    Coord left_ = 0, bottom_ = 0, right_ = 0, top_ = 0;

    bool set(int x, int row) const {
        return mask_.valid(x, row) && mask_.pixelIndex(x, row) != 0;
    }

    /* the bitmap in color: on where set, off elsewhere */
    QImage colored(QColor on, QColor off) const;
};

#endif
