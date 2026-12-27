local lm = require "luamake"
local platform = require "bee.platform"

local function shdc_plat()
	if platform.os == "windows" then
		return "win32"
	end
	if platform.os == "linux" then
		return "linux"
	end
	if platform.os == "macos" then
		return platform.Arch == "arm64" and "osx_arm64" or "osx"
	end
	return "unknown"
end
local paths = {
	windows = "$PATH/$NAME.exe",
	macos = "$PATH/$NAME",
	linux = "$PATH/$NAME",
}
local shdc = assert(paths[platform.os]):gsub("%$(%u+)", {
	PATH = tostring(lm.basedir / "bin/sokol-tools-bin/bin" / shdc_plat()),
	NAME = "sokol-shdc",
})

local function shader_lang()
	local plat = lm.platform
	if plat == "msvc" or plat == "clang-cl" or plat == "mingw" then
		return "hlsl4"
	end
	if plat == "macos" then
		return "metal_macos"
	end
	if plat == "emcc" then
		return "wgsl"
	end
	if plat == "android" then
		return "glsl310es"
	end
	if plat == "linux" then
		return "glsl430"
	end
	return "unknown"
end

return function(src, name)
	local dep = name .. "_shader"
	local target = lm.basedir / lm.builddir / name
	lm:runlua(dep) {
		script = lm.basedir / "clibs/soluna/shader2c.lua",
		inputs = { lm.basedir / src, shdc },
		outputs = target,
		args = {
			shdc,
			lm.basedir / src,
			"$out",
			shader_lang(),
		},
	}
	return dep
end
