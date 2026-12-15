local render = require "soluna.render"
local shape = require "soluna.material.shape"

local ctx = ...
shape.set_material_id(ctx.id)

local function buffers()
	local settings = ctx.settings
	local instances = render.buffer {
		type = "vertex",
		label = "shape-instance",
		size = shape.instance_size * settings.draw_instance,
	}
	local vertices = render.buffer {
		type = "vertex",
		label = "shape-vertex",
		size = shape.vertex_size * settings.shape_vertex_max,
	}
	local bindings = render.bindings()
	bindings:vbuffer(0, instances)
	bindings:vbuffer(1, vertices)
	bindings:view(0, ctx.views.storage)
	return {
		inst_buffer = instances,
		vertex_buffer = vertices,
		bindings = bindings,
		sr_buffer = ctx.sr_buffer,
		transient_buffer = ctx.transient_buffer,
	}
end

return {
	name = "shape",
	cobj = shape.new(ctx.settings.shape_max, ctx.settings.shape_vertex_max, buffers),
}
