@vs vs
@glsl_options fixup_clipspace
layout(binding=0) uniform vs_params {
	vec4 framesize;
	vec2 texsize;
	float depth;
};

struct sr_mat {
	mat2 m;
};

layout(binding=0) readonly buffer sr_lut {
	sr_mat sr[];
};

in vec3 position;
in uint offset;
in uint u;
in uint v;

out vec2 uv;

void main() {
	ivec2 uv_base = ivec2(u >> 16, v >> 16);
	ivec2 u2 = ivec2(0 , u & 0xffff);
	ivec2 v2 = ivec2(0 , v & 0xffff);
	ivec2 off = ivec2(offset >> 16 , offset & 0xffff) - 0x8000;
	vec2 uv_offset = vec2(u2[gl_VertexIndex & 1] , v2[gl_VertexIndex >> 1]);
	vec2 pos = ((uv_offset - off) * sr[int(position.z)].m + position.xy) * framesize.xy;
	gl_Position = vec4(pos + framesize.zw, depth, 1);
	uv = (uv_base + uv_offset) * texsize;
}

@end

@fs fs
layout(binding=1) uniform texture2D tex;
layout(binding=0) uniform sampler smp;

in vec2 uv;
out vec4 frag_color;

void main() {
	frag_color = texture(sampler2D(tex,smp), uv);
}
@end

@fs fs_alphatest
layout(binding=1) uniform texture2D tex;
layout(binding=0) uniform sampler smp;

in vec2 uv;
out vec4 frag_color;

void main() {
	frag_color = texture(sampler2D(tex,smp), uv);
	if (frag_color.a == 0)
		discard;
}
@end

@program texquad vs fs
@program texquad_alphatest vs fs_alphatest
