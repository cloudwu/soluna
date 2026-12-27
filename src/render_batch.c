#include <lua.h>
#include <lauxlib.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "sprite_submit.h"
#include "render_batch.h"
#include "render_target.h"

#define BATCH_CTRL_DEPTH 1
#define MAP_CACHE_SIZE 1021
#define RULE_CACHE_SIZE 8

#define TRANSFORM_KEEP (-1)
#define TRANSFORM_SKIP (-2)

#define TF_SPATIAL (1 << 0)
#define TF_MAP     (1 << 1)
#define TF_REMAT   (1 << 2)
#define TF_EXT     (1 << 3)
#define TF_SKIP    (1 << 4)
#define TF_CTRL    (1 << 5)

struct sprite_pair {
	uint32_t from;
	uint32_t to;
};

struct sprite_map {
	struct sprite_pair cache[MAP_CACHE_SIZE];
	struct sprite_pair map[];
};

struct batch_transform {
	struct transform trans;
	int match;		// 0 : default, 1..MATERIAL_BUILDIN-1 : ctrl, >= MATERIAL_BUILDIN : matid
	int material;	// -2 : skip, -1 : keep, 0 : default, >= MATERIAL_BUILDIN : matid
	int map_n;		// < 0 : no map, >= 0 : sorted pair count
	int flags;
	struct sprite_map *map;
};

struct batch_transform_set {
	int n;
	int expand;		// 2 if a default rule rematerializes to external, else 1
	struct batch_transform rules[];
};

struct depth_payload {
	struct draw_primitive_ctrl header;
	float depth;
};

typedef char depth_payload_size_check[
	(sizeof(struct depth_payload) <= sizeof(struct draw_primitive)) ? 1 : -1
];

static int
lbatch_reset(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	cb->command_n = 0;
	struct batch *b = &cb->b;
	b->n = 0;
	b->layer = 0;
	sprite_transform_identity(&b->trans);
	return 0;
}

static int
lbatch_release(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	cb->command_n = 0;
	struct batch *b = &cb->b;
	b->n = 0;
	b->n = 0;
	batch_delete(b->b);
	b->b = NULL;
	return 0;
}

static struct draw_primitive *
batch_add_sprite(lua_State *L, struct batch *b) {
	int n = b->n;
	struct draw_primitive * p = batch_reserve(b->b, n + 2);
	if (p == NULL)
		luaL_error(L, "batch_add_sprite : Out of memory, n = %d", n);
	
	p += n;
	
	lua_Integer id = luaL_checkinteger(L, 2);
	if (id <= 0)
		luaL_error(L, "Invalid sprite id %d", id);
	p->x = 0;
	p->y = 0;
	p->sr = 0;
	if (id > 0xffffffff) {
		int matid = id >> 32;
		p->material = -matid;
		struct draw_primitive_external *ext = (struct draw_primitive_external *)(p+1);
		uint32_t sprite = id & 0xffffffff;
		if (sprite == 0)
			luaL_error(L, "Invalid sprite id (%d:0)", matid);
		ext->sprite = sprite - 1;
		b->n = n + 2;
	} else {
		p->material = id;
		b->n = n + 1;
	}
	return p;
}

static struct draw_primitive *
batch_add_material(lua_State *L, struct batch *b) {
	int n = b->n;
	struct draw_primitive * p = batch_reserve(b->b, n + 2);
	if (p == NULL)
		luaL_error(L, "batch_add_material : Out of memory, n = %d", n);

	p += n;
	
	if (lua_getiuservalue(L, 2, 1) != LUA_TNUMBER)
		luaL_error(L, "Invalid material object");
	int matid = lua_tointeger(L, -1);
	if (matid <= 0)
		luaL_error(L, "Invalid material id %d", matid);
	lua_pop(L, 1);

	p->x = 0;
	p->y = 0;
	p->sr = 0;
	p->material = -matid;

	int sz = lua_rawlen(L, 2);
	if (sz > sizeof(struct draw_primitive))
		luaL_error(L, "Invalid material object size (%d > %d)", sz, sizeof(struct draw_primitive));
	
	memcpy(p+1, lua_touserdata(L, 2), sz);

	b->n = n + 2;

	return p;
}

static struct draw_primitive *
batch_add_stream(lua_State *L, struct batch *b, int *count) {
	int n = b->n;
	size_t sz = 0;
	const char * data = luaL_checklstring(L, 2, &sz);
	if (sz == 0)
		return NULL;
	*count = sz / 2 / sizeof(struct draw_primitive);
	if (*count * 2 * sizeof(struct draw_primitive) != sz)
		luaL_error(L, "Invalid stream size (%d)", sz);
	struct draw_primitive * p = batch_reserve(b->b, n + 2 * *count);
	if (p == NULL) {
		luaL_error(L, "batch_add_stream : Out of memory n = %d count = %d", n, *count);
	}
	p += n;
	b->n = n + *count * 2;
	memcpy(p, data, *count * 2 * sizeof(struct draw_primitive));
	return p;
}

static int
lbatch_add(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	struct draw_primitive *p;
	int n = 1;
	switch (lua_type(L, 2)) {
	case LUA_TNUMBER:
		p = batch_add_sprite(L, b);
		break;
	case LUA_TUSERDATA:
		p = batch_add_material(L, b);
		break;
	case LUA_TSTRING:
		p = batch_add_stream(L, b, &n);
		if (p == NULL)
			return 0;
		break;
	default:
		return luaL_error(L, "Invalid type %s", lua_typename(L, lua_type(L, 2)));
	}
	float x = luaL_optnumber(L, 3, 0);
	float y = luaL_optnumber(L, 4, 0);
	
	int i;
	
	for (i=0;i<n;i++) {
		sprite_apply_xy(p, x, y);
		sprite_transform_apply(p, &b->trans);
		p+=2;
	}
	return 0;
}

static int
lbatch_ptr(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	lua_pushlightuserdata(L, cb);
	return 1;
}

static void
layer_close(lua_State *L, struct batch *b) {
	if (b->layer <= 0)
		luaL_error(L, "none layer to close");
	if (b->layer == 1) {
		b->layer = 0;
		sprite_transform_identity(&b->trans);
	} else {
		--b->layer;
		struct layer *current = &b->stack[b->layer-1];
		sprite_transform_set(&b->trans, current->s, current->r, current->x, current->y);
	}
}

static struct layer *
layer_new(lua_State *L, struct batch *b) {
	if (b->layer >= b->layer_cap) {
		int cap = (b->layer + 1) * 3 / 2;
		struct layer * tmp = (struct layer *)lua_newuserdatauv(L, cap * sizeof(struct layer), 0);
		memcpy(tmp, b->stack, b->layer_cap * sizeof(struct layer));
		b->stack = tmp;
		b->layer_cap = cap;
		lua_setiuservalue(L, 1, 1);
	}
	struct layer * ret = &b->stack[b->layer];
	++b->layer;
	return ret;
}

static void 
layer_merge(struct layer *current, struct layer *last) {
	float x, y;
	if (last->r != 0) {
		float sinv = sinf(last->r);
		float cosv = cosf(last->r);
		y = current->y * cosv + current->x * sinv;
		x = current->x * cosv - current->y * sinv;
		current->r += last->r;
	} else {
		x = current->x;
		y = current->y;
	}
	if (last->s != 1) {
		x *= last->s;
		y *= last->s;
		current->s *= last->s;
	}
	current->x = x + last->x;
	current->y = y + last->y;
}

static void
parse_layer_args(lua_State *L, int from, struct layer *l) {
	switch (lua_gettop(L) - from + 1) {
	case 0:
		l->s = 1;
		l->r = 0;
		l->x = 0;
		l->y = 0;
		break;
	case 1:
		// rot only
		l->s = 1;
		l->r = luaL_checknumber(L, from);
		l->x = 0;
		l->y = 0;
		break;
	case 2:
		// trans only
		l->s = 1;
		l->r = 0;
		l->x = luaL_checknumber(L, from);
		l->y = luaL_checknumber(L, from + 1);
		break;
	case 3:
		// st, no rot
		l->s = luaL_checknumber(L, from);
		l->r = 0;
		l->x = luaL_checknumber(L, from + 1);
		l->y = luaL_checknumber(L, from + 2);
		break;
	case 4:
		// srt
		l->s = luaL_checknumber(L, from);
		l->r = luaL_checknumber(L, from + 1);
		l->x = luaL_checknumber(L, from + 2);
		l->y = luaL_checknumber(L, from + 3);
		break;
	default:
		luaL_error(L, "Too many arguments");
	}
}

static int
lbatch_layer(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	if (lua_gettop(L) == 1) {
		// close layer
		layer_close(L, b);
		return 0;
	}
	struct layer *new_layer = layer_new(L, b);
	parse_layer_args(L, 2, new_layer);
	if (new_layer->s == 0)
		luaL_error(L, "Scale can't be 0");
	if (b->layer > 1) {
		layer_merge(new_layer, new_layer-1);
	}
	sprite_transform_set(&b->trans, new_layer->s, new_layer->r, new_layer->x, new_layer->y);
	return 0;
}

static int
lbatch_point(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	if (b->layer == 0) {
		lua_settop(L, 3);
		return 2;
	}
	float x = luaL_checknumber(L, 2);
	float y = luaL_checknumber(L, 3);
	
	// to .8 fix number
	int fx = (int)(x * 256);
	int fy = (int)(y * 256);
	
	sprite_transform_point(&b->trans, &fx, &fy);
	
	lua_pushnumber(L, (float)fx / 256.0f);
	lua_pushnumber(L, (float)fy / 256.0f);
	return 2;
}

static int
lbatch_pass(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	if (cb->command_n >= cb->command_cap)
		return luaL_error(L, "Too many command %d/%d", cb->command_n, cb->command_cap);
	int n = cb->command_n;
	struct render_command *c = &cb->command[n];
	c->pass_id = luaL_checkinteger(L, 2);
	c->batch_start = cb->b.n;
	++cb->command_n;
	return 0;
}

static int
lctrl_noop(lua_State *L) {
	return 0;
}

static int
lctrl_depth_draw(lua_State *L) {
	struct depth_payload *prim = (struct depth_payload *)lua_touserdata(L, 2);
	struct render_target *rt = (struct render_target *)lua_touserdata(L, 5);
	rt->depth = prim->depth;
	return 0;
}

int
lrender_batch_controls(lua_State *L) {
	lua_newtable(L);
	luaL_Reg depth[] = {
		{ "reset", lctrl_noop },
		{ "submit", lctrl_noop },
		{ "draw", lctrl_depth_draw },
		{ NULL, NULL },
	};
	luaL_newlib(L, depth);
	lua_rawseti(L, -2, BATCH_CTRL_DEPTH);
	return 1;
}

static int
lbatch_depth(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	lua_Number d = luaL_optnumber(L, 2, 0.0);
	struct draw_primitive *p = (struct draw_primitive *)batch_reserve(b->b, b->n + 1);
	if (p == NULL)
		return luaL_error(L, "out of memory, n = %d", b->n);
	struct depth_payload * dp = (struct depth_payload *)(p + b->n);
	dp->header.material = -BATCH_CTRL_DEPTH;
	dp->depth = (float)d;
	++b->n;
	return 0;
}

static int
parse_material(lua_State *L, int idx) {
	lua_Integer v = luaL_checkinteger(L, idx);
	int matid = v >> 32;
	if (v != 0 && matid < MATERIAL_BUILDIN)
		return luaL_error(L, "Invalid material id %d", matid);
	return matid;
}

static int
parse_match(lua_State *L, int idx) {
	if (lua_isnoneornil(L, idx))
		return 0;
	if (lua_type(L, idx) == LUA_TSTRING) {
		const char *s = lua_tostring(L, idx);
		if (strcmp(s, "depth") == 0)
			return BATCH_CTRL_DEPTH;
		return luaL_error(L, "Unknown transform match %s", s);
	}
	return parse_material(L, idx);
}

static int
parse_target(lua_State *L, int idx) {
	if (lua_isnoneornil(L, idx))
		return TRANSFORM_KEEP;
	if (lua_type(L, idx) == LUA_TBOOLEAN) {
		if (!lua_toboolean(L, idx))
			return TRANSFORM_SKIP;
		return luaL_error(L, "Invalid transform material");
	}
	return parse_material(L, idx);
}

static void
update_flags(struct batch_transform *tr, int spatial) {
	int f = 0;
	if (tr->material == TRANSFORM_SKIP)
		f |= TF_SKIP;
	if (tr->match > 0 && tr->match < MATERIAL_BUILDIN) {
		tr->flags = f | TF_CTRL;
		return;
	}
	if (tr->match >= MATERIAL_BUILDIN)
		f |= TF_EXT;
	if (spatial)
		f |= TF_SPATIAL;
	if (tr->map_n >= 0)
		f |= TF_MAP;
	if (tr->material >= 0 && tr->material != tr->match)
		f |= TF_REMAT;
	tr->flags = f;
}

static lua_Number
field_number(lua_State *L, int idx, const char *key, lua_Number def) {
	lua_getfield(L, idx, key);
	lua_Number v = luaL_optnumber(L, -1, def);
	lua_pop(L, 1);
	return v;
}

static int
cmp_pair(const void *a, const void *b) {
	uint32_t ka = ((const struct sprite_pair *)a)->from;
	uint32_t kb = ((const struct sprite_pair *)b)->from;
	return (ka > kb) - (ka < kb);
}

static inline uint32_t
lookup_map(struct sprite_map *sm, int map_n, uint32_t id) {
	if (sm == NULL)
		return 0;
	struct sprite_pair *c = &sm->cache[id % MAP_CACHE_SIZE];
	if (c->from == id)
		return c->to;
	int lo = 0, hi = map_n;
	while (lo < hi) {
		int mid = (lo + hi) / 2;
		uint32_t key = sm->map[mid].from;
		if (key == id) {
			c->from = id;
			c->to = sm->map[mid].to;
			return c->to;
		}
		if (key < id)
			lo = mid + 1;
		else
			hi = mid;
	}
	c->from = id;
	c->to = 0;
	return 0;
}

static int
ltransform_set(lua_State *L) {
	struct batch_transform_set *set = luaL_checkudata(L, 1, "SOLUNA_TRANSFORM");
	struct layer l;
	parse_layer_args(L, 2, &l);
	if (!(l.s > 0))
		return luaL_error(L, "Invalid scale %f", l.s);
	struct transform trans;
	sprite_transform_set(&trans, l.s, l.r, l.x, l.y);
	int spatial = (l.s != 1.0f || l.r != 0.0f || l.x != 0.0f || l.y != 0.0f);
	for (int i = 0; i < set->n; i++) {
		struct batch_transform *tr = &set->rules[i];
		if (tr->flags & TF_CTRL)
			continue;
		tr->trans = trans;
		if (spatial)
			tr->flags |= TF_SPATIAL;
		else
			tr->flags &= ~TF_SPATIAL;
	}
	return 0;
}

static int
ltransform_material(lua_State *L) {
	struct batch_transform_set *set = luaL_checkudata(L, 1, "SOLUNA_TRANSFORM");
	struct batch_transform *tr = &set->rules[0];
	int target;
	if (lua_gettop(L) <= 2) {
		target = parse_target(L, 2);
	} else {
		int match = parse_match(L, 2);
		tr = NULL;
		for (int i = 0; i < set->n; i++) {
			if (set->rules[i].match == match) {
				tr = &set->rules[i];
				break;
			}
		}
		if (tr == NULL)
			return luaL_error(L, "Unknown transform match %d", match);
		target = parse_target(L, 3);
	}
	if ((tr->flags & TF_CTRL) && target >= 0)
		return luaL_error(L, "Invalid control material");
	tr->material = target;
	tr->flags &= ~(TF_SKIP | TF_REMAT);
	if (target == TRANSFORM_SKIP)
		tr->flags |= TF_SKIP;
	else if (target >= 0 && target != tr->match)
		tr->flags |= TF_REMAT;
	if (tr->match == 0)
		set->expand = target >= MATERIAL_BUILDIN ? 2 : 1;
	return 0;
}

static void
parse_rule(lua_State *L, int tidx, struct batch_transform *tr) {
	luaL_checktype(L, tidx, LUA_TTABLE);
	lua_getfield(L, tidx, "match");
	tr->match = parse_match(L, -1);
	lua_pop(L, 1);

	lua_getfield(L, tidx, "material");
	tr->material = parse_target(L, -1);
	lua_pop(L, 1);

	tr->map_n = -1;
	tr->map = NULL;
	if (tr->match > 0 && tr->match < MATERIAL_BUILDIN) {
		if (tr->material >= 0)
			luaL_error(L, "Invalid control material");
		sprite_transform_identity(&tr->trans);
		update_flags(tr, 0);
		lua_pushnil(L);
		return;
	}

	float x = field_number(L, tidx, "x", 0);
	float y = field_number(L, tidx, "y", 0);
	float scale = field_number(L, tidx, "scale", 1);
	if (!(scale > 0))
		luaL_error(L, "Invalid scale %f", scale);
	float rot = field_number(L, tidx, "rot", 0);
	int spatial = (scale != 1.0f || rot != 0.0f || x != 0.0f || y != 0.0f);
	sprite_transform_set(&tr->trans, scale, rot, x, y);

	if (lua_getfield(L, tidx, "map") != LUA_TNIL) {
		luaL_checktype(L, -1, LUA_TTABLE);
		int map_idx = lua_gettop(L);
		int map_n = 0;
		lua_pushnil(L);
		while (lua_next(L, map_idx) != 0) {
			lua_Integer k = luaL_checkinteger(L, -2);
			lua_Integer v = luaL_checkinteger(L, -1);
			if (k <= 0)
				luaL_error(L, "Invalid map key %I", k);
			if (v < 0 || v > INT32_MAX)
				luaL_error(L, "Invalid map value %I", v);
			if (v != 0)
				map_n++;
			lua_pop(L, 1);
		}
		tr->map_n = map_n;
	}
	update_flags(tr, spatial);
}

int
lrender_transform(lua_State *L) {
	int has_desc = !lua_isnoneornil(L, 1);
	int rule_n = 1;
	size_t map_pairs = 0;
	struct batch_transform tmp_buf[16];
	struct batch_transform *tmp = tmp_buf;
	int map_base = 0;

	if (has_desc) {
		luaL_checktype(L, 1, LUA_TTABLE);
		rule_n = 1 + (int)lua_rawlen(L, 1);
		if (rule_n > 16)
			tmp = lua_newuserdatauv(L, (size_t)rule_n * sizeof(*tmp), 0);
		luaL_checkstack(L, rule_n + 8, NULL);
		map_base = lua_gettop(L);
		for (int r = 0; r < rule_n; r++) {
			if (r == 0)
				lua_pushvalue(L, 1);
			else
				lua_rawgeti(L, 1, r);
			parse_rule(L, lua_gettop(L), &tmp[r]);
			lua_remove(L, -2);
			for (int prev = 0; prev < r; prev++) {
				if (tmp[prev].match == tmp[r].match)
					return luaL_error(L, "Duplicate transform match %d", tmp[r].match);
			}
			if (tmp[r].map_n > 0)
				map_pairs += MAP_CACHE_SIZE + (size_t)tmp[r].map_n;
		}
	}

	size_t head_sz = sizeof(struct batch_transform_set) + (size_t)rule_n * sizeof(struct batch_transform);
	size_t total_sz = head_sz + map_pairs * sizeof(struct sprite_pair);
	struct batch_transform_set *set = lua_newuserdatauv(L, total_sz, 0);
	memset(set, 0, total_sz);
	set->n = rule_n;
	set->expand = 1;

	if (!has_desc) {
		struct batch_transform *tr = &set->rules[0];
		sprite_transform_identity(&tr->trans);
		tr->material = TRANSFORM_KEEP;
		tr->map_n = -1;
	} else {
		memcpy(set->rules, tmp, (size_t)rule_n * sizeof(struct batch_transform));
		struct sprite_pair *tail = (struct sprite_pair *)((char *)set + head_sz);
		for (int r = 0; r < rule_n; r++) {
			if (set->rules[r].match == 0 && set->rules[r].material >= MATERIAL_BUILDIN)
				set->expand = 2;
			int map_n = set->rules[r].map_n;
			if (map_n > 0) {
				struct sprite_map *sm = (struct sprite_map *)tail;
				int map_idx = map_base + 1 + r;
				int i = 0;
				lua_pushnil(L);
				while (lua_next(L, map_idx) != 0) {
					uint32_t k = (uint32_t)lua_tointeger(L, -2);
					uint32_t v = (uint32_t)lua_tointeger(L, -1);
					if (v != 0) {
						sm->map[i].from = k;
						sm->map[i].to = v;
						i++;
					}
					lua_pop(L, 1);
				}
				qsort(sm->map, (size_t)map_n, sizeof(struct sprite_pair), cmp_pair);
				set->rules[r].map = sm;
				tail += MAP_CACHE_SIZE + map_n;
			}
		}
	}

	if (luaL_newmetatable(L, "SOLUNA_TRANSFORM")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "set", ltransform_set },
			{ "material", ltransform_material },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

static inline struct batch_transform *
find_rule(struct batch_transform_set *set, struct batch_transform **cache, int src_mat) {
	if (set->n == 1)
		return set->rules[0].match == src_mat ? &set->rules[0] : NULL;
	struct batch_transform **slot = &cache[src_mat & (RULE_CACHE_SIZE - 1)];
	if (*slot && (*slot)->match == src_mat)
		return *slot;
	for (int i = 0; i < set->n; i++) {
		if (set->rules[i].match == src_mat) {
			*slot = &set->rules[i];
			return *slot;
		}
	}
	return NULL;
}

static inline int
transform_run_(lua_State *L, const struct draw_primitive *base, int *pi, int finish,
	struct draw_primitive **pdst, struct batch_transform *tr, const int flags) {
	int i = *pi;
	struct draw_primitive *dst = *pdst;
	int emitted = 0;
	int32_t expect = -tr->match;
	int target = tr->material;
	while (i < finish) {
		const struct draw_primitive *p = base + i;
		if (flags & TF_EXT) {
			if (p->material != expect)
				break;
			if (i + 1 >= finish)
				return luaL_error(L, "Invalid batch segment");
			i += 2;
		} else {
			if (p->material <= 0)
				break;
			i += 1;
		}
		if ((flags & (TF_EXT | TF_MAP | TF_REMAT)) == TF_EXT) {
			dst[0] = p[0];
			if (flags & TF_SPATIAL)
				sprite_transform_apply(dst, &tr->trans);
			dst[1] = p[1];
			dst += 2;
			emitted++;
			continue;
		}
		uint32_t sprite_id;
		if (flags & TF_EXT) {
			int32_t s = ((const struct draw_primitive_external *)&p[1])->sprite;
			if (s < 0)
				return luaL_error(L, "Cannot remap non-sprite material %d", tr->match);
			sprite_id = (uint32_t)s + 1u;
		} else {
			sprite_id = (uint32_t)p->material;
		}
		if (flags & TF_MAP) {
			sprite_id = lookup_map(tr->map, tr->map_n, sprite_id);
			if (sprite_id == 0)
				continue;
		}
		dst[0] = p[0];
		if (flags & TF_SPATIAL)
			sprite_transform_apply(dst, &tr->trans);
		int out_mat = (flags & TF_REMAT) ? target : ((flags & TF_EXT) ? tr->match : 0);
		if (out_mat == 0) {
			dst->material = (int32_t)sprite_id;
			dst += 1;
		} else {
			dst->material = -out_mat;
			if (flags & TF_REMAT)
				memset(&dst[1], 0, sizeof(dst[1]));
			else
				dst[1] = p[1];
			((struct draw_primitive_external *)&dst[1])->sprite = (int32_t)(sprite_id - 1);
			dst += 2;
		}
		emitted++;
	}
	*pi = i;
	*pdst = dst;
	return emitted;
}

static int
lbatch_mark(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	lua_pushinteger(L, cb->b.n);
	return 1;
}

static int
lbatch_transform(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	int start = luaL_checkinteger(L, 2);
	int finish = luaL_checkinteger(L, 3);
	struct batch_transform_set *set = luaL_checkudata(L, 4, "SOLUNA_TRANSFORM");

	if (start < 0 || finish < start || finish > b->n)
		return luaL_error(L, "Invalid batch range [%d, %d)", start, finish);

	struct draw_primitive *base = batch_reserve(b->b, b->n + (finish - start) * set->expand);
	if (base == NULL)
		return luaL_error(L, "batch_transform : Out of memory, n = %d", b->n);

	struct draw_primitive *dst = base + b->n;
	struct batch_transform *cache[RULE_CACHE_SIZE] = { NULL };
	int i = start;
	int emitted = 0;

	while (i < finish) {
		int32_t m = base[i].material;
		if (m == 0)
			return luaL_error(L, "Invalid batch segment");
		int src_mat = m > 0 ? 0 : -m;
		struct batch_transform *tr = find_rule(set, cache, src_mat);
		if (tr == NULL)
			return luaL_error(L, "Unhandled material %d", src_mat);

		if (tr->flags & TF_SKIP) {
			if (src_mat == 0) {
				while (i < finish && base[i].material > 0)
					i += 1;
			} else {
				int stride = (tr->flags & TF_EXT) ? 2 : 1;
				while (i < finish && base[i].material == m) {
					if (stride == 2 && i + 1 >= finish)
						return luaL_error(L, "Invalid batch segment");
					i += stride;
				}
			}
			continue;
		}

		if (tr->flags & TF_CTRL) {
			while (i < finish && base[i].material == m) {
				*dst++ = base[i++];
				emitted++;
			}
			continue;
		}

#define RUN(f) case (f): emitted += transform_run_(L, base, &i, finish, &dst, tr, (f)); break;
		switch (tr->flags & 15) {
		RUN(0) RUN(1) RUN(2) RUN(3) RUN(4) RUN(5) RUN(6) RUN(7)
		RUN(8) RUN(9) RUN(10) RUN(11) RUN(12) RUN(13) RUN(14) RUN(15)
		}
#undef RUN
	}

	b->n = (int)(dst - base);
	lua_pushinteger(L, emitted);
	return 1;
}

int
lrender_batch(lua_State *L) {
	int size = luaL_checkinteger(L, 1);
	struct render_command_buffer *cb = (struct render_command_buffer *)lua_newuserdatauv(L, sizeof(*cb) + (size-1)*sizeof(cb->command[0]), 1);
	cb->command_n = 0;
	cb->command_cap = size;
	struct batch *b = &cb->b;
	b->n = 0;
	b->b = batch_new(0);
	if (b->b == NULL)
		return luaL_error(L, "sprite_newbatch : Out of memory");
	b->layer = 0;
	b->layer_cap = 0;
	b->stack = NULL;
	sprite_transform_identity(&b->trans);
		
	if (luaL_newmetatable(L, "SOLUNA_BATCH")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "pass", lbatch_pass },
			{ "reset", lbatch_reset },
			{ "add", lbatch_add },
			{ "ptr", lbatch_ptr },
			{ "release", lbatch_release },
			{ "layer", lbatch_layer },
			{ "point", lbatch_point },
			{ "depth", lbatch_depth },
			{ "mark", lbatch_mark },
			{ "transform", lbatch_transform },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	
	return 1;
}
