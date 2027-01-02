#ifndef SOLUNA_ANDROID_H
#define SOLUNA_ANDROID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <lua.h>

struct sapp_event;
struct sapp_image_desc;

void soluna_android_args(lua_State *L);
const char *soluna_android_datadir(void);
bool soluna_android_open_url(const char *url);
void soluna_android_set_title(const char *title);
void soluna_android_set_icon(const struct sapp_image_desc *image);
void soluna_android_set_mouse_cursor(int cursor);
bool soluna_android_input(const void *event, void (*emit)(const struct sapp_event *));
bool soluna_android_set_clipboard(const char *text, size_t size);
void soluna_android_apply_ime_rect(void);
void soluna_android_set_ime_font(const char *name, float size);

// Called on the app thread.
void soluna_emit_char(uint32_t codepoint, uint32_t modifiers, bool repeat);

#endif
