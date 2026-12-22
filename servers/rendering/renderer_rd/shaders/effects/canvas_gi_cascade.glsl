#[compute]

#version 450

#VERSION_DEFINES

// One radiance cascade of the 2D global illumination (board task 545), in the direction-first layout: the texture is split into
// D x D tiles (D = 2^(c+1) directions per axis), tile (i, j) holds direction i + j * D for every probe, so a hardware bilinear
// fetch inside a tile interpolates between probes. The texel count is the same for every cascade. Cascade c traces the interval
// [t_c, t_c+1] of each of its rays (cascade c + 1 holds the four sub-directions of each), then merges the cascade above, which has
// been written already (cascades run top down). Cascade 0's four direction bins are the output.
//
// The trace is sphere tracing on the jump flood field of the capture (canvas_gi_jfa.glsl): it steps by the distance to the nearest
// texel that holds something and samples the capture within a pixel and a half of one, at most `steps` iterations.

#include "canvas_gi_inc.glsl"

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D cap;
layout(set = 0, binding = 1) uniform sampler2D upper;
layout(set = 0, binding = 2, rgba16f) uniform restrict writeonly image2D out_img;
layout(set = 0, binding = 3) uniform sampler2D jfa; // the nearest seed of every texel

// Marches a to b through the capture and returns the radiance gathered in rgb and the transmittance left in a. Outside the content
// nothing emits and nothing blocks.
vec4 trace(vec2 a, vec2 b) {
	vec3 rad = vec3(0.0);
	float T = 1.0;
	vec2 delta = b - a;
	float len = length(delta);
	if (len < 1e-3) {
		return vec4(rad, T);
	}
	vec2 dv = delta / len;
	vec2 inv = 1.0 / vec2(params.size);
	vec2 lim = vec2(params.content);
	float s = 0.0;
	for (int i = 0; i < params.steps && s < len; i++) {
		vec2 p = a + dv * s;
		if (p.x < 0.0 || p.y < 0.0 || p.x >= lim.x || p.y >= lim.y) {
			break;
		}
		vec4 seed = texelFetch(jfa, ivec2(p), 0);
		float d = seed_valid(seed) ? length(seed_decode(seed) + 0.5 - p) : 1e4;
		if (d < 1.5) {
			vec4 c = textureLod(cap, p * inv, 0.0);
			rad += T * c.rgb; // the capture is premultiplied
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

void main() {
	ivec2 t = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(t, params.size))) {
		return;
	}
	int c = params.cascade;
	int D = 2 << c;
	ivec2 probes = params.size / D;
	ivec2 tile = t / probes;
	ivec2 pidx = t - tile * probes;
	int dir = tile.x + tile.y * D;
	vec2 pos = (vec2(pidx) + 0.5) * float(D);
	float ang = (float(dir) + 0.5) / float(D * D) * TAU;
	vec2 dv = vec2(cos(ang), sin(ang));
	float t0 = params.l0 * (pow(4.0, float(c)) - 1.0) / 3.0;
	float t1 = params.l0 * (pow(4.0, float(c + 1)) - 1.0) / 3.0;
	bool top = c == params.num_cascades - 1;
	int Du = D * 2;
	ivec2 uprobes = params.size / Du;
	vec3 result;
	if (params.bilinear_fix == 0 || top) {
		vec4 h = trace(pos + dv * t0, pos + dv * t1);
		vec3 up = vec3(0.0);
		if (!top && h.a > 0.0) {
			vec2 upos = clamp(pos / float(Du), vec2(0.5), vec2(uprobes) - 0.5);
			for (int j = 0; j < 4; j++) {
				int ud = dir * 4 + j;
				ivec2 utile = ivec2(ud % Du, ud / Du);
				vec2 uv = (vec2(utile * uprobes) + upos) / vec2(params.size);
				up += textureLod(upper, uv, 0.0).rgb;
			}
			up *= 0.25;
		}
		result = h.rgb + h.a * up;
	} else {
		// The bilinear fix: each of the four nearest upper probes gets its own ray, from this probe to where that probe's
		// interval starts, and the four are blended with the bilinear weights.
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
