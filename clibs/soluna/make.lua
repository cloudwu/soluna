local lm = require "luamake"
local subprocess = require "bee.subprocess"
local fs = require "bee.filesystem"
local compile_lua = require "compile_lua"

lm.rootdir = lm.basedir

local ok, process, errMsg = pcall(subprocess.spawn, {
	lm.os ~= "windows" and "git" or "C:\\Program Files\\Git\\cmd\\git.exe",
	"rev-parse",
	"HEAD",
	stdout = true,
})
local commit
if ok then
	if errMsg then
		print("Failed to start git process: " .. errMsg)
	else
		local output = process.stdout:read "a"
		commit = output:match "^%s*(.-)%s*$"
		process:wait()
	end
end

local objdeps = {}

compile_lua(objdeps)
for path in fs.pairs(lm.fs_basedir / "src") do
	if path:extension() == ".glsl" then
		objdeps[#objdeps + 1] = lm.compile_shader(path:string(), path:filename():string() .. ".h")
	end
end

lm:source_set "soluna_src" {
	sources = {
		"src/*.c",
		"3rd/miniaudio/extras/stb_vorbis.c",
		"extlua/extlua_impl.c",
		"extlua/materialapi_impl.c",
	},
	objdeps = objdeps,
	defines = {
		commit and string.format('SOLUNA_HASH_VERSION=\\"%s\\"', commit),
	},
	includes = {
		".",
		lm.basedir / lm.builddir,
		"src",
		"extlua",
		"3rd",
		"3rd/lua",
		"3rd/yoga",
		"3rd/zlib",
		"3rd/miniaudio",
	},
	android = {
		sources = "src/platform/android/*.c",
	},
	clang = {
		sources = lm.os == "macos" and {
			"src/platform/macos/*.m",
		},
		flags = lm.os == "macos" and {
			"-x objective-c",
		},
		frameworks = lm.os == "macos" and {
			"AudioToolbox",
			"IOKit",
			"CoreText",
			"CoreFoundation",
			"Foundation",
			"Cocoa",
			"Metal",
			"MetalKit",
			"QuartzCore",
		},
	},
	windows = {
		sources = lm.compiler ~= "emcc" and {
			"src/platform/windows/*.c",
		},
		includes = {
			"3rd/zlib/contrib/minizip",
		}
	},
	gcc = {
		sources = lm.os == "linux" and {
			"src/platform/linux/*.c",
		},
		links = lm.os == "linux" and {
			"pthread",
			"dl",
			"GL",
			"X11",
			"Xrandr",
			"Xi",
			"Xxf86vm",
			"Xcursor",
			"GLU",
			"asound",
			"fontconfig",
		},
	},
	msvc = {
		ldflags = {
			"-SUBSYSTEM:WINDOWS",
			"xinput.lib",
			"Ws2_32.lib",
			"ntdll.lib",
			"Imm32.lib",
		},
	},
	mingw = {
		links = {
			"kernel32",
			"user32",
			"shell32",
			"gdi32",
			"dxgi",
			"d3d11",
			"winmm",
			"ws2_32",
			"ntdll",
			"xinput",
			"imm32",
		},
		flags = {
			"-Wl,subsystem,windows",
		},
	},
}
