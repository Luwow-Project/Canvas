#pragma once

#include <cairomm/refptr.h>

typedef struct _GtkLayout GtkLayout;

namespace Gtk {
    class DrawingArea;
}
namespace Cairo {
    class Surface;
}

namespace Luwow::Canvas {

struct NativeCanvas {
    // In the Linux file, where the backing's type is known
    ~NativeCanvas();

    GtkLayout* layout = nullptr;
    Gtk::DrawingArea* area = nullptr;
    unsigned long resizeHandler = 0;
    unsigned long destroyHandler = 0;
    // The shapes drawn on a surface of its size, which a shape added is drawn on alone. All of them are drawn on it
    // again when it's drawn while it's stale, which it is once the shapes change otherwise.
    Cairo::RefPtr<Cairo::Surface> backing;
    int backingWidth = 0;
    int backingHeight = 0;
    bool stale = true;
};

} // namespace Luwow::Canvas
