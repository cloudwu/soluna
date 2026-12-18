#include <lua.h>
#include <lauxlib.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "sokol/sokol_gfx.h"
#include "shape.glsl.h"
#include "batch.h"
#include "shape_geo.h"
#include "material_util.h"
#include "render_bindings.h"
#include "transient.h"
#include "render_target.h"
#include "srbuffer.h"

#define PIXEL_SCALE 256.0f
#define MATERIAL_TYPE "SOLUNA_MATERIAL_SHAPE"

struct shape_command {
	struct draw_primitive_external header;
	uint32_t id;
	uint32_t color;		// ARGB
};

typedef char shape_command_size_check[(sizeof(struct shape_command) <= sizeof(struct draw_primitive)) ? 1 : -1];

struct instance {
	float x, y;
	uint32_t sr;
	unsigned char color[4];
};

struct material_shape {
	sg_pipeline pipeline[2];
	sg_buffer vertices, instances;
	struct render_bindings *bind;
	struct transient_buffer *tb;
	struct sr_buffer *sr;
	int submitted;
	int max_shape, max_vertex;
	int count, uploaded;
	int first[];	// vertex offsets, including one past the last mesh
};

static int material_id;
enum {
	UV_VERTICES = 1,
	UV_INSTANCES,
	UV_BINDINGS,
	UV_TRANSIENT,
	UV_SR,
	UV_PENDING,
	UV_BUFFERS,
};

static int
lload(lua_State *L) {
	struct material_shape *m = luaL_checkudata(L, 1, MATERIAL_TYPE);
	luaL_checktype(L, 2, LUA_TTABLE);
	size_t n = lua_rawlen(L, 2);
	if (n > (size_t)(m->max_shape - m->count))
		return luaL_error(L, "Too many shapes");
	lua_createtable(L, n, 0);
	int ids = lua_gettop(L);
	int count = m->count;
	// Keep new offsets private until every mesh has passed validation.
	for (int i = 1; i <= (int)n; i++) {
		if (lua_rawgeti(L, 2, i) != LUA_TSTRING)
			return luaL_error(L, "Expected shape geometry string at index %d", i);
		size_t size;
		const char *data = lua_tolstring(L, -1, &size);
		struct shape_geo_header h;
		if (size < sizeof(h))
			return luaL_error(L, "Missing shape header at %d", i);
		memcpy(&h, data, sizeof(h));
		if (h.version != SHAPE_GEO_VERSION || h.format > SHAPE_GEO_COVERAGE ||
			h.count == 0 || h.count % 3 != 0)
			return luaL_error(L, "Invalid shape header at %d", i);
		size_t stride = h.format == SHAPE_GEO_POSITION ? sizeof(struct shape_geo_position) : sizeof(struct shape_geo_vertex);
		size -= sizeof(h);
		if (size % stride || size / stride != h.count)
			return luaL_error(L, "Invalid shape size at %d", i);
		if (h.count > (uint32_t)(m->max_vertex - m->first[count]))
			return luaL_error(L, "Too many shape vertices");
		m->first[count + 1] = m->first[count] + h.count;
		lua_pop(L, 1);
		lua_pushinteger(L, ++count);
		lua_rawseti(L, ids, i);
	}
	lua_getiuservalue(L, 1, UV_PENDING);
	for (int i = 1; i <= (int)n; i++) {
		lua_rawgeti(L, 2, i);
		lua_rawseti(L, -2, m->count + i);
	}
	m->count = count;
	lua_pop(L, 1);
	return 1;
}

// GPU objects must be created on the render thread. Delay until first use.
static void
init_buffers(lua_State *L, struct material_shape *m) {
	lua_getiuservalue(L, 1, UV_BUFFERS);
	lua_call(L, 0, 1);
	lua_insert(L, 1);	// util_ref_object expects the descriptor before the material
	util_ref_object(L, &m->vertices, UV_VERTICES, "vertex_buffer", "SOKOL_BUFFER", 0);
	util_ref_object(L, &m->instances, UV_INSTANCES, "inst_buffer", "SOKOL_BUFFER", 0);
	util_ref_object(L, &m->bind, UV_BINDINGS, "bindings", "SOKOL_BINDINGS", 1);
	util_ref_object(L, &m->tb, UV_TRANSIENT, "transient_buffer", "SOKOL_TRANSIENT", 0);
	util_ref_object(L, &m->sr, UV_SR, "sr_buffer", "SOLUNA_SRBUFFER", 1);
	lua_remove(L, 1);
	lua_pushnil(L);
	lua_setiuservalue(L, 1, UV_BUFFERS);
	sg_pipeline_desc desc = {
		.primitive_type = SG_PRIMITIVETYPE_TRIANGLES,
		.layout.attrs = {
			[ATTR_shape_origin] = { .format = SG_VERTEXFORMAT_FLOAT2 },
			[ATTR_shape_idx] = { .format = SG_VERTEXFORMAT_UINT },
			[ATTR_shape_color] = { .format = SG_VERTEXFORMAT_UBYTE4N },
			[ATTR_shape_position] = { .buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT2 },
			[ATTR_shape_normal] = { .buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT2 },
			[ATTR_shape_coverage] = { .buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT },
		},
	};
	m->pipeline[0] = util_make_pipeline(&desc, shape_shader_desc, "shape-pipeline", 1);
	m->pipeline[1].id = SG_INVALID_ID;
}

static int
lreset(lua_State *L) {
	struct material_shape *m = luaL_checkudata(L, 1, MATERIAL_TYPE);
	if (!m->bind) {
		if (m->count == 0)
			return 0;
		init_buffers(L, m);
	}
	m->submitted = m->bind->base = 0;
	if (m->uploaded == m->count)
		return 0;
	int first = m->first[m->uploaded];
	size_t size = (m->first[m->count] - first) * sizeof(struct shape_geo_vertex);
	struct shape_geo_vertex *vertices = lua_newuserdatauv(L, size, 0);
	struct shape_geo_vertex *out = vertices;
	lua_getiuservalue(L, 1, UV_PENDING);
	for (int i = m->uploaded; i < m->count; i++) {
		lua_rawgeti(L, -1, i + 1);
		const char *data = lua_tostring(L, -1);
		struct shape_geo_header h;
		memcpy(&h, data, sizeof(h));
		data += sizeof(h);
		if (h.format == SHAPE_GEO_COVERAGE) {
			memcpy(out, data, h.count * sizeof(*out));
			out += h.count;
		} else {
			// Convert once so both formats share one pipeline and one draw order.
			for (uint32_t j = 0; j < h.count; j++) {
				struct shape_geo_position p;
				memcpy(&p, data, sizeof(p));
				data += sizeof(p);
				*out++ = (struct shape_geo_vertex){ p.x, p.y, 0, 0, 1 };
			}
		}
		lua_pop(L, 1);
	}
	util_transient_buffer_append(L, m->tb, m->vertices, vertices, size, first * sizeof(*out));
	m->uploaded = m->count;
	lua_newtable(L);
	lua_setiuservalue(L, 1, UV_PENDING);
	return 0;
}

static int
lsubmit(lua_State *L) {
	struct material_shape *m = luaL_checkudata(L, 1, MATERIAL_TYPE);
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int n = luaL_checkinteger(L, 3);
	if (!m->bind)
		return luaL_error(L, "No shapes loaded");
	if ((size_t)n > sg_query_buffer_size(m->instances) / sizeof(struct instance) - m->submitted)
		return luaL_error(L, "Too many shape instances");
	size_t size;
	struct instance *tmp = transient_buffer_tmp(m->tb, &size);
	int capacity = size / sizeof(*tmp);
	if (capacity == 0)
		return luaL_error(L, "Shape instance scratch buffer too small");
	while (n > 0) {
		int chunk = n < capacity ? n : capacity;
		for (int i = 0; i < chunk; i++, prim += 2) {
			struct shape_command *c = (struct shape_command *)(prim + 1);
			if (c->id == 0 || c->id > m->uploaded)
				return luaL_error(L, "Invalid shape id %I", (lua_Integer)c->id);
			int sr = srbuffer_add(m->sr, prim->sr);
			if (sr < 0)
				return luaL_error(L, "sr buffer is full");
			uint32_t color = c->color;
			tmp[i] = (struct instance) {
				prim->x / PIXEL_SCALE, prim->y / PIXEL_SCALE, sr,
				{ color >> 16, color >> 8, color, color >> 24 },
			};
		}
		util_transient_buffer_append(L, m->tb, m->instances, tmp, chunk * sizeof(*tmp), m->submitted * sizeof(*tmp));
		m->submitted += chunk;
		n -= chunk;
	}
	return 0;
}

static inline int
ldraw_(lua_State *L, int ex) {
	struct material_shape *m = luaL_checkudata(L, 1, MATERIAL_TYPE);
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int n = luaL_checkinteger(L, 3);
	struct render_target *rt = lua_touserdata(L, 5);
	vs_params_t vs = {0};
	memcpy(vs.framesize, rt->framesize, sizeof(vs.framesize));
	vs.expand = 1.0f / rt->dpi_scale;
	util_apply_pipeline(L, m->pipeline, rt);
	sg_apply_uniforms(UB_vs_params, &SG_RANGE(vs));
	if (ex)
		sg_apply_bindings(&m->bind->bindings);
	// Only combine adjacent instances. Overlapping transparent shapes need order.
	for (int i = 0; i < n;) {
		struct shape_command *c = (struct shape_command *)&prim[i * 2 + 1];
		int end = i + 1;
		while (end < n && ((struct shape_command *)&prim[end * 2 + 1])->id == c->id)
			++end;
		int first = m->first[c->id - 1];
		int count = m->first[c->id] - first;
		if (ex) {
			sg_draw_ex(first, count, end - i, 0, m->bind->base);
		} else {
			size_t offset = m->bind->base * sizeof(struct instance);
			m->bind->bindings.vertex_buffer_offsets[0] += offset;
			sg_apply_bindings(&m->bind->bindings);
			sg_draw(first, count, end - i);
			m->bind->bindings.vertex_buffer_offsets[0] -= offset;
		}
		m->bind->base += end - i;
		i = end;
	}
	return 0;
}

static int
ldraw(lua_State *L) {
	return ldraw_(L, 0);
}

static int
ldraw_ex(lua_State *L) {
	return ldraw_(L, 1);
}

static int
lnew_material_shape(lua_State *L) {
	lua_Integer max_shape = luaL_checkinteger(L, 1);
	lua_Integer max_vertex = luaL_checkinteger(L, 2);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	if (max_vertex <= 0 || max_vertex > INT_MAX / (int)sizeof(struct shape_geo_vertex))
		return luaL_error(L, "Invalid vertex capacity");
	if (max_shape <= 0 || max_shape >= INT_MAX || (size_t)max_shape >= (SIZE_MAX - sizeof(struct material_shape)) / sizeof(int))
		return luaL_error(L, "Invalid shape capacity");
	struct material_shape *m = lua_newuserdatauv(L, sizeof(*m) + (max_shape + 1) * sizeof(int), UV_BUFFERS);
	m->max_shape = max_shape;
	m->max_vertex = max_vertex;
	m->count = m->uploaded = m->first[0] = 0;
	m->bind = NULL;
	lua_pushvalue(L, 3);
	lua_setiuservalue(L, -2, UV_BUFFERS);
	lua_newtable(L);
	lua_setiuservalue(L, -2, UV_PENDING);
	if (luaL_newmetatable(L, MATERIAL_TYPE)) {
		luaL_Reg methods[] = {
			{ "load", lload },
			{ "reset", lreset },
			{ "submit", lsubmit },
			{ "draw", DRAWFUNC(ldraw) },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, methods, 0);
		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

static int
lset_material_id(lua_State *L) {
	int id = luaL_checkinteger(L, 1);
	if (id <= 0) {
		return luaL_error(L, "Invalid shape material id %d", id);
	}
	material_id = id;
	return 0;
}

static int
lshape(lua_State *L) {
	if (material_id <= 0) {
		return luaL_error(L, "Shape material is not registered");
	}
	lua_Integer id = luaL_checkinteger(L, 1);
	if (id <= 0 || id > (lua_Integer)UINT32_MAX)
		return luaL_argerror(L, 1, "invalid shape id");
	uint32_t color = (uint32_t)luaL_checkinteger(L, 2);
	if (!(color & 0xff000000))
		color |= 0xff000000;
	struct shape_command *c = (struct shape_command *)lua_newuserdatauv(L, sizeof(*c), 1);
	c->header.sprite = -1;
	c->id = (uint32_t)id;
	c->color = color;
	lua_pushinteger(L, material_id);
	lua_setiuservalue(L, -2, 1);
	return 1;
}

int
luaopen_material_shape(lua_State *L) {
	luaL_checkversion(L);
	luaL_Reg l[] = {
		{ "set_material_id", lset_material_id },
		{ "shape", lshape },
		{ "new", lnew_material_shape },
		{ NULL, NULL },
	};
	luaL_newlib(L, l);
	lua_pushinteger(L, sizeof(struct instance));
	lua_setfield(L, -2, "instance_size");
	lua_pushinteger(L, sizeof(struct shape_geo_vertex));
	lua_setfield(L, -2, "vertex_size");
	return 1;
}
