local soluna = require "soluna"
local app = require "soluna.app"
local shape = require "soluna.material.shape"
local batch = (...).batch

local function mesh(format, count, vertices)
	return string.pack("=I4I4I4", 1, count, format) .. vertices
end

local points = string.pack("=ffffff", 0, 0, 2, 0, 0, 2)
local plain = mesh(0, 3, points)
local vertices = string.pack("=fffff", 0, 0, 0, 0, 1)
	.. string.pack("=fffff", 2, 0, 0, 0, 1)
	.. string.pack("=fffff", 0, 2, 0, 0, 1)
local coverage = mesh(1, 3, vertices)

local function reject(geos)
	assert(not pcall(soluna.load_shapes, geos), "invalid batch was accepted")
end

assert(#soluna.load_shapes({}) == 0)
assert(soluna.load_shapes({ plain })[1] == 1)
-- A valid prefix must not consume IDs or vertices on failure.
for _, invalid in ipairs {
	{ geometry = plain }, 123, "",
	string.pack("=I4I4I4", 2, 3, 0) .. points,
	string.pack("=I4I4ffffI4", 1, 3, 0, 0, 2, 2, 0) .. points,
	mesh(0, 0, ""), mesh(0, 2, points:sub(1, 16)), mesh(2, 3, points),
	plain:sub(1, -2), plain .. points, mesh(0, 6, points), mesh(1, 3, points),
} do
	reject { plain, invalid }
end
reject { plain, plain, plain, plain } -- 5 shapes, 15 vertices
reject { plain, mesh(0, 12, points:rep(4)) } -- 3 shapes, 18 vertices
local ids = soluna.load_shapes { coverage, plain }
assert(#ids == 2 and ids[1] == 2 and ids[2] == 3)

assert(not pcall(shape.shape, 0, 0xffffff))
assert(not pcall(shape.shape, 0x100000000, 0xffffff))
local tile = shape.shape(1, 0x00ff88)
local edge = shape.shape(ids[1], 0x80ff0000)
local frame = 0
local callback = {}

function callback.frame()
	frame = frame + 1
	if frame == 1 then
		batch:add(tile)
		batch:add(edge)
	elseif frame == 2 then
		-- Append after the first upload and fill both capacities exactly.
		local last = soluna.load_shapes { mesh(1, 6, vertices:rep(2)) }
		assert(last[1] == 4)
		reject { plain }
		-- 9,000 consecutive instances exceed the 128 KiB scratch buffer.
		for i = 0, 8999 do
			batch:add(tile, (i % 180) * 2, (i // 180) * 2)
		end
		batch:add(edge)
		batch:add(shape.shape(ids[2], 0x800000ff))
		batch:add(shape.shape(last[1], 0x8000ff00))
	else
		print("Shape tests passed")
		app.quit()
	end
end

return callback
