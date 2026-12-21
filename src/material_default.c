#include <lua.h>
#include <lauxlib.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "sokol/sokol_gfx.h"
#include "texquad.glsl.h"
#include "srbuffer.h"
#include "batch.h"
#include "spritemgr.h"
#include "material_util.h"
#include "render_bindings.h"
#include "tmpbuffer.h"
#include "transient.h"
#include "render_target.h"

struct inst_object {
	float x, y;
	float sr_index;
	uint32_t offset;
	uint32_t u;
	uint32_t v;
};

struct material_default {
	sg_pipeline pip;
	sg_pipeline premultiplied;
	sg_pipeline noalpha;
	sg_buffer inst;
	uint32_t flags;
	int submit_n;
	struct transient_buffer *tb;
	struct render_bindings *bind;
	struct sr_buffer *srbuffer;
	struct sprite_bank *bank;
	struct tmp_buffer tmp;
};

static void
submit(lua_State *L, void *m_, struct draw_primitive *p, int n) {
	struct material_default *m = (struct material_default *)m_;
	struct sprite_rect *rect = m->bank->rect;
	struct inst_object *tmp = TMPBUFFER_PTR(struct inst_object, &m->tmp);
	int i;
	for (i=0;i<n;i++) {
		// calc scale/rot index
		int sr_index = srbuffer_add(m->srbuffer, p->sr);
		if (sr_index < 0) {
			// todo: support multiply srbuffer
			luaL_error(L, "sr buffer is full");
		}
		tmp[i].x = (float)p->x / 256.0f;
		tmp[i].y = (float)p->y / 256.0f;
		tmp[i].sr_index = (float)sr_index;
		int index = p->material - 1;
		if (index < 0) {
			   ++p;
			   struct draw_primitive_external * ext = (struct draw_primitive_external *)p;
			   index = ext->sprite;
		}
		struct sprite_rect *r = &rect[index];
		tmp[i].offset = r->off;
		tmp[i].u = r->u;
		tmp[i].v = r->v;
		++p;
	}
	util_transient_buffer_append(L, m->tb, m->inst, tmp, n * sizeof(tmp[0]), m->submit_n * sizeof(tmp[0]));
	m->submit_n += n;
}

static int
lmaterial_default_submit(lua_State *L) {
	struct material_default *m = (struct material_default *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_DEFAULT");
	int batch_n = TMPBUFFER_SIZE(struct inst_object, &m->tmp);
	util_submit_material(L, batch_n, m, submit);
	return 0;
}

static inline int
lmaterial_default_draw_(lua_State *L, int ex) {
	struct material_default *m = (struct material_default *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_DEFAULT");
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int prim_n = luaL_checkinteger(L, 3);
	struct texture_view *tv = (struct texture_view *)lua_touserdata(L, 4);
	m->bind->bindings.views[VIEW_tex] = tv->view;
	vs_params_t uniform;
	uniform.texsize[0] = tv->inv_width;
	uniform.texsize[1] = tv->inv_height;
	struct render_target *rt = (struct render_target *)lua_touserdata(L, 5);
	memcpy(uniform.framesize, rt->framesize, sizeof(uniform.framesize));
	uniform.depth = rt->depth;

	int sprite_index = prim->material - 1;
	if (sprite_index < 0) {
		struct draw_primitive_external * ext = (struct draw_primitive_external *)(prim+1);
		sprite_index = ext->sprite;
	}
	struct sprite_rect *r = &m->bank->rect[sprite_index];

	if (r->flags & SPRITE_FLAG_SOLID) {
		sg_apply_pipeline(m->noalpha);
	} else {
		sg_apply_pipeline((r->flags & SPRITE_FLAG_PREMULTIPLIED) ? m->premultiplied : m->pip);
	}
	sg_apply_uniforms(UB_vs_params, &(sg_range){ &uniform, sizeof(vs_params_t) });
	
	if (ex) {
		sg_apply_bindings(&m->bind->bindings);
		sg_draw_ex(0, 4, prim_n, 0, m->bind->base);
	} else {
		size_t base = m->bind->base * sizeof(struct inst_object);
		m->bind->bindings.vertex_buffer_offsets[0] += base;
		sg_apply_bindings(&m->bind->bindings);
		sg_draw(0, 4, prim_n);
		m->bind->bindings.vertex_buffer_offsets[0] -= base;
	}
	m->bind->base += prim_n;

	return 0;
}

static int
lmaterial_default_draw(lua_State *L) {
	return lmaterial_default_draw_(L, 0);
}

static int
lmaterial_default_draw_ex(lua_State *L) {
	return lmaterial_default_draw_(L, 1);
}

static void
init_pipeline(struct material_default *p) {
	sg_pipeline_desc desc = {
		.layout.attrs = {
			[ATTR_texquad_position].format = SG_VERTEXFORMAT_FLOAT3,
			[ATTR_texquad_offset].format = SG_VERTEXFORMAT_UINT,
			[ATTR_texquad_u].format = SG_VERTEXFORMAT_UINT,
			[ATTR_texquad_v].format = SG_VERTEXFORMAT_UINT,
        },
	};
	util_shader_desc_func default_shader;
	if (p->flags & MATERIAL_FLAG_DEPTH) {
		desc.depth.write_enabled = true;
		desc.depth.compare = SG_COMPAREFUNC_GREATER_EQUAL;
		default_shader = texquad_alphatest_shader_desc;
	} else {
		default_shader = texquad_shader_desc;
	}
	if (p->flags & MATERIAL_FLAG_ALPHATEST) {
		p->pip = util_make_pipeline(&desc, default_shader, "default-pipeline-alphatest", p->flags);
		p->premultiplied = p->pip;
		p->noalpha = util_make_pipeline(&desc, texquad_shader_desc, "default-pipeline-noalpha", p->flags);
	} else {
		p->pip = util_make_pipeline(&desc, default_shader, "default-pipeline", p->flags);
		desc.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_ONE;
		p->premultiplied = sg_make_pipeline(&desc);
		desc.colors[0].blend.enabled = false;
		p->noalpha = util_make_pipeline(&desc, texquad_shader_desc, "default-pipeline-noalpha", p->flags | MATERIAL_FLAG_ALPHATEST);
	}
}

static int
lmaterial_default_reset(lua_State *L) {
	struct material_default *m = (struct material_default *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_DEFAULT");
	m->bind->base = 0;
	m->submit_n = 0;
	return 0;
}

static int
read_optional(lua_State *L, const char *key, uint32_t mask) {
	if (lua_getfield(L, 1, key) == LUA_TNIL) {
		lua_pop(L, 1);
		return 0;
	}
	if (lua_type(L, -1) != LUA_TBOOLEAN) {
		return luaL_error(L, ".%s should be a boolean, it's a %s", key, lua_typename(L, lua_type(L, -1)));
	}
	int b = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return b ? mask : 0;
}

static int
read_flags(lua_State *L) {
	return read_optional(L, "alphatest", MATERIAL_FLAG_ALPHATEST) |
		read_optional(L, "depth", MATERIAL_FLAG_DEPTH);
}

static int
lnew_material_default(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	struct material_default *m = (struct material_default *)lua_newuserdatauv(L, sizeof(*m), 4);
	m->submit_n = 0;
	m->flags = read_flags(L);
	init_pipeline(m);
	util_ref_object(L, &m->inst, 1, "inst_buffer", "SOKOL_BUFFER", 0);
	util_ref_object(L, &m->bind, 2, "bindings", "SOKOL_BINDINGS", 1);
	util_ref_object(L, &m->srbuffer, 3, "sr_buffer", "SOLUNA_SRBUFFER", 1);
	util_ref_object(L, &m->tb, 4, "transient_buffer", "SOKOL_TRANSIENT", 0);
	tmp_buffer_init(&m->tmp, m->tb);
	if (lua_getfield(L, 1, "sprite_bank") != LUA_TLIGHTUSERDATA) {
		return luaL_error(L, "Missing .sprite_bank");
	}
	m->bank = lua_touserdata(L, -1);
	lua_pop(L, 1);

	if (luaL_newmetatable(L, "SOLUNA_MATERIAL_DEFAULT")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "submit", lmaterial_default_submit },
			{ "draw", DRAWFUNC(lmaterial_default_draw) },
			{ "reset", lmaterial_default_reset },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int
luaopen_material_default(lua_State *L) {
	luaL_checkversion(L);
	luaL_Reg l[] = {
		{ "new", lnew_material_default },
		{ "instance_size", NULL },
		{ NULL, NULL },
	};
	luaL_newlib(L, l);
	
	lua_pushinteger(L, sizeof(struct inst_object));
	lua_setfield(L, -2, "instance_size");
	return 1;
}
