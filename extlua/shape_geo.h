#ifndef soluna_shape_geo_h
#define soluna_shape_geo_h

#include <stdint.h>

// External builders pack each mesh as a header followed by count
// vertices of the specified format. Each three vertices form a triangle.

#define SHAPE_GEO_VERSION 1

enum shape_geo_format {
	SHAPE_GEO_POSITION = 0,
	SHAPE_GEO_COVERAGE = 1,
};

struct shape_geo_header {
	uint32_t version;
	uint32_t count;
	float minx, miny, maxx, maxy;
	uint32_t format;	// enum shape_geo_format
};

struct shape_geo_position {
	float x, y;
};

// SHAPE_GEO_COVERAGE uses this layout for both solid and fringe triangles.
struct shape_geo_vertex {
	float x, y;		// local position
	float nx, ny;		// outward normal of the AA fringe, 0 for inner vertex
	float coverage;		// 1 : fully inside, 0 : fully outside
};

#endif
