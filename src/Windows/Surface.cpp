// std::min and std::max rather than the macros
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "Canvas.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <map>
#include <memory>

namespace Luwow::Canvas {

namespace {

const char* const SurfaceClass = "LuwowCanvasSurface";
// Posted to the surface to put it behind its control's other children again
const UINT SinkMessage = WM_APP + 1;

POINT clientPoint(LPARAM lParam) {
    return { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
}

POINT screenToClient(HWND hWnd, LPARAM lParam) {
    POINT point = clientPoint(lParam);
    ScreenToClient(hWnd, &point);
    return point;
}

// The message font at a height in pixels
HFONT messageFont(int size) {
    static std::map<int, HFONT> fonts;
    HFONT& font = fonts[size];
    if (!font) {
        NONCLIENTMETRICSA metrics = {};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
        metrics.lfMessageFont.lfHeight = -size;
        font = CreateFontIndirectA(&metrics.lfMessageFont);
    }
    return font;
}

void drawImage(HDC dc, const Shape& shape) {
    const Image& image = *shape.image;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = image.width;
    // Its rows from the top
    info.bmiHeader.biHeight = -image.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bitmap) return;
    memcpy(bits, image.pixels.data(), image.pixels.size());
    HDC source = CreateCompatibleDC(dc);
    HGDIOBJ previous = SelectObject(source, bitmap);
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(dc, shape.x1, shape.y1, shape.x2 - shape.x1, shape.y2 - shape.y1, source, 0, 0, image.width, image.height, blend);
    SelectObject(source, previous);
    DeleteDC(source);
    DeleteObject(bitmap);
}

// The part of the surface a shape covers
RECT boundsOf(HDC dc, const Shape& shape) {
    RECT bounds = { std::min(shape.x1, shape.x2), std::min(shape.y1, shape.y2), std::max(shape.x1, shape.x2), std::max(shape.y1, shape.y2) };
    if (shape.kind == Shape::Kind::Text) {
        SIZE size = {};
        GetTextExtentPoint32A(dc, shape.text.c_str(), (int)shape.text.size(), &size);
        bounds = { shape.x1, shape.y1, shape.x1 + size.cx, shape.y1 + size.cy };
        InflateRect(&bounds, 1, 1);
    } else if (shape.kind == Shape::Kind::Line || shape.kind == Shape::Kind::Rect) {
        InflateRect(&bounds, shape.thickness + 1, shape.thickness + 1);
    }
    return bounds;
}

// A mouse's, which reports no pressure or angle
PointerData pointerAt(PointerData::source source, POINT point) {
    return { .src = source, .pos = { .x = (int)point.x, .y = (int)point.y } };
}

// A touch's or a pen's, with its pressure and angle where the device reports them. Windows' pressure is from 0 to
// 1024, and its angles are in degrees.
bool pointerInfo(WPARAM wParam, POINT point, PointerData& pointer) {
    UINT32 id = GET_POINTERID_WPARAM(wParam);
    POINTER_INPUT_TYPE type = PT_POINTER;
    if (!GetPointerType(id, &type)) return false;
    pointer = pointerAt(PointerData::Button1, point);
    if (type == PT_TOUCH) {
        POINTER_TOUCH_INFO info = {};
        if (GetPointerTouchInfo(id, &info)) {
            if (info.touchMask & TOUCH_MASK_PRESSURE) pointer.pressure = std::clamp(info.pressure / 1024.0f, 0.0f, 1.0f);
            if (info.touchMask & TOUCH_MASK_ORIENTATION) pointer.angle = (int)(info.orientation % 360);
        }
        return true;
    }
    if (type == PT_PEN) {
        POINTER_PEN_INFO info = {};
        if (GetPointerPenInfo(id, &info)) {
            if (info.penMask & PEN_MASK_PRESSURE) pointer.pressure = std::clamp(info.pressure / 1024.0f, 0.0f, 1.0f);
            if (info.penMask & PEN_MASK_ROTATION) pointer.angle = (int)(info.rotation % 360);
        }
        return true;
    }
    return false;
}

// Draws a shape, returning the part of the surface it covers
RECT paintShape(HDC dc, const Shape& shape) {
    int saved = SaveDC(dc);
    if (shape.clipped) IntersectClipRect(dc, shape.clipLeft, shape.clipTop, shape.clipRight, shape.clipBottom);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ previousFont = SelectObject(dc, shape.textSize > 0 ? (HGDIOBJ)messageFont(shape.textSize) : GetStockObject(DEFAULT_GUI_FONT));
    RECT bounds = boundsOf(dc, shape);
    COLORREF color = RGB(shape.red, shape.green, shape.blue);
    if (shape.kind == Shape::Kind::FilledRect) {
        HBRUSH brush = CreateSolidBrush(color);
        RECT rect = { shape.x1, shape.y1, shape.x2, shape.y2 };
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    } else if (shape.kind == Shape::Kind::Image) {
        drawImage(dc, shape);
    } else if (shape.kind == Shape::Kind::Text) {
        SetTextColor(dc, color);
        TextOutA(dc, shape.x1, shape.y1, shape.text.c_str(), (int)shape.text.size());
    } else {
        HPEN pen = CreatePen(PS_SOLID, shape.thickness, color);
        HGDIOBJ previousPen = SelectObject(dc, pen);
        if (shape.kind == Shape::Kind::Line) {
            MoveToEx(dc, shape.x1, shape.y1, NULL);
            LineTo(dc, shape.x2, shape.y2);
        } else {
            HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, shape.x1, shape.y1, shape.x2, shape.y2);
            SelectObject(dc, previousBrush);
        }
        SelectObject(dc, previousPen);
        DeleteObject(pen);
    }
    SelectObject(dc, previousFont);
    RestoreDC(dc, saved);
    if (shape.clipped) {
        RECT clip = { shape.clipLeft, shape.clipTop, shape.clipRight, shape.clipBottom };
        IntersectRect(&bounds, &bounds, &clip);
    }
    return bounds;
}

// Paints a part of the surface again from its bitmap, all of it for NULL
void show(Canvas& canvas, const RECT* area) {
    InvalidateRect(canvas.hSurface, area, FALSE);
    RECT shown = {};
    if (area) shown = *area;
    else GetClientRect(canvas.hSurface, &shown);
    MapWindowPoints(canvas.hSurface, NULL, (POINT*)&shown, 2);
    for (HWND sibling = GetWindow(canvas.hSurface, GW_HWNDFIRST); sibling; sibling = GetWindow(sibling, GW_HWNDNEXT)) {
        RECT siblingRect = {};
        RECT overlap = {};
        if (sibling == canvas.hSurface || !(GetWindowLongPtr(sibling, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) continue;
        GetWindowRect(sibling, &siblingRect);
        if (!IntersectRect(&overlap, &shown, &siblingRect)) continue;
        MapWindowPoints(NULL, sibling, (POINT*)&overlap, 2);
        InvalidateRect(sibling, &overlap, FALSE);
    }
}

void releaseBacking(Canvas& canvas) {
    if (!canvas.backing) return;
    SelectObject(canvas.backing, canvas.backingPrevious);
    DeleteObject(canvas.backingBitmap);
    DeleteDC(canvas.backing);
    canvas.backing = NULL;
    canvas.backingBitmap = NULL;
}

// Made again at the surface's size when it's resized
void updateBacking(Canvas& canvas) {
    RECT client = {};
    GetClientRect(canvas.hSurface, &client);
    if (!canvas.backing || client.right != canvas.backingWidth || client.bottom != canvas.backingHeight) {
        releaseBacking(canvas);
        HDC screen = GetDC(NULL);
        canvas.backing = CreateCompatibleDC(screen);
        canvas.backingBitmap = CreateCompatibleBitmap(screen, std::max(client.right, (LONG)1), std::max(client.bottom, (LONG)1));
        ReleaseDC(NULL, screen);
        canvas.backingPrevious = SelectObject(canvas.backing, canvas.backingBitmap);
        canvas.backingWidth = client.right;
        canvas.backingHeight = client.bottom;
        canvas.stale = true;
    }
    if (!canvas.stale) return;
    FillRect(canvas.backing, &client, GetSysColorBrush(COLOR_WINDOW));
    for (const Shape& shape : canvas.shapes) paintShape(canvas.backing, shape);
    canvas.stale = false;
}

// The surface follows its parent's size. A child made in the parent goes behind its siblings, so the surface is put
// behind it once it's made.
LRESULT CALLBACK ParentProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    (void)id;
    auto* canvas = (Canvas*)data;
    if (message == WM_SIZE) {
        MoveWindow(canvas->hSurface, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
    } else if (message == WM_PARENTNOTIFY && LOWORD(wParam) == WM_CREATE && (HWND)lParam != canvas->hSurface) {
        PostMessage(canvas->hSurface, SinkMessage, 0, 0);
    }
    return DefSubclassProc(hWnd, message, wParam, lParam);
}

// Lets go of its window and its parent's, which are being destroyed, or are already
void unhook(Canvas& canvas) {
    RemoveWindowSubclass(canvas.hParent, ParentProc, (UINT_PTR)&canvas);
    SetWindowLongPtr(canvas.hSurface, GWLP_USERDATA, 0);
    canvas.hSurface = NULL;
}

// A mouse button pressed or released on the surface, at a point of its client area
void press(Canvas& canvas, PointerData::source button, POINT point) {
    canvas.pressed[button == PointerData::Button2] = true;
    if (GetForegroundWindow() == GetAncestor(canvas.hSurface, GA_ROOT)) SetFocus(canvas.hSurface);
    SetCapture(canvas.hSurface);
    canvas.input(PointerPhase::Down, pointerAt(button, point));
}

void release(Canvas& canvas, PointerData::source button, POINT point) {
    bool& isPressed = canvas.pressed[button == PointerData::Button2];
    if (!isPressed) return;
    isPressed = false;
    if (!canvas.pressed[0] && !canvas.pressed[1]) ReleaseCapture();
    canvas.input(PointerPhase::Up, pointerAt(button, point));
}

// The mouse moved over the surface, or anywhere while a press holds the capture. With the button held, Button2 only
// when it's the right one alone, and Button1 while none is.
void moved(Canvas& canvas, POINT point) {
    if (point.x == canvas.lastMove.x && point.y == canvas.lastMove.y) return;
    canvas.lastMove = { point.x, point.y };
    canvas.input(PointerPhase::Move, pointerAt(canvas.pressed[1] && !canvas.pressed[0] ? PointerData::Button2 : PointerData::Button1, point));
}

// The capture was taken away, which ends the presses left where the cursor is. The canvas is held for both.
void captureLost(Canvas& canvas) {
    std::shared_ptr<Canvas> held = canvas.weak_from_this().lock();
    if (!held) return;
    POINT point = {};
    GetCursorPos(&point);
    ScreenToClient(canvas.hSurface, &point);
    bool ended[2] = { canvas.pressed[0], canvas.pressed[1] };
    canvas.pressed[0] = canvas.pressed[1] = false;
    if (ended[0]) canvas.input(PointerPhase::Up, pointerAt(PointerData::Button1, point));
    if (ended[1]) canvas.input(PointerPhase::Up, pointerAt(PointerData::Button2, point));
}

LRESULT CALLBACK SurfaceProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* canvas = (Canvas*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    if (!canvas) return DefWindowProc(hWnd, message, wParam, lParam);
    switch (message) {
        // Its bitmap, background and all, is copied, so it's never seen half drawn
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paintStruct = {};
            HDC dc = BeginPaint(hWnd, &paintStruct);
            updateBacking(*canvas);
            const RECT& area = paintStruct.rcPaint;
            BitBlt(dc, area.left, area.top, area.right - area.left, area.bottom - area.top, canvas->backing, area.left, area.top, SRCCOPY);
            EndPaint(hWnd, &paintStruct);
            return 0;
        }
        // Drawing it somewhere else
        case WM_PRINTCLIENT:
            updateBacking(*canvas);
            BitBlt((HDC)wParam, 0, 0, canvas->backingWidth, canvas->backingHeight, canvas->backing, 0, 0, SRCCOPY);
            return 0;
        case SinkMessage:
            SetWindowPos(hWnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            return 0;
        // Its control's window is destroyed, and the surface with it
        case WM_NCDESTROY:
            unhook(*canvas);
            canvas->surfaceGone();
            return DefWindowProc(hWnd, message, wParam, lParam);
        case WM_LBUTTONDOWN:
            press(*canvas, PointerData::Button1, clientPoint(lParam));
            return 0;
        case WM_RBUTTONDOWN:
            press(*canvas, PointerData::Button2, clientPoint(lParam));
            return 0;
        case WM_LBUTTONUP:
            release(*canvas, PointerData::Button1, clientPoint(lParam));
            return 0;
        case WM_RBUTTONUP:
            release(*canvas, PointerData::Button2, clientPoint(lParam));
            return 0;
        case WM_MOUSEMOVE:
            moved(*canvas, clientPoint(lParam));
            return 0;
        case WM_CAPTURECHANGED:
            if ((HWND)lParam != hWnd) captureLost(*canvas);
            return 0;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            int turn = GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1;
            if (message == WM_MOUSEWHEEL) canvas->scrolled(0, turn);
            else canvas->scrolled(turn, 0);
            return 0;
        }
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP: {
            PointerData pointer;
            if (!pointerInfo(wParam, screenToClient(hWnd, lParam), pointer)) break;
            PointerPhase phase = message == WM_POINTERDOWN ? PointerPhase::Down
                : message == WM_POINTERUP ? PointerPhase::Up : PointerPhase::Move;
            canvas->input(phase, pointer);
            return 0;
        }
    }
    return DefWindowProc(hWnd, message, wParam, lParam);
}

} // namespace

// A gui Window's and Panel's handles are the windows their controls are children of
bool Canvas::createSurface(const std::string& type, void* handle) {
    (void)type;
    static bool registered = [] {
        WNDCLASSEXA surfaceClass = {};
        surfaceClass.cbSize = sizeof(WNDCLASSEXA);
        surfaceClass.lpfnWndProc = SurfaceProc;
        surfaceClass.hInstance = GetModuleHandle(NULL);
        surfaceClass.hCursor = LoadCursor(NULL, IDC_ARROW);
        surfaceClass.hbrBackground = NULL;
        surfaceClass.lpszClassName = SurfaceClass;
        return RegisterClassExA(&surfaceClass) != 0;
    }();
    (void)registered;

    hParent = (HWND)handle;
    RECT client = {};
    GetClientRect(hParent, &client);
    hSurface = CreateWindowExA(0, SurfaceClass, "", WS_VISIBLE | WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        0, 0, client.right, client.bottom, hParent, NULL, GetModuleHandle(NULL), NULL);
    if (!hSurface) return false;
    SetWindowLongPtr(hSurface, GWLP_USERDATA, (LONG_PTR)this);
    SetWindowPos(hSurface, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowSubclass(hParent, ParentProc, (UINT_PTR)this, (DWORD_PTR)this);
    return true;
}

void Canvas::destroySurface() {
    releaseBacking(*this);
    if (!hSurface) return;
    HWND destroyed = hSurface;
    unhook(*this);
    DestroyWindow(destroyed);
}

void Canvas::redraw() {
    stale = true;
    if (hSurface) show(*this, NULL);
}

// Drawn on its bitmap while that's up to date, otherwise all of it is drawn when it's next painted
void Canvas::drawShape(const Shape& shape) {
    if (!hSurface) return;
    RECT client = {};
    GetClientRect(hSurface, &client);
    if (stale || !backing || client.right != backingWidth || client.bottom != backingHeight) {
        redraw();
        return;
    }
    RECT bounds = paintShape(backing, shape);
    show(*this, &bounds);
}

// Decoded by WIC, which reads PNG, JPEG, BMP, GIF and TIFF files
bool decodeImage(const void* data, size_t size, Image& image) {
    using Microsoft::WRL::ComPtr;
    if (size == 0 || size > MAXDWORD) return false;
    HRESULT initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    bool decoded = false;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        UINT width = 0;
        UINT height = 0;
        decoded = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
            && SUCCEEDED(factory->CreateStream(&stream))
            && SUCCEEDED(stream->InitializeFromMemory((BYTE*)data, (DWORD)size))
            && SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(), NULL, WICDecodeMetadataCacheOnDemand, &decoder))
            && SUCCEEDED(decoder->GetFrame(0, &frame))
            && SUCCEEDED(factory->CreateFormatConverter(&converter))
            && SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(converter->GetSize(&width, &height))
            && width > 0 && height > 0 && (UINT64)width * height * 4 <= MAXDWORD;
        if (decoded) {
            image.width = (int)width;
            image.height = (int)height;
            image.pixels.resize((size_t)width * height * 4);
            decoded = SUCCEEDED(converter->CopyPixels(NULL, width * 4, (UINT)image.pixels.size(), image.pixels.data()));
        }
    }
    // Left initialized when it already was some other way
    if (SUCCEEDED(initialized)) CoUninitialize();
    return decoded;
}

} // namespace Luwow::Canvas
