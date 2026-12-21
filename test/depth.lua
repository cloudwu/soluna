-- To run this sample :
-- bin/soluna.exe test/depth.game
-- You can try turn off depth by `bin/soluna.exe test/depth.game depth=false`

local soluna = require "soluna"
local ltask = require "ltask"

soluna.set_window_title "depth test"

local bundle = {}

local function generate_aa_circle()
	local radius = 63.0
	local center = 63.5
	local aa_half_width = 0.5
	local buf = {}
	local idx = 1

	for y = 0, 127 do
		for x = 0, 127 do
			local dx = x - center
			local dy = y - center
			local dist = math.sqrt(dx * dx + dy * dy)

			local sdf = dist - radius
			local alpha = 0.5 - (sdf / (2.0 * aa_half_width))
			if alpha < 0.0 then
				alpha = 0.0
			elseif alpha > 1.0 then
				alpha = 1.0
			end
			buf[idx] = alpha * alpha * (3.0 - 2.0 * alpha)
			idx = idx + 1
		end
	end
	return buf
end

local circle = generate_aa_circle()

local function gen(name, r,g,b)
	bundle[#bundle+1] = {
		name = name,
		filename = "@" .. name,
	}
	local pixels = {}
	for i=1, #circle do
		local a = circle[i]
		pixels[i] = string.pack("BBBB", r , g, b, (a * 255) // 1)
	end
	
	return {
		filename = "@" .. name,
		content = table.concat(pixels),
		w = 128,
		h = 128,
	}
end

soluna.preload {
	gen ("red", 255, 0, 0),
	gen ("green", 0, 255, 0),
	gen ("blue", 0, 0, 255),
}

local rects = soluna.load_sprites(bundle)

local args = ...
local batch = args.batch

local callback = {}

function callback.frame(count)
	batch:layer(2, 100, 100)
		batch:layer(0.5, 0, 0)
			batch:depth(0.5)
			batch:add(rects.green, 0, 0)
			batch:add(rects.blue | soluna.material.nodepth, 128, 0)
		batch:layer()
		batch:depth(0)
		batch:add(rects.red, 0, 0)
	batch:layer()
end

return callback

