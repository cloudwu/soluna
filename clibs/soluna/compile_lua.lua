local lm = require "luamake"
local fs = require "bee.filesystem"

local fs_basedir = lm.fs_basedir

local function compile_lua_code(script, src, name)
	local dep = name .. "_lua_code"
	local target = lm.basedir / lm.builddir / name
	local bindir = lm.bindir
	local deps = { "lua" }
	local inputs = { lm.basedir / src, lm.basedir / script }
	if lm.platform == "android" then
		bindir = lm.host_lua_dir or ("bin/%s/%s"):format(lm.hostos, lm.mode)
		deps = {}
		inputs[#inputs + 1] = lm.basedir / bindir / "lua"
	elseif lm.platform == "emcc" then
		bindir = lm.osbindir
	end
	lm:runlua(dep) {
		script = lm.basedir / "clibs/soluna/runlua.lua",
		deps = deps,
		inputs = inputs,
		outputs = target,
		args = {
			bindir,
			lm.basedir / script,
			lm.basedir / src,
			"$out",
		},
	}
	return dep
end

local lua_code_src = {
	"3rd/ltask/service",
	"3rd/ltask/lualib",
	"src/service",
	"src/lualib",
	"src/material",
}

return function(objdeps)
	for _, dir in ipairs(lua_code_src) do
		for path in fs.pairs(fs_basedir / dir) do
			if path:extension() == ".lua" then
				local base = path:stem():string()
				local dep = compile_lua_code("script/lua2c.lua", path:string(), base .. ".lua.h")
				objdeps[#objdeps + 1] = dep
			end
		end
	end

	for path in fs.pairs(fs_basedir / "src/data") do
		if path:extension() == ".dl" then
			local base = path:stem():string()
			local dep = compile_lua_code("script/datalist2c.lua", path:string(), base .. ".dl.h")
			objdeps[#objdeps + 1] = dep
		end
	end
end
