local clipmat = require "soluna.material.clip"

local ctx = ...
clipmat.set_material_id(ctx.id)

local material = {
	name = "clip",
	cobj = clipmat.new {}
}

return material
