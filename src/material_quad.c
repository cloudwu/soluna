#include <lua.h>
#include <lauxlib.h>
#include <assert.h>
#include <string.h>

#include "sokol/sokol_gfx.h"
#include "colorquad.glsl.h"
#include "srbuffer.h"
#include "batch.h"
#include "spritemgr.h"
#include "material_util.h"
#include "render_bindings.h"
#include "tmpbuffer.h"
#include "transient.h"
#include "render_target.h"

struct color {
	unsigned char channel[4];
};

struct quad {
	struct draw_primitive_external header;
	float w;
	float h;
	struct color c;
};

struct inst_object {
	float x, y;
	float w, h;
	int sr_index;
	struct color c;
};

struct material_quad {
	sg_pipeline pip[2];
	sg_buffer inst;
	int submit_n;
	struct transient_buffer *tb;
	struct render_bindings *bind;
	struct sr_buffer *srbuffer;
	struct tmp_buffer tmp;
};

static int material_id = 0;

static void
submit(lua_State *L, void *m_, struct draw_primitive *prim, int n) {
	struct material_quad *m = (struct material_quad *)m_;
	struct inst_object *tmp = TMPBUFFER_PTR(struct inst_object, &m->tmp);
	int i;
	for (i=0;i<n;i++) {
		struct draw_primitive *p = &prim[i*2];
		assert(p->sprite == -material_id);
		
		struct quad * q = (struct quad *)&prim[i*2+1];
		
		// calc scale/rot index
		int sr_index = srbuffer_add(m->srbuffer, p->sr);
		if (sr_index < 0) {
			// todo: support multiply srbuffer
			luaL_error(L, "sr buffer is full");
		}
		struct inst_object *inst = &tmp[i];
		inst->x = (float)p->x / 256.0f;
		inst->y = (float)p->y / 256.0f;
		inst->w = q->w;
		inst->h = q->h;
		inst->sr_index = sr_index;
		inst->c = q->c;
	}
	util_transient_buffer_append(L, m->tb, m->inst, tmp, n * sizeof(tmp[0]), m->submit_n * sizeof(tmp[0]));
	m->submit_n += n;
}

static int
lmateraial_quad_submit(lua_State *L) {
	struct material_quad *m = (struct material_quad *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_QUAD");
	int batch_n = TMPBUFFER_SIZE(struct inst_object, &m->tmp);
	util_submit_material(L, batch_n, m, submit);
	return 0;
}

static inline int
lmateraial_quad_draw_(lua_State *L, int ex) {
	struct material_quad *m = (struct material_quad *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_QUAD");
//	struct draw_primitive *prim = lua_touserdata(L, 2);
	int prim_n = luaL_checkinteger(L, 3);
	if (prim_n <= 0)
		return 0;
	// ignore texture (4)	
	vs_params_t uniform;
	struct render_target *rt = (struct render_target *)lua_touserdata(L, 5);
	memcpy(uniform.framesize, rt->framesize, sizeof(uniform.framesize));
	
	util_apply_pipeline(L, m->pip, rt);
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
lmateraial_quad_draw(lua_State *L) {
	return lmateraial_quad_draw_(L, 0);
}

static int
lmateraial_quad_draw_ex(lua_State *L) {
	return lmateraial_quad_draw_(L, 1);
}

static int
lset_material_id(lua_State *L) {
	int id = luaL_checkinteger(L, 1);
	if (id <= 0) {
		return luaL_error(L, "Invalid quad material id %d", id);
	}
	material_id = id;
	return 0;
}

static void
init_pipeline(struct material_quad *p) {
	sg_pipeline_desc desc = {
		.layout.attrs = {
			[ATTR_colorquad_position].format = SG_VERTEXFORMAT_FLOAT4,
			[ATTR_colorquad_idx].format = SG_VERTEXFORMAT_UINT,
			[ATTR_colorquad_c].format = SG_VERTEXFORMAT_UBYTE4N,
        },
    };
	p->pip[0] = util_make_pipeline(&desc, colorquad_shader_desc, "colorquad-pipeline", 1);
	p->pip[1].id = SG_INVALID_ID;
}

static int
lmateraial_quad_reset(lua_State *L) {
	struct material_quad *m = (struct material_quad *)luaL_checkudata(L, 1, "SOLUNA_MATERIAL_QUAD");
	m->bind->base = 0;
	m->submit_n = 0;
	return 0;
}

static int
lnew_material_quad(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	struct material_quad *m = (struct material_quad *)lua_newuserdatauv(L, sizeof(*m), 4);
	m->submit_n = 0;
	util_ref_object(L, &m->inst, 1, "inst_buffer", "SOKOL_BUFFER", 0);
	util_ref_object(L, &m->bind, 2, "bindings", "SOKOL_BINDINGS", 1);
	util_ref_object(L, &m->srbuffer, 3, "sr_buffer", "SOLUNA_SRBUFFER", 1);
	util_ref_object(L, &m->tb, 4, "transient_buffer", "SOKOL_TRANSIENT", 0);
	tmp_buffer_init(&m->tmp, m->tb);
	init_pipeline(m);

	if (luaL_newmetatable(L, "SOLUNA_MATERIAL_QUAD")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "submit", lmateraial_quad_submit },
			{ "draw", DRAWFUNC(lmateraial_quad_draw) },
			{ "reset", lmateraial_quad_reset },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

struct quad_primitive {
	struct draw_primitive pos;
	union {
		struct draw_primitive dummy;
		struct quad q;
	} u;
};

static int
lquad(lua_State *L) {
	if (material_id <= 0) {
		return luaL_error(L, "Quad material is not registered");
	}
	struct quad_primitive prim;
	prim.pos.x = 0;
	prim.pos.y = 0;
	prim.pos.sr = 0;
	prim.pos.sprite = -material_id;
	prim.u.q.w = luaL_checkinteger(L, 1);
	prim.u.q.h = luaL_checkinteger(L, 2);
	uint32_t color = luaL_checkinteger(L, 3);
	if (!(color & 0xff000000))
		color |= 0xff000000;
	prim.u.q.header.sprite = -1;
	prim.u.q.c.channel[0] = (color >> 16) & 0xff;
	prim.u.q.c.channel[1] = (color >> 8) & 0xff;
	prim.u.q.c.channel[2] = color & 0xff;
	prim.u.q.c.channel[3] = (color >> 24) & 0xff;
	lua_pushlstring(L, (const char *)&prim, sizeof(prim));
	return 1;
}

int
luaopen_material_quad(lua_State *L) {
	luaL_checkversion(L);
	luaL_Reg l[] = {
		{ "set_material_id", lset_material_id },
		{ "quad", lquad },
		{ "new", lnew_material_quad },
		{ "instance_size", NULL },
		{ NULL, NULL },
	};
	luaL_newlib(L, l);

	lua_pushinteger(L, sizeof(struct inst_object));
	lua_setfield(L, -2, "instance_size");
	
	return 1;
}
