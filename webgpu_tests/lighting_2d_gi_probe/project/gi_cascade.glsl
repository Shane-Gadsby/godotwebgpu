#[compute]
#version 450
// One cascade in the direction-first layout: the texture is split into D x D tiles (D = 2^(c+1) directions per axis), tile
// (i, j) holds direction i + j * D for every probe, so a hardware bilinear fetch inside a tile interpolates between probes.
// Texel count is the same for every cascade. Cascade c marches [t_c, t_c+1], then merges the four sub-directions of the
// cascade above (c+1), which has been written already (top down).
#include "gi_common.inc"

layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D cap;
layout(set = 0, binding = 1) uniform sampler2D upper;
layout(set = 0, binding = 2, rgba16f) uniform restrict writeonly image2D out_img;
layout(set = 0, binding = 3) uniform sampler2D jfa; // nearest seed (xy) of every texel that holds something

// Sphere tracing on the jump flood field: steps by the distance to the nearest non-empty texel, samples the capture within
// a pixel and a half of one. At most `steps` iterations.
vec4 march_sdf(vec2 a, vec2 b, int nmax) {
	vec3 rad = vec3(0.0);
	float T = 1.0;
	vec2 delta = b - a;
	float len = length(delta);
	if (len < 1e-3) {
		return vec4(rad, T);
	}
	vec2 dv = delta / len;
	vec2 inv = 1.0 / vec2(pc.size);
	vec2 lim = vec2(pc.content);
	float s = 0.0;
	for (int i = 0; i < nmax && s < len; i++) {
		vec2 p = a + dv * s;
		if (p.x < 0.0 || p.y < 0.0 || p.x >= lim.x || p.y >= lim.y) {
			break;
		}
		vec2 seed = texelFetch(jfa, ivec2(p), 0).xy;
		float d = seed.x < 0.0 ? 1e4 : length(seed + 0.5 - p);
		if (d < 1.5) {
			vec4 c = textureLod(cap, p * inv, 0.0);
			rad += T * c.rgb;
			T *= 1.0 - c.a;
			if (T < 0.01) {
				T = 0.0;
				break;
			}
			s += 1.0;
		} else {
			s += d - 1.0;
		}
	}
	return vec4(rad, T);
}

vec4 trace(vec2 a, vec2 b) {
	if (pc.mode == 1) {
		return march_sdf(a, b, pc.steps);
	}
	if (pc.mode == 2) {
		return march(cap, a, b, clamp(int(length(b - a)), 1, 512));
	}
	return march(cap, a, b, pc.steps);
}

void main() {
	ivec2 t = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(t, pc.size))) {
		return;
	}
	int c = pc.cascade;
	int D = 2 << c;
	ivec2 probes = pc.size / D;
	ivec2 tile = t / probes;
	ivec2 pidx = t - tile * probes;
	int dir = tile.x + tile.y * D;
	vec2 pos = (vec2(pidx) + 0.5) * float(D);
	float ang = (float(dir) + 0.5) / float(D * D) * TAU;
	vec2 dv = vec2(cos(ang), sin(ang));
	float t0 = pc.l0 * (pow(4.0, float(c)) - 1.0) / 3.0;
	float t1 = pc.l0 * (pow(4.0, float(c + 1)) - 1.0) / 3.0;
	bool top = c == pc.num_cascades - 1;
	int Du = D * 2;
	ivec2 uprobes = pc.size / Du;
	vec3 result;
	if (pc.bilinear_fix == 0 || top) {
		vec4 h = trace(pos + dv * t0, pos + dv * t1);
		vec3 up = vec3(0.0);
		if (!top && h.a > 0.0) {
			vec2 upos = clamp(pos / float(Du), vec2(0.5), vec2(uprobes) - 0.5);
			for (int j = 0; j < 4; j++) {
				int ud = dir * 4 + j;
				ivec2 utile = ivec2(ud % Du, ud / Du);
				vec2 uv = (vec2(utile * uprobes) + upos) / vec2(pc.size);
				up += textureLod(upper, uv, 0.0).rgb;
			}
			up *= 0.25;
		}
		result = h.rgb + h.a * up;
	} else {
		// The bilinear fix: each of the four nearest upper probes gets its own ray, from this probe to where that
		// probe's interval starts, and the four are blended with the bilinear weights.
		vec2 g = pos / float(Du) - 0.5;
		ivec2 g0 = ivec2(floor(g));
		vec2 fr = g - vec2(g0);
		result = vec3(0.0);
		for (int k = 0; k < 4; k++) {
			ivec2 off = ivec2(k & 1, k >> 1);
			ivec2 q = clamp(g0 + off, ivec2(0), uprobes - 1);
			float w = (off.x == 1 ? fr.x : 1.0 - fr.x) * (off.y == 1 ? fr.y : 1.0 - fr.y);
			vec2 qpos = (vec2(q) + 0.5) * float(Du);
			vec4 h = trace(pos + dv * t0, qpos + dv * t1);
			vec3 up = vec3(0.0);
			if (h.a > 0.0) {
				for (int j = 0; j < 4; j++) {
					int ud = dir * 4 + j;
					ivec2 utile = ivec2(ud % Du, ud / Du);
					up += texelFetch(upper, utile * uprobes + q, 0).rgb;
				}
				up *= 0.25;
			}
			result += w * (h.rgb + h.a * up);
		}
	}
	imageStore(out_img, t, vec4(result, 1.0));
}
