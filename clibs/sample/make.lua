local lm = require "luamake"

lm.rootdir = lm.basedir

local sample_shader = lm.compile_shader("extlua/perspective_quad.glsl", "perspective_quad.glsl.h")

lm:dll(lm.os == "android" and "libsample" or "sample") {
	sources = {
		"extlua/extlua.c",
		"extlua/materialapi.c",
		"extlua/extlua_sample.c",
	},
	objdeps = {
		sample_shader,
	},
	includes = {
		"3rd/lua",
		"3rd",
		lm.basedir / lm.builddir,
		"extlua",
	},
	gcc = {
		links = {
			"m",
		},
	},
}
