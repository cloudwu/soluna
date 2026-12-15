local soluna = require "soluna"
local matshape = require "soluna.material.shape"

soluna.set_window_title "Soluna shape sample"

local POSITION <const> = 0
local COVERAGE <const> = 1

local function geometry(format, triangles, x0, y0, x1, y1)
	return string.pack("=I4I4ffffI4", 1, #triangles * 3, x0, y0, x1, y1, format)
		.. table.concat(triangles)
end

local function position(x, y)
	return string.pack("=ff", x, y)
end

local function quad(t, x, y, w, h)
	local a, b = position(x, y), position(x + w, y)
	local c, d = position(x, y + h), position(x + w, y + h)
	t[#t + 1] = a .. b .. c
	t[#t + 1] = b .. d .. c
end

local function concave()
	local t = {}
	quad(t, 0, 0, 96, 24)
	quad(t, 0, 24, 24, 72)
	return geometry(POSITION, t, 0, 0, 96, 96)
end

local function hole()
	local t = {}
	quad(t, 0, 0, 96, 24)
	quad(t, 0, 24, 24, 48)
	quad(t, 72, 24, 24, 48)
	quad(t, 0, 72, 96, 24)
	return geometry(POSITION, t, 0, 0, 96, 96)
end

local function coverage(x, y, nx, ny, amount)
	return string.pack("=fffff", x, y, nx or 0, ny or 0, amount or 1)
end

-- A triangle fan with an optional one-pixel fringe along each edge.
local function polygon(n, radius, format)
	local vertex = format == COVERAGE and coverage or position
	local center = vertex(0, 0)
	local t = {}
	local step = 2 * math.pi / n
	local function point(i)
		local angle = (i % n) * step - math.pi / 2
		return radius * math.cos(angle), radius * math.sin(angle)
	end
	for i = 0, n - 1 do
		local x, y = point(i)
		local u, v = point(i + 1)
		local a, b = vertex(x, y), vertex(u, v)
		t[#t + 1] = center .. a .. b
		if format == COVERAGE then
			-- The shader moves the transparent vertices along the outward normal.
			local nx, ny = v - y, x - u
			local c = coverage(x, y, nx, ny, 0)
			local d = coverage(u, v, nx, ny, 0)
			t[#t + 1] = a .. c .. b
			t[#t + 1] = b .. c .. d
		end
	end
	return geometry(format, t, -radius, -radius, radius, radius)
end

local batch = (...).batch
local ids = soluna.load_shapes {
	concave(), hole(), polygon(3, 60, POSITION), polygon(3, 60, COVERAGE),
	polygon(96, 48, COVERAGE), polygon(5, 52, COVERAGE),
}
local colors = { 0xff5967, 0xab91ff, 0xffb349, 0xffb349, 0x45dac2, 0x72bdff }
local commands = {}
for i, id in ipairs(ids) do
	commands[i] = matshape.shape(id, colors[i])
end
local pass, sprite = soluna.target(840, 160)

local function draw_shapes(y, angle)
	batch:add(commands[1], 22, y - 48)
	batch:add(commands[2], 162, y - 48)
	-- Same triangle without and with edge coverage.
	batch:add(commands[3], 350, y + 15)
	batch:add(commands[4], 490, y + 15)
	batch:add(commands[5], 630, y)
	batch:layer(1, angle, 770, y)
		batch:add(commands[6])
	batch:layer()
end

local callback = {}

function callback.frame(count)
	local angle = count * math.pi / 360
	batch:pass(pass)
	draw_shapes(80, angle)
	batch:pass(1)
	draw_shapes(80, angle)
	batch:add(sprite, 0, 160)
end

return callback
