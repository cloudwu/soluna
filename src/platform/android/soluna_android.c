#include <android/log.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <lauxlib.h>
#include "sokol/sokol_app.h"
#include "soluna_android.h"
#include "ime_state.h"
#include "android.lua.h"

static void *
log_output(void *arg) {
	FILE *input = arg;
	char line[4096];
	while (fgets(line, sizeof(line), input)) {
		__android_log_write(ANDROID_LOG_INFO, "Soluna", line);
	}
	fclose(input);
	return NULL;
}

static void
redirect_logs(void) {
	int fds[2];
	if (pipe(fds) != 0) {
		return;
	}
	FILE *input = fdopen(fds[0], "r");
	pthread_t thread;
	if (input && pthread_create(&thread, NULL, log_output, input) == 0) {
		pthread_detach(thread);
		dup2(fds[1], STDOUT_FILENO);
		dup2(fds[1], STDERR_FILENO);
		setvbuf(stdout, NULL, _IOLBF, 0);
		setvbuf(stderr, NULL, _IOLBF, 0);
	} else if (input) {
		fclose(input);
	} else {
		close(fds[0]);
	}
	close(fds[1]);
}

const char *
soluna_android_datadir(void) {
	const ANativeActivity *activity = sapp_android_get_native_activity();
	return activity->internalDataPath;
}

static void
app_path(lua_State *L, JNIEnv *env, jobject info, jclass cls, const char *field, const char *suffix) {
	jfieldID id = (*env)->GetFieldID(env, cls, field, "Ljava/lang/String;");
	jstring value = id ? (*env)->GetObjectField(env, info, id) : NULL;
	const char *path = value ? (*env)->GetStringUTFChars(env, value, NULL) : NULL;
	if (path == NULL) {
		(*env)->ExceptionClear(env);
		luaL_error(L, "Cannot read ApplicationInfo.%s", field);
	}
	lua_pushfstring(L, "%s%s", path, suffix);
	(*env)->ReleaseStringUTFChars(env, value, path);
}

// sokol_main runs on the NativeActivity thread.
void
soluna_android_args(lua_State *L) {
	redirect_logs();
	const ANativeActivity *activity = sapp_android_get_native_activity();
	if (chdir(activity->internalDataPath) != 0) {
		luaL_error(L, "Cannot enter the app data directory");
	}
	JNIEnv *env = activity->env;
	jclass cls = (*env)->GetObjectClass(env, activity->clazz);
	jmethodID method = cls ? (*env)->GetMethodID(env, cls, "getApplicationInfo",
		"()Landroid/content/pm/ApplicationInfo;") : NULL;
	jobject info = method ? (*env)->CallObjectMethod(env, activity->clazz, method) : NULL;
	jclass info_class = info ? (*env)->GetObjectClass(env, info) : NULL;
	if (info_class == NULL) {
		(*env)->ExceptionClear(env);
		luaL_error(L, "Cannot read ApplicationInfo");
	}
	app_path(L, env, info, info_class, "sourceDir", "");
	lua_setfield(L, -2, "zipfile");
	app_path(L, env, info, info_class, "nativeLibraryDir", "/lib?.so");
	lua_setfield(L, -2, "cpath");
}

struct activity_call {
	JNIEnv *env;
	const ANativeActivity *activity;
	jmethodID method;
	bool attached;
};

static bool
end_call(struct activity_call *call) {
	JNIEnv *env = call->env;
	bool success = !(*env)->ExceptionCheck(env);
	if (!success) {
		(*env)->ExceptionDescribe(env);
		(*env)->ExceptionClear(env);
	}
	(*env)->PopLocalFrame(env, NULL);
	if (call->attached) {
		JavaVM *vm = call->activity->vm;
		(*vm)->DetachCurrentThread(vm);
	}
	return success;
}

static bool
begin_call(struct activity_call *call, const char *method, const char *signature) {
	call->activity = sapp_android_get_native_activity();
	if (!call->activity) {
		return false;
	}
	JavaVM *vm = call->activity->vm;
	jint status = (*vm)->GetEnv(vm, (void **)&call->env, JNI_VERSION_1_6);
	call->attached = status == JNI_EDETACHED;
	if (call->attached) {
		status = (*vm)->AttachCurrentThread(vm, &call->env, NULL);
	}
	if (status != JNI_OK) {
		return false;
	}
	JNIEnv *env = call->env;
	if ((*env)->PushLocalFrame(env, 4) != JNI_OK) {
		(*env)->ExceptionClear(env);
		if (call->attached) {
			(*vm)->DetachCurrentThread(vm);
		}
		return false;
	}
	jclass klass = (*env)->GetObjectClass(env, call->activity->clazz);
	call->method = klass ? (*env)->GetMethodID(env, klass, method, signature) : NULL;
	if (!call->method) {
		end_call(call);
		return false;
	}
	return true;
}

static jbyteArray
new_bytes(JNIEnv *env, const void *src, size_t size) {
	if (size > INT_MAX) {
		return NULL;
	}
	jbyteArray bytes = (*env)->NewByteArray(env, (jsize)size);
	if (bytes && size) {
		(*env)->SetByteArrayRegion(env, bytes, 0, (jsize)size, src);
	}
	return bytes;
}

static bool
call_text(const char *method, const char *text, size_t size) {
	struct activity_call call;
	if (!begin_call(&call, method, "([B)V")) {
		return false;
	}
	JNIEnv *env = call.env;
	jbyteArray bytes = new_bytes(env, text, size);
	if (bytes) {
		(*env)->CallVoidMethod(env, call.activity->clazz, call.method, bytes);
	}
	return end_call(&call) && bytes != NULL;
}

bool
soluna_android_open_url(const char *url) {
	return call_text("openUrl", url, strlen(url));
}

void
soluna_android_set_title(const char *title) {
	call_text("setTaskTitle", title, strlen(title));
}

void
soluna_android_set_icon(const sapp_image_desc *image) {
	struct activity_call call;
	if (begin_call(&call, "setTaskIcon", "([BII)V")) {
		JNIEnv *env = call.env;
		jbyteArray bytes = new_bytes(env, image->pixels.ptr, image->pixels.size);
		if (bytes) {
			(*env)->CallVoidMethod(env, call.activity->clazz, call.method, bytes, image->width, image->height);
		}
		end_call(&call);
	}
}

void
soluna_android_set_mouse_cursor(int cursor) {
	struct activity_call call;
	if (begin_call(&call, "setMouseCursor", "(I)V")) {
		(*call.env)->CallVoidMethod(call.env, call.activity->clazz, call.method, cursor);
		end_call(&call);
	}
}

bool
soluna_android_set_clipboard(const char *text, size_t size) {
	return call_text("setClipboardText", text, size);
}

void
soluna_android_set_ime_font(const char *name, float size) {
	struct activity_call call;
	if (begin_call(&call, "setImeFont", "([BF)V")) {
		JNIEnv *env = call.env;
		jbyteArray bytes = name ? new_bytes(env, name, strlen(name)) : NULL;
		if (!name || bytes) {
			(*env)->CallVoidMethod(env, call.activity->clazz, call.method, bytes, size);
		}
		end_call(&call);
	}
}

static void
request_paste(void) {
	struct activity_call call;
	if (begin_call(&call, "pasteClipboard", "()V")) {
		(*call.env)->CallVoidMethod(call.env, call.activity->clazz, call.method);
		end_call(&call);
	}
}

static bool
emit_key_characters(int device, int key, int meta, bool repeat) {
	struct activity_call call;
	if (!begin_call(&call, "keyCharacters", "(III)J"))
		return false;
	jlong codes = (*call.env)->CallLongMethod(call.env, call.activity->clazz, call.method, device, key, meta);
	if (!end_call(&call) || !codes)
		return false;
	uint32_t accent = (uint32_t)(codes >> 32);
	if (accent)
		soluna_emit_char(accent, 0, false);
	soluna_emit_char((uint32_t)codes, 0, repeat);
	return true;
}

struct input_item {
	char *text;
	int before, after;
	sapp_keycode key;
	bool clipboard;
};

#define INPUT_CAPACITY 256
#define MAX_TEXT_BYTES (256 * 1024)
#define MAX_DELETE_KEYS 256

// The UI thread queues edits. Only the start service consumes them.
static pthread_mutex_t input_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct input_item input_queue[INPUT_CAPACITY];
static lua_Integer input_read;
static unsigned input_count;
static bool input_running;
static int clipboard_size;
// Owned by the app thread. Repeats and releases follow the initial press.
static bool ime_key[AKEYCODE_MOVE_END + 1];
static struct {
	int buttons;
	float x, y;
	float scroll_x, scroll_y;
} mouse;

// Lua can set the caret every frame. Only post changes to the UI thread.
static struct soluna_ime_rect_state last_rect;

void
soluna_android_apply_ime_rect(void) {
	const struct soluna_ime_rect_state *r = &g_soluna_ime_rect;
	if (r->valid == last_rect.valid && (!r->valid ||
		(r->x == last_rect.x && r->y == last_rect.y && r->w == last_rect.w &&
		 r->h == last_rect.h && r->text_color == last_rect.text_color)))
		return;
	struct activity_call call;
	if (!begin_call(&call, "setImeRect", "(ZFFFFI)V"))
		return;
	(*call.env)->CallVoidMethod(call.env, call.activity->clazz, call.method,
		(jboolean)r->valid, r->x, r->y, r->w, r->h, (jint)r->text_color);
	if (end_call(&call))
		last_rect = *r;
}

static struct ime_state {
	bool visible;
	int height;
} ime;
// Composition only controls routing of editing keys between Android and Sokol.
static bool composing;

JNIEXPORT void JNICALL
Java_org_soluna_SolunaActivity_preeditChanged(JNIEnv *env, jclass klass, jboolean active) {
	pthread_mutex_lock(&input_mutex);
	if (input_running)
		composing = active;
	pthread_mutex_unlock(&input_mutex);
}

JNIEXPORT void JNICALL
Java_org_soluna_SolunaActivity_imeChanged(JNIEnv *env, jclass klass, jboolean visible, jint height) {
	pthread_mutex_lock(&input_mutex);
	if (input_running) {
		ime.visible = visible;
		ime.height = height;
	}
	pthread_mutex_unlock(&input_mutex);
}

static bool
queue_input(struct input_item item) {
	pthread_mutex_lock(&input_mutex);
	bool queued = input_running && input_count < INPUT_CAPACITY;
	if (queued) {
		input_queue[(input_read + input_count++) % INPUT_CAPACITY] = item;
		// Release editing keys atomically with a successful commit.
		if (item.text && !item.clipboard)
			composing = false;
	}
	pthread_mutex_unlock(&input_mutex);
	return queued;
}

// Pair the IME state with the last edit it describes. The host only needs
// the queue position to order edits relative to native events.
static int
lsnapshot(lua_State *L) {
	bool with_ime = lua_toboolean(L, 1);
	struct ime_state state;
	pthread_mutex_lock(&input_mutex);
	lua_Integer end = input_count ? input_read + input_count : 0;
	if (with_ime)
		state = ime;
	pthread_mutex_unlock(&input_mutex);
	if (end)
		lua_pushinteger(L, end);
	else
		lua_pushnil(L);
	if (!with_ime)
		return 1;
	lua_pushboolean(L, state.visible);
	lua_pushinteger(L, state.height);
	return 3;
}

static int
lstart_input(lua_State *L) {
	last_rect.valid = false;
	memset(ime_key, 0, sizeof(ime_key));
	memset(&mouse, 0, sizeof(mouse));
	sapp_desc desc = sapp_query_desc();
	pthread_mutex_lock(&input_mutex);
	clipboard_size = desc.enable_clipboard ? desc.clipboard_size : 0;
	input_running = true;
	pthread_mutex_unlock(&input_mutex);
	return 0;
}

static int
lstop_input(lua_State *L) {
	pthread_mutex_lock(&input_mutex);
	input_running = false;
	composing = false;
	memset(&ime, 0, sizeof(ime));
	clipboard_size = 0;
	for (unsigned i = 0; i < input_count; ++i)
		free(input_queue[(input_read + i) % INPUT_CAPACITY].text);
	input_count = 0;
	input_read = 0;
	pthread_mutex_unlock(&input_mutex);
	return 0;
}

static bool
queue_java_text(JNIEnv *env, jbyteArray text, size_t max_size, struct input_item item) {
	size_t size = (*env)->GetArrayLength(env, text);
	if (size > max_size) {
		return false;
	}
	char *bytes = malloc(size + 1);
	if (!bytes) {
		return false;
	}
	(*env)->GetByteArrayRegion(env, text, 0, (jsize)size, (jbyte *)bytes);
	bytes[size] = '\0';
	item.text = bytes;
	if (!(*env)->ExceptionCheck(env) && !memchr(bytes, '\0', size) && queue_input(item)) {
		return true;
	}
	free(bytes);
	return false;
}

JNIEXPORT jboolean JNICALL
Java_org_soluna_SolunaActivity_queueText(JNIEnv *env, jclass klass, jbyteArray text) {
	return queue_java_text(env, text, MAX_TEXT_BYTES, (struct input_item){ 0 });
}

JNIEXPORT jboolean JNICALL
Java_org_soluna_SolunaActivity_deleteText(JNIEnv *env, jclass klass, jint before, jint after, jboolean codepoints) {
	if (before == 0 && after == 0)
		return true;
	// Without the game text, two UTF-16 units could mean one emoji or two characters.
	if (!codepoints && (before > 1 || after > 1))
		return false;
	if (before < 0 || after < 0 || before > MAX_DELETE_KEYS - after)
		return false;
	return queue_input((struct input_item){ .before = before, .after = after });
}

JNIEXPORT jboolean JNICALL
Java_org_soluna_SolunaActivity_receiveClipboard(JNIEnv *env, jclass klass, jbyteArray text) {
	// A late UI callback must not query Sokol after shutdown.
	pthread_mutex_lock(&input_mutex);
	int size = clipboard_size;
	pthread_mutex_unlock(&input_mutex);
	return size > 0 && queue_java_text(env, text, size - 1, (struct input_item){ .clipboard = true });
}

static int
lpoll_input(lua_State *L) {
	lua_Integer end = luaL_checkinteger(L, 1);
	pthread_mutex_lock(&input_mutex);
	if (input_count == 0 || input_read >= end) {
		pthread_mutex_unlock(&input_mutex);
		return 0;
	}
	struct input_item item = input_queue[input_read++ % INPUT_CAPACITY];
	--input_count;
	pthread_mutex_unlock(&input_mutex);

	if (item.text) {
		lua_pushstring(L, item.clipboard ? "clipboard_pasted" : "commit");
		lua_pushstring(L, item.text);
		free(item.text);
		return 2;
	} else if (item.key) {
		lua_pushliteral(L, "key");
		lua_pushinteger(L, item.key);
		return 2;
	} else {
		lua_pushliteral(L, "delete");
		lua_pushinteger(L, item.before);
		lua_pushinteger(L, item.after);
		return 3;
	}
}

int
luaopen_soluna_android(lua_State *L) {
	luaL_Reg lib[] = {
		{ "start_input", lstart_input },
		{ "stop_input", lstop_input },
		{ "snapshot", lsnapshot },
		{ "poll_input", lpoll_input },
		{ NULL, NULL },
	};
	if (luaL_loadbuffer(L, (const char *)luasrc_android, sizeof(luasrc_android) - 1, "@src/lualib/android.lua") != LUA_OK)
		return lua_error(L);
	luaL_newlib(L, lib);
	lua_pushinteger(L, SAPP_KEYCODE_BACKSPACE);
	lua_setfield(L, -2, "BACKSPACE");
	lua_pushinteger(L, SAPP_KEYCODE_DELETE);
	lua_setfield(L, -2, "DELETE");
	lua_call(L, 1, 1);
	return 1;
}

static const sapp_keycode KEYCODES[] = {
	[AKEYCODE_SPACE] = SAPP_KEYCODE_SPACE,
	[AKEYCODE_APOSTROPHE] = SAPP_KEYCODE_APOSTROPHE,
	[AKEYCODE_COMMA] = SAPP_KEYCODE_COMMA,
	[AKEYCODE_MINUS] = SAPP_KEYCODE_MINUS,
	[AKEYCODE_PERIOD] = SAPP_KEYCODE_PERIOD,
	[AKEYCODE_SLASH] = SAPP_KEYCODE_SLASH,
	[AKEYCODE_SEMICOLON] = SAPP_KEYCODE_SEMICOLON,
	[AKEYCODE_EQUALS] = SAPP_KEYCODE_EQUAL,
	[AKEYCODE_LEFT_BRACKET] = SAPP_KEYCODE_LEFT_BRACKET,
	[AKEYCODE_BACKSLASH] = SAPP_KEYCODE_BACKSLASH,
	[AKEYCODE_RIGHT_BRACKET] = SAPP_KEYCODE_RIGHT_BRACKET,
	[AKEYCODE_GRAVE] = SAPP_KEYCODE_GRAVE_ACCENT,
	[AKEYCODE_ESCAPE] = SAPP_KEYCODE_ESCAPE,
	[AKEYCODE_ENTER] = SAPP_KEYCODE_ENTER,
	[AKEYCODE_TAB] = SAPP_KEYCODE_TAB,
	[AKEYCODE_DEL] = SAPP_KEYCODE_BACKSPACE,
	[AKEYCODE_INSERT] = SAPP_KEYCODE_INSERT,
	[AKEYCODE_FORWARD_DEL] = SAPP_KEYCODE_DELETE,
	[AKEYCODE_DPAD_RIGHT] = SAPP_KEYCODE_RIGHT,
	[AKEYCODE_DPAD_LEFT] = SAPP_KEYCODE_LEFT,
	[AKEYCODE_DPAD_DOWN] = SAPP_KEYCODE_DOWN,
	[AKEYCODE_DPAD_UP] = SAPP_KEYCODE_UP,
	[AKEYCODE_PAGE_UP] = SAPP_KEYCODE_PAGE_UP,
	[AKEYCODE_PAGE_DOWN] = SAPP_KEYCODE_PAGE_DOWN,
	[AKEYCODE_MOVE_HOME] = SAPP_KEYCODE_HOME,
	[AKEYCODE_MOVE_END] = SAPP_KEYCODE_END,
	[AKEYCODE_CAPS_LOCK] = SAPP_KEYCODE_CAPS_LOCK,
	[AKEYCODE_SCROLL_LOCK] = SAPP_KEYCODE_SCROLL_LOCK,
	[AKEYCODE_NUM_LOCK] = SAPP_KEYCODE_NUM_LOCK,
	[AKEYCODE_SYSRQ] = SAPP_KEYCODE_PRINT_SCREEN,
	[AKEYCODE_BREAK] = SAPP_KEYCODE_PAUSE,
	[AKEYCODE_NUMPAD_DOT] = SAPP_KEYCODE_KP_DECIMAL,
	[AKEYCODE_NUMPAD_DIVIDE] = SAPP_KEYCODE_KP_DIVIDE,
	[AKEYCODE_NUMPAD_MULTIPLY] = SAPP_KEYCODE_KP_MULTIPLY,
	[AKEYCODE_NUMPAD_SUBTRACT] = SAPP_KEYCODE_KP_SUBTRACT,
	[AKEYCODE_NUMPAD_ADD] = SAPP_KEYCODE_KP_ADD,
	[AKEYCODE_NUMPAD_ENTER] = SAPP_KEYCODE_KP_ENTER,
	[AKEYCODE_NUMPAD_EQUALS] = SAPP_KEYCODE_KP_EQUAL,
	[AKEYCODE_SHIFT_LEFT] = SAPP_KEYCODE_LEFT_SHIFT,
	[AKEYCODE_CTRL_LEFT] = SAPP_KEYCODE_LEFT_CONTROL,
	[AKEYCODE_ALT_LEFT] = SAPP_KEYCODE_LEFT_ALT,
	[AKEYCODE_META_LEFT] = SAPP_KEYCODE_LEFT_SUPER,
	[AKEYCODE_SHIFT_RIGHT] = SAPP_KEYCODE_RIGHT_SHIFT,
	[AKEYCODE_CTRL_RIGHT] = SAPP_KEYCODE_RIGHT_CONTROL,
	[AKEYCODE_ALT_RIGHT] = SAPP_KEYCODE_RIGHT_ALT,
	[AKEYCODE_META_RIGHT] = SAPP_KEYCODE_RIGHT_SUPER,
	[AKEYCODE_MENU] = SAPP_KEYCODE_MENU,
};

static sapp_keycode
map_key(int key) {
	if (key >= AKEYCODE_A && key <= AKEYCODE_Z) return SAPP_KEYCODE_A + key - AKEYCODE_A;
	if (key >= AKEYCODE_0 && key <= AKEYCODE_9) return SAPP_KEYCODE_0 + key - AKEYCODE_0;
	if (key >= AKEYCODE_F1 && key <= AKEYCODE_F12) return SAPP_KEYCODE_F1 + key - AKEYCODE_F1;
	if (key >= AKEYCODE_NUMPAD_0 && key <= AKEYCODE_NUMPAD_9) return SAPP_KEYCODE_KP_0 + key - AKEYCODE_NUMPAD_0;
	return (unsigned)key < sizeof(KEYCODES) / sizeof(KEYCODES[0]) ? KEYCODES[key] : SAPP_KEYCODE_INVALID;
}

JNIEXPORT jboolean JNICALL
Java_org_soluna_SolunaActivity_queueKey(JNIEnv *env, jclass klass, jint key) {
	return queue_input((struct input_item){ .key = map_key(key) });
}

static bool
key_input(const AInputEvent *native, void (*emit)(const sapp_event *)) {
	int key = AKeyEvent_getKeyCode(native);
	int action = AKeyEvent_getAction(native);
	if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) {
		return false;
	}
	bool down = action == AKEY_EVENT_ACTION_DOWN;
	bool repeat = AKeyEvent_getRepeatCount(native) > 0;
	// Leave editing keys to Android while the IME owns the composing text.
	if ((key >= AKEYCODE_DPAD_UP && key <= AKEYCODE_DPAD_RIGHT) ||
		key == AKEYCODE_MOVE_HOME || key == AKEYCODE_MOVE_END ||
		key == AKEYCODE_DEL || key == AKEYCODE_FORWARD_DEL) {
		if (down && !repeat) {
			pthread_mutex_lock(&input_mutex);
			ime_key[key] = composing;
			pthread_mutex_unlock(&input_mutex);
		}
		if (ime_key[key]) {
			if (!down)
				ime_key[key] = false;
			return false;
		}
	}
	int meta = AKeyEvent_getMetaState(native);
	sapp_event event = {
		.type = down ? SAPP_EVENTTYPE_KEY_DOWN : SAPP_EVENTTYPE_KEY_UP,
		.key_code = map_key(key), .key_repeat = repeat,
	};
	if (event.key_code) {
		emit(&event);
	}
	if (down && ((key == AKEYCODE_V && (meta & AMETA_CTRL_ON)) || key == AKEYCODE_PASTE)) {
		if (!repeat && clipboard_size > 0) {
			request_paste();
		}
		return true;
	}
	// Leave Android Back, volume, and similar system keys to the activity.
	if (down && key != AKEYCODE_BACK && !(meta & (AMETA_CTRL_ON | AMETA_META_ON)) &&
		emit_key_characters(AInputEvent_getDeviceId(native), key, meta, repeat))
		return true;
	return event.key_code != SAPP_KEYCODE_INVALID;
}

static bool
mouse_input(const AInputEvent *native, void (*emit)(const sapp_event *)) {
	static const int buttons[] = {
		[SAPP_MOUSEBUTTON_LEFT] = AMOTION_EVENT_BUTTON_PRIMARY,
		[SAPP_MOUSEBUTTON_RIGHT] = AMOTION_EVENT_BUTTON_SECONDARY,
		[SAPP_MOUSEBUTTON_MIDDLE] = AMOTION_EVENT_BUTTON_TERTIARY,
	};
	ANativeWindow *window = (ANativeWindow *)sapp_android_get_native_window();
	int width = window ? ANativeWindow_getWidth(window) : 0;
	int height = window ? ANativeWindow_getHeight(window) : 0;
	if (width <= 0 || height <= 0)
		return false;
	int action = AMotionEvent_getAction(native) & AMOTION_EVENT_ACTION_MASK;
	int pressed = action == AMOTION_EVENT_ACTION_CANCEL ? 0 : AMotionEvent_getButtonState(native);
	// Some devices report a drag through the action alone.
	if (pressed == 0) {
		if (action == AMOTION_EVENT_ACTION_DOWN)
			pressed = AMOTION_EVENT_BUTTON_PRIMARY;
		else if (action == AMOTION_EVENT_ACTION_MOVE)
			pressed = mouse.buttons;
	}
	// Match the framebuffer coordinates of sokol touch events.
	sapp_event event = {0};
	event.mouse_x = AMotionEvent_getX(native, 0) / width * sapp_width();
	event.mouse_y = AMotionEvent_getY(native, 0) / height * sapp_height();
	if (action == AMOTION_EVENT_ACTION_HOVER_ENTER) {
		event.type = SAPP_EVENTTYPE_MOUSE_ENTER;
		emit(&event);
	}
	if (event.mouse_x != mouse.x || event.mouse_y != mouse.y) {
		event.type = SAPP_EVENTTYPE_MOUSE_MOVE;
		emit(&event);
		mouse.x = event.mouse_x;
		mouse.y = event.mouse_y;
	}
	for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
		if ((pressed ^ mouse.buttons) & buttons[i]) {
			event.type = pressed & buttons[i] ? SAPP_EVENTTYPE_MOUSE_DOWN : SAPP_EVENTTYPE_MOUSE_UP;
			event.mouse_button = (sapp_mousebutton)i;
			emit(&event);
		}
	}
	mouse.buttons = pressed;
	if (action == AMOTION_EVENT_ACTION_SCROLL) {
		// Lua's mouse_scroll callback takes whole steps. Keep fractional trackpad deltas.
		mouse.scroll_x += AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_HSCROLL, 0);
		mouse.scroll_y += AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_VSCROLL, 0);
		event.scroll_x = (int)mouse.scroll_x;
		event.scroll_y = (int)mouse.scroll_y;
		if (event.scroll_x || event.scroll_y) {
			mouse.scroll_x -= event.scroll_x;
			mouse.scroll_y -= event.scroll_y;
			event.type = SAPP_EVENTTYPE_MOUSE_SCROLL;
			emit(&event);
		}
	} else if (action == AMOTION_EVENT_ACTION_HOVER_EXIT) {
		event.type = SAPP_EVENTTYPE_MOUSE_LEAVE;
		emit(&event);
	}
	return true;
}

bool
soluna_android_input(const void *event, void (*emit)(const sapp_event *)) {
	int type = AInputEvent_getType(event);
	if (type == AINPUT_EVENT_TYPE_KEY) {
		return key_input(event, emit);
	}
	if (type == AINPUT_EVENT_TYPE_MOTION &&
		(AInputEvent_getSource(event) & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE) {
		return mouse_input(event, emit);
	}
	return false;
}
