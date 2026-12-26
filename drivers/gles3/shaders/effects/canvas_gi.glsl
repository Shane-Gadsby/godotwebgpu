/* clang-format off */
#[modes]

// 2D global illumination (board task 919): the Compatibility renderer's copy of Forward+'s compute passes,
// servers/rendering/renderer_rd/shaders/effects/canvas_gi_{jfa,cascade,occluder}.glsl, run as full-screen fragment passes
// (WebGL 2 has no compute; each pass writes one texel from samplers only, so they map one to one). Keep the two in step:
// the reasoning behind the layouts and the march is commented there.

mode_jfa = #define MODE_JFA
mode_cascade = #define MODE_CASCADE
mode_occluder = #define MODE_OCCLUDER

#[specializations]

#[vertex]

#ifdef MODE_OCCLUDER

layout(location = 0) in highp vec2 vertex_attrib; // a line's first end
layout(location = 1) in highp vec2 other_attrib; // a line's second end
layout(location = 2) in highp vec4 color_attrib; // premultiplied: rgb what the surface sends back, a how much it blocks
layout(location = 3) in highp float corner_attrib; // a line quad's corner, 0 to 3; negative for a triangle's vertex

flat out highp vec4 color_interp;

/* clang-format on */

// canvas to clip space, as two rows
uniform highp vec4 modelview_x;
uniform highp vec4 modelview_y;
// half a line quad's width in clip space, per axis
uniform highp vec2 line_width;

void main() {
	vec4 canvas = vec4(vertex_attrib, 0.0, 1.0);
	vec2 pos = vec2(dot(canvas, modelview_x), dot(canvas, modelview_y));
	if (corner_attrib >= 0.0) {
		vec2 a = pos;
		vec4 other = vec4(other_attrib, 0.0, 1.0);
		vec2 b = vec2(dot(other, modelview_x), dot(other, modelview_y));
		// Built in GI pixels (clip / width), where the quad is two pixels wide whatever the target's shape.
		vec2 along = (b - a) / line_width;
		vec2 dir = dot(along, along) > 0.0 ? normalize(along) : vec2(1.0, 0.0);
		vec2 side = vec2(-dir.y, dir.x);
		// The ends are stretched by the half width, so corners join.
		int index = int(corner_attrib);
		vec2 end = (index & 2) != 0 ? b + dir * line_width : a - dir * line_width;
		pos = end + ((index & 1) != 0 ? side : -side) * line_width;
	}
	color_interp = color_attrib;
	gl_Position = vec4(pos, 0.0, 1.0);
}

/* clang-format off */

#else

layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

void main() {
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */

#endif // MODE_OCCLUDER

#[fragment]

#ifdef MODE_OCCLUDER
flat in highp vec4 color_interp;
#endif

/* clang-format on */

layout(location = 0) out highp vec4 frag_color;

#ifndef MODE_OCCLUDER

// texture size, padded so that every cascade tiles it exactly
uniform highp vec2 size;
// the GI resolution the scene is captured in (size minus padding)
uniform highp vec2 content;
// cascade pass: the cascade this pass computes. Jump flood pass: the jump
uniform highp float cascade;
uniform highp float num_cascades;
// length of cascade 0's ray interval, in GI pixels
uniform highp float interval_length;
// trace iterations per interval, at most
uniform highp float steps;
// 0: hardware bilinear merge, 1: four reprojected rays per merge
uniform highp float bilinear_fix;
// jump flood pass: 0 seeds from the capture, 1 jumps
uniform highp float mode;

const float TAU = 6.28318530718;

// A jump flood seed is stored as (x / 64, x mod 64, y / 64, y mod 64), so that the coordinate is exact in half floats.
// Nothing there: x / 64 below zero.
const vec4 SEED_NONE = vec4(-1.0, 0.0, 0.0, 0.0);

vec4 seed_encode(ivec2 p_texel) {
	vec2 hi = floor(vec2(p_texel) / 64.0);
	vec2 lo = vec2(p_texel) - hi * 64.0;
	return vec4(hi.x, lo.x, hi.y, lo.y);
}

bool seed_valid(vec4 p_seed) {
	return p_seed.x >= 0.0;
}

vec2 seed_decode(vec4 p_seed) {
	return vec2(p_seed.x * 64.0 + p_seed.y, p_seed.z * 64.0 + p_seed.w);
}

#endif // MODE_OCCLUDER

#ifdef MODE_JFA

uniform highp sampler2D source_texture; //texunit:0

void main() {
	ivec2 t = ivec2(gl_FragCoord.xy);
	ivec2 isize = ivec2(size);
	vec4 res = SEED_NONE;
	if (mode < 0.5) {
		vec4 c = texelFetch(source_texture, t, 0);
		if (c.a > 0.01 || max(c.r, max(c.g, c.b)) > 0.01) {
			res = seed_encode(t);
		}
	} else {
		float best = 1e9;
		vec2 here = vec2(t) + 0.5;
		int jump = int(cascade);
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				ivec2 q = t + ivec2(i, j) * jump;
				if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, isize))) {
					continue;
				}
				vec4 s = texelFetch(source_texture, q, 0);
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
	frag_color = res;
}

#endif // MODE_JFA

#ifdef MODE_CASCADE

uniform highp sampler2D source_texture; //texunit:0
uniform highp sampler2D upper_texture; //texunit:1
uniform highp sampler2D field_texture; //texunit:2

// Marches a to b through the capture and returns the radiance gathered in rgb and the transmittance left in a. Outside the
// content nothing emits and nothing blocks.
vec4 trace(vec2 a, vec2 b) {
	vec3 rad = vec3(0.0);
	float T = 1.0;
	vec2 delta = b - a;
	float len = length(delta);
	if (len < 1e-3) {
		return vec4(rad, T);
	}
	vec2 dv = delta / len;
	vec2 inv = 1.0 / size;
	float s = 0.0;
	int iterations = int(steps);
	for (int i = 0; i < iterations && s < len; i++) {
		vec2 p = a + dv * s;
		if (p.x < 0.0 || p.y < 0.0 || p.x >= content.x || p.y >= content.y) {
			break;
		}
		vec4 seed = texelFetch(field_texture, ivec2(p), 0);
		float d = seed_valid(seed) ? length(seed_decode(seed) + 0.5 - p) : 1e4;
		if (d < 1.5) {
			vec4 c = textureLod(source_texture, p * inv, 0.0);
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
	ivec2 t = ivec2(gl_FragCoord.xy);
	ivec2 isize = ivec2(size);
	int c = int(cascade);
	int D = 2 << c;
	ivec2 probes = isize / D;
	ivec2 tile = t / probes;
	ivec2 pidx = t - tile * probes;
	int dir = tile.x + tile.y * D;
	vec2 pos = (vec2(pidx) + 0.5) * float(D);
	float ang = (float(dir) + 0.5) / float(D * D) * TAU;
	vec2 dv = vec2(cos(ang), sin(ang));
	float t0 = interval_length * (pow(4.0, float(c)) - 1.0) / 3.0;
	float t1 = interval_length * (pow(4.0, float(c + 1)) - 1.0) / 3.0;
	bool top = c == int(num_cascades) - 1;
	int Du = D * 2;
	ivec2 uprobes = isize / Du;
	vec3 result;
	if (bilinear_fix < 0.5 || top) {
		vec4 h = trace(pos + dv * t0, pos + dv * t1);
		vec3 up = vec3(0.0);
		if (!top && h.a > 0.0) {
			vec2 upos = clamp(pos / float(Du), vec2(0.5), vec2(uprobes) - 0.5);
			for (int j = 0; j < 4; j++) {
				int ud = dir * 4 + j;
				ivec2 utile = ivec2(ud % Du, ud / Du);
				vec2 uv = (vec2(utile * uprobes) + upos) / size;
				up += textureLod(upper_texture, uv, 0.0).rgb;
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
					up += texelFetch(upper_texture, utile * uprobes + q, 0).rgb;
				}
				up *= 0.25;
			}
			result += w * (h.rgb + h.a * up);
		}
	}
	frag_color = vec4(result, 1.0);
}

#endif // MODE_CASCADE

#ifdef MODE_OCCLUDER

void main() {
	frag_color = color_interp;
}

#endif // MODE_OCCLUDER
