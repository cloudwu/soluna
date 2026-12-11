#ifndef soluna_spritemgr_h
#define soluna_spritemgr_h

#include <stdint.h>
#include <assert.h>

#define INVALID_TEXTUREID 0xffff
#define SPRITE_FLAG_SOLID 1
#define SPRITE_FLAG_RT 2
#define SPRITE_FLAG_PREMULTIPLIED 4

struct sprite_rect {
	uint32_t off;	// (dx + 0x8000) << (dy + 0x8000)
	uint32_t u;		// x << 16 | w
	uint32_t v;		// y << 16 | h
	uint16_t texid;
	uint16_t flags;
};

struct sprite_bank {
	int n;
	int cap;
	int texture_size;
	int texture_n;
	struct sprite_rect rect[1];
};

#endif
