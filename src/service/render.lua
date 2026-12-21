local ltask = require "ltask"
local render = require "soluna.render"
local image = require "soluna.image"
local embedsource = require "soluna.embedsource"
local drawmgr = require "soluna.drawmgr"
local file = require "soluna.file"

global require, assert, pairs, pcall, ipairs, print, load, type, tostring, print_r, table, math, setmetatable

local setting = require "soluna".settings()
local STATE
local font = {}

local function create_texture_view (img, width, height)
	return render.texture_view {
		width = width,
		height = height,
		view = render.view { texture = img }
	}
end

local function create_materials(ctx)
	local materials = {}
	local ids = {}
	local function load_material(source, chunkname, id)
		local chunk = assert(load(source, chunkname))
		local mctx = {
			id = id,
			bank_ptr = ctx.arg.bank_ptr,
			views = ctx.views,
			settings = ctx.settings,
			font = ctx.font,
			render = ctx.render,
			transient_buffer = ctx.transient_buffer,
			default_sampler = ctx.default_sampler,
			sr_buffer = ctx.sr_buffer,
		}
		local material = assert(chunk(mctx), chunkname .. " : no material returned")
		materials[id] = material
		if material.name then
			ids[material.name] = id
		end
	end

	local MATERIAL_EXTLUA_BASE <const> = 256
	local MATERIAL_BUILDIN_BASE = assert(drawmgr.buildin_material)

	do -- buildin batch ctrls
		for id, ctrl in pairs(render.batch_controls()) do
			assert(id >= 1 and id < MATERIAL_BUILDIN_BASE)
			materials[id] = { cobj = ctrl }
		end
	end

	MATERIAL_BUILDIN_BASE = MATERIAL_BUILDIN_BASE - 2

	do
		for id, name in ipairs(embedsource.material) do
			local matid
			if id == 1 then
				matid = 0
			else
				matid = MATERIAL_BUILDIN_BASE + id
			end
			assert(matid < MATERIAL_EXTLUA_BASE)
			local loader = assert(embedsource.material[name])
			load_material(loader(), "@src/material/" .. name .. ".lua", matid)
		end
	end
	if setting.extlua_material then
		local list = setting.extlua_material
		if type(list) == "string" then
			list = { list }
		end
		local path = assert(setting.extlua_material_path)
		local next_id = MATERIAL_EXTLUA_BASE
		for _, name in ipairs(list) do
			local id = next_id
			next_id = id + 1
			local fullname = assert(file.searchpath(name, path))
			load_material(file.load(fullname), "@" .. fullname, id)
		end
	end
	return materials, ids
end

do
	local mgr = require "soluna.font.manager"
	local fontapi = require "soluna.font"
	local texture_ptr

	function font.init()
		mgr.init(embedsource.runtime.fontmgr(), "@src/lualib/fontmgr.lua")
		font.texture_size = fontapi.texture_size
		font.cobj = fontapi.cobj()
		texture_ptr = fontapi.texture()
	end

	function font.shutdown()
		mgr.shutdown()
	end

	function font.submit(img)
		if fontapi.submit() then
			img:update(STATE.transient_buffer, texture_ptr)
		end
	end
end

local batch = {}; do
	local thread
	local submit_n = 0
	function batch.register(addr)
		local n = #batch + 1
		batch[n] = {
			source = addr,
			tokens = {},
		}
		return n
	end

	function batch.wait()
		if submit_n ~= #batch then
			thread = ltask.current_token()
			ltask.wait()
		end
		submit_n = 0
	end

	function batch.submit(id, ptr)
		local q = batch[id]
		local token = ltask.current_token()
		if q[1] == nil then
			submit_n = submit_n + 1
			if thread and submit_n == #batch then
				ltask.wakeup(thread)
				thread = nil
			end
			q[1] = ptr
			q.tokens[1] = token
		else
			local n = #q + 1
			q[n] = ptr
			q.tokens[n] = token
		end
		ltask.wait()
	end

	function batch.consume(id)
		local q = batch[id]
		local token = table.remove(q.tokens, 1)
		table.remove(q, 1)
		return token
	end
end

local S = {}

function S.app(settings)
	local soluna_app = require "soluna.app"
	for k, v in pairs(settings) do
		local f = soluna_app[k]
		if f then
			f(v)
		end
	end
end

local update_image
local new_targets = {}
local update_image_meta = {}

function update_image_meta:__call()
	for tid, mem in pairs(self) do
		local tex = STATE.textures[tid]
		if tex == nil then
			local texture_size = setting.texture_size
			tex = render.image {
				width = texture_size,
				height = texture_size,
			}
			STATE.textures[tid] = tex
			STATE.views[tid] = create_texture_view(tex, texture_size, texture_size)
		end
		tex:update(STATE.transient_buffer, mem)
	end
	update_image = nil
end

local function merge_imgmem(sets, imgmem)
	local from = imgmem.from
	for i = 1, #imgmem do
		local tid = from + i
		sets[tid] = imgmem[i]
	end
	return sets
end

local function delay_update_image(imgmem)
	if update_image == nil then
		update_image = merge_imgmem({}, imgmem)
		setmetatable(update_image, update_image_meta)
	else
		merge_imgmem(update_image, imgmem)
	end
end

local function frame(count)
	STATE.transient_buffer:reset()

	local batch_size = setting.batch_size

	-- todo: do not wait all batch commits
	local batch_n = #batch
	if update_image then update_image() end
	if new_targets[1] then
		for _, f in ipairs(new_targets) do
			f()
		end
		new_targets = {}
	end
	local mgr = STATE.drawmgr
	mgr:reset()
	for _, mat in pairs(STATE.materials_cobj) do
		mat:reset()
	end

	for i = 1, batch_n do
		local ptr = batch[i][1]
		if ptr then
			mgr:append(ptr, STATE.pass)
		end
	end
	mgr:sortswapchain()
	local materials = STATE.materials_cobj
	local views = STATE.views
	local from
	while true do
		local to, pass
		pass, from, to = mgr:nextpass(from)
		if pass == nil then
			break
		end
		for i = from , to do
			local mat, ptr, n, tex = mgr(i)
			materials[mat]:submit(ptr, n)
		end
		from = to + 1
	end

	STATE.srbuffer:update(STATE.transient_buffer, STATE.srbuffer_mem:ptr())
	font.submit(STATE.font_texture)
	STATE.transient_buffer:copy()
	local from
	while true do
		local to, pass
		pass, from, to = mgr:nextpass(from)
		if pass == nil then
			break
		end
		mgr:beginpass(from)
		for i = from , to do
			local mat_id, ptr, n, tex = mgr(i)
			local mat = materials[mat_id]
			mat:draw(ptr, n, tex and views[tex+1] or views[mat], pass)
		end
		mgr:endpass(from)
		from = to + 1
	end
	mgr:submit()
end

function S.frame(count)
	batch.wait()
	local ok, err = pcall(ltask.mainthread_run, frame, count)
	if not ok then
		print("RENDER ERR", err)
	end
	for i = 1, #batch do
		local token = batch.consume(i)
		if token then
			ltask.wakeup(token)
		end
	end
	assert(ok, err)
end

S.register_batch = assert(batch.register)
S.submit_batch = assert(batch.submit)

function S.quit()
	local workers = {}
	for _, v in ipairs(batch) do
		workers[v.source] = true
	end

	S.submit_batch = function() end -- prevent submit

	for _, v in ipairs(batch) do
		for _, token in ipairs(v.tokens) do
			ltask.wakeup(token)
		end
	end

	for addr in pairs(workers) do
		ltask.call(addr, "quit")
	end
	font.shutdown()
end

local function new_target(id, texid, desc, colors)
	local w, h = desc.width, desc.height
	local att = {}
	local pass = {
		attachment = att,
		width = w,
		height = h,
	}
	for i = 0, colors - 1 do
		local tid = texid - i
		local img = render.image { width = w, height = h, color_attachment = true }
		STATE.textures[tid + 1] = img
		STATE.views[tid + 1] = create_texture_view(img, w, h)
		local key = "color" .. i
		att[key] = render.view { color_attachment = img }
		pass[key] = desc[key] or "clear"
	end
	if setting.depth then
		local dimg = render.image { width = w, height = h, depth_stencil_attachment = true }
		att.depth_stencil = render.view { depth_stencil_attachment = dimg }
		pass.depth = desc.depth or 0
	end
	STATE.pass[id] = STATE.drawmgr:newpass(pass)
end

function S.target(desc)
	assert(type(desc) == "table", "Invalid target desc")
	local colors = desc.colors or 1
	assert(math.type(colors) == "integer" and colors >= 1 and colors <= STATE.max_color_attachments, "Invalid target colors")
	assert(desc.depth == nil or setting.depth, "Target depth needs depth in settings")
	local loader = ltask.uniqueservice "loader"
	local sprites, texid = ltask.call(loader, "target", desc)
	STATE.pass_n = STATE.pass_n + 1
	local id = STATE.pass_n
	new_targets[#new_targets + 1] = function()
		new_target(id, texid, desc, colors)
	end
	return id, table.unpack(sprites, 1, colors)
end

function S.load_sprites(name)
	local loader = ltask.uniqueservice "loader"
	local spr = ltask.call(loader, "loadbundle", name)
	local rects, from = ltask.call(loader, "pack")
	local imgmems = { from = from }
	for i = 1, #rects do
		local imgmem = image.new(setting.texture_size, setting.texture_size)
		local canvas = imgmem:canvas()
		for id, v in pairs(rects[i]) do
			local src = image.canvas(v.data, v.w, v.h, v.stride)
			image.blit(canvas, src, v.x, v.y)
			if v.solid then
				image.blit_border(canvas, src, v.x, v.y)
			end
		end
		imgmems[i] = imgmem
	end
	delay_update_image(imgmems)
	return spr
end

function S.load_shapes(geos)
	return STATE.shape:load(geos)
end

local function render_init(arg)
	font.init()

	local texture_size = setting.texture_size
	
	local sr_buffer = render.buffer {
		type = "storage",
		label = "texquad-scalerot",
		size = render.buffer_size("srbuffer", setting.srbuffer_size),
	}
	-- todo: don't load texture here

	local font_texture = render.image {
		width = font.texture_size,
		height = font.texture_size,
		pixel_format = "R8",
	}
	local views = {
		storage = render.view { storage = sr_buffer },
	}

	local mgr = drawmgr.new(arg.bank_ptr, setting.draw_instance)
	local sprite_sampler = setting.sprite_sampler
	sprite_sampler.label = sprite_sampler.label or "texquad-sampler"

	STATE = {
		max_color_attachments = render.max_color_attachments(),
		pass = {
			-- 1. swapchain pass
			mgr:newpass { color0 = setting.background, swapchain = true, depth = setting.depth and 0 or nil },
		},
		pass_n = 1,
		default_sampler = render.sampler(sprite_sampler),
		textures = {},
		font_texture = font_texture,
		views = views,
		drawmgr = mgr,
	}
	STATE.srbuffer = assert(sr_buffer)
	STATE.srbuffer_mem = render.srbuffer(setting.srbuffer_size)

	STATE.transient_buffer = render.transient_buffer(setting.transient_buffer, setting.tmpbuffer_size)
	STATE.materials, STATE.materials_id = create_materials {
		state = STATE,
		arg = arg,
		settings = setting,
		font = font,
		render = render,
		transient_buffer = STATE.transient_buffer,
		views = views,
		sr_buffer = STATE.srbuffer_mem,
		default_sampler = STATE.default_sampler,
	}
	local materials_cobj = {}
	STATE.materials_cobj = materials_cobj
	for k,v in pairs(STATE.materials) do
		materials_cobj[k] = v.cobj
		if v.name == "shape" then
			STATE.shape = v.cobj
		elseif v.name == "text" then
			views[v.cobj] = create_texture_view (font_texture, font.texture_size, font.texture_size)
		end
	end
end

function S.materials()
	return STATE.materials_id
end

function S.init(arg)
	ltask.mainthread_run(render_init, arg)
end

return S
