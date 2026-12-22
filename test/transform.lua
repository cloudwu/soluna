-- To run this sample :
-- bin/soluna test/transform.game

local soluna = require "soluna"

soluna.set_window_title "soluna batch transform sample"

local function rgba(c)
	return string.pack("BBBB", c >> 16 & 0xff, c >> 8 & 0xff, c & 0xff, c >> 24 & 0xff)
end

local EMPTY <const> = "\0\0\0\0"
local function make_slices(name, n, sz, fn)
	local w = n * sz
	local t = table.create(w * sz)
	local mid = (sz - 1) * 0.5
	for y = 0, sz - 1 do
		local dy = y - mid
		for i = 0, n - 1 do
			for x = 0, sz - 1 do
				local c = fn(x - mid, dy, i)
				t[#t + 1] = c and rgba(c) or EMPTY
			end
		end
	end
	soluna.preload { filename = "@" .. name, content = table.concat(t), w = w, h = sz }
	return { name = name, filename = "@" .. name, number = n, size = sz, x = sz // 2, y = sz // 2 }
end

local spr = soluna.load_sprites {
	-- floating pixel island with rocky underside, grass top, and circular road
	make_slices("island", 8, 88, function(x, y, i)
		local r = math.sqrt(x * x + y * y)
		local rim = i < 6 and (36 + i) or 42
		if r > rim then return nil end
		if r > rim - 1.2 then return 0xff192334 end
		if i < 6 then return i < 3 and 0xff5e4948 or 0xff826558 end
		if i == 6 then return 0xff3d8a5c end
		if r > 22 and r < 33 then
			if math.abs(r - 27.5) < 0.8 and ((math.atan(y, x) * 12) % 2) < 1 then return 0xffe8dcc0 end
			return 0xff677487
		end
		return r < 14 and 0xff78be72 or 0xff58a864
	end),
	-- red-roofed cottage with glowing windows
	make_slices("cottage", 22, 24, function(x, y, i)
		local ax, ay = math.abs(x), math.abs(y)
		if i < 11 then
			if ax > 8 or ay > 8 then return nil end
			if ax > 7 and ay > 7 then return 0xff4a332b end
			if ax > 7 or ay > 7 then
				if i >= 3 and i <= 7 and (ax < 2.2 or ay < 2.2) then return 0xffffda6b end
				return i < 2 and 0xff8d8b94 or 0xffefe4cf
			end
			return 0xffd8ccb4
		end
		local half = 10.5 - (i - 11) * 0.95
		if half < 0.6 or ax > half or ay > half then return nil end
		if ax > half - 1.2 or ay > half - 1.2 then return 0xff8c2d34 end
		return i % 2 == 0 and 0xffd94e4e or 0xffe8655a
	end),
	-- tiered pixel pine
	make_slices("pine", 16, 18, function(x, y, i)
		local ax, ay = math.abs(x), math.abs(y)
		if i < 4 then return (ax <= 1.6 and ay <= 1.6) and 0xff6e4735 or nil end
		local rad = (7.4 - (i - 4) * 0.44) - ((i - 4) % 4) * 0.55
		local d = math.max(ax + ay * 0.55, ay + ax * 0.55)
		if d > rad then return nil end
		if d > rad - 1.1 then return 0xff1b433b end
		return i > 12 and 0xff74cc7a or (i > 8 and 0xff48a868 or 0xff2d7d59)
	end),
	-- retro pixel coupe
	make_slices("car", 9, 18, function(x, y, i)
		local ax, ay = math.abs(x), math.abs(y)
		if i < 2 then return (ax >= 2.2 and ax <= 5.2 and ay >= 2.5 and ay <= 4.6) and 0xff1c212c or nil end
		if i < 6 then
			if ax > 7 or ay > 4.2 then return nil end
			if x > 5.8 and ay > 1.2 and ay < 3.4 then return 0xfffff099 end
			if x < -5.8 and ay > 1.2 and ay < 3.4 then return 0xffff4242 end
			return (ax > 6 or ay > 3.2) and 0xff9e232e or 0xffe83f48
		end
		if ax > 3.6 or ay > 3.2 then return nil end
		return (i < 8 and (ax > 2.6 or ay > 2.2)) and 0xff8ed8f8 or 0xfff5efe2
	end),
}

local args = ...
local batch = args.batch
local scale <const> = math.max(1, math.min(args.width, args.height) // 130)
local cx <const>, cy <const> = args.width * 0.5, args.height * 0.56

local prev_map = {}
for _, list in pairs(spr) do
	for i = 2, #list do
		prev_map[list[i]] = list[i - 1]
	end
end
local step_rule = soluna.transform { map = prev_map, y = scale }

local ISLAND_H <const> = #spr.island
local MINI_S <const> = 0.35
local MINI_X <const> = 46 * scale * MINI_S + 12
local MINI_Y <const> = MINI_X
local MINI_DX <const> = MINI_X - cx * MINI_S
local MINI_DY_ISLAND <const> = MINI_Y - (cy - (ISLAND_H - 1) * scale) * MINI_S
local MINI_DY_PROPS <const> = MINI_Y - (cy - (ISLAND_H + 4) * scale) * MINI_S
local mini_rule = soluna.transform {
	material = soluna.material.nodepth,
	{ match = "depth", material = false },
}
local car = { spr = spr.car, x = 27.5, y = 0, r = 0 }
local props = {
	{ spr = spr.cottage, x = 0, y = 0, r = 0 },
	{ spr = spr.pine, x = -23, y = -29, r = 0.2 },
	{ spr = spr.pine, x = 30, y = -21, r = 0.8 },
	{ spr = spr.pine, x = -31, y = 20, r = 1.4 },
	{ spr = spr.pine, x = 21, y = 30, r = 2.0 },
	car,
}
local by_top_z = {}
local max_z = ISLAND_H - 1
for i = 1, #props do
	local p = props[i]
	local tz = ISLAND_H + #p.spr - 1
	if tz > max_z then max_z = tz end
	local bucket = by_top_z[tz]
	if not bucket then
		bucket = {}
		by_top_z[tz] = bucket
	end
	bucket[#bucket + 1] = p
end

local mouse_a
local callback = {}

function callback.mouse_move(x)
	mouse_a = (x / args.width - 0.5) * math.pi * 2
end

function callback.frame(count)
	local a = mouse_a or count * 0.012
	local ca, sa = math.cos(a), math.sin(a)
	local t = count * 0.03
	car.x, car.y, car.r = math.cos(t) * 27.5, math.sin(t) * 27.5, t + math.pi * 0.5

	local step <const> = 1 / 32
	local prev_s = batch:mark()
	local prev_e = prev_s
	local island_s, island_e, props_s, props_e
	for z = max_z, 0, -1 do
		local layer_s = prev_e
		batch:depth((z + 1) * step)
		local cur_s = batch:mark()
		batch:transform(prev_s, prev_e, step_rule)
		if z == ISLAND_H - 1 then
			batch:layer(scale, a, cx, cy - z * scale)
				batch:add(spr.island[ISLAND_H])
			batch:layer()
		else
			local list = by_top_z[z]
			if list then
				for i = 1, #list do
					local p = list[i]
					local px = cx + (p.x * ca - p.y * sa) * scale
					local py = cy + (p.x * sa + p.y * ca - z) * scale
					batch:layer(scale, a + p.r, px, py)
						batch:add(p.spr[#p.spr])
					batch:layer()
				end
			end
		end
		prev_s, prev_e = cur_s, batch:mark()
		if z == ISLAND_H - 1 then
			island_s, island_e = layer_s, prev_e
		elseif z == ISLAND_H + 4 then
			props_s, props_e = layer_s, prev_e
		end
	end
	batch:depth()
	mini_rule:set(MINI_S, MINI_DX, MINI_DY_ISLAND)
	batch:transform(island_s, island_e, mini_rule)
	mini_rule:set(MINI_S, MINI_DX, MINI_DY_PROPS)
	batch:transform(props_s, props_e, mini_rule)
end

return callback
