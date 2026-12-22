#[compute]
#version 450
// Validation: the mean of cascade 0's four bins (the mean radiance over all directions) at each point of a grid.
#include "gi_common.inc"

layout(local_size_x = 64) in;
layout(set = 0, binding = 0) uniform sampler2D casc0;
layout(set = 0, binding = 1, std430) restrict writeonly buffer Out {
	vec4 v[];
}
outb;

void main() {
	int i = int(gl_GlobalInvocationID.x);
	if (i >= pc.aux.x * pc.aux.y) {
		return;
	}
	ivec2 ij = ivec2(i % pc.aux.x, i / pc.aux.x);
	vec2 pos = (vec2(ij) + 0.5) / vec2(pc.aux) * vec2(pc.content);
	ivec2 probes = pc.size / 2;
	vec2 upos = clamp(pos / 2.0, vec2(0.5), vec2(probes) - 0.5);
	vec3 sum = vec3(0.0);
	for (int j = 0; j < 4; j++) {
		ivec2 tile = ivec2(j & 1, j >> 1);
		sum += textureLod(casc0, (vec2(tile * probes) + upos) / vec2(pc.size), 0.0).rgb;
	}
	outb.v[i] = vec4(sum * 0.25, 0.0);
}
