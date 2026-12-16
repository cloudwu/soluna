@vs vs
layout(binding=0) uniform vs_params {
	vec4 framesize;
	float expand;
};

struct sr_mat {
	mat2 m;
};
layout(binding=0) readonly buffer sr_lut {
	sr_mat sr[];
};

in vec2 origin;
in uint idx;
in vec4 color;
in vec2 position;
in vec2 normal;
in float coverage;
out vec4 v_color;

void main() {
	mat2 m = sr[idx].m;
	vec2 p = position * m + origin;
	vec2 n = normal * m;
	// Expand after scaling so the fringe stays one physical pixel wide.
	if (dot(n, n) > 0.0) {
		p += normalize(n) * expand * (1.0 - coverage);
	}
	gl_Position = vec4(p * framesize.xy + framesize.zw, 0, 1);
	v_color = vec4(color.rgb, color.a * coverage);
}
@end

@fs fs
in vec4 v_color;
out vec4 frag_color;

void main() {
	frag_color = v_color;
}
@end

@program shape vs fs
