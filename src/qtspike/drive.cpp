/*
 * Scripted input for a program with its own main(): linked into it, this
 * plays the script in IVQT_SCRIPT once the program's QApplication exists.
 * One step runs per timer, so a step can land inside a nested read, as a
 * drag's motions do.  Steps are separated by spaces:
 *
 *   m X Y     move the pointer to X, Y from the main window's top left
 *   d N, u N  press, release button N, numbered as X does
 *   t TEXT    type TEXT, where _ is a space and ~ is Return
 *   c KEY     type KEY with Control as X means it
 *   f X Y     tap a finger at X, Y; F taps two, one each side of it
 *   w MS      wait
 *   s FILE    save an image of every visible window, placed as on screen
 *   q         exit with status 0
 */

#include <QApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QTest>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

static QStringList steps;
static QPointer<QWidget> mainwin;
static QPointer<QWindow> pressed;     /* gets the pointer until the release */
static Qt::MouseButton held = Qt::NoButton;

static QString next() { return steps.isEmpty() ? QString() : steps.takeFirst(); }

static QWindow* under(const QPoint& at) {
    if (pressed) return pressed;
    QWidget* w = QApplication::topLevelAt(at);
    return w != nullptr ? w->windowHandle() : nullptr;
}

static void save(const QString& file) {
    QRect all;
    QWidgetList shown;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (!w->isVisible()) continue;
        if (w == mainwin) shown.prepend(w);
        else shown.append(w);
        all |= w->frameGeometry();
    }
    QImage img(all.size(), QImage::Format_RGB32);
    img.fill(Qt::darkGray);
    for (QWidget* w : shown) w->render(&img, w->geometry().topLeft() - all.topLeft());
    img.save(file);
}

static Qt::MouseButton button(const QString& n) {
    return n == "1" ? Qt::LeftButton : n == "2" ? Qt::MiddleButton : Qt::RightButton;
}

/* QTest numbers its events instead of timing them; time them, so that a
 * quick second press is a double click and a slow release a drag */
static void stamp() {
    static QElapsedTimer clock;
    if (!clock.isValid()) clock.start();
    QTest::lastMouseTimestamp = 1000 + int(clock.elapsed());
}

static void step() {
    if (!mainwin) {
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (w->isVisible()) mainwin = w;
        }
        QTimer::singleShot(100, step);
        return;
    }
    if (steps.isEmpty()) return;
    QString op = next();
    QStringList args;
    for (int n = op == "m" || op == "f" || op == "F" ? 2 : op == "q" ? 0 : 1; n > 0; --n) args << next();
    /* armed first: a step may not return until later ones have run */
    QTimer::singleShot(op == "w" ? args[0].toInt() : 30, step);

    stamp();
    QPoint at = QCursor::pos();
    if (op == "m") {
        at = mainwin->mapToGlobal(QPoint(args[0].toInt(), args[1].toInt()));
        QCursor::setPos(at);
        if (QWindow* w = under(at)) QTest::mouseMove(w, w->mapFromGlobal(at));
    } else if (op == "d") {
        QWindow* w = under(at);
        if (w == nullptr) return;
        pressed = w;
        held = button(args[0]);
        QTest::mousePress(w, held, {}, w->mapFromGlobal(at));
    } else if (op == "u") {
        QWindow* w = under(at);
        pressed = nullptr;
        if (w != nullptr) QTest::mouseRelease(w, button(args[0]), {}, w->mapFromGlobal(at));
    } else if (op == "f" || op == "F") {
        static QPointingDevice* screen = QTest::createTouchDevice();
        QPoint to = mainwin->mapToGlobal(QPoint(args[0].toInt(), args[1].toInt()));
        QWindow* w = under(to);
        if (w == nullptr) return;
        QPoint p = w->mapFromGlobal(to), half(20, 0);
        if (op == "F") {
            QTest::touchEvent(w, screen).press(0, p - half);
            QTest::touchEvent(w, screen).stationary(0).press(1, p + half);
            QTest::touchEvent(w, screen).release(0, p - half).release(1, p + half);
        } else {
            QTest::touchEvent(w, screen).press(0, p);
            QTest::touchEvent(w, screen).release(0, p);
        }
    } else if (op == "t" || op == "c") {
        QWidget* to = QApplication::activePopupWidget();
        if (to == nullptr) to = QApplication::activeWindow();
        if (to == nullptr) to = mainwin;
        Qt::KeyboardModifiers mods;
        if (op == "c") mods = Qt::ControlModifier;
        for (QChar c : args[0]) {
            char k = c == '_' ? ' ' : c == '~' ? '\r' : c.toLatin1();
            QTest::keyClick(to->windowHandle(), k, mods);
        }
    } else if (op == "s") {
        save(args[0]);
    } else if (op == "q") {
        fflush(nullptr);
        _exit(0);
    }
}

static void start() {
    const char* script = getenv("IVQT_SCRIPT");
    if (script == nullptr) return;
    steps = QString::fromUtf8(script).split(' ', Qt::SkipEmptyParts);
    QTimer::singleShot(100, step);
}

Q_COREAPP_STARTUP_FUNCTION(start)
