-- This is the type system for the canvas API as it exists in C++ code.

local gui = require("@Luwow/gui")

--[=[
	A position's x and y, or a size's width and height, in pixels. `{ 400, 300 }`
]=]
export type Vector = gui.Vector

--[=[
	A color's red, green and blue, each 0 to 255. `{ 255, 128, 0 }`
]=]
export type Color = { number }

--[=[
	A pointer on a canvas. Its source is the mouse button, Button1 for the left one and for a touch or a pen, and
	Button2 for the right one. The mouse moving with no button held is Button1 too. Button3 is the scroll wheel.

	Its position is in pixels from the canvas's top left. For Button3 it's which way the wheel turned instead: x is 1
	right and -1 left, y is 1 up and -1 down, and 0 the way it didn't turn.

	Its pressure is from 0 to 1, and its angle from 0 to 359 degrees, both nil from a device that doesn't report them,
	such as a mouse.
]=]
export type PointerData = {
	source: string,
	position: { x: number, y: number },
	pressure: number?,
	angle: number?,
}

--[=[
	A surface in a gui Window or Panel, filling the area its controls are placed in, with the same coordinates, behind
	those controls. It follows that area's size, and covers a Panel's frame and title. It's shown and hidden with its
	Window or Panel.

	Its surface is gone once its Window or Panel is removed, or its window is closed, or destroy is called. Its signals'
	handlers are disconnected then, and what's drawn after isn't shown.
]=]
export type Canvas = {
	Enabled: boolean,
	read PointerDown: gui.Signal<PointerData>,
	read PointerMove: gui.Signal<PointerData>,
	read PointerUp: gui.Signal<PointerData>,

	--[=[
		Draws a line.

		@param from Where it starts, in pixels from the canvas's top left.
		@param to Where it ends.
		@param color Black when it's left out.
		@param thickness In pixels, 1 when it's left out.
	]=]
	drawLine: (self: Canvas, from: Vector, to: Vector, color: Color?, thickness: number?) -> (),

	--[=[
		Draws a rectangle's 1 pixel outline, or fills it.

		@param position Its top left, in pixels from the canvas's top left.
		@param size Its width and height.
		@param color Black when it's left out.
		@param filled Whether it's filled, false when it's left out.
	]=]
	drawRect: (self: Canvas, position: Vector, size: Vector, color: Color?, filled: boolean?) -> (),

	--[=[
		Draws text in the platform's font.

		@param text The text.
		@param position Its top left, in pixels from the canvas's top left.
		@param color Black when it's left out.
		@param size Its height in pixels. The platform's when it's left out or 0.
	]=]
	drawText: (self: Canvas, text: string, position: Vector, color: Color?, size: number?) -> (),

	--[=[
		Draws an image file's picture, such as a PNG's or a JPEG's, over what's drawn, its transparent parts too.

		@param data The file's contents.
		@param position Its top left, in pixels from the canvas's top left.
		@param size Its width and height, each more than 0, stretching it. Its own when it's left out.
	]=]
	drawImage: (self: Canvas, data: buffer, position: Vector, size: Vector?) -> (),

	--[=[
		Cuts what's drawn after it off outside a rectangle, until it's set again. What's drawn before keeps its own.
		With no arguments, nothing drawn after it is cut off.

		@param position The rectangle's top left.
		@param size Its width and height, 0 or more.
	]=]
	setClip: (self: Canvas, position: Vector?, size: Vector?) -> (),

	--[=[
		Takes away everything drawn, and the clip rectangle.
	]=]
	clear: (self: Canvas) -> (),

	--[=[
		Takes the canvas's surface out of its Window or Panel, and disconnects its signals' handlers.
	]=]
	destroy: (self: Canvas) -> (),
}

local canvas = {}

--[=[
	Puts a canvas in a gui Window or Panel.

	@param control A Window, or a Panel in one, that isn't closed.
	@return The new canvas.
]=]
function canvas.new(control: gui.Window | gui.Panel): Canvas
	return nil :: any
end

return table.freeze(canvas)
