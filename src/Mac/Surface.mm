#import <Cocoa/Cocoa.h>

#include "Canvas.h"
#include <algorithm>
#include <cmath>

using Luwow::Canvas::PointerData;
using Luwow::Canvas::PointerPhase;
using Luwow::Canvas::Shape;

@interface LuwowCanvasSurfaceView : NSView {
    CGContextRef backing;
    NSSize backingSize;
    CGFloat backingScale;
}
@property (nonatomic, assign) Luwow::Canvas::Canvas* cppCanvas;
@property (nonatomic, assign) BOOL stale;
- (void)redraw;
- (void)drawShape:(const Shape&)shape;
@end

namespace Luwow::Canvas {
namespace {

// The view left its window, with its control's view
void viewGone(Canvas& canvas) {
    LuwowCanvasSurfaceView* view = (__bridge_transfer LuwowCanvasSurfaceView*)canvas.nativeView;
    canvas.nativeView = nullptr;
    view.cppCanvas = nullptr;
    canvas.surfaceGone();
}

} // namespace
} // namespace Luwow::Canvas

@implementation LuwowCanvasSurfaceView
- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) _stale = YES;
    return self;
}

- (void)dealloc {
    if (backing) CGContextRelease(backing);
}

- (BOOL)isFlipped {
    return YES;
}

- (void)viewDidMoveToWindow {
    if ([self window] || !self.cppCanvas) return;
    LuwowCanvasSurfaceView* keep = self;
    (void)keep;
    Luwow::Canvas::viewGone(*self.cppCanvas);
}

- (void)redraw {
    self.stale = YES;
    [self setNeedsDisplay:YES];
}

// Drawn on its bitmap while that's up to date, otherwise all of it is drawn when it's next drawn
- (void)drawShape:(const Shape&)shape {
    CGFloat scale = [self window] ? [[self window] backingScaleFactor] : 1;
    if (self.stale || !backing || !NSEqualSizes(backingSize, [self bounds].size) || backingScale != scale) {
        [self redraw];
        return;
    }
    [self setNeedsDisplayInRect:[self paintOnBacking:shape]];
}

- (NSRect)paintOnBacking:(const Shape&)shape {
    [NSGraphicsContext saveGraphicsState];
    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithCGContext:backing flipped:YES]];
    NSRect bounds = [self paintShape:shape];
    [NSGraphicsContext restoreGraphicsState];
    return bounds;
}

- (void)updateBacking {
    NSSize size = [self bounds].size;
    CGFloat scale = [self window] ? [[self window] backingScaleFactor] : 1;
    if (!backing || !NSEqualSizes(backingSize, size) || backingScale != scale) {
        if (backing) CGContextRelease(backing);
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        size_t width = (size_t)MAX(ceil(size.width * scale), 1.0);
        size_t height = (size_t)MAX(ceil(size.height * scale), 1.0);
        backing = CGBitmapContextCreate(nullptr, width, height, 8, 0, space, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        CGColorSpaceRelease(space);
        if (!backing) return;
        CGContextTranslateCTM(backing, 0, height);
        CGContextScaleCTM(backing, scale, -scale);
        backingSize = size;
        backingScale = scale;
        self.stale = YES;
    }
    if (!self.stale) return;
    CGContextClearRect(backing, CGRectMake(0, 0, size.width, size.height));
    if (self.cppCanvas) {
        for (const Shape& shape : self.cppCanvas->shapes) [self paintOnBacking:shape];
    }
    self.stale = NO;
}

// Its bitmap, which Core Graphics draws from its bottom up, so the flipped view is flipped back around it
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    [self updateBacking];
    if (!backing) return;
    CGImageRef image = CGBitmapContextCreateImage(backing);
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    CGContextSaveGState(context);
    CGContextTranslateCTM(context, 0, backingSize.height);
    CGContextScaleCTM(context, 1, -1);
    CGContextDrawImage(context, CGRectMake(0, 0, backingSize.width, backingSize.height), image);
    CGContextRestoreGState(context);
    CGImageRelease(image);
}

// A 1 point wide outline is drawn on the points' centers, half a point in, so it covers them rather than two halves.
// Returns the part of the view the shape covers.
- (NSRect)paintShape:(const Shape&)shape {
    NSColor* color = [NSColor colorWithSRGBRed:shape.red / 255.0 green:shape.green / 255.0 blue:shape.blue / 255.0 alpha:1];
    NSRect rect = NSMakeRect(shape.x1, shape.y1, shape.x2 - shape.x1, shape.y2 - shape.y1);
    NSRect bounds = NSInsetRect(CGRectStandardize(rect), -1, -1);
    NSRect clip = NSMakeRect(shape.clipLeft, shape.clipTop, shape.clipRight - shape.clipLeft, shape.clipBottom - shape.clipTop);
    [NSGraphicsContext saveGraphicsState];
    if (shape.clipped) NSRectClip(clip);
    [color set];
    if (shape.kind == Shape::Kind::FilledRect) {
        NSRectFill(rect);
    } else if (shape.kind == Shape::Kind::Rect) {
        [NSBezierPath strokeRect:NSInsetRect(rect, 0.5, 0.5)];
    } else if (shape.kind == Shape::Kind::Line) {
        NSBezierPath* path = [NSBezierPath bezierPath];
        [path setLineWidth:shape.thickness];
        [path moveToPoint:NSMakePoint(shape.x1 + 0.5, shape.y1 + 0.5)];
        [path lineToPoint:NSMakePoint(shape.x2 + 0.5, shape.y2 + 0.5)];
        [path stroke];
        bounds = NSInsetRect(bounds, -shape.thickness, -shape.thickness);
    } else if (shape.kind == Shape::Kind::Image) {
        [self drawImage:*shape.image in:rect];
    } else {
        NSString* text = [NSString stringWithUTF8String:shape.text.c_str()];
        NSFont* font = [NSFont systemFontOfSize:shape.textSize];
        NSDictionary* attributes = @{ NSForegroundColorAttributeName: color, NSFontAttributeName: font };
        [text drawAtPoint:NSMakePoint(shape.x1, shape.y1) withAttributes:attributes];
        NSSize size = [text sizeWithAttributes:attributes];
        bounds = NSInsetRect(NSMakeRect(shape.x1, shape.y1, size.width, size.height), -1, -1);
    }
    [NSGraphicsContext restoreGraphicsState];
    return shape.clipped ? NSIntersectionRect(bounds, clip) : bounds;
}

// Core Graphics draws an image from its bottom up, so the flipped view is flipped back around it
- (void)drawImage:(const Luwow::Canvas::Image&)image in:(NSRect)rect {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, image.pixels.data(), image.pixels.size(), nullptr);
    CGImageRef drawn = CGImageCreate(image.width, image.height, 8, 32, image.width * 4, space,
        kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little, provider, nullptr, false, kCGRenderingIntentDefault);
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    CGContextSaveGState(context);
    CGContextTranslateCTM(context, rect.origin.x, rect.origin.y + rect.size.height);
    CGContextScaleCTM(context, 1, -1);
    CGContextDrawImage(context, CGRectMake(0, 0, rect.size.width, rect.size.height), drawn);
    CGContextRestoreGState(context);
    CGImageRelease(drawn);
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(space);
}

- (BOOL)acceptsFirstMouse:(NSEvent*)event {
    (void)event;
    return YES;
}

// From the view's top left. A tablet's pen gives its pressure, from 0 to 1, and its rotation in degrees, which a mouse doesn't.
- (void)report:(NSEvent*)event phase:(PointerPhase)phase button:(PointerData::source)button {
    if (!self.cppCanvas) return;
    NSPoint point = [self convertPoint:[event locationInWindow] fromView:nil];
    PointerData pointer = { .src = button, .pos = { .x = (int)point.x, .y = (int)point.y } };
    if ([event subtype] == NSEventSubtypeTabletPoint) {
        pointer.pressure = std::clamp((float)[event pressure], 0.0f, 1.0f);
        pointer.angle = (((int)std::lround([event rotation])) % 360 + 360) % 360;
    }
    self.cppCanvas->input(phase, pointer);
}

- (void)mouseDown:(NSEvent*)event { [self report:event phase:PointerPhase::Down button:PointerData::Button1]; }
- (void)mouseUp:(NSEvent*)event { [self report:event phase:PointerPhase::Up button:PointerData::Button1]; }
- (void)rightMouseDown:(NSEvent*)event { [self report:event phase:PointerPhase::Down button:PointerData::Button2]; }
- (void)rightMouseUp:(NSEvent*)event { [self report:event phase:PointerPhase::Up button:PointerData::Button2]; }

// With the button held, and Button1 while none is
- (void)mouseMoved:(NSEvent*)event { [self report:event phase:PointerPhase::Move button:PointerData::Button1]; }
- (void)mouseDragged:(NSEvent*)event { [self report:event phase:PointerPhase::Move button:PointerData::Button1]; }
- (void)rightMouseDragged:(NSEvent*)event { [self report:event phase:PointerPhase::Move button:PointerData::Button2]; }

// A trackpad's scrolling goes on after the fingers lift, which isn't the user's input. The deltas are positive to
// the left and up, the other way with natural scrolling, which turns them back to the way the wheel turned.
- (void)scrollWheel:(NSEvent*)event {
    if (!self.cppCanvas || [event momentumPhase] != NSEventPhaseNone) return;
    CGFloat way = [event isDirectionInvertedFromDevice] ? -1 : 1;
    CGFloat left = [event scrollingDeltaX] * way;
    CGFloat up = [event scrollingDeltaY] * way;
    if (left == 0 && up == 0) return;
    self.cppCanvas->scrolled((left < 0) - (left > 0), (up > 0) - (up < 0));
}
@end

namespace Luwow::Canvas {

// A Window's handle is its window, whose content view the controls are in, and a Panel's is the view they're in. A
// Panel's view has its box first, which the surface goes over. A Window's content view has the controls alone, which
// go over the surface.
bool Canvas::createSurface(const std::string& type, void* handle) {
    NSView* parent = nil;
    if (type == "Window") parent = [(__bridge NSWindow*)handle contentView];
    else if (type == "Panel") parent = (__bridge NSView*)handle;
    if (!parent) return false;
    @autoreleasepool {
        LuwowCanvasSurfaceView* view = [[LuwowCanvasSurfaceView alloc] initWithFrame:[parent bounds]];
        view.cppCanvas = this;
        [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
        // Follows the view's bounds as it's resized
        NSTrackingAreaOptions tracking = NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect;
        [view addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:tracking owner:view userInfo:nil]];
        NSView* box = [[parent subviews] firstObject];
        if ([box isKindOfClass:[NSBox class]]) {
            [parent addSubview:view positioned:NSWindowAbove relativeTo:box];
        } else {
            [parent addSubview:view positioned:NSWindowBelow relativeTo:nil];
        }
        nativeView = (__bridge_retained void*)view;
    }
    return true;
}

void Canvas::destroySurface() {
    @autoreleasepool {
        if (!nativeView) return;
        LuwowCanvasSurfaceView* view = (__bridge_transfer LuwowCanvasSurfaceView*)nativeView;
        nativeView = nullptr;
        view.cppCanvas = nullptr;
        [view removeFromSuperview];
    }
}

void Canvas::redraw() {
    if (nativeView) [(__bridge LuwowCanvasSurfaceView*)nativeView redraw];
}

void Canvas::drawShape(const Shape& shape) {
    if (nativeView) [(__bridge LuwowCanvasSurfaceView*)nativeView drawShape:shape];
}

// Drawn into a bitmap of Image's format, which Core Graphics calls little-endian 32 bit, alpha first and
// premultiplied
bool decodeImage(const void* data, size_t size, Image& image) {
    @autoreleasepool {
        NSData* bytes = [NSData dataWithBytesNoCopy:const_cast<void*>(data) length:size freeWhenDone:NO];
        NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:bytes];
        CGImageRef decoded = [rep CGImage];
        if (!decoded) return false;
        image.width = (int)CGImageGetWidth(decoded);
        image.height = (int)CGImageGetHeight(decoded);
        image.pixels.assign((size_t)image.width * image.height * 4, 0);
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(image.pixels.data(), image.width, image.height, 8, image.width * 4, space,
            kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        CGColorSpaceRelease(space);
        if (!context) return false;
        CGContextDrawImage(context, CGRectMake(0, 0, image.width, image.height), decoded);
        CGContextRelease(context);
        return true;
    }
}

} // namespace Luwow::Canvas
