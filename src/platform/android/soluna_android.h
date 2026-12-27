#ifndef SOLUNA_ANDROID_H
#define SOLUNA_ANDROID_H

#include <stdbool.h>
#include <stddef.h>
#include <lua.h>

struct sapp_image_desc;

void soluna_android_args(lua_State *L);
const char *soluna_android_datadir(void);
bool soluna_android_open_url(const char *url);
void soluna_android_set_title(const char *title);
void soluna_android_set_icon(const struct sapp_image_desc *image);

#endif
