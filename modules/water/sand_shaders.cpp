/**************************************************************************/
/*  sand_shaders.cpp                                                      */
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

#include "sand_shaders.h"

// The shader of SandMaterial3D (see TASKS.md section 2.84).
static const char *sand_shader_code = R"GDSHADER(
shader_type spatial;
render_mode cull_back, no_wetness;

// Beach sand that the sea wets. The water module publishes how far the sea has reached as global shader parameters
// (see WaterSurface3D): the sand below the highest recent water is wet, the sand the sea has just left is glossy, and
// a lace of foam stays at the edge. Dry sand has wind ripples and a few glints.

global uniform sampler2D water_shore_swash;
global uniform vec4 water_shore_rect;
global uniform float water_sea_level;

group_uniforms albedo;
uniform vec3 dry_color : source_color = vec3(0.80, 0.68, 0.48);
uniform vec3 dry_tint : source_color = vec3(0.70, 0.58, 0.42);
uniform sampler2D albedo_texture : source_color, filter_linear_mipmap, repeat_enable, hint_default_white;
uniform float texture_scale = 0.25;
uniform float tint_scale = 0.07;
group_uniforms;

group_uniforms wetness;
uniform float wetness_override : hint_range(0.0, 1.0) = 0.0;
uniform float darkening = 0.62;
uniform float porosity = 1.0;
uniform float wet_roughness = 0.5;
uniform float dry_roughness = 0.95;
uniform float film_gloss = 1.0;
uniform float edge_softness = 0.07;
uniform float foam_residue = 1.0;
group_uniforms;

group_uniforms detail;
uniform float ripple_strength = 1.0;
uniform float ripple_wavelength = 0.16;
uniform float wind_direction = 20.0;
uniform float grain_strength = 0.5;
uniform float detail_fade = 30.0;
uniform float glint_strength = 1.0;
group_uniforms;

varying vec3 v_world;
varying float l_film;
varying float l_dry;
varying float l_glint;

float hash21(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

vec2 hash22(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.xx + p3.yz) * p3.zy);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x), mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}

float fbm(vec2 p) {
	return vnoise(p) * 0.5 + vnoise(p * 2.03 + 11.7) * 0.25 + vnoise(p * 4.1 + 5.3) * 0.125 + vnoise(p * 8.3 + 2.9) * 0.0625;
}

// The height of the ripples that wind leaves on dry sand: crests across the wind, bent and broken by noise, so no two
// look alike and nothing repeats.
float ripple_height(vec2 p, vec2 wind) {
	vec2 across = vec2(-wind.y, wind.x);
	float warp = fbm(p * 0.35) * 3.0 + fbm(p * 1.3 + 4.0) * 0.8;
	float phase = dot(p, wind) / ripple_wavelength * 6.2831853 + warp * 2.5;
	float r = sin(phase);
	// Crests are sharper than troughs, and they come and go along their length.
	r = r * 0.5 + 0.5;
	r = r * r * (3.0 - 2.0 * r);
	float breakup = smoothstep(0.25, 0.75, fbm(p * 0.8 + across * 3.0));
	return r * breakup * ripple_wavelength * 0.06;
}

// What the sea has done to this spot: x how wet (0 dry, 1 soaked), y how fresh (a film of water still draining), z foam
// left at the edge.
vec3 sea_state(vec3 wpos, float noise) {
	if (wetness_override >= 1.0) {
		return vec3(1.0, 0.0, 0.0);
	}
	vec3 r = vec3(wetness_override, 0.0, 0.0);
	if (water_shore_rect.w > 0.5) {
		vec2 uv = (wpos.xz - vec2(water_shore_rect.x, water_shore_rect.y)) * water_shore_rect.z;
		if (min(uv.x, uv.y) > 0.0 && max(uv.x, uv.y) < 1.0) {
			vec4 s = textureLod(water_shore_swash, uv, 0.0);
			float y = wpos.y - water_sea_level;
			float peak = s.r + (noise - 0.5) * 0.035;
			float wet = 1.0 - smoothstep(-edge_softness, 0.0, y - peak);
			float above_now = y - s.g;
			// A film of water stays on sand the sea has just left, and thins as the sand dries.
			float film = wet * (1.0 - smoothstep(0.0, 0.12, above_now)) * step(0.0, above_now + 0.02);
			// Foam is left in a thin band at the top of the swash where the water has gone back down.
			float edge = smoothstep(0.0, 0.035, peak - y) * (1.0 - smoothstep(0.035, 0.1, peak - y));
			float gone = smoothstep(0.0, 0.08, s.g < peak - 0.02 ? 1.0 : 0.0);
			r = vec3(max(r.x, wet), film, edge * gone);
		}
	}
	return r;
}

void vertex() {
	v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	vec3 wpos = v_world;
	float dist = length(VERTEX);
	float far_fade = 1.0 - smoothstep(detail_fade * 0.5, detail_fade, dist);
	float n_edge = fbm(wpos.xz * 1.7);
	vec3 st = sea_state(wpos, n_edge);
	float wet = st.x;
	float film = st.y * film_gloss;

	// Albedo: broad tinted patches, and the grain.
	float patch = fbm(wpos.xz * tint_scale);
	vec3 base = mix(dry_color, dry_tint, smoothstep(0.35, 0.7, patch));
	base *= texture(albedo_texture, wpos.xz * texture_scale).rgb;
	float grain = vnoise(wpos.xz * 90.0) * 0.5 + vnoise(wpos.xz * 37.0) * 0.5;
	base *= 1.0 + (grain - 0.5) * 0.18 * grain_strength * far_fade;

	// Porosity: wet sand scatters its light deeper and loses much of it (Lagarde, Jensen et al.): the albedo goes down
	// as a power, and a little more saturated.
	float k = wet * porosity;
	vec3 wet_base = pow(base, vec3(1.0 + 1.1 * darkening)) * (1.0 - 0.18 * darkening);
	vec3 albedo = mix(base, wet_base, k);

	// Foam left behind: a lace of white at the edge of the swash.
	float lace = smoothstep(0.52, 0.72, vnoise(wpos.xz * 14.0) * 0.6 + vnoise(wpos.xz * 33.0) * 0.4);
	float foam = st.z * lace * foam_residue;
	albedo = mix(albedo, vec3(0.92, 0.94, 0.95), foam * 0.85);

	// The ripples: strongest where the sand is dry, flat and open; the sea smooths them.
	vec3 nrm = vec3(0.0, 0.0, 1.0);
	float slope_mask = 1.0;
	vec3 geo_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	slope_mask = smoothstep(0.80, 0.97, geo_n.y);
	float amp = ripple_strength * (1.0 - smoothstep(0.1, 0.8, wet)) * slope_mask * far_fade;
	if (amp > 0.001 || grain_strength > 0.0) {
		vec2 wind = vec2(cos(radians(wind_direction)), sin(radians(wind_direction)));
		float e = 0.01;
		float h0 = ripple_height(wpos.xz, wind) * amp;
		float hx = ripple_height(wpos.xz + vec2(e, 0.0), wind) * amp;
		float hz = ripple_height(wpos.xz + vec2(0.0, e), wind) * amp;
		float g0 = vnoise(wpos.xz * 160.0);
		float gx = vnoise((wpos.xz + vec2(e * 0.2, 0.0)) * 160.0);
		float gz = vnoise((wpos.xz + vec2(0.0, e * 0.2)) * 160.0);
		vec2 d = vec2(hx - h0, hz - h0) / e + vec2(gx - g0, gz - g0) / (e * 0.2) * 0.012 * grain_strength * far_fade * (1.0 - wet * 0.8);
		// Back to a surface normal in the tangent space: x east, y north, z up.
		nrm = normalize(vec3(-d.x, -d.y, 1.0));
	}
	// Water on the surface flattens it.
	nrm = normalize(mix(nrm, vec3(0.0, 0.0, 1.0), clamp(film * 0.9 + wet * 0.3, 0.0, 1.0)));
	// The normal is in world axes (x, z, y), so the ripples work on a beach whatever its mesh.
	vec3 nw = vec3(nrm.x, nrm.z, nrm.y);
	// Bend the geometric normal by the detail, not replace it.
	vec3 perturbed = normalize(geo_n + vec3(nw.x, 0.0, nw.z) * 1.0);
	NORMAL = normalize((VIEW_MATRIX * vec4(perturbed, 0.0)).xyz);

	ALBEDO = albedo;
	ROUGHNESS = mix(mix(dry_roughness, wet_roughness, wet), 0.1, clamp(film, 0.0, 1.0));
	ROUGHNESS = mix(ROUGHNESS, 0.9, foam);
	SPECULAR = 0.5;
	l_film = clamp(film, 0.0, 1.0);
	l_dry = (1.0 - wet) * far_fade;
	l_glint = glint_strength;
}

// Lit here (not by the engine) so the glints can be added: a diffuse term, a GGX highlight (sharper where the sand is wet
// and glossy), and, on dry sand near the eye, the few grains whose faces happen to catch the light.
void light() {
	float nl = max(dot(NORMAL, LIGHT), 0.0);
	DIFFUSE_LIGHT += LIGHT_COLOR * ATTENUATION * nl * (1.0 / PI);
	if (nl > 0.0) {
		vec3 H = normalize(LIGHT + VIEW);
		float nh = max(dot(NORMAL, H), 1e-3);
		float nv = max(dot(NORMAL, VIEW), 1e-3);
		float a = max(ROUGHNESS * ROUGHNESS, 0.004);
		float a2 = a * a;
		float dd = nh * nh * (a2 - 1.0) + 1.0;
		float D = a2 / (PI * dd * dd);
		float k = (ROUGHNESS + 1.0) * (ROUGHNESS + 1.0) / 8.0;
		float G = (nl / (nl * (1.0 - k) + k)) * (nv / (nv * (1.0 - k) + k));
		float vh = clamp(dot(VIEW, H), 0.0, 1.0);
		float F0 = mix(0.035, 0.02, l_film);
		float F = F0 + (1.0 - F0) * pow(1.0 - vh, 5.0);
		SPECULAR_LIGHT += LIGHT_COLOR * ATTENUATION * (D * G * F / (4.0 * nv));
		// Glints: grains a few millimetres across, each with its own tilt; a grain shines when the half vector is
		// inside its face. Cells shrink to nothing at a distance (the fade), where they would only sparkle.
		if (l_dry > 0.0 && l_glint > 0.0) {
			vec3 hw = normalize((INV_VIEW_MATRIX * vec4(H, 0.0)).xyz);
			vec2 cell = floor(v_world.xz / 0.004);
			vec2 r = hash22(cell);
			float present = step(0.82, hash21(cell + 17.0));
			vec3 gn = normalize(vec3((r.x - 0.5) * 1.4, 1.0, (r.y - 0.5) * 1.4));
			float align = pow(clamp(dot(gn, hw), 0.0, 1.0), 900.0);
			SPECULAR_LIGHT += LIGHT_COLOR * ATTENUATION * nl * present * align * l_dry * l_glint * 0.9;
		}
	}
}
)GDSHADER";

const char *sand_get_shader_code() {
	return sand_shader_code;
}
