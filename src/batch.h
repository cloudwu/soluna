#ifndef soluna_batch_h
#define soluna_batch_h

#include <stdint.h>

#define MATERIAL_BUILDIN 16

struct draw_primitive {
	int32_t material;		// <= 0 :material ; > 0 : default material, (material - 1) is sprite id
	int32_t x;		// sign bit + 23 + 8   fix number
	int32_t y;
	uint32_t sr;	// scale + rot
};

struct draw_primitive_ctrl {
	int32_t material;
};

struct draw_primitive_external {
	int32_t sprite;
};

struct draw_batch;

struct draw_batch * batch_new(int size);
struct draw_primitive * batch_reserve(struct draw_batch *, int size);
void batch_delete(struct draw_batch *);

#endif
