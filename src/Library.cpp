#include "Library.h"
#include "Canvas.h"
#include "IGuiModule.h"
#include "SignalCore.h"
#include "Userdata.h"
#include "lua.h"
#include "lualib.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>

namespace Luwow::Canvas {

namespace {

ILuauHost* host = nullptr;

void runWork(void* work) {
    (*static_cast<const std::function<void()>*>(work))();
}

// Runs work on the gui library's main thread, where the native windows are used, and waits for it
void onMainThread(lua_State* L, const std::function<void()>& work) {
    Luwow::Engine::Message message;
    message.topic = Luwow::Gui::Topics::RunOnMainThread;
    message.data = std::to_string(reinterpret_cast<uintptr_t>(&runWork)) + " " + std::to_string(reinterpret_cast<uintptr_t>(&work));
    message.state = L;
    if (!host->request(message)) luaL_error(L, "canvas needs the gui library");
    if (message.result != 1) luaL_error(L, "canvas can't reach the gui library's windows, its main loop has ended");
}

// Raises that the method's argument at index, named name, isn't what it must be
[[noreturn]] void argError(lua_State* L, const char* method, int index, const char* name, const char* what) {
    luaL_error(L, "Canvas:%s's %s must be %s, got %s", method, name, what, luaL_typename(L, index));
}

// The {x, y} or {width, height} argument, rounded to whole pixels
void pointArg(lua_State* L, int index, const char* method, const char* name, int& first, int& second) {
    bool read = lua_istable(L, index) && lua_objlen(L, index) == 2;
    if (read) {
        lua_rawgeti(L, index, 1);
        lua_rawgeti(L, index, 2);
        read = lua_isnumber(L, -2) && lua_isnumber(L, -1);
        if (read) {
            first = (int)std::lround(lua_tonumber(L, -2));
            second = (int)std::lround(lua_tonumber(L, -1));
        }
        lua_pop(L, 2);
    }
    if (!read) argError(L, method, index, name, "a table of two numbers");
}

// The optional { red, green, blue } argument, each 0 to 255, black when it's left out
void colorArg(lua_State* L, int index, const char* method, Shape& shape) {
    if (lua_isnoneornil(L, index)) return;
    bool read = lua_istable(L, index) && lua_objlen(L, index) == 3;
    unsigned char* channels[] = { &shape.red, &shape.green, &shape.blue };
    for (int i = 0; read && i < 3; ++i) {
        lua_rawgeti(L, index, i + 1);
        double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1;
        lua_pop(L, 1);
        read = value >= 0 && value <= 255;
        if (read) *channels[i] = (unsigned char)value;
    }
    if (!read) argError(L, method, index, "color", "{ red, green, blue }, each 0 to 255");
}

// The optional whole number argument, at least least, fallback when it's left out
int countArg(lua_State* L, int index, const char* method, const char* name, int least, int fallback, const char* what) {
    if (lua_isnoneornil(L, index)) return fallback;
    double value = lua_isnumber(L, index) ? lua_tonumber(L, index) : least - 1;
    if (!(value >= least && value <= 1e6)) argError(L, method, index, name, what);
    return (int)std::lround(value);
}

class CanvasHandle {
public:
    static constexpr const char* Name = "Canvas";

    explicit CanvasHandle(std::shared_ptr<Canvas> canvas) : canvas(std::move(canvas)) {}

    // canvas:drawLine(from, to, color?, thickness?)
    int drawLine(lua_State* L) {
        Shape shape;
        pointArg(L, 2, "drawLine", "from", shape.x1, shape.y1);
        pointArg(L, 3, "drawLine", "to", shape.x2, shape.y2);
        colorArg(L, 4, "drawLine", shape);
        shape.thickness = countArg(L, 5, "drawLine", "thickness", 1, 1, "a number, 1 or more");
        add(L, std::move(shape));
        return 0;
    }

    // canvas:drawRect(position, size, color?, filled?)
    int drawRect(lua_State* L) {
        Shape shape;
        int width = 0;
        int height = 0;
        pointArg(L, 2, "drawRect", "position", shape.x1, shape.y1);
        pointArg(L, 3, "drawRect", "size", width, height);
        shape.x2 = shape.x1 + width;
        shape.y2 = shape.y1 + height;
        colorArg(L, 4, "drawRect", shape);
        if (!lua_isnoneornil(L, 5) && !lua_isboolean(L, 5)) argError(L, "drawRect", 5, "filled", "a boolean");
        shape.kind = lua_toboolean(L, 5) ? Shape::Kind::FilledRect : Shape::Kind::Rect;
        add(L, std::move(shape));
        return 0;
    }

    // canvas:drawText(text, position, color?, size?)
    int drawText(lua_State* L) {
        Shape shape;
        shape.kind = Shape::Kind::Text;
        if (!lua_isstring(L, 2)) argError(L, "drawText", 2, "text", "a string");
        shape.text = lua_tostring(L, 2);
        pointArg(L, 3, "drawText", "position", shape.x1, shape.y1);
        colorArg(L, 4, "drawText", shape);
        shape.textSize = countArg(L, 5, "drawText", "size", 0, 0, "a number, 0 or more");
        add(L, std::move(shape));
        return 0;
    }

    // canvas:drawImage(data, position, size?), the image file in a buffer, at its own size by default
    int drawImage(lua_State* L) {
        if (!lua_isbuffer(L, 2)) argError(L, "drawImage", 2, "data", "a buffer");
        size_t size = 0;
        void* data = lua_tobuffer(L, 2, &size);
        Shape shape;
        shape.kind = Shape::Kind::Image;
        pointArg(L, 3, "drawImage", "position", shape.x1, shape.y1);
        auto image = std::make_shared<Image>();
        if (!decodeImage(data, size, *image)) luaL_error(L, "Canvas:drawImage's data couldn't be read, expected a PNG or a JPEG");
        int width = image->width;
        int height = image->height;
        if (!lua_isnoneornil(L, 4)) pointArg(L, 4, "drawImage", "size", width, height);
        if (width <= 0 || height <= 0) luaL_error(L, "Canvas:drawImage's size must be more than 0 each way");
        shape.x2 = shape.x1 + width;
        shape.y2 = shape.y1 + height;
        shape.image = std::move(image);
        add(L, std::move(shape));
        return 0;
    }

    // canvas:setClip(position, size), cutting what's drawn after it off outside that rectangle
    int setClip(lua_State* L) {
        if (lua_isnoneornil(L, 2) && lua_isnoneornil(L, 3)) {
            canvas->clip.reset();
            return 0;
        }
        int left = 0;
        int top = 0;
        int width = 0;
        int height = 0;
        pointArg(L, 2, "setClip", "position", left, top);
        pointArg(L, 3, "setClip", "size", width, height);
        if (width < 0 || height < 0) luaL_error(L, "Canvas:setClip's size must be 0 or more each way");
        canvas->clip = std::array<int, 4>{ left, top, left + width, top + height };
        return 0;
    }

    // canvas:clear(), taking away everything drawn, and the clip rectangle
    int clear(lua_State* L) {
        canvas->clip.reset();
        onMainThread(L, [&] { canvas->clear(); });
        return 0;
    }

    // canvas:destroy(), taking its surface out of its control and disconnecting its signals' handlers
    int destroy(lua_State* L) {
        onMainThread(L, [&] { canvas->detach(); });
        canvas->forget(L);
        return 0;
    }

    // canvas.PointerDown, canvas.PointerMove and canvas.PointerUp, named by the key
    int getSignal(lua_State* L) {
        canvas->pushSignal(L, lua_tostring(L, 2));
        return 1;
    }

    // canvas.Enabled, whether its pointer's events fire
    int getEnabled(lua_State* L) {
        lua_pushboolean(L, canvas->enabled);
        return 1;
    }

    int setEnabled(lua_State* L) {
        if (!lua_isboolean(L, 3)) luaL_error(L, "Canvas's Enabled must be a boolean, got %s", luaL_typename(L, 3));
        canvas->enabled = lua_toboolean(L, 3);
        return 0;
    }

private:
    // Draws the shape over what's drawn, cut off by the clip rectangle
    void add(lua_State* L, Shape shape) {
        if (canvas->clip) {
            shape.clipped = true;
            shape.clipLeft = (*canvas->clip)[0];
            shape.clipTop = (*canvas->clip)[1];
            shape.clipRight = (*canvas->clip)[2];
            shape.clipBottom = (*canvas->clip)[3];
        }
        onMainThread(L, [&] { canvas->add(std::move(shape)); });
    }

    std::shared_ptr<Canvas> canvas;
};

using Handle = Luwow::Engine::Userdata<CanvasHandle>;

// canvas.new(control)
int canvasNew(lua_State* L) {
    Luwow::Engine::Message message;
    message.topic = Luwow::Gui::Topics::NativeHandle;
    message.state = L;
    lua_pushvalue(L, 1);
    bool handled = host->request(message);
    lua_pop(L, 1);
    if (!handled) luaL_error(L, "canvas needs the gui library");
    if (message.result != 1) luaL_error(L, "canvas.new takes a gui Window or Panel, got %s", luaL_typename(L, 1));

    // "<Type> <address>"
    size_t space = message.data.rfind(' ');
    std::string type = message.data.substr(0, space);
    void* nativeHandle = reinterpret_cast<void*>((uintptr_t)std::strtoull(message.data.c_str() + space + 1, nullptr, 10));
    if (type != "Window" && type != "Panel") luaL_error(L, "canvas.new takes a gui Window or Panel, got a %s", type.c_str());
    if (!nativeHandle) luaL_error(L, "canvas.new's %s isn't in an open window", type.c_str());

    std::shared_ptr<Canvas> canvas;
    onMainThread(L, [&] { canvas = Canvas::attach(host, type, nativeHandle); });
    if (!canvas) luaL_error(L, "canvas.new couldn't make a surface in the %s", type.c_str());
    Handle::Push(L, std::move(canvas));
    return 1;
}

LuauExport exports[] = {
    { "new", canvasNew },
    { nullptr, nullptr }
};

} // namespace

ILuauModule* Library::initialize(ILuauHost* luauHost) {
    host = luauHost;
    lua_State* L = host->getMainState();
    Signals::registerSignals(L, host);
    Handle::Register(L,
        {
            { "drawLine", &CanvasHandle::drawLine },
            { "drawRect", &CanvasHandle::drawRect },
            { "drawText", &CanvasHandle::drawText },
            { "drawImage", &CanvasHandle::drawImage },
            { "setClip", &CanvasHandle::setClip },
            { "clear", &CanvasHandle::clear },
            { "destroy", &CanvasHandle::destroy },
        },
        {
            { "PointerDown", &CanvasHandle::getSignal, nullptr },
            { "PointerMove", &CanvasHandle::getSignal, nullptr },
            { "PointerUp", &CanvasHandle::getSignal, nullptr },
            { "Enabled", &CanvasHandle::getEnabled, &CanvasHandle::setEnabled },
        });
    return new Library();
}

Luwow::Engine::RunMode Library::getRunMode() const {
    return LUWOW_MODULE_RUN_MODE;
}

const char* Library::getModuleName() const {
    return "canvas";
}

const char* Library::getModuleAlias() const {
    return "Luwow";
}

const LuauExport* Library::getExports() const {
    return exports;
}

} // namespace Luwow::Canvas

LUWOW_REGISTER_MODULE(Luwow::Canvas::Library)
