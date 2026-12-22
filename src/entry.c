#define SOKOL_IMPL

#include <lua.h>
#include <lauxlib.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <locale.h>

#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)

#define SOKOL_D3D11

#elif defined(__APPLE__)

#define SOKOL_METAL

#elif defined(__EMSCRIPTEN__)

#define SOKOL_WGPU

#elif defined(__ANDROID__)

#define SOKOL_GLES3

#elif defined(__linux__)

#define SOKOL_GLCORE
#define SOLUNA_DESKTOP_LINUX

#else

#error Unsupport platform

#endif

#include "version.h"

#define SOLUNA_MESSAGE_MAX 4
#define FRAME_CALLBACK 1
#define CLEANUP_CALLBACK 2
#define EVENT_CALLBACK 3
#define APPMSG_CALLBACK 4
#define CALLBACK_COUNT 4

#include "sokol/sokol_app.h"
#include "sokol/sokol_gfx.h"
#include "sokol/sokol_glue.h"
#include "sokol/sokol_log.h"
#include "sokol/sokol_time.h"
#if defined(__linux__)
#include <errno.h>
#include <time.h>
#endif
#include "sokol/sokol_args.h"
#include "loginfo.h"
#include "appevent.h"
#include "ime_state.h"

#if defined(__APPLE__)
#include "platform/macos/soluna_macos_ime.h"
#endif
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
#include "platform/windows/soluna_windows_ime.h"
#endif
#if defined(__ANDROID__)
#include "platform/android/soluna_android.h"
#elif defined(SOLUNA_DESKTOP_LINUX)
#include "platform/linux/soluna_linux_ime.h"
#endif
#if defined(__EMSCRIPTEN__)
#include "platform/wasm/soluna_wasm_ime.h"
#endif



static void app_event(const sapp_event* ev);

#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)

#define PLATFORM "windows"

#elif defined(__APPLE__)

#define PLATFORM "macos"

#elif defined(__EMSCRIPTEN__)

#define PLATFORM "wasm"

#elif defined(__ANDROID__)

#define PLATFORM "android"

#elif defined(SOLUNA_DESKTOP_LINUX)

#define PLATFORM "linux"

#else

#define PLATFORM "unknown"

#endif

struct app_context {
	lua_State *L;
	lua_State *quitL;
	int (*send_log)(void *ud, unsigned int id, void *data, uint32_t sz);
	void *send_log_ud;
	void *mqueue;
	int in_frame;
	bool unfocused;
	bool iconified;
	bool suspended;
	int fps;
	int background_fps;
	int active_fps;
	uint64_t skipped;
	double deadline;
#if defined(_WIN32)
	HANDLE frame_timer;
#endif
};

static struct app_context *CTX = NULL;

struct soluna_ime_rect_state g_soluna_ime_rect = { 0.0f, 0.0f, 0.0f, 0.0f, 0, false };

void soluna_emit_char(uint32_t codepoint, uint32_t modifiers, bool repeat);

struct soluna_message {
	const char *type;
	char fmt[SOLUNA_MESSAGE_MAX];
	char content[];
};

static struct soluna_message *
message_create(lua_State *L, const char *type, const char *fmt, int index) {
	int i;
	size_t sz = 0;
	for (i=0;fmt[i] && i<SOLUNA_MESSAGE_MAX;i++) {
		switch(fmt[i]) {
		case 'd':
			luaL_checkinteger(L, index+i);
			sz += sizeof(int);
			break;
		case 'i':
			luaL_checkinteger(L, index+i);
			sz += sizeof(int64_t);
			break;
		case 's':	// string: const char *
			size_t string_sz;
			luaL_checklstring(L, index+i, &string_sz);
			sz += string_sz + 1;
			break;
		case 'b':	// boolean
			luaL_checktype(L, index+i, LUA_TBOOLEAN);
			sz += 1;
			break;
		default:
			luaL_error(L, "Invalid message fmt %s", fmt);
			break;
		}
	}
	struct soluna_message * r = (struct soluna_message *)malloc(sizeof(*r) + sz);
	r->type = type;
	char * content = r->content;
	for (i=0;i<SOLUNA_MESSAGE_MAX;i++) {
		r->fmt[i] = fmt[i];
		if (fmt[i] == 0)
			break;
		switch(fmt[i]) {
		case 'd':
			int tmp_int = lua_tointeger(L, index+i);
			memcpy(content, &tmp_int, sizeof(int));
			content += sizeof(int);
			break;
		case 'i':
			int64_t tmp_int64 = lua_tointeger(L, index+i);
			memcpy(content, &tmp_int64, sizeof(int64_t));
			content += sizeof(int64_t);
			break;
		case 's':	// string: const char *, size_t
			size_t tmp_size;
			const char * tmp_str = lua_tolstring(L, index+i, &tmp_size);
			memcpy(content, tmp_str, tmp_size+1);
			content += tmp_size+1;
			break;
		case 'b':	// boolean
			int tmp_bool = lua_toboolean(L, index+i);
			*content = tmp_bool ? 1 : 0;
			content += 1;
			break;
		}
	}
	return r;
}

static inline void
message_release(struct soluna_message *msg) {
	free(msg);
}

void
soluna_emit_char(uint32_t codepoint, uint32_t modifiers, bool repeat) {
	sapp_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = SAPP_EVENTTYPE_CHAR;
	ev.frame_count = sapp_frame_count();
	ev.char_code = codepoint;
	ev.modifiers = modifiers;
	ev.key_repeat = repeat;
	app_event(&ev);
}

static const char *
check_cstr(lua_State *L, int index) {
	if (lua_type(L, index) == LUA_TSTRING) {
		return lua_tostring(L, index);
	} else {
		luaL_checktype(L, index, LUA_TLIGHTUSERDATA);
		return (const char *)lua_touserdata(L, index);
	}
}

static int
lmessage_send(lua_State *L) {
	luaL_checktype(L, 1, LUA_TLIGHTUSERDATA);
	luaL_checktype(L, 2, LUA_TLIGHTUSERDATA);
	int (*send_message)(void *ud, void *p) = lua_touserdata(L, 1);
	void *send_message_ud = lua_touserdata(L, 2);
	const char * what = check_cstr(L, 3);
	const char * fmt = check_cstr(L, 4);
	struct soluna_message * msg = message_create(L, what, fmt, 5);
	int fail = send_message(send_message_ud, msg);
	if (fail) {
		message_release(msg);
	}
	lua_pushboolean(L, !fail);
	return 1;
}

static int
lmessage_unpack(lua_State *L) {
	luaL_checktype(L, 1, LUA_TLIGHTUSERDATA);
	struct soluna_message *m = (struct soluna_message *)lua_touserdata(L,1);
	lua_pushstring(L, m->type);
	int i;
	const char * content = m->content;
	for (i=0;m->fmt[i] && i<SOLUNA_MESSAGE_MAX;i++) {
		switch(m->fmt[i]) {
		case 'd':
			int tmp_int;
			memcpy(&tmp_int, content, sizeof(int));
			lua_pushinteger(L, tmp_int);
			content += sizeof(int);
			break;
		case 'i':
			int64_t tmp_int64;
			memcpy(&tmp_int64, content, sizeof(int64_t));
			lua_pushinteger(L, tmp_int64);
			content += sizeof(int64_t);
			break;
		case 'b':
			int tmp_bool = *content ? 1 : 0;
			lua_pushboolean(L, tmp_bool);
			content += 1;
			break;
		case 's':
			int tmp_size = strlen(content);
			lua_pushlstring(L, content, tmp_size);
			content += tmp_size+1;
			break;
		default:
			const char *fmt = m->fmt;
			message_release(m);
			return luaL_error(L, "Invalid message fmt %s", fmt);
		}
	}
	message_release(m);
	return 1 + i;
}

static void
request_app_quit(void) {
	if (CTX) {
		CTX->quitL = CTX->L;
		CTX->L = NULL;
	}
}

static int
lquit_signal(lua_State *L) {
	request_app_quit();
	return 0;
}

#if defined(__EMSCRIPTEN__)
EMSCRIPTEN_KEEPALIVE
void
soluna_runtime_quit(void) {
	request_app_quit();
}
#endif

static int
levent_unpack(lua_State *L) {
	luaL_checktype(L, 1, LUA_TLIGHTUSERDATA);
	struct event_message em;
	app_event_unpack(L, &em, lua_touserdata(L, 1));
	lua_pushlightuserdata(L, (void *)em.typestr);
	lua_pushlightuserdata(L, (void *)em.fmt);
	int i;
	int pindex = 0;
	for (i=0;em.fmt[i] && i < SOLUNA_MESSAGE_MAX;i++) {
		switch(em.fmt[i]) {
		case 'd':
		case 'i':
			lua_pushinteger(L, em.p[pindex]);
			++pindex;
			break;
		case 'b':
			lua_pushboolean(L, em.p[pindex]);
			++pindex;
			break;
		case 's':
			if (em.str == NULL)
				lua_pushstring(L, "");
			else
				lua_pushstring(L, em.str);
			break;
		default:
			return luaL_error(L, "Invalid event fmt %s", em.fmt);
		}
	}
	return 2 + i;
}

static int
lset_window_title(lua_State *L) {
	if (CTX == NULL || lua_type(L, 1) != LUA_TSTRING)
		return 0;
	const char * text = lua_tostring(L, 1);
#if defined(__ANDROID__)
	soluna_android_set_title(text);
#else
	sapp_set_window_title(text);
#endif
	return 0;
}

static const char *const MOUSE_CURSOR_NAMES[] = {
	"default",
	"arrow",
	"ibeam",
	"crosshair",
	"pointing_hand",
	"resize_ew",
	"resize_ns",
	"resize_nwse",
	"resize_nesw",
	"resize_all",
	"not_allowed",
	NULL,
};

static sapp_mouse_cursor
check_mouse_cursor(lua_State *L, int index) {
	if (lua_isnoneornil(L, index)) {
		return SAPP_MOUSECURSOR_DEFAULT;
	}
	return (sapp_mouse_cursor)luaL_checkoption(L, index, NULL, MOUSE_CURSOR_NAMES);
}

static int
lset_mouse_cursor(lua_State *L) {
	if (CTX == NULL)
		return 0;
	sapp_set_mouse_cursor(check_mouse_cursor(L, 1));
	return 0;
}

static int
lset_clipboard_text(lua_State *L) {
	const char *text = luaL_checkstring(L, 1);
#if defined(__EMSCRIPTEN_PTHREADS__)
	if (!emscripten_is_main_browser_thread()) {
		emscripten_async_run_in_main_runtime_thread(EM_FUNC_SIG_VI, sapp_set_clipboard_string, text);
		return 0;
	}
#endif
	sapp_set_clipboard_string(text);
	return 0;
}

struct icon_pixels {
	uint8_t *ptr;
};

static void
icon_free_pixels(struct icon_pixels *payloads, int count) {
	for (int i = 0; i < count; ++i) {
		free(payloads[i].ptr);
	}
}

static int
icon_get_int(lua_State *L, int index, const char *field, const char *fallback) {
	int abs_index = lua_absindex(L, index);
	int value = 0;
	int type = lua_getfield(L, abs_index, field);
	if (type == LUA_TNUMBER) {
		value = (int)lua_tointeger(L, -1);
		lua_pop(L, 1);
		return value;
	}
	lua_pop(L, 1);
	if (fallback) {
		type = lua_getfield(L, abs_index, fallback);
		if (type == LUA_TNUMBER) {
			value = (int)lua_tointeger(L, -1);
			lua_pop(L, 1);
			return value;
		}
		lua_pop(L, 1);
	}
	luaL_error(L, "icon missing %s", field);
	return 0;
}

static void
icon_copy_image(lua_State *L, int index, sapp_image_desc *dst, struct icon_pixels *payload) {
	int abs_index = lua_absindex(L, index);
	int width = icon_get_int(L, abs_index, "w", "width");
	int height = icon_get_int(L, abs_index, "h", "height");
	if (width <= 0 || height <= 0) {
		luaL_error(L, "icon size (%d * %d) must be positive", width, height);
	}

	size_t stride = 0;
	if (lua_getfield(L, abs_index, "stride") == LUA_TNUMBER) {
		stride = (size_t)lua_tointeger(L, -1);
	}
	lua_pop(L, 1);

	size_t explicit_size = 0;
	if (lua_getfield(L, abs_index, "size") == LUA_TNUMBER) {
		explicit_size = (size_t)lua_tointeger(L, -1);
	}
	lua_pop(L, 1);

	int type = lua_getfield(L, abs_index, "data");
	const uint8_t *src = NULL;
	size_t src_size = 0;
	if (type == LUA_TSTRING) {
		src = (const uint8_t *)lua_tolstring(L, -1, &src_size);
	} else if (type == LUA_TUSERDATA) {
		src = (const uint8_t *)lua_touserdata(L, -1);
		src_size = lua_rawlen(L, -1);
	} else if (type == LUA_TLIGHTUSERDATA) {
		src = (const uint8_t *)lua_touserdata(L, -1);
		src_size = explicit_size;
	} else {
		lua_pop(L, 1);
		luaL_error(L, "icon.data must be buffer");
	}
	lua_pop(L, 1);
	if (src == NULL) {
		luaL_error(L, "icon data missing");
	}

	size_t row_bytes = (size_t)width * 4;
	if (stride == 0) {
		stride = row_bytes;
	}
	if (stride < row_bytes) {
		luaL_error(L, "icon stride < width");
	}
	if (!(type == LUA_TLIGHTUSERDATA && explicit_size == 0)) {
		size_t required = stride * (size_t)height;
		if (src_size < required) {
			luaL_error(L, "icon buffer too small");
		}
	}

	size_t copy_size = row_bytes * (size_t)height;
	uint8_t *copy = (uint8_t *)malloc(copy_size);
	if (copy == NULL) {
		luaL_error(L, "icon alloc fail");
	}

	if (stride == row_bytes) {
		memcpy(copy, src, copy_size);
	} else {
		const uint8_t *s = src;
		uint8_t *d = copy;
		int y;
		for (y = 0; y < height; ++y) {
			memcpy(d, s, row_bytes);
			s += stride;
			d += row_bytes;
		}
	}

	dst->width = width;
	dst->height = height;
	dst->pixels.ptr = copy;
	dst->pixels.size = copy_size;
	payload->ptr = copy;
}

static float
get_field_float(lua_State *L, int index, const char *field) {
	lua_getfield(L, index, field);
	if (lua_getfield(L, index, field) != LUA_TNUMBER) {
      return luaL_error(L, "Invalid .%s type (%s is not a number)",
        field, lua_typename(L, lua_type(L, -1)));
	}
 	float value = (float)lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

static int
lset_icon(lua_State *L) {
	if (lua_isnoneornil(L, 1))
		return 0;

	luaL_checktype(L, 1, LUA_TTABLE);

	sapp_icon_desc desc;
	memset(&desc, 0, sizeof(desc));
	struct icon_pixels payloads[SAPP_MAX_ICONIMAGES];
	memset(payloads, 0, sizeof(payloads));
	int count = 0;
	int abs_index = lua_absindex(L, 1);

	if (lua_getfield(L, abs_index, "data") != LUA_TNIL) {
		lua_pop(L, 1);
		icon_copy_image(L, abs_index, &desc.images[count], &payloads[count]);
		++count;
	} else {
		lua_pop(L, 1);
		int len = (int)lua_rawlen(L, abs_index);
		for (int i = 1; i <= len; ++i) {
			if (count >= SAPP_MAX_ICONIMAGES) {
				icon_free_pixels(payloads, count);
				luaL_error(L, "too many icon images");
			}
			lua_rawgeti(L, abs_index, i);
			luaL_checktype(L, -1, LUA_TTABLE);
			icon_copy_image(L, -1, &desc.images[count], &payloads[count]);
			++count;
			lua_pop(L, 1);
		}
	}

	if (count > 0) {
#if defined(__ANDROID__)
		soluna_android_set_icon(&desc.images[0]);
#else
		sapp_set_icon(&desc);
#endif
	}

	icon_free_pixels(payloads, count);
	return 0;
}

static int
lset_ime_rect(lua_State *L) {
#if defined(__APPLE__) || defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__) || defined(__linux__) || defined(__EMSCRIPTEN__)
	if (lua_isnoneornil(L, 1)) {
		g_soluna_ime_rect.text_color = 0;
		g_soluna_ime_rect.valid = false;
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
		soluna_win32_apply_ime_rect();
#elif defined(__APPLE__)
		soluna_macos_hide_ime_label();
#elif defined(SOLUNA_DESKTOP_LINUX)
		soluna_linux_on_rect_cleared();
#elif defined(__EMSCRIPTEN__)
		soluna_wasm_hide();
#endif
		return 0;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	g_soluna_ime_rect.x = get_field_float(L, 1, "x");
	g_soluna_ime_rect.y = get_field_float(L, 1, "y");
	g_soluna_ime_rect.w = get_field_float(L, 1, "width");
	g_soluna_ime_rect.h = get_field_float(L, 1, "height");

	if (lua_getfield(L, 1, "text_color") == LUA_TNIL) {
		g_soluna_ime_rect.text_color = 0;
	} else {
		uint32_t color = (uint32_t)luaL_checkinteger(L, -1);
		if ((color & 0xff000000) == 0) {
			color |= 0xff000000;
		}
		g_soluna_ime_rect.text_color = color;
	}
	lua_pop(L, 1);
	g_soluna_ime_rect.valid = true;
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
	soluna_win32_apply_ime_rect();
#elif defined(__APPLE__)
	soluna_macos_apply_ime_rect();
#elif defined(SOLUNA_DESKTOP_LINUX)
	soluna_linux_update_spot();
#elif defined(__EMSCRIPTEN__)
	soluna_wasm_apply_rect();
#endif
#endif
	return 0;
}

static int
lset_ime_font(lua_State *L) {
	const char *name = NULL; (void)name;
	float size = 0.0f;
	int top = lua_gettop(L);
	if (top == 0) {
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
		soluna_win32_reset_ime_font();
#endif
#if defined(__APPLE__)
		soluna_macos_set_ime_font(NULL, 0.0f);
#endif
#if defined(__EMSCRIPTEN__)
		soluna_wasm_set_font(NULL, 0.0f);
#endif
		return 0;
	}
	if (top == 1) {
		size = (float)luaL_checknumber(L, 1);
	} else {
		if (!lua_isnoneornil(L, 1)) {
			if (lua_type(L, 1) != LUA_TSTRING) {
				return luaL_error(L, "set_ime_font expects string font name");
			}
			name = lua_tostring(L, 1);
		}
		size = (float)luaL_checknumber(L, 2);
	}
	if (size < 0.0f) {
		size = 0.0f;
	}
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
	soluna_win32_set_ime_font(name, size);
#endif
#if defined(__APPLE__)
	soluna_macos_set_ime_font(name, size);
#endif
#if defined(__EMSCRIPTEN__)
	soluna_wasm_set_font(name, size);
#endif
	return 0;
}

static int
lclose_window(lua_State *L) {
	sapp_quit();
	return 0;
}

static int
lmqueue(lua_State *L) {
	if (CTX == NULL || CTX->mqueue == NULL) {
		return luaL_error(L, "Not init mqueue");
	}
	lua_pushlightuserdata(L, CTX->mqueue);
	return 1;
}

static int
lversion(lua_State *L) {
	lua_pushinteger(L, SOLUNA_API_VERSION);
	lua_pushstring(L, SOLUNA_HASH_VERSION);
	return 2;
}

static void
desc_get_boolean(lua_State *L, bool *r, int index, const char * key) {
	if (lua_getfield(L, index, key) == LUA_TBOOLEAN) {
		*r = lua_toboolean(L, -1);
	} else {
		luaL_checktype(L, -1, LUA_TNIL);
	}
	lua_pop(L, 1);
}

static void
desc_get_int(lua_State *L, int *r, int index, const char * key) {
	if (lua_getfield(L, index, key) == LUA_TNUMBER) {
		*r = lua_tointeger(L, -1);
	} else {
		luaL_checktype(L, -1, LUA_TNIL);
	}
	lua_pop(L, 1);
}

static void
desc_get_string(lua_State *L, const char **r, int index, const char * key) {
	if (lua_getfield(L, index, key) == LUA_TSTRING) {
		*r = lua_tostring(L, -1);
	} else {
		luaL_checktype(L, -1, LUA_TNIL);
	}
	lua_pop(L, 1);
}

#if defined(_WIN32) && !defined(CREATE_WAITABLE_TIMER_HIGH_RESOLUTION)
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x2
#endif

static bool
wait_frame(double remaining) {
#if defined(__EMSCRIPTEN__) || defined(__APPLE__)
	// Pick the nearest display callback without blocking the event loop.
	return remaining <= 0.5 * sapp_frame_duration();
#elif defined(_WIN32)
	HANDLE timer = CTX->frame_timer;
	LARGE_INTEGER due;
	due.QuadPart = -(LONGLONG)(remaining * 10000000.0 + 1);
	if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
		WaitForSingleObject(timer, INFINITE);
	} else {
		Sleep((DWORD)(remaining * 1000.0 + 1));
	}
	return true;
#elif defined(__linux__)
	struct timespec delay;
	delay.tv_sec = (time_t)remaining;
	delay.tv_nsec = (long)((remaining - delay.tv_sec) * 1000000000.0);
	while (nanosleep(&delay, &delay) == -1 && errno == EINTR) {}
	return true;
#endif
}

static int
lset_frame_rate(lua_State *L) {
	struct app_context *ctx = CTX;
	if (ctx == NULL || ctx->L != L)
		return luaL_error(L, "Not in main thread");
	lua_Integer fps = luaL_checkinteger(L, 1);
	lua_Integer background = luaL_checkinteger(L, 2);
	if (fps < 1 || fps > 1000 || background < 1 || background > 1000)
		return luaL_error(L, "invalid frame rate");
#if defined(_WIN32)
	if (!ctx->fps) {
		ctx->frame_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
			TIMER_MODIFY_STATE | SYNCHRONIZE);
	}
#endif
	ctx->fps = (int)fps;
	ctx->background_fps = (int)background;
	return 0;
}

static bool
pace_frame(struct app_context *ctx) {
	if (!ctx->fps)
		return true;
	bool background = ctx->unfocused || ctx->iconified || ctx->suspended;
	int fps = background ? ctx->background_fps : ctx->fps;
	double now = stm_sec(stm_now());
	double period = 1.0 / fps;
	// Rebase on rate changes and missed frames. Otherwise include render and present time.
	if (ctx->active_fps != fps || now >= ctx->deadline + period) {
		ctx->active_fps = fps;
		ctx->deadline = now;
	}
	double remaining = ctx->deadline - now;
	if (remaining > 0 && !wait_frame(remaining))
		return false;
	ctx->deadline += period;
	return true;
}

static int
linit_desc(lua_State *L) {
	luaL_checktype(L, 1, LUA_TLIGHTUSERDATA);
	luaL_checktype(L, 2, LUA_TTABLE);
	sapp_desc *d = lua_touserdata(L, 1);
	desc_get_boolean(L, &d->high_dpi, 2, "high_dpi");
	desc_get_boolean(L, &d->fullscreen, 2, "fullscreen");
	desc_get_int(L, &d->width, 2, "width");
	desc_get_int(L, &d->height, 2, "height");
	desc_get_boolean(L, &d->enable_clipboard, 2, "enable_clipboard");
	desc_get_int(L, &d->clipboard_size, 2, "clipboard_size");
	desc_get_boolean(L, &d->enable_dragndrop, 2, "enable_dragndrop");
	desc_get_int(L, &d->max_dropped_files, 2, "max_dropped_files");
	desc_get_string(L, &d->window_title, 2, "window_title");
	bool enable_depth;
	desc_get_boolean(L, &enable_depth, 2, "depth");
	if (enable_depth) {
		d->depth_format = SAPP_PIXELFORMAT_DEPTH;
	}
	return 0;
}

int
luaopen_soluna_app(lua_State *L) {
	luaL_checkversion(L);
	luaL_Reg l[] = {
		{ "mqueue", lmqueue },
		{ "unpackmessage", lmessage_unpack },
		{ "sendmessage", lmessage_send },
		{ "unpackevent", levent_unpack },
		{ "set_frame_rate", lset_frame_rate },
		{ "set_window_title", lset_window_title },
		{ "set_mouse_cursor", lset_mouse_cursor },
		{ "set_clipboard_text", lset_clipboard_text },
		{ "set_icon", lset_icon },
		{ "set_ime_rect", lset_ime_rect },
		{ "set_ime_font", lset_ime_font },
		{ "quit", lquit_signal },
		{ "close_window", lclose_window },
		{ "platform", NULL },
		{ "version", lversion },
		{ "init_desc", linit_desc },
		{ NULL, NULL },
	};
	luaL_newlib(L, l);
	lua_pushliteral(L, PLATFORM);
	lua_setfield(L, -2, "platform");

	return 1;
}

static void
log_func(const char* tag, uint32_t log_level, uint32_t log_item, const char* message, uint32_t line_nr, const char* filename, void* user_data) {
	if (CTX == NULL || CTX->send_log == NULL) {
		fprintf(stderr, "%s (%d) : %s\n", filename, line_nr, message);
		return;
	}
	struct log_info *msg = (struct log_info *)malloc(sizeof(*msg));
	if (tag) {
		strncpy(msg->tag, tag, sizeof(msg->tag));
		msg->tag[sizeof(msg->tag)-1] = 0;
	} else {
		msg->tag[0] = 0;
	}
	msg->log_level = log_level;
	msg->log_item = log_item;
	msg->line_nr = line_nr;
	if (message) {
		strncpy(msg->message, message, sizeof(msg->message));
		msg->message[sizeof(msg->message)-1] = 0;
	} else {
		msg->message[0] = 0;
	}
	msg->filename = filename;
	CTX->send_log(CTX->send_log_ud, 0, msg, sizeof(*msg));
}

void soluna_openlibs(lua_State *L);

static const char *code = "local embed = require 'soluna.embedsource' ; local f = load(embed.runtime.main()) ; return f(...)";

static int
pmain(lua_State *L) {
	char** argv = (char **)lua_touserdata(L, 1);
	soluna_openlibs(L);
	int n = sargs_num_args();
	luaL_checkstack(L, n+1, NULL);
	int i;
	lua_newtable(L);
	int arg_table = lua_gettop(L);
#if defined(__ANDROID__)
	soluna_android_args(L);
#endif
	for (i=0;i<n;i++) {
		const char *k = sargs_key_at(i);
		const char *v = sargs_value_at(i);
		if (v[0] == 0) {
			lua_pushstring(L, argv[i+1]);
		} else {
			lua_pushstring(L, v);
			lua_setfield(L, arg_table, k);
		}
	}
	int arg_n = lua_gettop(L) - arg_table + 1;
	if (luaL_loadstring(L, code) != LUA_OK) {
		return lua_error(L);
	}
	lua_insert(L, -arg_n-1);
	lua_call(L, arg_n, 1);
	return 1;
}

static void *
get_ud(lua_State *L, const char *key) {
	if (lua_getfield(L, -1, key) != LUA_TLIGHTUSERDATA) {
		lua_pop(L, 1);
		return NULL;
	}
	void * ud = lua_touserdata(L, -1);
	lua_pop(L, 1);
	return ud;
}

static int
get_function(lua_State *L, const char *key, int index) {
	if (lua_getfield(L, -1, key) != LUA_TFUNCTION) {
		fprintf(stderr, "main.lua need return a %s function", key);
		return 1;
	}
	lua_insert(L, index);
	return 0;
}

static int
init_callback(lua_State *L, struct app_context * ctx) {
	if (!lua_istable(L, -1)) {
		fprintf(stderr, "main.lua need return a table, it's %s\n", lua_typename(L, lua_type(L, -1)));
		return 1;
	}
	ctx->send_log = get_ud(L, "send_log");
	ctx->send_log_ud = get_ud(L, "send_log_ud");
	ctx->mqueue = get_ud(L, "mqueue");
	if (get_function(L, "frame", FRAME_CALLBACK))
		return 1;
	if (get_function(L, "cleanup", CLEANUP_CALLBACK))
		return 1;
	if (get_function(L, "event", EVENT_CALLBACK))
		return 1;
	if (get_function(L, "appmsg", APPMSG_CALLBACK))
		return 1;
	lua_settop(L, CALLBACK_COUNT);
	return 0;
}

static int
msghandler(lua_State *L) {
	const char *msg = lua_tostring(L, 1);
	luaL_traceback(L, L, msg, 1);
	return 1;
}

static void
get_app_info(lua_State *L) {
	lua_newtable(L);
	const float dpi_scale = sapp_dpi_scale();
	const float safe_scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
	const int fb_width = sapp_width();
	const int fb_height = sapp_height();
	const int logical_width = (int)((float)fb_width / safe_scale + 0.5f);
	const int logical_height = (int)((float)fb_height / safe_scale + 0.5f);
	lua_pushinteger(L, logical_width);
	lua_setfield(L, -2, "width");
	lua_pushinteger(L, logical_height);
	lua_setfield(L, -2, "height");
}

static int
start_app(lua_State *L) {
	if (L == NULL) {
		fprintf(stderr, "Can't open lua state\n");
		return 1;
	}

	if (lua_islightuserdata(L, 1)) {
		fprintf(stderr, "Init fatal : %s\n", (const char *)lua_touserdata(L, 1));
		return 1;
	}

	if (lua_gettop(L) != 2) {
		fprintf(stderr, "Invalid lua stack (top = %d)\n", lua_gettop(L));
		return 1;
	}
	if (lua_getfield(L, -1, "start") != LUA_TFUNCTION) {
		fprintf(stderr, "No start function\n");
		return 1;
	}
	lua_replace(L, -2);
	get_app_info(L);
	if (lua_pcall(L, 1, 1, 1) != LUA_OK) {
		fprintf(stderr, "Start fatal : %s\n", lua_tostring(L, -1));
		return 1;
	} else {
		return init_callback(L, CTX);
	}
}

static void
app_init() {
	stm_setup();
#if defined(__APPLE__)
	soluna_macos_install_ime();
#endif
#if defined(SOLUNA_DESKTOP_LINUX)
	soluna_linux_ensure_im();
#endif
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
	// Sokol starts delivering focus events after init.
	HWND hwnd = (HWND)sapp_win32_get_hwnd();
	CTX->unfocused = GetForegroundWindow() != hwnd;
	CTX->iconified = IsIconic(hwnd);
	soluna_win32_install_wndproc();
#endif
	sg_setup(&(sg_desc) {
        .environment = sglue_environment(),
        .logger.func = log_func,			
	});
		
	lua_State *L = CTX->L;
	if (start_app(L)) {
		if (L) {
			lua_close(L);
		}
		CTX->L = NULL;
		CTX->quitL = NULL;
		sapp_quit();
	}
}

static lua_State *
get_L(struct app_context *ctx) {
	if (ctx == NULL)
		return NULL;
	lua_State *L = ctx->L;
	if (L == NULL) {
		if (ctx->quitL != NULL) {
			sapp_quit();
		}
	}
	return L;
}

static bool
invoke_callback(lua_State *L, int index, int nargs) {
	lua_pushvalue(L, index);
	if (nargs > 0) {
		lua_insert(L, -nargs-1);
	}
	if (lua_pcall(L, nargs, 0, 0) != LUA_OK) {
		fprintf(stderr, "Error in callback(%d) : %s\n", index, lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	return true;
}

static void
app_frame() {
	CTX->in_frame = 1;
	lua_State *L = get_L(CTX);
	if (L && invoke_callback(L, APPMSG_CALLBACK, 0) && CTX->L) {
		if (pace_frame(CTX)) {
			lua_pushinteger(L, sapp_frame_count() - CTX->skipped);
			invoke_callback(L, FRAME_CALLBACK, 1);
		} else {
			++CTX->skipped;
		}
	}
	CTX->in_frame = 0;
}

static void
app_cleanup() {
	if (CTX == NULL)
		return;
#if defined(_WIN32)
	if (CTX->frame_timer) {
		CloseHandle(CTX->frame_timer);
		CTX->frame_timer = NULL;
	}
#endif
	lua_State *L = CTX->quitL;
	if (L == NULL) {
		L = CTX->L;
		CTX->L = NULL;
	}
	if (L) {
		invoke_callback(L, CLEANUP_CALLBACK, 0);
		lua_close(L);
		CTX->quitL = NULL;
	}
#if defined(SOLUNA_DESKTOP_LINUX)
	soluna_linux_shutdown_ime();
#endif
#if defined(__EMSCRIPTEN__)
	soluna_wasm_hide();
#endif
	sg_shutdown();
}

static void
app_event(const sapp_event* ev) {
	switch (ev->type) {
	case SAPP_EVENTTYPE_FOCUSED:
	case SAPP_EVENTTYPE_UNFOCUSED:
		CTX->unfocused = ev->type == SAPP_EVENTTYPE_UNFOCUSED;
		break;
	case SAPP_EVENTTYPE_ICONIFIED:
	case SAPP_EVENTTYPE_RESTORED:
		CTX->iconified = ev->type == SAPP_EVENTTYPE_ICONIFIED;
		break;
	case SAPP_EVENTTYPE_SUSPENDED:
	case SAPP_EVENTTYPE_RESUMED:
		CTX->suspended = ev->type == SAPP_EVENTTYPE_SUSPENDED;
		break;
	default:
		break;
	}
#if defined(__APPLE__)
	if (soluna_macos_is_composition_active() &&
		(ev->type == SAPP_EVENTTYPE_KEY_DOWN ||
		 ev->type == SAPP_EVENTTYPE_KEY_UP)) {
		return;
	}
#endif
#if defined(__EMSCRIPTEN__)
	if (soluna_wasm_should_block_key_event(ev)) {
		return;
	}
#endif
#if defined(SOLUNA_DESKTOP_LINUX)
	if (soluna_linux_should_skip_event(ev)) {
		return;
	}
#endif
#if defined(__EMSCRIPTEN__)
	if (soluna_wasm_filter_char_event(ev)) {
		return;
	}
#endif
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
	if (ev->type == SAPP_EVENTTYPE_FOCUSED && g_soluna_ime_rect.valid) {
		soluna_win32_apply_ime_rect();
	}
#endif
#if defined(SOLUNA_DESKTOP_LINUX)
	soluna_linux_handle_event(ev);
#endif
#if defined(__EMSCRIPTEN__)
	soluna_wasm_handle_event(ev);
#endif
	lua_State *L = get_L(CTX);
	if (L && !CTX->in_frame) {
		lua_pushlightuserdata(L, (void *)ev);
		invoke_callback(L, EVENT_CALLBACK, 1);
	}
}

static int
init_settings(lua_State *L, sapp_desc *desc) {
	if (lua_gettop(L) != 2) {
		lua_pushlightuserdata(L, (void *)"Invalid lua stack");
		return 1;
	}
	if (lua_getfield(L, -1, "init") != LUA_TFUNCTION) {
		lua_pushlightuserdata(L, (void *)"No start function");
		return 1;
	}
	lua_pushlightuserdata(L, (void *)desc);
	if (lua_pcall(L, 1, 0, 1) != LUA_OK) {
		const char * err = lua_tostring(L, -1);
		lua_pushlightuserdata(L, (void *)err);
		return 1;
	} else {
		return 0;
	}
}

sapp_desc
sokol_main(int argc, char* argv[]) {
	// init sargs
	sargs_desc arg_desc;
	memset(&arg_desc, 0, sizeof(arg_desc));
	arg_desc.argc = argc;
	arg_desc.argv = argv;
	sargs_setup(&arg_desc);
	
	// default sapp_desc
	sapp_desc d;
	memset(&d, 0, sizeof(d));

	d.init_cb = app_init;
	d.frame_cb = app_frame;
	d.cleanup_cb = app_cleanup;
	d.event_cb = app_event;
	d.logger.func = log_func;
	d.win32.console_utf8 = 1;
	d.win32.console_attach = 1;
	d.enable_clipboard = true;
	// 2d pipeline doesn't need depth
	d.depth_format = SAPP_PIXELFORMAT_NONE;
	
	// init L
	static struct app_context app;
	lua_State *L = luaL_newstate();

	if (L) {
		lua_settop(L, 0);
		lua_pushcfunction(L, msghandler);
		lua_pushcfunction(L, pmain);
		lua_pushlightuserdata(L, (void *)argv);
		
		if (lua_pcall(L, 1, 1, 1) != LUA_OK) {
			const char * err = lua_tostring(L, -1);
			lua_pushlightuserdata(L, (void *)err);
			lua_replace(L, 1);
		}
		sargs_shutdown();
		
		if (init_settings(L, &d)) {
			lua_replace(L, 1);
		}
	}

	app.L = L;
	app.quitL = NULL;
	app.send_log = NULL;
	app.send_log_ud = NULL;
	app.mqueue = NULL;
	
	CTX = &app;

	return d;
}
