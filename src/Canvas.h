#pragma once

#include "ILuauHost.h"
#include "Natives.h"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace Luwow::Canvas {

struct PointerData {
    enum source {
        Button1,
        Button2,
        Button3
    } src;

    struct position {
        int x;
        int y;
    } pos;

    // From 0 to 1, and from 0 to 359 degrees. Empty from a device that doesn't report it, such as a mouse.
    std::optional<float> pressure;
    std::optional<int> angle;
};

// Where an input is in its life on a canvas
enum class PointerPhase {
    Down,
    Move,
    Up
};

// A picture decoded for a canvas, its pixels 32 bit, premultiplied, blue first
struct Image {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels;
};

// Decodes the image file's data. The platform's.
bool decodeImage(const void* data, size_t size, Image& image);

// A shape drawn on a canvas, in pixels from its top left.
struct Shape {
    enum class Kind { Line, Rect, FilledRect, Text, Image };
    Kind kind = Kind::Line;
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
    // In pixels, a line's and a rectangle's outline's
    int thickness = 1;
    // The text's height in pixels, 0 for the platform's
    int textSize = 0;
    // Only what's within the clip rectangle, its left and top in and its right and bottom out, is drawn
    int clipLeft = 0;
    int clipTop = 0;
    int clipRight = 0;
    int clipBottom = 0;
    bool clipped = false;
    // 0 to 255
    unsigned char red = 0;
    unsigned char green = 0;
    unsigned char blue = 0;
    std::string text;
    std::shared_ptr<const Image> image;
};

// What's drawn on a gui Window or Panel, and the signals of the pointer on it. It keeps itself while its surface is
// there, so what's drawn stays when its handle is collected.
class Canvas final : public std::enable_shared_from_this<Canvas>, public NativeCanvas {
public:
    // A canvas with a surface in the native window of a gui control of that type, nullptr when it can't have one.
    // On the main thread.
    static std::shared_ptr<Canvas> attach(Luwow::Engine::ILuauHost* host, const std::string& type, void* handle);
    // What's left of its surface goes with it
    ~Canvas();

    // Draws the shape over what's drawn, and takes everything drawn away
    void add(Shape shape);
    void clear();
    void detach();

    void pushSignal(lua_State* L, const std::string& event);
    // lets go of its signals and of itself
    void forget(lua_State* L);

    // Left, top, right and bottom of the clip rectangle shapes drawn now get. Used with the state lock.
    std::optional<std::array<int, 4>> clip;
    // Whether its pointer's events fire. Used with the state lock.
    bool enabled = true;
    // What's drawn, in order, kept after its surface is gone. Used on the main thread.
    std::vector<Shape> shapes;

    // Makes its surface in the native window of a gui control of that type, its handle as the gui library gives it.
    // False when the platform couldn't.
    bool createSurface(const std::string& type, void* handle);
    // Takes its surface away and lets go of what it drew with.
    void destroySurface();
    // Draws all of the shapes again
    void redraw();
    // Draws one of the shapes, the last one, over what's drawn
    void drawShape(const Shape& shape);

    // The pointer went down, moved or went up
    void input(PointerPhase phase, const PointerData& pointer);
    // A turn of the scroll wheel, which begins and ends at once. Each way is 1, -1 or 0 as input gives it.
    void scrolled(int right, int up);
    // Its native view went away with its control's, after which it draws nothing
    void surfaceGone();

private:
    Luwow::Engine::ILuauHost* host = nullptr;
    std::unordered_map<std::string, int> signals;
    std::shared_ptr<Canvas> self;
};

} // namespace Luwow::Canvas
