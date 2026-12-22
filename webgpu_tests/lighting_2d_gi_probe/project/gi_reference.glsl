#[compute]
#version 450
// Validation: the brute force answer for the same points, `rays` rays marched at half a pixel to the same range the
// cascades cover. One workgroup per point, 64 threads sharing the rays.
#include "gi_common.inc"

layout(local_size_x = 64) in;
layout(set = 0, binding = 0) uniform sampler2D cap;
layout(set = 0, binding = 1, std430) restrict writeonly buffer Out {
	vec4 v[];
}
outb;

shared vec3 acc[64];

void main() {
	int i = int(gl_WorkGroupID.x);
	uint lid = gl_LocalInvocationID.x;
	ivec2 ij = ivec2(i % pc.aux.x, i / pc.aux.x);
	vec2 pos = (vec2(ij) + 0.5) / vec2(pc.aux) * vec2(pc.content);
	float range = pc.l0 * (pow(4.0, float(pc.num_cascades)) - 1.0) / 3.0;
	int n = int(range * 2.0);
	vec3 sum = vec3(0.0);
	for (int r = int(lid); r < pc.rays; r += 64) {
		float ang = (float(r) + 0.5) / float(pc.rays) * TAU;
		vec2 dv = vec2(cos(ang), sin(ang));
		sum += march(cap, pos, pos + dv * range, n).rgb;
	}
	acc[lid] = sum;
	barrier();
	for (uint s = 32u; s > 0u; s >>= 1) {
		if (lid < s) {
			acc[lid] += acc[lid + s];
		}
		barrier();
	}
	if (lid == 0u) {
		outb.v[i] = vec4(acc[0] / float(pc.rays), 0.0);
	}
}
