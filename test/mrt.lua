local soluna = require "soluna"
local matquad = require "soluna.material.quad"
local matmrt = require "ext.material.depth_mrt"

soluna.set_window_title "soluna target depth & MRT sample"

local flat_pass, flat_color = soluna.target(160, 120, 0x203040)
local depth_pass, depth_color, depth_value = soluna.target {
	width = 160, height = 120, colors = 2, color0 = 0x203040, color1 = 0, depth = 0,
}

-- the near (red) quad is drawn before the far (blue) one
local red, blue = 0xd24c40, 0x4080d0
local quads = matmrt.quad(64, 60, 0.8, 72, red) .. matmrt.quad(96, 60, 0.3, 72, blue)

local args = ...
local batch = args.batch
local callback = {}

function callback.frame()
	batch:pass(flat_pass)
	batch:add(matquad.quad(72, 72, red), 28, 24)
	batch:add(matquad.quad(72, 72, blue), 60, 24)
	batch:pass(depth_pass)
	batch:add(quads)
	batch:pass(1)
	-- left : no depth, the later draw covers the near quad
	batch:add(flat_color, 16, 16)
	-- middle : with depth, the near quad stays in front
	batch:add(depth_color, 192, 16)
	-- right : the second color target written by the same draw
	batch:add(depth_value, 368, 16)
end

return callback
