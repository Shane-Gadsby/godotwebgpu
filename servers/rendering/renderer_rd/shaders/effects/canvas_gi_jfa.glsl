#[compute]

#version 450

#VERSION_DEFINES

// Jump flood: mode 0 seeds every texel of the capture that holds anything with its own coordinate, mode 1 (cascade = the jump) takes
// the nearest seed among the nine texels a jump away. The field then gives the cascades' sphere tracing its step (the distance to
// the nearest texel that holds something): the probe (task 544) found that 8 fixed march steps per interval leave the light 42 %
// short, and that sphere tracing on this field reaches the quality of one pixel steps for the cost of the flood (about 10 passes,
// 0.1 ms at half resolution on an RTX 4080).

#include "canvas_gi_inc.glsl"

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D src; // mode 0: the capture, mode 1: the previous field
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image2D dst;

void main() {
	ivec2 t = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(t, params.size))) {
		return;
	}
	vec4 res = SEED_NONE;
	if (params.mode == 0) {
		vec4 c = texelFetch(src, t, 0);
		if (c.a > 0.01 || max(c.r, max(c.g, c.b)) > 0.01) {
			res = seed_encode(t);
		}
	} else {
		float best = 1e9;
		vec2 here = vec2(t) + 0.5;
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				ivec2 q = t + ivec2(i, j) * params.cascade;
				if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, params.size))) {
					continue;
				}
				vec4 s = texelFetch(src, q, 0);
				if (!seed_valid(s)) {
					continue;
				}
				float d = length(seed_decode(s) + 0.5 - here);
				if (d < best) {
					best = d;
					res = s;
				}
			}
		}
	}
	imageStore(dst, t, res);
}
