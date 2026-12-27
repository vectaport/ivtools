/*
 * Qt spike: a Qt-owned window whose one widget draws an InterViews Glyph
 * tree through the Qt-backed Canvas.
 */

#include <QApplication>
#include <QWidget>

#include "glyphwidget.h"
#include "tree.h"

int dispatch_test();
int event_test();
int event_demo(const char* grab);
int reenter_test();
int reactor_test();
int canvas_test();
int input_test();

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    /* --dispatch-test checks QtDispatcher and exits */
    if (argc > 1 && QString(argv[1]) == "--dispatch-test") {
        return dispatch_test();
    }
    /* --event-test checks Qt input as InterViews Events and exits */
    if (argc > 1 && QString(argv[1]) == "--event-test") {
        return event_test();
    }
    /* --event-demo opens a window to click, drag and type in */
    if (argc > 1 && QString(argv[1]) == "--event-demo") {
        return event_demo(argc > 2 ? argv[2] : nullptr);
    }
    /* --reenter-test pumps and tears down the bridge from its own callbacks */
    if (argc > 1 && QString(argv[1]) == "--reenter-test") {
        return reenter_test();
    }
#ifdef HAVE_ACE
    /* --reactor-test checks the ACE-lite reactor waiting in Qt's event loop */
    if (argc > 1 && QString(argv[1]) == "--reactor-test") {
        return reactor_test();
    }
#endif
    /* --canvas-test checks Canvas's buffer and damage interface */
    if (argc > 1 && QString(argv[1]) == "--canvas-test") {
        return canvas_test();
    }
#ifdef HAVE_QTTEST
    /* --input-test checks input reaching nested 2.6 Interactors */
    if (argc > 1 && QString(argv[1]) == "--input-test") {
        return input_test();
    }
#endif
    GlyphWidget w(make_tree());
    w.setWindowTitle("qtspike");
    /* --grab file.png renders once and saves it, for checking without a window */
    if (argc > 2 && QString(argv[1]) == "--grab") {
        return w.grab().save(argv[2]) ? 0 : 1;
    }
    w.show();
    return app.exec();
}
