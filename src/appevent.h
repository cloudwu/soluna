#ifndef soluna_app_event_h
#define soluna_app_event_h

#define SOLUNA_MESSAGE_MAX 4

static const char SOLUNA_EVENT_MOUSE_MOVE[] = "mouse_move";
static const char SOLUNA_EVENT_MOUSE_BUTTON[] = "mouse_button";
static const char SOLUNA_EVENT_MOUSE_SCROLL[] = "mouse_scroll";
static const char SOLUNA_EVENT_MOUSE[] = "mouse";
static const char SOLUNA_EVENT_TOUCH_BEGIN[] = "touch_begin";
static const char SOLUNA_EVENT_TOUCH_MOVED[] = "touch_moved";
static const char SOLUNA_EVENT_TOUCH_END[] = "touch_end";
static const char SOLUNA_EVENT_TOUCH_CANCELLED[] = "touch_cancelled";
static const char SOLUNA_EVENT_TOUCH[] = "touch";
static const char SOLUNA_EVENT_WINDOW_RESIZE[] = "window_resize";
static const char SOLUNA_EVENT_WINDOW_FOCUS[] = "window_focus";
static const char SOLUNA_EVENT_WINDOW[] = "window";
static const char SOLUNA_EVENT_CHAR[] = "char";
static const char SOLUNA_EVENT_KEY[] = "key";
static const char SOLUNA_EVENT_CLIPBOARD_PASTED[] = "clipboard_pasted";
static const char SOLUNA_EVENT_FILES_DROPPED[] = "files_dropped";
static const char SOLUNA_EVENT_MESSAGE[] = "message";

struct event_message {
	const char *typestr;
	const char *fmt;
	const char *str;
	int p[3];
};

static inline void
get_xy(struct event_message *em, float x, float y) {
	float dpi_scale = sapp_dpi_scale();
	float inv;
	if (dpi_scale <= 0.0f) {
		dpi_scale = 1.0f;
		inv = 1.0f;
	} else {
		inv = 1.0f / dpi_scale;
	}
	float logical_x = x * inv;
	float logical_y = y * inv;
	if (logical_x >= 0.0f)
		em->p[0] = (int)(logical_x + 0.5f);
	else
		em->p[0] = (int)(logical_x - 0.5f);
	if (logical_y >= 0.0f)
		em->p[1] = (int)(logical_y + 0.5f);
	else
		em->p[1] = (int)(logical_y - 0.5f);
}

static inline void
mouse_message(struct event_message *em, const sapp_event* ev) {
	switch (ev->type) {
	case SAPP_EVENTTYPE_MOUSE_MOVE:
		em->typestr = SOLUNA_EVENT_MOUSE_MOVE;
		em->fmt = "dd";
		get_xy(em, ev->mouse_x, ev->mouse_y);
		break;
	case SAPP_EVENTTYPE_MOUSE_DOWN:
	case SAPP_EVENTTYPE_MOUSE_UP:
		em->typestr = SOLUNA_EVENT_MOUSE_BUTTON;
		em->fmt = "dd";
		em->p[0] = ev->mouse_button;
		em->p[1] = ev->type == SAPP_EVENTTYPE_MOUSE_DOWN;
		break;
	case SAPP_EVENTTYPE_MOUSE_SCROLL:
		em->typestr = SOLUNA_EVENT_MOUSE_SCROLL;
		em->fmt = "dd";
		em->p[0] = ev->scroll_y;
		em->p[1] = ev->scroll_x;
		break;
	default:
		em->typestr = SOLUNA_EVENT_MOUSE;
		em->fmt = "d";
		em->p[0] = ev->type;
		break;
	}
}

static inline void
touch_message(struct event_message *em, const sapp_event* ev) {
	// todo : support multi touch points
	// get 1st touch point now
    const sapp_touchpoint *t = &ev->touches[0];
	em->fmt = "ddb";
	get_xy(em, t->pos_x, t->pos_y);
	em->p[2] = t->changed;
	switch (ev->type) {
	case SAPP_EVENTTYPE_TOUCHES_BEGAN:
		em->typestr = SOLUNA_EVENT_TOUCH_BEGIN;
		break;
	case SAPP_EVENTTYPE_TOUCHES_MOVED:
		em->typestr = SOLUNA_EVENT_TOUCH_MOVED;
		break;
	case SAPP_EVENTTYPE_TOUCHES_ENDED:
		em->typestr = SOLUNA_EVENT_TOUCH_END;
		break;
	case SAPP_EVENTTYPE_TOUCHES_CANCELLED:
		em->typestr = SOLUNA_EVENT_TOUCH_CANCELLED;
		break;
	default:
		em->typestr = SOLUNA_EVENT_TOUCH;
		break;
	}
}

static inline void
window_message(struct event_message *em, const sapp_event *ev) {
	switch (ev->type) {
	case SAPP_EVENTTYPE_RESIZED:
		em->typestr = SOLUNA_EVENT_WINDOW_RESIZE;
		em->fmt = "dd";
#if defined(__ANDROID__)
		// Android reports the native window size in physical pixels.
		get_xy(em, ev->framebuffer_width, ev->framebuffer_height);
#else
		em->p[0] = ev->window_width;
		em->p[1] = ev->window_height;
#endif
		break;
	case SAPP_EVENTTYPE_FOCUSED:
	case SAPP_EVENTTYPE_UNFOCUSED:
		em->typestr = SOLUNA_EVENT_WINDOW_FOCUS;
		em->fmt = "b";
		em->p[0] = ev->type == SAPP_EVENTTYPE_FOCUSED;
		break;
	default:
		em->typestr = SOLUNA_EVENT_WINDOW;
		em->fmt = "d";
		em->p[0] = ev->type;
		break;
	}
}

static inline void
key_message(struct event_message *em, const sapp_event *ev) {
	switch (ev->type) {
	case SAPP_EVENTTYPE_CHAR:
		em->typestr = SOLUNA_EVENT_CHAR;
		em->fmt = "dd";
		em->p[0] = (int)ev->char_code;
		em->p[1] = 0;
		break;
	default:
		em->typestr = SOLUNA_EVENT_KEY;
		em->fmt = "dd";
		em->p[0] = (int)ev->key_code;
		em->p[1] = ev->type == SAPP_EVENTTYPE_KEY_DOWN;
		break;
	}
}

static const char *
dropped_files(lua_State *L) {
	luaL_Buffer b;
	luaL_buffinit(L, &b);
	int count = sapp_get_num_dropped_files();
	for (int i=0;i<count;i++) {
		const char *path = sapp_get_dropped_file_path(i);
		if (strchr(path, '|'))
			luaL_error(L, "Dropped file path contains '|': %s", path);
		if (i > 0)
			luaL_addchar(&b, '|');
		luaL_addstring(&b, path);
	}
	luaL_pushresult(&b);
	// Keep the string on the stack until levent_unpack returns.
	return lua_tostring(L, -1);
}

static inline void
app_event_unpack(lua_State *L, struct event_message *em, const sapp_event* ev) {
	em->typestr = NULL;
	em->str = NULL;
	em->p[0] = 0;
	em->p[1] = 0;
	em->p[2] = 0;
	switch (ev->type) {
	case SAPP_EVENTTYPE_MOUSE_MOVE:
	case SAPP_EVENTTYPE_MOUSE_DOWN:
	case SAPP_EVENTTYPE_MOUSE_UP:
	case SAPP_EVENTTYPE_MOUSE_SCROLL:
	case SAPP_EVENTTYPE_MOUSE_ENTER:
	case SAPP_EVENTTYPE_MOUSE_LEAVE:
		mouse_message(em, ev);
		break;
	case SAPP_EVENTTYPE_TOUCHES_BEGAN:
	case SAPP_EVENTTYPE_TOUCHES_MOVED:
	case SAPP_EVENTTYPE_TOUCHES_ENDED:
	case SAPP_EVENTTYPE_TOUCHES_CANCELLED:
		touch_message(em, ev);
		break;
	case SAPP_EVENTTYPE_RESIZED:
	case SAPP_EVENTTYPE_FOCUSED:
	case SAPP_EVENTTYPE_UNFOCUSED:
		window_message(em, ev);
		break;
	case SAPP_EVENTTYPE_CHAR:
	case SAPP_EVENTTYPE_KEY_DOWN:
	case SAPP_EVENTTYPE_KEY_UP:
		key_message(em, ev);
		break;
	case SAPP_EVENTTYPE_FILES_DROPPED:
		em->typestr = SOLUNA_EVENT_FILES_DROPPED;
		em->str = dropped_files(L);
		em->fmt = "s";
		break;
	case SAPP_EVENTTYPE_CLIPBOARD_PASTED:
		em->typestr = SOLUNA_EVENT_CLIPBOARD_PASTED;
		em->str = sapp_get_clipboard_string();
		em->fmt = "s";
		break;
	default:
		em->typestr = SOLUNA_EVENT_MESSAGE;
		em->fmt = "d";
		em->p[0] = ev->type;
		break;
	}
}

#endif
