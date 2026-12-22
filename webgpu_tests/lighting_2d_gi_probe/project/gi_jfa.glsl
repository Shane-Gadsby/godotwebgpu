#[compute]
#version 450
// Jump flood: mode 0 seeds every texel of the capture that holds anything with its own coordinate, mode 1 (cascade = the jump)
// takes the nearest seed among the nine texels a jump away. The field then gives sphere tracing its step.
#include "gi_common.inc"

layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D src; // mode 0: the capture, mode 1: the previous field
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image2D dst;

void main() {
	ivec2 t = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(t, pc.size))) {
		return;
	}
	vec4 res = vec4(-1.0, -1.0, 0.0, 0.0);
	if (pc.mode == 0) {
		vec4 c = texelFetch(src, t, 0);
		if (c.a > 0.01 || max(c.r, max(c.g, c.b)) > 0.01) {
			res = vec4(vec2(t), 0.0, 1.0);
		}
	} else {
		float best = 1e9;
		vec2 here = vec2(t) + 0.5;
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				ivec2 q = t + ivec2(i, j) * pc.cascade;
				if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, pc.size))) {
					continue;
				}
				vec4 s = texelFetch(src, q, 0);
				if (s.x < 0.0) {
					continue;
				}
				float d = length(s.xy + 0.5 - here);
				if (d < best) {
					best = d;
					res = vec4(s.xy, 0.0, 1.0);
				}
			}
		}
	}
	imageStore(dst, t, res);
}
