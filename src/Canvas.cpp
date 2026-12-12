#include "Canvas.h"
#include "SignalCore.h"
#include "lua.h"
#include "lualib.h"

namespace Luwow::Canvas {

namespace {

const char* sourceName(PointerData::source source) {
    switch (source) {
        case PointerData::Button1: return "Button1";
        case PointerData::Button2: return "Button2";
        case PointerData::Button3: return "Button3";
    }
    return "";
}

const char* phaseEvent(PointerPhase phase) {
    switch (phase) {
        case PointerPhase::Down: return "PointerDown";
        case PointerPhase::Move: return "PointerMove";
        case PointerPhase::Up: return "PointerUp";
    }
    return "";
}

// { source, position = { x, y }, pressure, angle }, without pressure and angle when the device doesn't report them
void pushPointer(lua_State* L, const PointerData& pointer) {
    lua_createtable(L, 0, 4);
    lua_pushstring(L, sourceName(pointer.src));
    lua_setfield(L, -2, "source");
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, pointer.pos.x);
    lua_setfield(L, -2, "x");
    lua_pushinteger(L, pointer.pos.y);
    lua_setfield(L, -2, "y");
    lua_setfield(L, -2, "position");
    if (pointer.pressure) {
        lua_pushnumber(L, *pointer.pressure);
        lua_setfield(L, -2, "pressure");
    }
    if (pointer.angle) {
        lua_pushinteger(L, *pointer.angle);
        lua_setfield(L, -2, "angle");
    }
}

} // namespace

std::shared_ptr<Canvas> Canvas::attach(Luwow::Engine::ILuauHost* host, const std::string& type, void* handle) {
    if (type != "Window" && type != "Panel") return nullptr;
    auto canvas = std::make_shared<Canvas>();
    canvas->host = host;
    if (!canvas->createSurface(type, handle)) return nullptr;
    canvas->self = canvas;
    return canvas;
}

Canvas::~Canvas() {
    destroySurface();
}

// Its surface draws nothing once it's gone
void Canvas::add(Shape shape) {
    shapes.push_back(std::move(shape));
    drawShape(shapes.back());
}

void Canvas::clear() {
    shapes.clear();
    redraw();
}

void Canvas::detach() {
    destroySurface();
}

void Canvas::pushSignal(lua_State* L, const std::string& event) {
    auto it = signals.find(event);
    if (it != signals.end()) {
        lua_getref(L, it->second);
        return;
    }
    Signals::pushSignal(L);
    signals[event] = lua_ref(L, -1);
}

void Canvas::forget(lua_State* L) {
    for (auto& [event, ref] : signals) {
        lua_getref(L, ref);
        Signals::disconnectAll(L, -1);
        lua_pop(L, 1);
        lua_unref(L, ref);
    }
    signals.clear();
    // The last hold on it may be this one, which ends it once it's let go of here
    std::shared_ptr<Canvas> last = std::move(self);
}

// Held while its handlers run, unless it's being let go of already
void Canvas::input(PointerPhase phase, const PointerData& pointer) {
    std::shared_ptr<Canvas> held = weak_from_this().lock();
    if (!held) return;
    Luwow::Engine::StateLock lock(host);
    if (!enabled) return;
    auto it = signals.find(phaseEvent(phase));
    if (it == signals.end()) return;
    lua_State* L = host->getMainState();
    lua_getref(L, it->second);
    pushPointer(L, pointer);
    Signals::fireSignal(L, -2, 1);
    lua_pop(L, 1);
}

void Canvas::scrolled(int right, int up) {
    std::shared_ptr<Canvas> held = weak_from_this().lock();
    if (!held) return;
    PointerData data { .src = PointerData::Button3, .pos = { .x = right, .y = up } };
    input(PointerPhase::Down, data);
    input(PointerPhase::Up, data);
}

// Its surface is left as it is, since this runs from it. The last of what holds the canvas may be let go of as this returns.
void Canvas::surfaceGone() {
    std::shared_ptr<Canvas> held = weak_from_this().lock();
    if (!held) return;
    Luwow::Engine::StateLock lock(host);
    forget(host->getMainState());
}

} // namespace Luwow::Canvas
