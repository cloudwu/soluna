local lm = require "luamake"
local fs = require "bee.filesystem"

lm:required_version "1.11"

local function detect_emcc()
	if lm.compiler == "emcc" then
		return true
	end
	if type(lm.cc) == "string" and lm.cc:find("emcc", 1, true) then
		return true
	end
	return false
end

local osplat = (function()
	if lm.os == "windows" then
		if lm.compiler == "gcc" then
			return "mingw"
		end
		if lm.cc == "clang-cl" then
			return "clang-cl"
		end
		return "msvc"
	end
	return lm.os
end)()

local plat = (function()
	if detect_emcc() then
		return "emcc"
	end
	return osplat
end)()

lm.platform = plat
lm.basedir = lm:path "."
lm.fs_basedir = fs.path(tostring(lm.basedir))
if lm.os ~= "android" then
	lm.bindir = ("bin/%s/%s"):format(plat, lm.mode)
end
lm.osbindir = ("bin/%s/%s"):format(osplat, lm.mode)

lm:conf {
	cxx = "c++20",
	android = {
		sys = "android29",
		flags = { "-fPIC" },
	},
	clang = {
		c = "c11",
	},
	flags = {
		lm.mode ~= "debug" and "-O2",
	},
	msvc = {
		c = "c11",
		flags = {
			"-W3",
			"-utf-8",
			"-experimental:c11atomics",
			"/wd4244",
			"/wd4267",
			"/wd4305",
			"/wd4996",
			"/wd4018",
			"/wd4113",
		},
		defines = {
			"_CRT_SECURE_NO_WARNINGS",
			"_CRT_NONSTDC_NO_DEPRECATE",
			"_CRT_SECURE_NO_DEPRECATE"
		},
	},
	mingw = {
		c = "c99",
	},
	gcc = {
		c = "c11",
		flags = {
			"-Wall",
		},
		defines = {
			"_POSIX_C_SOURCE=199309L",
			"_GNU_SOURCE",
		},
		links = {
			"m",
		},
	},
	emcc = {
		c = "gnu11",
		flags = {
			"-Wall",
			"-pthread",
			"-fPIC",
			"--use-port=emdawnwebgpu",
			"-fwasm-exceptions",
		},
		links = {
			"idbfs.js",
		},
		ldflags = {
			"--use-port=emdawnwebgpu",
			"-s ALLOW_MEMORY_GROWTH",
			"-s FORCE_FILESYSTEM=1",
			"-s USE_PTHREADS=1",
			"-fwasm-exceptions",

			lm.mode == "debug" and "-gsource-map",
			lm.mode == "debug" and "-s EXCEPTION_STACK_TRACES=1",
			lm.mode == "debug" and "-s ASSERTIONS=2",
			-- lm.mode == "debug" and "-s SAFE_HEAP=1",
			lm.mode == "debug" and "-s STACK_OVERFLOW_CHECK=1",
			lm.mode == "debug" and "-s PTHREADS_DEBUG=1",
		},
		defines = {
			"_POSIX_C_SOURCE=200809L",
			"_GNU_SOURCE",
		},
	},
	defines = {
		-- lm.mode == "debug" and "DEBUGLOG",
		lm.mode == "debug" and "SOKOL_DEBUG",
	}
}

local deps = { "soluna_src" }

for path in fs.pairs(lm.fs_basedir / "clibs") do
	local name = path:stem():string()
	if name ~= "soluna" and name ~= "sample" and fs.exists(path / "make.lua") then
		local makefile = ("clibs/%s/make.lua"):format(name)
		lm:import(makefile)
		deps[#deps + 1] = name .. "_src"
	end
end

lm.compile_shader = require "clibs.soluna.compile_shader"
lm:import "clibs/soluna/make.lua"
lm:import "clibs/sample/make.lua"

if lm.os == "android" then
	lm:dll "libsoluna_android" {
		deps = deps,
		links = { "android", "log", "EGL", "GLESv3", "dl", "m", "c++_shared" },
		ldflags = { "-Wl,--no-undefined,-soname,libsoluna_android.so" },
	}
	lm:default "libsoluna_android"
	return
end

if lm.platform == "linux" then
	local dir = lm.builddir .. "/android/" .. lm.mode
	-- Quote the destination for Ninja and the host shell.
	local target = (lm.apkdir or dir):gsub("%$", "$$"):gsub("'", "'\\''")
	lm:runlua "apk" {
		script = "script/build_android.lua",
		deps = { "lua" },
		inputs = lm.android_project or "test/android/sample",
		args = {
			"$luamake", lm.mode, lm.bindir, dir, "'" .. target .. "'", "$in", lm.android_unsigned or "0",
		},
		pool = "console",
	}
end

lm:exe "soluna" {
	deps = deps,
	emcc = {
		ldflags = {
			"--js-library=src/platform/wasm/soluna_ime.js",
			"--js-library=src/platform/wasm/soluna_openurl.js",
			"-s MODULARIZE=1",
			"-s EXPORT_ES6=1",
			"-s EXPORT_NAME=createApp",
			[=[-s EXPORTED_FUNCTIONS=[\"_main\"]]=],
			[=[-s EXPORTED_RUNTIME_METHODS=[\"FS\",\"FS_createPath\",\"FS_createDataFile\",\"IDBFS\"]]=],
			[=[-s "PTHREAD_POOL_SIZE=Math.max(2,navigator.hardwareConcurrency)"]=],
			"-s PTHREAD_POOL_SIZE_STRICT=2",
			"-s MAIN_MODULE=2",
			"-Wl,-u,emscripten_builtin_memalign",
			"-Wl,--export=emscripten_builtin_memalign",
		},
	},
}

lm:import "script/act_targets.lua"

lm:runlua "cc" {
	script = "script/compile_commands.lua",
	args = {
		"build/build.ninja",
		"compile_commands.json",
	},
	inputs = {
		"build/build.ninja",
		"script/compile_commands.lua",
	},
	outputs = {
		"compile_commands.json",
	},
}

lm:default "soluna"
