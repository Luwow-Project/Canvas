#include "Canvas.h"

#include <gtkmm/drawingarea.h>

#include <algorithm>
#include <cmath>

namespace Luwow::Canvas {

namespace {

// The layout a gui Window's or Panel's controls are put in. A Panel's handle is its layout, and a Window's is the
// window, whose first layout it is.
GtkLayout* layoutOf(const std::string& type, void* handle) {
    GtkWidget* widget = static_cast<GtkWidget*>(handle);
    if (type == "Panel") return GTK_IS_LAYOUT(widget) ? GTK_LAYOUT(widget) : nullptr;
    std::vector<GtkWidget*> found = { widget };
    for (size_t i = 0; i < found.size(); ++i) {
        if (GTK_IS_LAYOUT(found[i])) return GTK_LAYOUT(found[i]);
        if (!GTK_IS_CONTAINER(found[i])) continue;
        GList* children = gtk_container_get_children(GTK_CONTAINER(found[i]));
        for (GList* child = children; child; child = child->next) found.push_back(static_cast<GtkWidget*>(child->data));
        g_list_free(children);
    }
    return nullptr;
}

// At x and y, with its pressure and angle where the device reports them, such as a pen. GTK gives both from 0 to 1,
// the angle as a part of a turn.
PointerData pointerAt(PointerData::source source, GdkEvent* event, double x, double y) {
    PointerData pointer = { .src = source, .pos = { .x = (int)x, .y = (int)y } };
    double value = 0;
    if (gdk_event_get_axis(event, GDK_AXIS_PRESSURE, &value)) pointer.pressure = (float)std::clamp(value, 0.0, 1.0);
    if (gdk_event_get_axis(event, GDK_AXIS_ROTATION, &value)) pointer.angle = (int)std::lround(std::clamp(value, 0.0, 1.0) * 360) % 360;
    return pointer;
}

// Puts the layout's other children after the area, so they're drawn over it. A Panel's frame stays first.
void sendToBack(Canvas& canvas) {
    GtkWidget* surface = GTK_WIDGET(canvas.area->gobj());
    GList* children = gtk_container_get_children(GTK_CONTAINER(canvas.layout));
    for (GList* child = children; child; child = child->next) {
        GtkWidget* widget = static_cast<GtkWidget*>(child->data);
        if (widget == surface || (child == children && GTK_IS_FRAME(widget))) continue;
        int left = 0;
        int top = 0;
        gtk_container_child_get(GTK_CONTAINER(canvas.layout), widget, "x", &left, "y", &top, nullptr);
        g_object_ref(widget);
        gtk_container_remove(GTK_CONTAINER(canvas.layout), widget);
        gtk_layout_put(canvas.layout, widget, left, top);
        g_object_unref(widget);
    }
    g_list_free(children);
}

// Lets go of the area and the layout, whose area is being destroyed
void unhook(Canvas& canvas) {
    g_signal_handler_disconnect(canvas.layout, canvas.resizeHandler);
    g_signal_handler_disconnect(canvas.area->gobj(), canvas.destroyHandler);
    canvas.area = nullptr;
}

void layoutResized(GtkWidget* layout, GdkRectangle* allocation, gpointer data) {
    (void)layout;
    auto* canvas = static_cast<Canvas*>(data);
    int width = 0;
    int height = 0;
    canvas->area->get_size_request(width, height);
    if (width != allocation->width || height != allocation->height) canvas->area->set_size_request(allocation->width, allocation->height);
}

// Its control's layout is destroyed, and the area with it. gtkmm deletes the area once it's destroyed.
void areaDestroyed(GtkWidget* widget, gpointer data) {
    (void)widget;
    auto* canvas = static_cast<Canvas*>(data);
    unhook(*canvas);
    canvas->surfaceGone();
}

// A 1 pixel wide outline is drawn on the pixels' centers, half a pixel in, so it covers them rather than two halves.
// Returns the part of the surface the shape covers.
Gdk::Rectangle paintShape(Canvas& canvas, const Cairo::RefPtr<Cairo::Context>& cairo, const Shape& shape) {
    int left = std::min(shape.x1, shape.x2);
    int top = std::min(shape.y1, shape.y2);
    Gdk::Rectangle bounds(left, top, std::max(shape.x1, shape.x2) - left, std::max(shape.y1, shape.y2) - top);
    cairo->save();
    if (shape.clipped) {
        cairo->rectangle(shape.clipLeft, shape.clipTop, shape.clipRight - shape.clipLeft, shape.clipBottom - shape.clipTop);
        cairo->clip();
    }
    cairo->set_source_rgb(shape.red / 255.0, shape.green / 255.0, shape.blue / 255.0);
    if (shape.kind == Shape::Kind::FilledRect) {
        cairo->rectangle(shape.x1, shape.y1, shape.x2 - shape.x1, shape.y2 - shape.y1);
        cairo->fill();
    } else if (shape.kind == Shape::Kind::Rect) {
        cairo->set_line_width(1);
        cairo->rectangle(shape.x1 + 0.5, shape.y1 + 0.5, shape.x2 - shape.x1 - 1, shape.y2 - shape.y1 - 1);
        cairo->stroke();
    } else if (shape.kind == Shape::Kind::Line) {
        cairo->set_line_width(shape.thickness);
        cairo->move_to(shape.x1 + 0.5, shape.y1 + 0.5);
        cairo->line_to(shape.x2 + 0.5, shape.y2 + 0.5);
        cairo->stroke();
        int reach = shape.thickness + 1;
        bounds = Gdk::Rectangle(left - reach, top - reach, bounds.get_width() + reach * 2, bounds.get_height() + reach * 2);
    } else if (shape.kind == Shape::Kind::Image) {
        const Image& image = *shape.image;
        // Cairo only reads it
        auto surface = Cairo::ImageSurface::create(const_cast<unsigned char*>(image.pixels.data()), Cairo::FORMAT_ARGB32,
            image.width, image.height, image.width * 4);
        cairo->save();
        cairo->translate(shape.x1, shape.y1);
        cairo->scale((double)(shape.x2 - shape.x1) / image.width, (double)(shape.y2 - shape.y1) / image.height);
        cairo->set_source(surface, 0, 0);
        cairo->paint();
        cairo->restore();
    } else {
        cairo->move_to(shape.x1, shape.y1);
        Glib::RefPtr<Pango::Layout> text = canvas.area->create_pango_layout(shape.text);
        if (shape.textSize > 0) {
            Pango::FontDescription font = text->get_context()->get_font_description();
            font.set_absolute_size(shape.textSize * PANGO_SCALE);
            text->set_font_description(font);
        }
        text->show_in_cairo_context(cairo);
        Pango::Rectangle ink;
        Pango::Rectangle logical;
        text->get_pixel_extents(ink, logical);
        int right = std::max(ink.get_x() + ink.get_width(), logical.get_x() + logical.get_width());
        int bottom = std::max(ink.get_y() + ink.get_height(), logical.get_y() + logical.get_height());
        bounds = Gdk::Rectangle(shape.x1 - 1, shape.y1 - 1, right + 2, bottom + 2);
    }
    cairo->restore();
    if (shape.clipped) {
        Gdk::Rectangle clip(shape.clipLeft, shape.clipTop, shape.clipRight - shape.clipLeft, shape.clipBottom - shape.clipTop);
        gdk_rectangle_intersect(bounds.gobj(), clip.gobj(), bounds.gobj());
    }
    return bounds;
}

bool onDraw(Canvas& canvas, const Cairo::RefPtr<Cairo::Context>& cairo) {
    int width = canvas.area->get_allocated_width();
    int height = canvas.area->get_allocated_height();
    if (width <= 0 || height <= 0) return false;
    if (!canvas.backing || width != canvas.backingWidth || height != canvas.backingHeight) {
        canvas.backing = canvas.area->get_window()->create_similar_image_surface(Cairo::FORMAT_ARGB32, width, height, 0);
        canvas.backingWidth = width;
        canvas.backingHeight = height;
        canvas.stale = true;
    }
    if (canvas.stale) {
        auto context = Cairo::Context::create(canvas.backing);
        context->set_operator(Cairo::OPERATOR_CLEAR);
        context->paint();
        context->set_operator(Cairo::OPERATOR_OVER);
        for (const Shape& shape : canvas.shapes) paintShape(canvas, context, shape);
        canvas.stale = false;
    }
    cairo->set_source(canvas.backing, 0, 0);
    cairo->paint();
    return false;
}

bool onButton(Canvas& canvas, GdkEventButton* event) {
    bool down = event->type == GDK_BUTTON_PRESS;
    if ((!down && event->type != GDK_BUTTON_RELEASE) || gdk_event_get_pointer_emulated((GdkEvent*)event)) return true;
    if (event->button != GDK_BUTTON_PRIMARY && event->button != GDK_BUTTON_SECONDARY) return false;
    PointerData::source button = event->button == GDK_BUTTON_PRIMARY ? PointerData::Button1 : PointerData::Button2;
    canvas.input(down ? PointerPhase::Down : PointerPhase::Up, pointerAt(button, (GdkEvent*)event, event->x, event->y));
    return true;
}

// Over the surface, or anywhere while a press grabs the pointer, with the button held: Button2 only when it's the
// right one alone, and Button1 while none is
bool onMotion(Canvas& canvas, GdkEventMotion* event) {
    if (gdk_event_get_pointer_emulated((GdkEvent*)event)) return true;
    bool right = (event->state & GDK_BUTTON3_MASK) && !(event->state & GDK_BUTTON1_MASK);
    canvas.input(PointerPhase::Move, pointerAt(right ? PointerData::Button2 : PointerData::Button1, (GdkEvent*)event, event->x, event->y));
    return true;
}

bool onScroll(Canvas& canvas, GdkEventScroll* event) {
    switch (event->direction) {
        case GDK_SCROLL_UP: canvas.scrolled(0, 1); break;
        case GDK_SCROLL_DOWN: canvas.scrolled(0, -1); break;
        case GDK_SCROLL_LEFT: canvas.scrolled(-1, 0); break;
        case GDK_SCROLL_RIGHT: canvas.scrolled(1, 0); break;
        case GDK_SCROLL_SMOOTH:
            if (event->delta_x != 0 || event->delta_y != 0) {
                canvas.scrolled((event->delta_x > 0) - (event->delta_x < 0), (event->delta_y < 0) - (event->delta_y > 0));
            }
            break;
    }
    return true;
}

// A touch is Button1
bool onTouch(Canvas& canvas, GdkEventTouch* event) {
    PointerData pointer = pointerAt(PointerData::Button1, (GdkEvent*)event, event->x, event->y);
    if (event->type == GDK_TOUCH_BEGIN) {
        canvas.input(PointerPhase::Down, pointer);
    } else if (event->type == GDK_TOUCH_UPDATE) {
        canvas.input(PointerPhase::Move, pointer);
    } else if (event->type == GDK_TOUCH_END || event->type == GDK_TOUCH_CANCEL) {
        canvas.input(PointerPhase::Up, pointer);
    }
    return true;
}

} // namespace

NativeCanvas::~NativeCanvas() = default;

bool Canvas::createSurface(const std::string& type, void* handle) {
    layout = layoutOf(type, handle);
    if (!layout) return false;
    area = Gtk::manage(new Gtk::DrawingArea());
    area->add_events(Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::SCROLL_MASK | Gdk::TOUCH_MASK);
    GtkAllocation allocation = {};
    gtk_widget_get_allocation(GTK_WIDGET(layout), &allocation);
    if (allocation.width > 1 && allocation.height > 1) area->set_size_request(allocation.width, allocation.height);
    gtk_layout_put(layout, GTK_WIDGET(area->gobj()), 0, 0);
    sendToBack(*this);
    area->show();

    // Disconnected when the area is deleted with the surface
    area->signal_button_press_event().connect([this](GdkEventButton* event) { return onButton(*this, event); }, false);
    area->signal_button_release_event().connect([this](GdkEventButton* event) { return onButton(*this, event); }, false);
    area->signal_scroll_event().connect([this](GdkEventScroll* event) { return onScroll(*this, event); }, false);
    area->signal_motion_notify_event().connect([this](GdkEventMotion* event) { return onMotion(*this, event); }, false);
    area->signal_touch_event().connect([this](GdkEventTouch* event) { return onTouch(*this, event); }, false);
    area->signal_draw().connect([this](const Cairo::RefPtr<Cairo::Context>& cairo) { return onDraw(*this, cairo); }, false);
    resizeHandler = g_signal_connect_after(layout, "size-allocate", G_CALLBACK(layoutResized), this);
    destroyHandler = g_signal_connect(area->gobj(), "destroy", G_CALLBACK(areaDestroyed), this);
    return true;
}

void Canvas::destroySurface() {
    backing = Cairo::RefPtr<Cairo::Surface>();
    if (!area) return;
    Gtk::DrawingArea* destroyed = area;
    unhook(*this);
    delete destroyed;
}

void Canvas::redraw() {
    stale = true;
    if (area) area->queue_draw();
}

void Canvas::drawShape(const Shape& shape) {
    if (!area) return;
    if (stale || !backing || area->get_allocated_width() != backingWidth || area->get_allocated_height() != backingHeight) {
        redraw();
        return;
    }
    Gdk::Rectangle bounds = paintShape(*this, Cairo::Context::create(backing), shape);
    area->queue_draw_area(bounds.get_x(), bounds.get_y(), bounds.get_width(), bounds.get_height());
}

bool decodeImage(const void* data, size_t size, Image& image) {
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    bool written = gdk_pixbuf_loader_write(loader, static_cast<const guchar*>(data), size, nullptr);
    bool closed = gdk_pixbuf_loader_close(loader, nullptr);
    GdkPixbuf* pixbuf = written && closed ? gdk_pixbuf_loader_get_pixbuf(loader) : nullptr;
    if (pixbuf) {
        image.width = gdk_pixbuf_get_width(pixbuf);
        image.height = gdk_pixbuf_get_height(pixbuf);
        image.pixels.assign((size_t)image.width * image.height * 4, 0);
        cairo_surface_t* surface = cairo_image_surface_create_for_data(image.pixels.data(), CAIRO_FORMAT_ARGB32, image.width, image.height, image.width * 4);
        cairo_t* cairo = cairo_create(surface);
        gdk_cairo_set_source_pixbuf(cairo, pixbuf, 0, 0);
        cairo_paint(cairo);
        cairo_destroy(cairo);
        cairo_surface_destroy(surface);
    }
    g_object_unref(loader);
    return pixbuf != nullptr;
}

} // namespace Luwow::Canvas
