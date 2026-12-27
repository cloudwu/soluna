local quad = require "soluna.material.quad"
local args = ...
local batch = args.batch
local square = quad.quad(128, 128, 0xffad42)
local x, y = args.width / 2, args.height / 2

local callback = {}

function callback.touch_begin(tx, ty)
	x, y = tx, ty
end

callback.touch_moved = callback.touch_begin

function callback.window_resize(w, h)
	x, y = w / 2, h / 2
end

function callback.frame(count)
	batch:layer(1, count * math.pi / 180, x, y)
	batch:add(square, -64, -64)
	batch:layer()
end

return callback
