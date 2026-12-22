#[compute]
#version 450
// Stands in for the consume step: for every output pixel, reads cascade 0 (its four direction bins) at the pixel's GI
// position and weights them by a procedural normal. In the engine this runs in the canvas item shader instead of its own pass.
#include "gi_common.inc"

layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D casc0;
layout(set = 0, binding = 1) uniform sampler2D cap;
layout(set = 0, binding = 2, rgba8) uniform restrict writeonly image2D out_img;

void main() {
	ivec2 o = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(o, pc.aux))) {
		return;
	}
	vec2 uvn = (vec2(o) + 0.5) / vec2(pc.aux);
	vec2 pos = uvn * vec2(pc.content);
	ivec2 probes = pc.size / 2;
	vec2 upos = clamp(pos / 2.0, vec2(0.5), vec2(probes) - 0.5);
	// A flat surface facing up and a quarter turn off: four taps like a normal mapped item, but no pattern in the picture.
	vec2 n = vec2(0.0, -1.0);
	vec3 irr = vec3(0.0);
	for (int j = 0; j < 4; j++) {
		ivec2 tile = ivec2(j & 1, j >> 1);
		vec2 uv = (vec2(tile * probes) + upos) / vec2(pc.size);
		float ang = (float(j) + 0.5) / 4.0 * TAU;
		float w = 0.25 + 0.5 * max(dot(n, vec2(cos(ang), sin(ang))), 0.0);
		irr += w * textureLod(casc0, uv, 0.0).rgb;
	}
	vec4 s = textureLod(cap, uvn * vec2(pc.content) / vec2(pc.size), 0.0);
	vec3 col = vec3(1.0) - exp(-irr * 0.9) + s.rgb * s.a * 0.15;
	imageStore(out_img, o, vec4(col, 1.0));
}
