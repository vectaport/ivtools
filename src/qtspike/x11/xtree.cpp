/*
 * The spike's demo Glyph tree in an X11 InterViews window, for comparing
 * the Qt backend's rendering against the original.  Built against the
 * installed libIV, outside the spike's CMake project; see ../README.md.
 */

#include <InterViews/session.h>
#include <InterViews/window.h>

#include "../tree.h"

int main(int argc, char** argv) {
    Session* session = new Session("xtree", argc, argv);
    ApplicationWindow* w = new ApplicationWindow(make_tree());
    return session->run_window(w);
}
