#pragma once

#include <climits>

struct HWND__;
struct HDC__;
struct HBITMAP__;

namespace Luwow::Canvas {

struct NativeCanvas {
    HWND__* hParent = nullptr;
    HWND__* hSurface = nullptr;
    // Where the mouse last moved to
    struct {
        long x;
        long y;
    } lastMove = { INT_MIN, INT_MIN };
    // The shapes drawn on a bitmap of its size, which a shape added is drawn on alone.
    HDC__* backing = nullptr;
    HBITMAP__* backingBitmap = nullptr;
    void* backingPrevious = nullptr;
    int backingWidth = 0;
    int backingHeight = 0;
    bool stale = true;
    bool pressed[2] = {};
};

} // namespace Luwow::Canvas
