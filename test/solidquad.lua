-- https://github.com/cloudwu/soluna/issues/127
local soluna = require "soluna"

local SZ = 32

local function solid(r, g, b)
	return string.rep(string.pack("BBBB", r, g, b, 255), SZ * SZ)
end

soluna.preload {
	{ filename = "@white", content = solid(255, 255, 255), w = SZ, h = SZ },
	{ filename = "@red", content = solid(210, 40, 40), w = SZ, h = SZ },
}

local rects = soluna.load_sprites {
	{ name = "white", filename = "@white", solid = true },
	{ name = "red", filename = "@red", solid = true },
}

local args = ...
local batch = args.batch

local ZOOM = 6

local callback = {}

function callback.frame(count)
	batch:layer(ZOOM, 30, 60)
	batch:add(rects.white, 0, 0)
	batch:layer()

	batch:layer(ZOOM, 300, 60)
	batch:add(rects.red, 0, 0)
	batch:layer()
end

return callback