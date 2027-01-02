#include <assert.h>
#include <lualib.h>
#include "platform/android/soluna_android.c"
#include "appevent.h"

// Supply the NDK events and window state that normally come from the device.
struct AInputEvent {
	int type, action, key, repeat;
	int buttons;
	float x, y, scroll_x, scroll_y;
};

int32_t AInputEvent_getType(const AInputEvent *e) { return e->type; }
int32_t AInputEvent_getSource(const AInputEvent *e) {
	return e->type == AINPUT_EVENT_TYPE_MOTION ? AINPUT_SOURCE_MOUSE : AINPUT_SOURCE_KEYBOARD;
}
int32_t AInputEvent_getDeviceId(const AInputEvent *e) { return 1; }
int32_t AKeyEvent_getAction(const AInputEvent *e) { return e->action; }
int32_t AKeyEvent_getKeyCode(const AInputEvent *e) { return e->key; }
int32_t AKeyEvent_getMetaState(const AInputEvent *e) { return 0; }
int32_t AKeyEvent_getRepeatCount(const AInputEvent *e) { return e->repeat; }
int32_t AMotionEvent_getAction(const AInputEvent *e) { return e->action; }
int32_t AMotionEvent_getButtonState(const AInputEvent *e) { return e->buttons; }
float AMotionEvent_getX(const AInputEvent *e, size_t i) { return e->x; }
float AMotionEvent_getY(const AInputEvent *e, size_t i) { return e->y; }
float AMotionEvent_getAxisValue(const AInputEvent *e, int32_t axis, size_t i) {
	return axis == AMOTION_EVENT_AXIS_HSCROLL ? e->scroll_x : e->scroll_y;
}
const void *sapp_android_get_native_activity(void) { return NULL; }
const void *sapp_android_get_native_window(void) { static int window; return &window; }
int32_t ANativeWindow_getWidth(ANativeWindow *window) { return 1440; }
int32_t ANativeWindow_getHeight(ANativeWindow *window) { return 3200; }
int sapp_width(void) { return 720; }
int sapp_height(void) { return 1600; }
float sapp_dpi_scale(void) { return 2; }
static bool running = true;
sapp_desc sapp_query_desc(void) {
	assert(running);
	return (sapp_desc){ .enable_clipboard = true, .clipboard_size = 4096 };
}
static lua_State *L;

static struct event_message motion[4];
static int motions;

static void
on_mouse(const sapp_event *ev) {
	assert(motions < 4);
	mouse_message(&motion[motions++], ev);
}

static void
check_mouse(void) {
	// A click at a new position must deliver logical coordinates before the button.
	AInputEvent e = { .type = AINPUT_EVENT_TYPE_MOTION, .action = AMOTION_EVENT_ACTION_DOWN,
		.x = 720, .y = 800, .buttons = AMOTION_EVENT_BUTTON_SECONDARY };
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 2 && motion[0].typestr == SOLUNA_EVENT_MOUSE_MOVE);
	assert(motion[0].p[0] == 180 && motion[0].p[1] == 200);
	assert(motion[1].typestr == SOLUNA_EVENT_MOUSE_BUTTON);
	assert(motion[1].p[0] == SAPP_MOUSEBUTTON_RIGHT && motion[1].p[1] == 1);
	e.action = AMOTION_EVENT_ACTION_CANCEL;
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 3 && motion[2].p[0] == SAPP_MOUSEBUTTON_RIGHT && motion[2].p[1] == 0);

	e.action = AMOTION_EVENT_ACTION_SCROLL;
	e.buttons = 0;
	e.scroll_x = 0.25f;
	e.scroll_y = -0.25f;
	for (int i = 0; i < 5; ++i)
		assert(soluna_android_input(&e, on_mouse));
	assert(motions == 4 && motion[3].typestr == SOLUNA_EVENT_MOUSE_SCROLL);
	assert(motion[3].p[0] == -1 && motion[3].p[1] == 1);
	lstop_input(L);
	lstart_input(L);
	motions = 0;
	e.scroll_x = 0.75f;
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 1 && motion[0].typestr == SOLUNA_EVENT_MOUSE_MOVE);

	// A mouse without button state still holds the primary button until Up.
	motions = 0;
	e.action = AMOTION_EVENT_ACTION_DOWN;
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 1 && motion[0].p[0] == SAPP_MOUSEBUTTON_LEFT && motion[0].p[1] == 1);
	e.action = AMOTION_EVENT_ACTION_MOVE;
	e.x += 20;
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 2 && motion[1].typestr == SOLUNA_EVENT_MOUSE_MOVE);
	e.action = AMOTION_EVENT_ACTION_UP;
	assert(soluna_android_input(&e, on_mouse));
	assert(motions == 3 && motion[2].p[0] == SAPP_MOUSEBUTTON_LEFT && motion[2].p[1] == 0);
}

// Record key releases as negative codes so we can check the order across callbacks.
static int events[2 * INPUT_CAPACITY];
static int count;
static int ime_events;
static struct ime_state status;
static bool pointer_received;

static void
commit(const char *text) {
	assert(queue_input((struct input_item){ .text = strdup(text) }));
}

void
soluna_emit_char(uint32_t codepoint, uint32_t modifiers, bool repeat) {
	assert(modifiers == 0 && !repeat);
	assert(count < 2 * INPUT_CAPACITY);
	events[count++] = codepoint;
}

static int
on_ime(lua_State *L) {
	assert(lua_gettop(L) == 2 && lua_isboolean(L, 1) && lua_isinteger(L, 2));
	status.visible = lua_toboolean(L, 1);
	status.height = lua_tointeger(L, 2);
	++ime_events;
	return 0;
}

static int
on_pointer(lua_State *L) {
	pointer_received = true;
	return 0;
}

static int
on_char(lua_State *L) {
	assert(lua_gettop(L) == 2);
	soluna_emit_char(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2), false);
	// Simulate a new UI edit arriving while a batch is being dispatched.
	if (lua_tointeger(L, 1) == 'x')
		commit("y");
	return 0;
}

static int
on_key(lua_State *L) {
	assert(count < 2 * INPUT_CAPACITY);
	int key = luaL_checkinteger(L, 1);
	events[count++] = luaL_checkinteger(L, 2) ? key : -key;
	return 0;
}

static int
on_paste(lua_State *L) {
	assert(count < 2 * INPUT_CAPACITY && strcmp(luaL_checkstring(L, 1), "ABC") == 0);
	events[count++] = 0;
	return 0;
}

static void
on_event(const sapp_event *ev) {
	assert(ev->type == SAPP_EVENTTYPE_KEY_DOWN || ev->type == SAPP_EVENTTYPE_KEY_UP);
	lua_getglobal(L, "native_key");
	lua_pushinteger(L, ev->key_code);
	lua_pushinteger(L, ev->type == SAPP_EVENTTYPE_KEY_DOWN);
	lua_call(L, 2, 0);
}

static void
frame(void) {
	lua_getglobal(L, "frame");
	lua_pushinteger(L, 42);
	lua_call(L, 1, 0);
}

static void
check_cancel(const char *event) {
	int before = ime_events;
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	frame();
	assert(composing && ime_events == before);
	// Cancelling without a commit queues no text. The very next tap must work.
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, false);
	pointer_received = false;
	lua_getglobal(L, event);
	lua_call(L, 0, 0);
	assert(!composing && pointer_received && ime_events == before);
	frame();
	assert(ime_events == before);
}

static void
check_ime(bool visible, int height) {
	assert(status.visible == visible && status.height == height);
}

int
main(void) {
	L = luaL_newstate();
	luaL_openlibs(L);
	luaL_requiref(L, "soluna.android", luaopen_soluna_android, 0);
	lua_pop(L, 1);
	luaL_Reg cb[] = {
		{ "ime", on_ime }, { "char", on_char }, { "key", on_key },
		{ "touch_begin", on_pointer }, { "mouse_button", on_pointer },
		{ "clipboard_pasted", on_paste }, { NULL, NULL },
	};
	luaL_newlib(L, cb);
	lua_setglobal(L, "callback");
	if (luaL_dofile(L, "test/android/input.lua") != LUA_OK)
		lua_error(L);
	check_mouse();
	// A commit and the IME's Home command must precede the next hardware key.
	commit("a中😀");
	assert(Java_org_soluna_SolunaActivity_queueKey(NULL, NULL, AKEYCODE_MOVE_HOME));
	AInputEvent backspace = { AINPUT_EVENT_TYPE_KEY, AKEY_EVENT_ACTION_DOWN, AKEYCODE_DEL };
	assert(soluna_android_input(&backspace, on_event));
	assert(count == 6 && events[0] == 'a' && events[1] == 0x4e2d && events[2] == 0x1f600);
	assert(events[3] == SAPP_KEYCODE_HOME && events[4] == -SAPP_KEYCODE_HOME);
	assert(events[5] == SAPP_KEYCODE_BACKSPACE);
	count = 0;

	// A long commit produces characters only, independent of the delete limit.
	char word[301];
	memset(word, 'a', sizeof(word) - 1);
	word[sizeof(word) - 1] = '\0';
	commit(word);
	frame();
	assert(count == 300);
	for (int i = 0; i < count; ++i)
		assert(events[i] == 'a');
	count = 0;

	// Only the text queued before this key may overtake it.
	commit("x");
	assert(soluna_android_input(&backspace, on_event));
	assert(count == 2 && events[0] == 'x' && events[1] == SAPP_KEYCODE_BACKSPACE);
	frame();
	assert(count == 3 && events[2] == 'y');
	count = 0;

	// Editing keys sent to the view share the queue with commits and produce one press each.
	int editing_keys[] = { AKEYCODE_DEL, AKEYCODE_FORWARD_DEL, AKEYCODE_DPAD_LEFT,
		AKEYCODE_DPAD_RIGHT, AKEYCODE_DPAD_UP, AKEYCODE_DPAD_DOWN,
		AKEYCODE_MOVE_HOME, AKEYCODE_MOVE_END };
	int expected[] = { SAPP_KEYCODE_BACKSPACE, SAPP_KEYCODE_DELETE, SAPP_KEYCODE_LEFT,
		SAPP_KEYCODE_RIGHT, SAPP_KEYCODE_UP, SAPP_KEYCODE_DOWN,
		SAPP_KEYCODE_HOME, SAPP_KEYCODE_END };
	int nkeys = sizeof(editing_keys) / sizeof(editing_keys[0]);
	commit("中");
	for (int i = 0; i < nkeys; ++i)
		assert(Java_org_soluna_SolunaActivity_queueKey(NULL, NULL, editing_keys[i]));
	frame();
	assert(count == 1 + 2 * nkeys && events[0] == 0x4e2d);
	for (int i = 0; i < nkeys; ++i)
		assert(events[1 + 2*i] == expected[i] && events[2 + 2*i] == -expected[i]);
	count = 0;

	assert(Java_org_soluna_SolunaActivity_queueKey(NULL, NULL, AKEYCODE_DPAD_RIGHT));
	commit("!");
	frame();
	assert(count == 3 && events[0] == SAPP_KEYCODE_RIGHT && events[2] == '!');
	count = 0;

	// A paste and a following key can also arrive between frames.
	assert(queue_input((struct input_item){ .text = strdup("ABC"), .clipboard = true }));
	assert(soluna_android_input(&backspace, on_event));
	assert(count == 2 && events[0] == 0 && events[1] == SAPP_KEYCODE_BACKSPACE);
	count = 0;

	check_ime(false, 0);
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, true, 140);
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, true, 250);
	frame();
	check_ime(true, 250);
	assert(ime_events == 1);
	frame();
	assert(ime_events == 1);
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, true, 0);
	frame();
	check_ime(true, 0); // Floating keyboard
	check_cancel("tap");
	check_cancel("click");

	// Empty deletes must not consume queue slots.
	assert(Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 0, 0, false));
	assert(Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 0, 0, true));
	assert(input_count == 0);

	// Without the game text, a multi-unit UTF-16 delete is ambiguous.
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	assert(!Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, -1, 0, false));
	assert(!Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 0, -1, true));
	assert(!Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 1, INT_MAX, true));
	assert(!Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 2, 0, false));
	assert(!Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 0, 2, false));
	assert(Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 1, 0, false));
	assert(Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 1, 2, true));
	frame();
	assert(count == 8 && composing);
	for (int i = 0; i < count; i += 2) {
		int key = i < 4 ? SAPP_KEYCODE_BACKSPACE : SAPP_KEYCODE_DELETE;
		assert(events[i] == key && events[i + 1] == -key);
	}
	count = 0;

	// Repeats and releases follow the original press even if composition ends.
	for (int i = 0; i < nkeys; ++i) {
		AInputEvent key = { AINPUT_EVENT_TYPE_KEY, AKEY_EVENT_ACTION_DOWN, editing_keys[i] };
		assert(!soluna_android_input(&key, on_event));
		Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, false);
		key.repeat = 1;
		assert(!soluna_android_input(&key, on_event));
		key.repeat = 0;
		key.action = AKEY_EVENT_ACTION_UP;
		assert(!soluna_android_input(&key, on_event));
		Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	}
	assert(count == 0);
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, false);
	assert(soluna_android_input(&backspace, on_event));
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	backspace.action = AKEY_EVENT_ACTION_UP;
	assert(soluna_android_input(&backspace, on_event));
	assert(count == 2 && events[0] == SAPP_KEYCODE_BACKSPACE && events[1] == -SAPP_KEYCODE_BACKSPACE);
	count = 0;

	// Committing and starting another composition before the next frame
	// must not produce a keyboard visibility or inset notification.
	int before = ime_events;
	commit("中😀");
	assert(!composing);
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	frame();
	assert(count == 2 && events[0] == 0x4e2d && events[1] == 0x1f600);
	count = 0;
	assert(composing && ime_events == before);

	commit("中");
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, false, 0);
	check_ime(true, 0);
	frame();
	assert(count == 1 && events[0] == 0x4e2d && !composing);
	count = 0;
	check_ime(false, 0);

	// Apps without an ime callback still receive committed characters.
	before = ime_events;
	commit("a");
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, true, 100);
	lua_getglobal(L, "frame_no_ime");
	lua_pushinteger(L, 42);
	lua_call(L, 1, 0);
	assert(count == 1 && events[0] == 'a' && ime_events == before);
	count = 0;

	// Reject a commit without ending composition when the queue is full.
	for (int i = 0; i < INPUT_CAPACITY; ++i)
		assert(Java_org_soluna_SolunaActivity_deleteText(NULL, NULL, 1, 0, true));
	Java_org_soluna_SolunaActivity_preeditChanged(NULL, NULL, true);
	assert(!queue_input((struct input_item){ .text = "😀" }));
	backspace.action = AKEY_EVENT_ACTION_DOWN;
	assert(!soluna_android_input(&backspace, on_event));
	frame();
	assert(count == INPUT_CAPACITY * 2 && composing);

	lua_getglobal(L, "cleanup");
	lua_call(L, 0, 0);
	Java_org_soluna_SolunaActivity_imeChanged(NULL, NULL, true, 300);
	frame();
	check_ime(false, 0);
	running = false;
	assert(!Java_org_soluna_SolunaActivity_receiveClipboard(NULL, NULL, NULL));
	lua_close(L);
	return 0;
}
