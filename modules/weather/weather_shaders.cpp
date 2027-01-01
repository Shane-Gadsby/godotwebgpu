/**************************************************************************/
/*  weather_shaders.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "weather_shaders.h"

// The rain: a stateless field of streaks. Every drop is a pure function of its instance id, the time and the camera, so
// the volume follows the camera at any speed with no gap in front of it and no pop (webgpu_notes/TASKS.md section 2.88).
static const char *rain_shader_code = R"GDSHADER(
shader_type spatial;
render_mode skip_vertex_transform, blend_mix, depth_draw_never, cull_disabled, specular_disabled, no_wetness;

// The drops live in a lattice of boxes tiling the world; the copy nearest the camera is the one drawn, so the volume is
// centred on the camera and a drop that leaves it at one face has already faded out when it enters at the other.
uniform vec3 box_size = vec3(48.0, 30.0, 48.0);
uniform vec3 fall_velocity = vec3(0.0, -9.0, 0.0); // the wind included
uniform vec3 camera_velocity = vec3(0.0);
uniform float density : hint_range(0.0, 1.0) = 1.0;
uniform float shutter = 0.0167;
uniform float streak_min = 0.25;
uniform float streak_max = 6.0;
uniform float drop_width = 0.012;
uniform vec3 rain_color : source_color = vec3(0.75, 0.82, 0.9);
uniform float opacity = 0.35;
uniform float forward_scatter = 1.0;

// The WeatherExclusion3D boxes: four vec4 each, three axes (xyz, w: minus the box's centre along it) and the half size.
uniform vec4 exclusion_boxes[128];
uniform int exclusion_count = 0;

varying float v_alpha;

// Whether the segment from a to b (world space) crosses any box: a streak that pokes into a room is dropped whole, as
// its far end would show inside.
bool in_exclusion(vec3 a, vec3 b) {
	for (int i = 0; i < exclusion_count; i++) {
		int k = i * 4;
		vec4 ax = exclusion_boxes[k];
		vec4 ay = exclusion_boxes[k + 1];
		vec4 az = exclusion_boxes[k + 2];
		vec3 half_size = exclusion_boxes[k + 3].xyz;
		vec3 pa = vec3(dot(ax.xyz, a) + ax.w, dot(ay.xyz, a) + ay.w, dot(az.xyz, a) + az.w);
		vec3 pb = vec3(dot(ax.xyz, b) + ax.w, dot(ay.xyz, b) + ay.w, dot(az.xyz, b) + az.w);
		vec3 d = pb - pa;
		vec3 inv = 1.0 / mix(d, vec3(1e-6), lessThan(abs(d), vec3(1e-6)));
		vec3 t0 = (-half_size - pa) * inv;
		vec3 t1 = (half_size - pa) * inv;
		vec3 near_t = min(t0, t1);
		vec3 far_t = max(t0, t1);
		float enter = max(max(near_t.x, near_t.y), max(near_t.z, 0.0));
		float leave = min(min(far_t.x, far_t.y), min(far_t.z, 1.0));
		if (enter <= leave) {
			return true;
		}
	}
	return false;
}

uint pcg(uint v) {
	uint state = v * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

vec4 hash4(uint n) {
	uint a = pcg(n);
	uint b = pcg(a ^ 0x68E31DA4u);
	uint c = pcg(b + 0xB5297A4Du);
	uint d = pcg(c ^ 0x1B56C4E9u);
	return vec4(float(a >> 8u), float(b >> 8u), float(c >> 8u), float(d >> 8u)) * (1.0 / 16777215.0);
}

void vertex() {
	vec2 q = VERTEX.xy; // x across the streak (-1 or 1), y along it (0 at the head, 1 at the tail)
	vec4 h = hash4(uint(INSTANCE_ID));
	vec3 cam_mod = mod(INV_VIEW_MATRIX[3].xyz, box_size);
	vec3 phase = fract(fall_velocity * TIME / box_size) * box_size;
	vec3 rel = mod(h.xyz * box_size + phase - cam_mod + 0.5 * box_size, box_size) - 0.5 * box_size;

	vec3 vel_rel = fall_velocity - camera_velocity;
	float speed = length(vel_rel);
	vec3 dir_w = vel_rel / max(speed, 0.0001);
	float len = clamp(speed * shutter, streak_min, streak_max);

	mat3 view_rot = mat3(VIEW_MATRIX);
	vec3 head = view_rot * rel;
	vec3 dir_v = view_rot * dir_w;
	vec3 centre = head - dir_v * (len * q.y);
	vec3 to_centre = normalize(centre);
	vec3 side = cross(dir_v, to_centre);
	float side_len = length(side);
	side = side_len > 0.001 ? side / side_len : normalize(cross(dir_v, vec3(0.0, 1.0, 0.0)));

	// At least a pixel wide, with the alpha lowered by the same ratio, so a far streak thins out rather than shimmers.
	float pixel = abs(centre.z) * 2.0 / (PROJECTION_MATRIX[1][1] * VIEWPORT_SIZE.y);
	float width = max(drop_width, pixel);
	VERTEX = centre + side * q.x * 0.5 * width;
	NORMAL = -to_centre;
	UV = vec2(q.x * 0.5 + 0.5, q.y);
	vec3 ar = abs(rel) / (0.5 * box_size);
	float edge = 1.0 - smoothstep(0.7, 1.0, max(ar.x, max(ar.y, ar.z)));
	float near = smoothstep(0.4, 2.5, length(rel));
	float ramp = clamp((density - h.w) * 10.0, 0.0, 1.0);
	v_alpha = edge * near * ramp * (drop_width / width);
	vec3 head_w = INV_VIEW_MATRIX[3].xyz + rel;
	if (exclusion_count > 0 && in_exclusion(head_w, head_w - dir_w * len)) {
		VERTEX = vec3(0.0);
		v_alpha = 0.0;
	}
}

void fragment() {
	float across = 1.0 - abs(UV.x * 2.0 - 1.0);
	float profile = smoothstep(0.0, 0.6, across) * smoothstep(0.0, 0.05, UV.y) * (1.0 - UV.y * UV.y);
	ALBEDO = rain_color;
	ROUGHNESS = 1.0;
	SPECULAR = 0.0;
	ALPHA = v_alpha * opacity * profile;
}

void light() {
	// Water in sunlight is mostly seen when the light comes from behind it: a forward scattering lobe, and a floor so
	// a lamp in front of the rain still lights it.
	float c = dot(normalize(LIGHT), normalize(VIEW));
	float lobe = mix(0.3, 1.0, pow(clamp(0.5 - 0.5 * c, 0.0, 1.0), 2.0) * forward_scatter);
	DIFFUSE_LIGHT += LIGHT_COLOR * ATTENUATION * lobe / PI;
}
)GDSHADER";

// Drops on the lens. A full-screen quad that refracts the screen through a few layers of water: big drops that grow, sit
// and run down in their own cell, a film of fine ones, and the trails the big ones leave. The whole thing runs in a frame
// whose second axis is the way the water runs, so wind and speed only turn and stretch that frame.
static const char *lens_shader_code = R"GDSHADER(
shader_type spatial;
render_mode unshaded, depth_test_disabled, depth_draw_never, cull_disabled, fog_disabled, no_wetness, blend_mix;

uniform sampler2D screen_tex : hint_screen_texture, repeat_disable, filter_linear_mipmap;
uniform float amount : hint_range(0.0, 1.0) = 0.5;
uniform vec2 slide_dir = vec2(0.0, 1.0); // the way the water runs, on the screen (y down)
uniform float stretch : hint_range(0.0, 1.0) = 0.0; // 0 still, 1 blown out into streaks by speed
uniform float drop_scale = 1.0;
uniform float blur_strength = 1.5;

vec4 hash42(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.xxyz + p3.yzzx) * p3.zyxz);
}

// One layer of drops. Returns the refraction offset in the sliding frame (xy), the blur (z) and the coverage (w).
vec4 big_drops(vec2 q, float scale, float seed, float t, float wet) {
	float s = 1.0 + 1.0 * stretch;
	vec2 g = vec2(q.x, q.y / s) * scale + vec2(seed * 7.13, seed * 3.71);
	vec2 id = floor(g);
	vec2 f = fract(g) - 0.5;
	vec4 h = hash42(id + seed * 19.7);
	float present = smoothstep(h.w, h.w + 0.15, wet);
	float life = fract(t * (0.02 + 0.03 * h.z) + h.y);
	float grow = smoothstep(0.0, 0.2, life);
	float fade = 1.0 - smoothstep(0.88, 1.0, life);
	float run = smoothstep(0.35, 0.92, life);
	float r = mix(0.05, 0.11, h.x) * grow;
	float y0 = (h.y - 0.5) * 0.3 - 0.2;
	float travel = 0.55 * run * (0.5 + h.z);
	vec2 c = vec2((h.x - 0.5) * 0.3, y0 + travel);
	// A drop in motion is drawn out along its way.
	float elong = 1.0 + run * 0.5 + stretch * 0.8;
	vec2 d = f - c;
	vec2 n = vec2(d.x / r, d.y / (r * elong));
	float rr = dot(n, n);
	float inside = 1.0 - smoothstep(0.85, 1.0, rr);
	vec2 off = -n * r * 1.2 * inside;
	// The trail the drop leaves: a thin wet line from where it started to where it is.
	float trail_w = r * 0.28;
	float trail = (1.0 - smoothstep(trail_w * 0.5, trail_w, abs(d.x))) * step(y0, f.y) * step(f.y, y0 + travel) * run;
	float k = present * fade;
	return vec4(off * k, (1.0 - inside) * trail * 0.6 * k, max(inside, trail * 0.5) * k);
}

// A film of fine drops: many small static lenses.
vec4 fine_drops(vec2 q, float scale, float t, float wet) {
	vec2 g = q * scale;
	vec2 id = floor(g);
	vec2 f = fract(g) - 0.5;
	vec4 h = hash42(id + 41.0);
	float present = smoothstep(h.w * 0.9, h.w * 0.9 + 0.2, wet);
	float life = fract(t * 0.04 * (0.5 + h.z) + h.y);
	float r = (0.12 + 0.18 * h.x) * smoothstep(0.0, 0.3, life) * (1.0 - smoothstep(0.85, 1.0, life));
	vec2 d = f - (h.xy - 0.5) * 0.5;
	vec2 n = d / max(r, 0.0001);
	float rr = dot(n, n);
	float inside = (1.0 - smoothstep(0.7, 1.0, rr)) * present;
	return vec4(-n * r * 0.8 * inside, 0.0, inside);
}

void vertex() {
	POSITION = vec4(VERTEX.xy, 1.0, 1.0);
}

void fragment() {
	vec2 uv = SCREEN_UV;
	float aspect = VIEWPORT_SIZE.x / VIEWPORT_SIZE.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
	vec2 a = normalize(slide_dir);
	vec2 b = vec2(-a.y, a.x);
	vec2 q = vec2(dot(p, b), dot(p, a)) * drop_scale;
	float t = TIME;

	vec4 d1 = big_drops(q, 2.6, 0.0, t, amount);
	vec4 d2 = big_drops(q + vec2(0.37, 0.61), 4.3, 1.0, t * 1.1, amount);
	vec4 d3 = fine_drops(q, 17.0, t, amount);

	// Offsets are in the sliding frame, in cell units; bring them back to screen uv.
	vec2 off_frame = d1.xy / 2.6 + d2.xy / 4.3 + d3.xy / 17.0;
	vec2 off_p = b * off_frame.x + a * off_frame.y;
	vec2 off_uv = off_p / vec2(aspect, 1.0) / max(drop_scale, 0.001);

	float coverage = clamp(max(d1.w, max(d2.w, d3.w * 0.6)), 0.0, 1.0);
	float mist = clamp(d1.z + d2.z + d3.w * 0.15, 0.0, 1.0);
	float lod = (mist + 0.35 * coverage) * blur_strength;
	vec3 col = textureLod(screen_tex, clamp(uv + off_uv, vec2(0.001), vec2(0.999)), lod).rgb;
	// A drop's body is a little darker, with a small bright speck where the light enters.
	col *= 1.0 - 0.12 * max(d1.w, d2.w);
	col += vec3(0.04) * d1.w * d1.w;
	ALBEDO = col;
	ALPHA = clamp(max(coverage, mist * 0.8), 0.0, 1.0);
}
)GDSHADER";

// The mist of a wheel's spray: a soft puff, billboarded, that keeps the scale a particle has.
static const char *spray_shader_code = R"GDSHADER(
shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, specular_disabled, no_wetness;

uniform vec3 spray_color : source_color = vec3(0.86, 0.9, 0.95);
uniform float opacity = 0.5;
uniform float softness = 1.0;

varying vec3 v_world_seed;

float hash12(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), u.x), mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

void vertex() {
	float s = length(MODEL_MATRIX[0].xyz);
	mat4 billboard = mat4(INV_VIEW_MATRIX[0] * s, INV_VIEW_MATRIX[1] * s, INV_VIEW_MATRIX[2] * s, MODEL_MATRIX[3]);
	MODELVIEW_MATRIX = VIEW_MATRIX * billboard;
	MODELVIEW_NORMAL_MATRIX = mat3(MODELVIEW_MATRIX);
	v_world_seed = MODEL_MATRIX[3].xyz;
}

void fragment() {
	vec2 p = UV * 2.0 - 1.0;
	float r = length(p);
	float seed = fract(sin(dot(v_world_seed, vec3(12.9898, 78.233, 37.719))) * 43758.5453) * 40.0;
	float n = vnoise(p * 2.5 + seed) * 0.6 + vnoise(p * 5.0 - seed) * 0.4;
	float shape = smoothstep(1.0, 0.15 / max(softness, 0.05), r + (n - 0.5) * 0.5);
	ALBEDO = spray_color * COLOR.rgb;
	ROUGHNESS = 1.0;
	ALPHA = shape * opacity * COLOR.a;
}

void light() {
	// Soft wrap lighting: spray scatters light in every direction.
	float w = 0.5 + 0.5 * dot(normalize(NORMAL), normalize(LIGHT));
	DIFFUSE_LIGHT += LIGHT_COLOR * ATTENUATION * mix(0.5, 1.0, w) / PI;
}
)GDSHADER";

const char *weather_get_rain_shader_code() {
	return rain_shader_code;
}

const char *weather_get_lens_shader_code() {
	return lens_shader_code;
}

const char *weather_get_spray_shader_code() {
	return spray_shader_code;
}
