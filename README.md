# Canvas
A library extending GUI to make components draw-able on by the user, for the GUI library's Windows and Panels.

This repository is not stand-alone. You must build it externally from within another
repository like https://github.com/Luwow-Project/Release

## Project Overview

This project contains the sources for Luwow Canvas library.

A canvas is a surface in a GUI Window or Panel that scripts draw lines, rectangles, text and images on, and that fires signals as the mouse, a touch or a pen is used on it.

It draws with each platform's own toolkit: GDI on Windows, with WIC decoding images, GTK 3 and Cairo on Linux, and Cocoa and Core Graphics on macOS.

The types are in `scripts/canvas.luau`.

```luau
local gui = require("@Luwow/gui")
local canvas = require("@Luwow/canvas")

local window = gui.createComponent({ Type = "Window", Title = "Sketch", Size = { 400, 300 } })
local sketch = canvas.new(window)

sketch:drawRect({ 10, 10 }, { 120, 40 }, { 0, 120, 215 }, true)
sketch:drawText("Draw with the left button", { 18, 22 }, { 255, 255, 255 })

-- Lines follow the mouse while its left button is held
local last: { x: number, y: number }?
sketch.PointerDown:Connect(function(pointer)
	if pointer.source == "Button1" then last = pointer.position end
end)
sketch.PointerMove:Connect(function(pointer)
	if not last then return end
	sketch:drawLine({ last.x, last.y }, { pointer.position.x, pointer.position.y }, nil, 2)
	last = pointer.position
end)
sketch.PointerUp:Connect(function()
	last = nil
end)

window:show()
```

## Library Documentation

Positions and sizes are `{ x, y }` and `{ width, height }` in pixels from the canvas's top left, rounded to whole pixels. Colors are `{ red, green, blue }`, each from 0 to 255, and black when they're left out.

### `canvas.new(control: gui.Window | gui.Panel) -> Canvas`

Puts a canvas in a Window, or in a Panel in one, that isn't closed. It fills the area the control places its children in, with the same coordinates, behind them, and follows that area's size. In a Panel it covers the frame and the title. It's shown and hidden with its control.

### Drawing

What's drawn stays, in the order it was drawn, until `clear`, also when the canvas's handle is collected.

### `Canvas:drawLine(from: Vector, to: Vector, color: Color?, thickness: number?)`

Draws a line, `thickness` pixels wide, 1 when it's left out.

### `Canvas:drawRect(position: Vector, size: Vector, color: Color?, filled: boolean?)`

Draws a rectangle with 1 pixel outline, or fills it when `filled` is true.

### `Canvas:drawText(text: string, position: Vector, color: Color?, size: number?)`

Draws text in the platform's font, its top left at `position`. `size` is its height in pixels, the platform's when it's left out or 0.

### `Canvas:drawImage(data: buffer, position: Vector, size: Vector?)`

Draws an image file's picture over what's drawn, its transparent parts too. `data` is the file's contents. `size` stretches it, each way more than 0, and its own size is used when it's left out.

### `Canvas:setClip(position: Vector?, size: Vector?)`

Cuts off what's drawn after it outside a rectangle, until it's set again. With no arguments, nothing drawn after it is cut off.

### `Canvas:clear()`

Takes away everything drawn, and the clip rectangle.

### `Canvas:destroy()`

Takes the canvas's surface out of its control, and disconnects its signals' handlers. Drawing after it isn't an error, but nothing is shown.

### `Canvas.Enabled: boolean`

Whether its pointer's signals fire, true at first.

### `Canvas.PointerDown`, `Canvas.PointerMove`, `Canvas.PointerUp: Signal<PointerData>`

A mouse button, a touch or a pen pressed on the canvas fires `PointerDown`, and its release fires `PointerUp`, a mouse button's where it's released, even off the canvas. `PointerMove` fires when the mouse or a pen moves over the canvas, or anywhere while a button pressed on it is held, and when a touch on it moves. A turn of the scroll wheel fires `PointerDown` and `PointerUp` at once. None of them fires while the canvas isn't `Enabled`.

```luau
type PointerData = {
	source: string,
	position: { x: number, y: number },
	pressure: number?,
	angle: number?,
}
```

`source` is the mouse button: `"Button1"` for the left one, a touch and a pen, `"Button2"` for the right one, and `"Button3"` for the scroll wheel. The mouse moving with no button held is `"Button1"` too. `position` is in pixels from the canvas's top left. For `"Button3"` it's which way the wheel turned instead: `x` is 1 right and -1 left, `y` is 1 up and -1 down, and 0 the way it didn't turn. `pressure` is from 0 to 1 and `angle` from 0 to 359 degrees, both nil from a device that doesn't report them, such as a mouse.

### When the surface goes

A canvas's surface is gone once its Window or Panel is removed, its window is closed, or `destroy` is called. Its signals' handlers are disconnected then, and what's drawn after isn't shown.

## Source Layout

`Canvas` is one class, the same on every platform. Each platform defines its surface's part of it:

- `Canvas.h`, `Canvas.cpp`: the canvas, what's drawn on it and its pointer's signals.
- `Library.cpp`: `canvas.new` and the canvas's methods, run on the GUI library's main thread.
- `<Platform>/Surface.cpp`, or `Surface.mm` on macOS: the platform's `Canvas::createSurface`, `destroySurface`, `redraw` and `drawShape`, and the image decoder.
- `<Platform>/Natives.h`: what a canvas keeps of its surface on that platform, which `Canvas` derives from.

It's built with the GUI library's sources at `GUI_ROOT`, whose `IGuiModule.h` has the topics, and links `Luwow.SignalCore`. On Linux it needs gtkmm 3 (`libgtkmm-3.0-dev` on Debian and Ubuntu, `gtkmm3-devel` on Fedora).
