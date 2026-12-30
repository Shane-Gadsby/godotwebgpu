/**************************************************************************/
/*  water_shaders.cpp                                                     */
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

#include "water_shaders.h"

// The surface shader of the FFT ocean. The mesh is a set of nested rings around the camera (see
// WaterSurface3D::_build_mesh()); the vertex stage snaps each ring to its own grid, so the vertices stay on fixed world
// positions while the camera moves, and displaces them from the cascades. UV holds which edges of the ring's hole the
// vertex is on (they are moved onto the next finer ring's edge) and UV2 the ring's spacing and level.
static const char *water_shader_code = R"GDSHADER(
shader_type spatial;
render_mode blend_mix, depth_draw_always, cull_disabled, no_wetness;

uniform sampler2DArray ocean_disp : filter_linear, repeat_enable;
uniform sampler2DArray ocean_norm : filter_linear, repeat_enable;
uniform sampler2D screen_tex : hint_screen_texture, filter_linear_mipmap, repeat_disable;
uniform sampler2D depth_tex : hint_depth_texture, filter_nearest, repeat_disable;

uniform vec4 cascade_len = vec4(400.0, 100.0, 25.0, 6.25);
uniform int cascade_count = 4;
uniform float inv_resolution = 0.00390625;
uniform float lod_scale = 0.03125;
uniform float base_spacing = 0.5;

uniform vec3 shallow_color : source_color = vec3(0.10, 0.50, 0.52);
uniform vec3 deep_color : source_color = vec3(0.01, 0.10, 0.20);
uniform vec3 absorption = vec3(0.30, 0.055, 0.035);
uniform float scatter_rate = 0.12;
uniform vec3 foam_color : source_color = vec3(0.92, 0.96, 1.0);
uniform float foam_amount = 1.0;
uniform float shore_foam = 1.0;
uniform float shore_foam_distance = 1.5;
uniform float refraction_strength = 0.05;
uniform float normal_strength = 1.0;
uniform float body_glow = 0.12;
uniform int ssr_steps = 16;
uniform float reflection_strength = 1.0;

// Wave statistics per cascade (xx, zz and xz of the mean square slope, in world axes) and the sea's height spread.
uniform vec4 slope_xx = vec4(0.0);
uniform vec4 slope_zz = vec4(0.0);
uniform vec4 slope_xz = vec4(0.0);
uniform float height_rms = 1.0;
uniform float slope_filtering = 1.0;
uniform float crest_scatter = 1.0;
uniform float glitter = 0.6;
uniform vec3 sun_dir = vec3(0.0, 1.0, 0.0); // World space, towards the sun.
uniform float sun_visible = 0.0;
uniform float caustics = 1.0;
uniform vec3 crest_color : source_color = vec3(0.10, 0.62, 0.45);

// The shore: the ground under the sea (R height, GB slope, A 1 where known), and the waves that run on it (R height, GB
// how far the crests lean, A foam), over a window of the world that starts at shore_rect.xy and is 1 / shore_rect.z wide.
uniform sampler2D shore_ground : filter_linear, repeat_disable;
uniform sampler2D shore_wave : filter_linear, repeat_disable;
uniform vec4 shore_rect = vec4(0.0);
uniform float shore_texel = 1.0;
uniform float shore_foam_gain = 1.0;

varying vec2 v_grid;
varying float v_height;
// Handed from fragment() to light().
varying vec3 l_cov;
varying float l_foam;
varying float l_crest;

// Where cascade c's tile starts, in tiles. The FFT's texel i holds the sea at i / N of a tile but a texture lookup of
// i / N lands between texels i - 1 and i, so the half texel is added: without it the drawn sea sits half a texel
// (0.8 m on the 400 m tile) away from where OceanSpectrum, and so the floating bodies, say it is.
vec2 cascade_offset(int c) {
	return vec2(0.37, 0.61) * float(c) + vec2(0.5 * inv_resolution);
}

// 1 where the sea's own waves keep their size, less in the shallows where the shore waves take over (water_shore.glsl).
float sea_weight(float depth) {
	return mix(0.15, 1.0, smoothstep(0.2, 2.5, depth));
}

void vertex() {
	vec2 cam = INV_VIEW_MATRIX[3].xz;
	float s = UV2.x;
	vec2 o = floor(cam / s + 0.5) * s;
	vec2 p = o + VERTEX.xz * s;
	// Vertices on the hole's edge move onto the finer ring's edge, which was snapped to half this spacing.
	if (UV.x != 0.0 || UV.y != 0.0) {
		float fs = s * 0.5;
		vec2 fine_o = floor(cam / fs + 0.5) * fs;
		vec2 d = fine_o - o;
		p += vec2(UV.x != 0.0 ? d.x : 0.0, UV.y != 0.0 ? d.y : 0.0);
	}
	float dist = length(p - cam);
	float s_eff = max(dist * lod_scale, base_spacing);
	vec3 disp = vec3(0.0);
	for (int c = 0; c < cascade_count; c++) {
		float w = smoothstep(6.0, 16.0, cascade_len[c] / s_eff);
		if (w > 0.0) {
			disp += textureLod(ocean_disp, vec3(p / cascade_len[c] + cascade_offset(c), float(c)), 0.0).xyz * w;
		}
	}
	vec2 suv = (p - shore_rect.xy) * shore_rect.z;
	if (shore_rect.w > 0.5 && min(suv.x, suv.y) > 0.0 && max(suv.x, suv.y) < 1.0) {
		float edge = smoothstep(0.0, 0.06, min(min(suv.x, suv.y), min(1.0 - suv.x, 1.0 - suv.y)));
		vec4 gt = textureLod(shore_ground, suv, 0.0);
		float depth = MODEL_MATRIX[3].y - gt.r;
		disp *= mix(1.0, sea_weight(depth), edge * step(0.99, gt.a));
		vec4 wv = textureLod(shore_wave, suv, 0.0);
		disp += vec3(wv.g, wv.r, wv.b) * edge;
	}
	v_grid = p;
	v_height = disp.y;
	VERTEX = vec3(p.x + disp.x, disp.y, p.y + disp.z);
	// The capture that finds the ground (see WaterSurface3D) is not a view of the water: draw nothing into it.
	if ((CAMERA_VISIBLE_LAYERS & 0x40000000u) != 0u) {
		VERTEX = vec3(0.0, 1.0e8, 0.0);
	}
}

float lin_depth(vec2 uv, float d, mat4 inv_proj) {
	vec4 v = inv_proj * vec4(uv * 2.0 - 1.0, d, 1.0);
	return -(v.z / v.w);
}

// A web of bright filaments, the pattern that a wavy surface focuses sunlight into: four folded sine fields whose
// reciprocal lengths pile up on the lines where they cross (after Dave Hoskins' water turbulence). Two layers drifting
// the opposite way, multiplied, give the shimmer; each colour reads the pattern at a slightly different scale, which
// puts the fringes on its edges. The curvature of the real waves is not used: its second derivative from a texture is
// all noise below a metre of depth.
float caustic_layer(vec2 uv, float t) {
	vec2 p = mod(uv * 6.28318530718, 6.28318530718) - 250.0;
	vec2 i = p;
	float c = 1.0;
	for (int n = 0; n < 4; n++) {
		float tt = t * (1.0 - 3.5 / float(n + 1));
		i = p + vec2(cos(tt - i.x) + sin(tt + i.y), sin(tt - i.y) + cos(tt + i.x));
		c += 1.0 / length(vec2(p.x / (sin(i.x + tt) * 200.0), p.y / (cos(i.y + tt) * 200.0)));
	}
	c /= 4.0;
	c = 1.17 - pow(c, 1.4);
	return pow(abs(c), 8.0);
}

// The sun's light on the seabed at world position `seabed`, `depth` below the surface. The sun ray that lands there
// came through the surface at q, so the pattern is laid out along the refracted ray, not straight down; its cells grow
// with depth, as the light spreads out the further it travels.
vec3 caustic_gain(vec3 seabed, float depth, float t) {
	vec3 tr = refract(-sun_dir, vec3(0.0, 1.0, 0.0), 0.7519);
	vec2 q = seabed.xz - tr.xz * (depth / max(-tr.y, 0.2));
	float cell = 0.5 + depth * 0.1;
	vec3 r = vec3(0.0);
	for (int ch = 0; ch < 3; ch++) {
		vec2 u = q / cell + vec2(float(ch) - 1.0, 0.0) * 0.035;
		r[ch] = caustic_layer(u * 0.33 + vec2(0.0, t * 0.02), t * 0.9) * 0.5 + caustic_layer(u * 0.43 - vec2(t * 0.017, 0.0) + 7.3, t * 0.7 + 3.0) * 0.5;
	}
	return clamp(vec3(0.8) + r * 3.4, vec3(0.0), vec3(6.0));
}

float hash21(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x), mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}

void fragment() {
	vec2 p = v_grid;
	vec2 fw = fwidth(p);
	float pix = max(max(fw.x, fw.y), 1e-4);

	// The slopes and foam of every cascade that the pixel can still resolve. What it cannot resolve is not lost: the
	// waves of a cascade that fades out stay in the surface as slope variance, which widens the highlight and roughens
	// the sky's reflection instead of sparkling (the energy that fades from the slopes, w^2, is what moves over).
	vec2 slope = vec2(0.0);
	float foam = 0.0;
	vec3 lost_cov = vec3(0.0);
	// The reflection reads a smoother normal than the shading does: a ray per pixel through the finest ripples is the
	// noise that an anti-aliasing pass has to clean up, so it uses the waves the pixel covers at least four times.
	vec2 slope_r = vec2(0.0);
	vec3 lost_r = vec3(0.0);
	float jac = 0.0;
	for (int c = 0; c < cascade_count; c++) {
		vec4 n = texture(ocean_norm, vec3(p / cascade_len[c] + cascade_offset(c), float(c)));
		float texel = cascade_len[c] * inv_resolution;
		float w = 1.0 - smoothstep(0.7, 2.0, pix / texel);
		slope += n.xy * w;
		foam += n.z * w;
		jac += (n.w - 1.0) * w;
		float wr = 1.0 - smoothstep(0.15, 0.5, pix / texel);
		slope_r += n.xy * wr;
		lost_r += (1.0 - wr * wr) * vec3(slope_xx[c], slope_zz[c], slope_xz[c]);
		lost_cov += (1.0 - w * w) * vec3(slope_xx[c], slope_zz[c], slope_xz[c]);
	}
	// The shore: the sea's own waves shrink in the shallows, and the shore waves add their slope and their foam.
	vec2 shore_slope = vec2(0.0);
	float shore_foam_here = 0.0;
	vec2 shore_uv = (p - shore_rect.xy) * shore_rect.z;
	if (shore_rect.w > 0.5 && min(shore_uv.x, shore_uv.y) > 0.0 && max(shore_uv.x, shore_uv.y) < 1.0) {
		float edge = smoothstep(0.0, 0.06, min(min(shore_uv.x, shore_uv.y), min(1.0 - shore_uv.x, 1.0 - shore_uv.y)));
		vec4 gt = textureLod(shore_ground, shore_uv, 0.0);
		float fwt = mix(1.0, sea_weight(MODEL_MATRIX[3].y - gt.r), edge * step(0.99, gt.a));
		slope *= fwt;
		slope_r *= fwt;
		foam *= fwt;
		lost_cov *= fwt * fwt;
		lost_r *= fwt * fwt;
		float du = shore_texel * shore_rect.z;
		float hr = textureLod(shore_wave, shore_uv + vec2(du, 0.0), 0.0).r;
		float hl = textureLod(shore_wave, shore_uv - vec2(du, 0.0), 0.0).r;
		float hu = textureLod(shore_wave, shore_uv + vec2(0.0, du), 0.0).r;
		float hd = textureLod(shore_wave, shore_uv - vec2(0.0, du), 0.0).r;
		shore_slope = vec2(hr - hl, hu - hd) / (2.0 * shore_texel) * edge;
		shore_foam_here = textureLod(shore_wave, shore_uv, 0.0).a * edge * shore_foam_gain;
		slope += shore_slope;
		slope_r += shore_slope;
		foam += shore_foam_here * 0.7;
	}
	slope *= normal_strength;
	slope_r *= normal_strength;
	// Slope variance the surface shows beyond what its normal resolves, plus the little that sits below the finest
	// cascade (the waves smaller than a texel of it), and the sun's own width.
	vec3 cov = lost_cov * (normal_strength * normal_strength) * slope_filtering + vec3(0.0003, 0.0003, 0.0);
	float alpha_b = sqrt(cov.x + cov.y);
	vec3 nw = normalize(vec3(-slope.x, 1.0, -slope.y));
	vec3 nv = normalize((VIEW_MATRIX * vec4(nw, 0.0)).xyz);
	NORMAL = nv;
	vec3 V = normalize(-VERTEX);
	if (!FRONT_FACING) {
		// Seen from below: a window onto what is above, squeezed into the angle where light can leave the water, and
		// beyond it a mirror of the water itself (total internal reflection).
		vec3 nd = -nv;
		NORMAL = nd;
		float cosi = clamp(dot(nd, V), 0.0, 1.0);
		float sin_t2 = 1.7689 * (1.0 - cosi * cosi);
		float cos_t = sqrt(max(1.0 - sin_t2, 0.0));
		// Past the critical angle cos_t is 0 and the Schlick term is exactly 1, so no branch is needed. With the pow inside
		// a ternary, NVIDIA's native Vulkan compile gave another fres_u near the critical angle (a green band of the sky
		// through the underside of the surface); lavapipe and the web agree without it (TASKS.md 3, trap 151-a).
		float fres_u = 0.02 + 0.98 * pow(1.0 - cos_t, 5.0);
		vec3 t = refract(-V, nd, 1.33);
		vec2 off = (t.xy - (-V).xy) * 0.5;
		vec2 buv = clamp(SCREEN_UV + vec2(off.x, -off.y), vec2(0.001), vec2(0.999));
		vec3 above = textureLod(screen_tex, buv, 1.0).rgb;
		vec3 mirror = mix(shallow_color, deep_color, 0.7) * (0.35 + 0.65 * smoothstep(0.0, 1.0, cosi));
		ALBEDO = vec3(0.0);
		EMISSION = above * (1.0 - fres_u) * 0.85 + mirror * fres_u;
		METALLIC = 0.0;
		ROUGHNESS = 0.1;
		SPECULAR = 0.0;
		ALPHA = 1.0;
	} else {
	float ndv = clamp(dot(nv, V), 0.0, 1.0);
	// Schlick with the grazing end lowered by roughness (Lagarde): a rough surface shadows itself at the horizon.
	float fres = 0.02 + (max(1.0 - alpha_b, 0.02) - 0.02) * pow(1.0 - ndv, 5.0);

	// What lies under the water, bent by the surface, and how thick the water in front of it is.
	float surf_depth = -VERTEX.z;
	vec2 suv = SCREEN_UV;
	float scene_d0 = lin_depth(suv, texture(depth_tex, suv).r, INV_PROJECTION_MATRIX);
	float thick0 = clamp(scene_d0 - surf_depth, 0.0, 1000.0);
	// The bend is the tilt of this surface against undisturbed water, as seen from this camera: the view space normal of
	// flat water is not zero once the camera pitches, and offsetting by nv.xy itself shifted the whole refracted picture.
	// The bend also fades out towards the screen edges, where there is nothing further out to read.
	vec3 nv_flat = normalize((VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz);
	vec2 edge_d = min(suv, 1.0 - suv);
	float edge_fade = smoothstep(0.0, 0.12, min(edge_d.x, edge_d.y));
	vec2 ruv = suv + (nv.xy - nv_flat.xy) * edge_fade * refraction_strength * clamp(thick0, 0.0, 2.0) / max(surf_depth * 0.05, 1.0);
	ruv = clamp(ruv, vec2(0.001), vec2(0.999));
	float raw1 = texture(depth_tex, ruv).r;
	float scene_d1 = lin_depth(ruv, raw1, INV_PROJECTION_MATRIX);
	if (scene_d1 < surf_depth) {
		ruv = suv;
		raw1 = texture(depth_tex, ruv).r;
		scene_d1 = scene_d0;
	}
	float thick = clamp(scene_d1 - surf_depth, 0.0, 1000.0);
	float path = thick * length(VERTEX) / max(surf_depth, 0.001);
	vec3 bg = textureLod(screen_tex, ruv, clamp(log2(1.0 + path * 0.5), 0.0, 5.0)).rgb;
	// Caustics on whatever lies under the water, found from the depth buffer.
	if (caustics > 0.0 && sun_visible > 0.0 && thick > 0.05) {
		vec4 sv = INV_PROJECTION_MATRIX * vec4(ruv * 2.0 - 1.0, raw1, 1.0);
		vec3 seabed = (INV_VIEW_MATRIX * vec4(sv.xyz / sv.w, 1.0)).xyz;
		float surf_y = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).y;
		float depth = max(surf_y - seabed.y, 0.0);
		float k = caustics * sun_visible * (1.0 - smoothstep(4.0, 16.0, depth)) * exp(-depth * 0.12) * smoothstep(0.05, 0.4, thick);
		if (k > 0.001 && raw1 > 1.0e-6) {
			bg *= mix(vec3(1.0), caustic_gain(seabed, depth, TIME * 0.6), k);
		}
	}
	vec3 trans = exp(-absorption * path);
	float body = 1.0 - exp(-path * scatter_rate);
	vec3 body_color = mix(shallow_color, deep_color, body);
	float crest = clamp(v_height * 0.15 + foam, 0.0, 1.0);
	body_color = mix(body_color, shallow_color * 1.4, crest * 0.3);

	// Reflections of the screen, found by marching the reflected ray against the depth buffer; the sky and the lights
	// are the engine's own specular term, which this fades out where the march found something. The march starts at a
	// different place along its first step for every pixel (the anti-aliasing resolves the pattern), a hit is refined
	// by bisection between the last two steps, and the colour is read from the screen's mip chain at a level that grows
	// with the width of the reflection cone, so a rough sea reflects a blur of the shore, not a scatter of its pixels.
	vec3 refl = vec3(0.0);
	float refl_conf = 0.0;
	if (ssr_steps > 0) {
		vec3 nr = normalize((VIEW_MATRIX * vec4(normalize(vec3(-slope_r.x, 1.0, -slope_r.y)), 0.0)).xyz);
		float alpha_r = sqrt(lost_r.x + lost_r.y) * normal_strength + 0.02;
		vec3 R = reflect(normalize(VERTEX), nr);
		if (R.z < 0.0) {
			float jitter = 0.5;
			float stride = clamp(surf_depth * 0.02, 0.3, 30.0);
			vec3 prev = VERTEX;
			vec3 pos = VERTEX + R * stride * jitter;
			for (int i = 0; i < ssr_steps; i++) {
				vec3 next = pos + R * stride;
				vec4 cp = PROJECTION_MATRIX * vec4(next, 1.0);
				if (cp.w <= 0.0) {
					break;
				}
				vec2 uv = cp.xy / cp.w * 0.5 + 0.5;
				if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) {
					break;
				}
				float sd = lin_depth(uv, texture(depth_tex, uv).r, INV_PROJECTION_MATRIX);
				float diff = -next.z - sd;
				if (diff > 0.0 && sd > 0.0) {
					if (diff < stride * 3.0 + 1.0) {
						vec3 lo = pos;
						vec3 hi = next;
						for (int j = 0; j < 5; j++) {
							vec3 mid = (lo + hi) * 0.5;
							vec4 mp = PROJECTION_MATRIX * vec4(mid, 1.0);
							vec2 muv = mp.xy / mp.w * 0.5 + 0.5;
							float msd = lin_depth(muv, texture(depth_tex, muv).r, INV_PROJECTION_MATRIX);
							if (-mid.z - msd > 0.0) {
								hi = mid;
							} else {
								lo = mid;
							}
						}
						vec4 hp = PROJECTION_MATRIX * vec4(hi, 1.0);
						vec2 huv = hp.xy / hp.w * 0.5 + 0.5;
						float travel = length(hi - VERTEX);
						float px = max(-hi.z, 0.1) * 2.0 / (PROJECTION_MATRIX[1][1] * VIEWPORT_SIZE.y);
						float lod = clamp(log2(max(alpha_r * travel * 2.0 / px, 1.0)), 0.0, 6.0);
						vec2 e = min(huv, 1.0 - huv);
						refl_conf = smoothstep(0.0, 0.1, min(e.x, e.y)) * (1.0 - float(i) / float(ssr_steps)) * (1.0 - smoothstep(0.12, 0.4, alpha_r));
						refl = textureLod(screen_tex, huv, lod).rgb;
					}
					break;
				}
				prev = pos;
				pos = next;
				stride *= 1.25;
			}
		}
	}
	refl_conf *= reflection_strength;

	// Foam: wave crests where the surface folds, and a line along the shore where the water is shallow.
	float detail = vnoise(p * 1.7 + vec2(TIME * 0.05, 0.0)) * 0.6 + vnoise(p * 6.0 - vec2(0.0, TIME * 0.1)) * 0.4;
	float wave_foam = smoothstep(0.15, 0.9, foam) * smoothstep(0.1, 0.7, detail + foam * 0.4);
	float shore_k = 1.0 - smoothstep(0.0, shore_foam_distance, thick);
	float shore = shore_k * shore_k * shore_foam * smoothstep(0.1, 0.8, vnoise(p * 2.5 + vec2(TIME * 0.2, TIME * 0.12)) + 0.15);
	float foam_mask = clamp(wave_foam + shore, 0.0, 1.0);

	vec3 lit_body = body_color * (1.0 - dot(trans, vec3(0.3333)));
	// Beckmann's alpha squared is the slope variance, GGX's roughness squared is its alpha.
	float rough = pow(max(cov.x + cov.y, 1e-6), 0.25);
	l_cov = cov;
	l_foam = foam_mask;
	// Crests are thin: a wave is thick where it is high, and thin where the Jacobian says it folds.
	float crest_height = smoothstep(0.3, 2.2, v_height / max(height_rms, 0.01));
	float pinch = smoothstep(0.0, 0.6, -jac);
	l_crest = clamp(crest_height + pinch * 0.5, 0.0, 1.0) * crest_scatter;
	ALBEDO = mix(lit_body, foam_color * (0.75 + 0.25 * detail), foam_mask);
	EMISSION = (bg * trans * (1.0 - fres) + refl * fres * refl_conf + body_color * body_glow * (1.0 - body * 0.5)) * (1.0 - foam_mask);
	METALLIC = 0.0;
	ROUGHNESS = clamp(mix(rough, 0.75, foam_mask), 0.02, 0.9);
	SPECULAR = 0.55 * min(reflection_strength, 1.0) * (1.0 - refl_conf) * (1.0 - foam_mask);
	ALPHA = clamp(thick / 0.08, 0.0, 1.0);
	}
}

// The sun's (and every other light's) contribution is computed here instead of by the engine, because the highlight of
// a sea is an anisotropic Gaussian of slopes (Cox and Munk): the covariance of the waves the pixel cannot resolve
// stretches the sun's glitter along the view direction, and stays the same from frame to frame.
void light() {
	vec3 N = NORMAL;
	vec3 V = VIEW;
	vec3 L = LIGHT;
	float nl = dot(N, L);
	float foam_k = 1.0 - l_foam;
	DIFFUSE_LIGHT += LIGHT_COLOR * ATTENUATION * max(nl, 0.0) * (1.0 / PI);
	if (nl > 0.0) {
		vec3 H = normalize(L + V);
		float nv = max(dot(N, V), 1e-3);
		float nh = max(dot(N, H), 1e-3);
		vec3 nw = normalize((INV_VIEW_MATRIX * vec4(N, 0.0)).xyz);
		vec3 hw = (INV_VIEW_MATRIX * vec4(H, 0.0)).xyz;
		vec3 t = normalize(vec3(1.0, 0.0, 0.0) - nw * nw.x);
		vec3 b = cross(t, nw);
		vec2 sl = vec2(dot(hw, t), dot(hw, b)) / nh;
		vec3 c = l_cov;
		float det = max(c.x * c.y - c.z * c.z, 1e-9);
		float q = (c.y * sl.x * sl.x - 2.0 * c.z * sl.x * sl.y + c.x * sl.y * sl.y) / det;
		float nh2 = nh * nh;
		float d = exp(-0.5 * q) / (2.0 * PI * sqrt(det) * nh2 * nh2);
		float k = sqrt(c.x + c.y) * 0.7979;
		float g = (nv / (nv * (1.0 - k) + k)) * (nl / (nl * (1.0 - k) + k));
		float vh = clamp(dot(V, H), 0.0, 1.0);
		float f = 0.02 + 0.98 * pow(1.0 - vh, 5.0);
		// A sea's glitter is far brighter than anything else in view; rolling it off softly keeps the path luminous without
		// a white slab, and keeps its sparkle (the ratio between its bright and dim parts) from clipping.
		vec3 spec = LIGHT_COLOR * ATTENUATION * (d * g * f / (4.0 * nv)) * glitter;
		SPECULAR_LIGHT += spec / (vec3(1.0) + spec * 0.4) * foam_k;
	}
	// Light that comes through a thin crest towards the eye: the sun behind the wave, the normal bending the lobe.
	float through = pow(clamp(dot(V, -(L + N * 0.6)), 0.0, 1.0), 3.0);
	SPECULAR_LIGHT += LIGHT_COLOR * ATTENUATION * crest_color * (through * l_crest * foam_k * (1.0 / PI));
}
)GDSHADER";

// What a WaterSurface3D draws where it cannot run the simulation (Mobile, Compatibility, the web, or the switch off):
// a flat plane, shaded from three scrolling sine ripples.
static const char *fallback_shader_code = R"GDSHADER(
shader_type spatial;
render_mode blend_mix, depth_draw_always, cull_back, no_wetness;

uniform vec3 shallow_color : source_color = vec3(0.10, 0.50, 0.52);
uniform vec3 deep_color : source_color = vec3(0.01, 0.10, 0.20);

varying vec2 v_xz;

void vertex() {
	vec2 cam = INV_VIEW_MATRIX[3].xz;
	vec2 snapped = floor(cam / 64.0) * 64.0;
	VERTEX.xz += snapped;
	v_xz = VERTEX.xz;
}

void fragment() {
	vec2 p = v_xz;
	float t = TIME;
	vec2 slope = vec2(0.0);
	slope += vec2(0.8, 0.3) * 0.020 * cos(dot(p, vec2(0.8, 0.3)) * 0.45 + t * 1.1);
	slope += vec2(-0.4, 0.9) * 0.012 * cos(dot(p, vec2(-0.4, 0.9)) * 1.1 + t * 1.7);
	slope += vec2(0.9, -0.5) * 0.006 * cos(dot(p, vec2(0.9, -0.5)) * 2.7 + t * 2.6);
	float fade = 1.0 - smoothstep(60.0, 600.0, length(VERTEX));
	vec3 nw = normalize(vec3(-slope.x * fade, 1.0, -slope.y * fade));
	NORMAL = normalize((VIEW_MATRIX * vec4(nw, 0.0)).xyz);
	float ndv = clamp(dot(NORMAL, normalize(-VERTEX)), 0.0, 1.0);
	ALBEDO = mix(deep_color, shallow_color, pow(1.0 - ndv, 3.0) * 0.4);
	METALLIC = 0.0;
	ROUGHNESS = 0.06;
	SPECULAR = 0.55;
}
)GDSHADER";

// Under the surface: a screen filling quad drawn after the water, in two passes. The multiply pass takes what the water
// absorbs out of everything seen through it and lights the sea floor with caustics; the add pass puts back the light the
// water scatters. Both rebuild the ray of every pixel and the flat plane of the surface under the camera from uniforms,
// work out how much of the ray is under water (to the depth buffer or to where it leaves the water, whichever is
// first) and do nothing for pixels whose near plane point is in the air, which is what splits the screen along the
// waterline.
static const char *underwater_shader_code = R"GDSHADER(
shader_type spatial;
render_mode unshaded, blend_mul, depth_test_disabled, depth_draw_never, cull_disabled, fog_disabled;
//UW_DEFINE

uniform sampler2D depth_tex : hint_depth_texture, filter_nearest, repeat_disable;

uniform float surf_y = 0.0;
uniform vec3 surf_n = vec3(0.0, 1.0, 0.0);
uniform vec3 absorption = vec3(0.30, 0.055, 0.035);
uniform float visibility = 1.0;
uniform float scatter_rate = 0.12;
uniform vec3 shallow_color : source_color = vec3(0.10, 0.50, 0.52);
uniform vec3 deep_color : source_color = vec3(0.01, 0.10, 0.20);
uniform float glow = 0.12;
uniform float caustic_strength = 0.8;
uniform float caustic_scale = 0.4;
uniform vec3 light_dir = vec3(0.3, -0.94, 0.2);
uniform float water_time = 0.0;

void vertex() {
	POSITION = vec4(VERTEX.xy, 1.0, 1.0);
}

float caustic(vec2 p, float t) {
	float c = 0.0;
	vec2 q = p;
	for (int i = 0; i < 3; i++) {
		float fi = float(i);
		q += 0.75 * vec2(sin(q.y * 1.37 + t * 0.9 + fi * 2.1), cos(q.x * 1.19 - t * 0.8 + fi * 1.3));
		float r = 1.0 - abs(sin(q.x + fi) * sin(q.y * 0.93 + 0.7 * fi));
		c += pow(r, 8.0);
	}
	return c * 0.95;
}

void fragment() {
	vec3 cam = INV_VIEW_MATRIX[3].xyz;
	float d = texture(depth_tex, SCREEN_UV).r;
	vec4 vf = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, d, 1.0);
	vec3 wpos = (INV_VIEW_MATRIX * vec4(vf.xyz / vf.w, 1.0)).xyz;
	vec4 vn = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, 1.0, 1.0);
	vec3 npos = (INV_VIEW_MATRIX * vec4(vn.xyz / vn.w, 1.0)).xyz;

	vec3 plane_pt = vec3(cam.x, surf_y, cam.z);
	float t_near = length(npos - cam);
	vec3 dir = (npos - cam) / max(t_near, 1e-4);
	float t_end = length(wpos - cam);
	float s0 = dot(cam - plane_pt, surf_n);
	float s_near = dot(npos - plane_pt, surf_n);
	float dn = dot(dir, surf_n);
	float t_s = dn > 1e-4 ? -s0 / dn : 1e9;
	float wet = s_near <= 0.0 ? 1.0 : 0.0;
	float L = max(min(t_end, t_s) - t_near, 0.0) * wet;
	vec3 trans = exp(-absorption * visibility * L);

#ifdef UW_ADD
	float cam_depth = max(-s0, 0.0);
	vec3 body = mix(shallow_color, deep_color, 0.6 * (1.0 - exp(-cam_depth * 0.08)));
	vec3 light = max(exp(-absorption * visibility * cam_depth * 0.5), vec3(0.12));
	vec3 scatter = body * light * (1.0 - exp(-L * scatter_rate * 2.0)) * (0.6 + glow);
	ALBEDO = scatter * wet;
	ALPHA = 1.0;
#else
	vec3 gain = vec3(1.0);
	if (wet > 0.5 && t_end < t_s && d > 0.0 && caustic_strength > 0.0) {
		float fd = max(-dot(wpos - plane_pt, surf_n), 0.0);
		vec3 nf = normalize(cross(dFdx(wpos), dFdy(wpos)));
		if (dot(nf, cam - wpos) < 0.0) {
			nf = -nf;
		}
		float ndl = max(dot(nf, -normalize(light_dir)), 0.0);
		vec2 cp = (wpos.xz - wpos.y * (normalize(light_dir).xz / min(normalize(light_dir).y, -0.05))) * caustic_scale;
		float c = caustic(cp, water_time);
		float reach = exp(-absorption.g * visibility * fd * 0.6) * smoothstep(0.0, 0.6, fd);
		gain = vec3(max(1.0 + caustic_strength * (c - 0.4) * ndl * reach, 0.5));
	}
	ALBEDO = mix(vec3(1.0), trans * gain, wet);
	ALPHA = 1.0;
#endif
}
)GDSHADER";

const char *water_get_surface_shader_code() {
	return water_shader_code;
}

String water_shader_code_without_fog(const String &p_surface_code) {
	return p_surface_code.replace_first("render_mode ", "render_mode fog_disabled, ");
}

const char *water_get_fallback_shader_code() {
	return fallback_shader_code;
}

String water_get_underwater_shader_code(bool p_add_pass) {
	// The two passes are one source: the multiply flavour is the shader as written, the add flavour switches on UW_ADD.
	if (p_add_pass) {
		return String(underwater_shader_code).replace("//UW_DEFINE", "#define UW_ADD").replace("blend_mul", "blend_add");
	}
	return String(underwater_shader_code).replace("//UW_DEFINE", "");
}
