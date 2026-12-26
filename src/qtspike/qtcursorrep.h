/* CursorRep for the Qt spike: a Qt shape, or an image with a hot spot. */

#ifndef qtspike_cursorrep_h
#define qtspike_cursorrep_h

#include <QCursor>
#include <QImage>
#include <QPixmap>

class CursorRep {
public:
    Qt::CursorShape shape_ = Qt::ArrowCursor;
    QImage image_;                    /* used in place of shape_ unless null */
    int hot_x_ = 0, hot_y_ = 0;       /* from the top left */

    /* made on demand: a Cursor can precede the QApplication a pixmap needs */
    QCursor cursor() const {
        if (image_.isNull()) return QCursor(shape_);
        return QCursor(QPixmap::fromImage(image_), hot_x_, hot_y_);
    }
};

#endif
