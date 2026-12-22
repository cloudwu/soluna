local ltask = require "ltask"
local app = require "soluna.app"
local mqueue = require "ltask.mqueue"
local math = math

global require, error, string, assert, package, setmetatable, tostring, pairs

local soluna = {
	platform = app.platform
}

function soluna.gamepad_init()
	local gamepad = require "soluna.gamepad"
	local state = {}
	soluna.gamepad = state
	local gs = ltask.uniqueservice "gamepad"
	local S = ltask.dispatch()

	function S._gamepad_update()
		gamepad.update(state)
	end

	ltask.call(gs, "register", ltask.self(), "_gamepad_update")

	return state
end

local settings
function soluna.settings()
	if settings == nil then
		local s = ltask.queryservice "settings"
		settings = ltask.call(s, "get")
	end
	return settings
end

local function valid_rate(rate)
	return math.type(rate) == "integer" and rate >= 1 and rate <= 1000
end

function soluna.set_frame_rate(fps, background)
	if background == nil then
		background = fps
	end
	assert(valid_rate(fps) and valid_rate(background), "Expected frame rates from 1 to 1000")
	mqueue.send(app.mqueue(), ltask.pack("set_frame_rate", fps, background))
end

function soluna.set_window_title(text)
	mqueue.send(app.mqueue(), ltask.pack("set_title", text))
end

function soluna.set_mouse_cursor(cursor)
	mqueue.send(app.mqueue(), ltask.pack("set_cursor", cursor))
end

function soluna.set_icon(data)
	mqueue.send(app.mqueue(), ltask.pack("set_icon", data))
end

local function recursion_mkdir(root, path)
	local lfs = require "soluna.lfs"
	for p in path:gmatch "[^/\\]+" do
		root = root .. "/" .. p
		lfs.mkdir(root)
	end
	return (root:gsub("[^/\\]$", "%0/"))
end

function soluna.gamedir(name)
	if name == nil then
		name = soluna.settings().project or error "missing project name in settings"
	end
	local lfs = require "soluna.lfs"
	local path
	if soluna.platform == "windows" then
		path = "My Games/"
	elseif soluna.platform == "macos" or soluna.platform == "linux" then
		path = ".local/share/"
	elseif soluna.platform == "wasm" then
		path = "persistent/games/"
	elseif soluna.platform == "android" then
		path = ""
	else
		error "TODO: support none windows"
	end
	path = path .. name
	return recursion_mkdir(lfs.personaldir(), path)
end

function soluna.load_sprites(filename)
	local render = ltask.uniqueservice "render"
	local sprites = ltask.call(render, "load_sprites", filename)
	return sprites
end

local init_materials = {}

local function query_materials(self)
	setmetatable(self, nil)
	local render = ltask.uniqueservice "render"
	local ids = ltask.call(render, "materials")
	for k,v in pairs(ids) do
		self[k] = v << 32
	end
end

function init_materials:__index(k)
	query_materials(self)
	return self[k]
end

function init_materials:__pairs()
	query_materials(self)
	return pairs(self)
end

soluna.material = setmetatable({}, init_materials)

function soluna.transform(desc)
	local f = require("soluna.render").transform
	soluna.transform = f
	return f(desc)
end

function soluna.load_shapes(geos)
	local render = ltask.uniqueservice "render"
	return ltask.call(render, "load_shapes", geos)
end

function soluna.target(desc)
	local render = ltask.uniqueservice "render"
	return ltask.call(render, "target", desc)
end

local audio_service

local voice_index = {}
local voice_mt = { __index = voice_index }

function voice_index:stop(fade_seconds)
	return ltask.call(audio_service, "voice_stop", self.id, fade_seconds)
end

function voice_index:playing()
	return ltask.call(audio_service, "voice_playing", self.id)
end

function voice_index:set_volume(volume)
	return ltask.call(audio_service, "voice_set_volume", self.id, volume)
end

function voice_index:set_pan(pan)
	return ltask.call(audio_service, "voice_set_pan", self.id, pan)
end

function voice_index:set_pitch(pitch)
	return ltask.call(audio_service, "voice_set_pitch", self.id, pitch)
end

function voice_index:set_loop(loop)
	return ltask.call(audio_service, "voice_set_loop", self.id, loop)
end

function voice_index:seek(seconds)
	return ltask.call(audio_service, "voice_seek", self.id, seconds)
end

function voice_index:tell()
	return ltask.call(audio_service, "voice_tell", self.id)
end

local bus_index = {}
local bus_mt = { __index = bus_index }

function bus_index:set_volume(volume)
	return ltask.call(audio_service, "bus_set_volume", self.name, volume)
end

function soluna.load_sounds(filename)
	audio_service = audio_service or ltask.uniqueservice "audio"
	ltask.call(audio_service, "init", filename)
end

function soluna.play_sound(name, opts)
	local id, err = ltask.call(audio_service, "play_sound", name, opts)
	if not id then
		return nil, err
	end
	return setmetatable({ id = id }, voice_mt)
end

function soluna.audio_bus(name)
	if not ltask.call(audio_service, "has_bus", name) then
		return nil, "Unknown audio bus " .. tostring(name)
	end
	return setmetatable({ name = name }, bus_mt)
end

function soluna.preload(spr)
	local loader = ltask.uniqueservice "loader"
	if #spr == 0 then
		ltask.call(loader, "preload", spr.filename, spr.content, spr.w, spr.h)
	else
		local async = ltask.async()
		for i = 1, #spr do
			local s = spr[i]
			async:request(loader, "preload", s.filename, s.content, s.w, s.h)
		end
		async:wait()
	end
end

local function version()
	local api, hash = app.version()
	soluna.version_api = api
	return string.format("%03x", api) .. hash:sub(1, 7)
end

soluna.version = version()

return soluna
