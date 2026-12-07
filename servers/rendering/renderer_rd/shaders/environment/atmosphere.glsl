#[compute]

#version 450

#VERSION_DEFINES

// A physically based atmosphere after Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering
// Technique" (EGSR 2020): a transmittance LUT, a multiple scattering LUT, a sky-view LUT and an aerial perspective
// froxel volume. All distances here are kilometers from the planet's center, the planet's up is world +Y, and every
// luminance is per unit of sun illuminance: the renderer multiplies in the sun's colour and energy when it reads them.
//
// One pass per define: MODE_TRANSMITTANCE, MODE_MULTISCATTER, MODE_SKYVIEW, MODE_AERIAL (and, for shafts, SHAFTS with SEGMENTS, then COMBINE). See environment/atmosphere.cpp.

#define PI 3.14159265359

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0, std140) uniform AtmosphereData {
	vec4 rayleigh_scattering; // rgb: scattering per km at sea level, a: exponential falloff per km (negative).
	vec4 mie_scattering; // rgb, a: exponential falloff per km.
	vec4 mie_extinction; // rgb, a: the phase function's anisotropy g.
	vec4 ozone_extinction; // rgb: extinction per km at the ozone layer's peak, a: the planet's radius.
	vec4 ground_albedo; // rgb, a: the atmosphere's top radius.
	vec4 sun; // xyz: the direction toward the sun, w: the camera's distance from the planet's center.
	vec4 cam_right; // xyz: the camera's x axis in the world, w: kilometers per world meter along a view ray.
	vec4 cam_up; // xyz, w: the depth in meters the aerial perspective volume covers.
	vec4 cam_back; // xyz, w: exponent of the volume's depth distribution (a lookup is pow(depth / length, exponent)).
	vec4 steps; // x: sky-view steps, y: aerial perspective steps per slice, z: the sun disc's angular radius, w: the shafts' strength.
	mat4 view_inv_projection;
	vec4 extra; // x: the sun's slot in the directional light buffer.
}
atm;

#define BOTTOM_RADIUS atm.ozone_extinction.a
#define TOP_RADIUS atm.ground_albedo.a

#ifdef MODE_AERIAL
layout(set = 1, binding = 0, rgba16f) uniform restrict writeonly image3D dest;
#else
layout(set = 1, binding = 0, rgba16f) uniform restrict writeonly image2D dest;
#endif

#ifdef SHAFTS
// The aerial perspective volume with the sun's shadows in it: the directional light buffer and its shadow atlas, as the
// volumetric fog reads them (volumetric_fog_process.glsl).
#include "../light_data_inc.glsl"

layout(set = 3, binding = 0, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;
layout(set = 3, binding = 1) uniform texture2D directional_shadow_depth_atlas;
layout(set = 3, binding = 2) uniform sampler depth_sampler;

// Higher values make light fade out sooner when something shadows it, as in the volumetric fog.
const float INV_FOG_FADE = 10.0;

float texture_linear_depth(texture2D p_tex, vec2 p_uv) {
	vec2 size = vec2(textureSize(sampler2D(p_tex, depth_sampler), 0));
	vec2 f = fract(p_uv * size - 0.5);
	// Components: x = (u0, v1), y = (u1, v1), z = (u1, v0), w = (u0, v0).
	vec4 g = textureGather(sampler2D(p_tex, depth_sampler), p_uv, 0);
	return mix(mix(g.w, g.z, f.x), mix(g.x, g.y, f.x), f.y);
}

// How much of the sun reaches a point of the air: 1 in the light, less in a shadow. p is in kilometers from the planet's
// center, the camera at (0, r, 0) and the axes the world's, so p minus the camera is a world offset.
float sun_shadow(vec3 p) {
	uint index = uint(atm.extra.x);
	float opacity = directional_lights.data[index].shadow_opacity;
	// A shadow the cascades do not hold (a ray traced one, or a clipmap's) leaves the haze as it was.
	if (opacity <= 0.001 || directional_lights.data[index].rt_shadow != 0u) {
		return 1.0;
	}
	vec3 rel = (p - vec3(0.0, atm.sun.w, 0.0)) / atm.cam_right.w; // meters
	vec3 view_pos = vec3(dot(rel, atm.cam_right.xyz), dot(rel, atm.cam_up.xyz), dot(rel, atm.cam_back.xyz));
	float depth_z = -view_pos.z;
	if (depth_z <= 0.0) {
		return 1.0;
	}

	vec4 pssm_coord;
	float z_range;
	vec4 v = vec4(view_pos, 1.0);
	if (depth_z < directional_lights.data[index].shadow_split_offsets.x) {
		pssm_coord = directional_lights.data[index].shadow_matrix1 * v;
		z_range = directional_lights.data[index].shadow_z_range.x;
	} else if (depth_z < directional_lights.data[index].shadow_split_offsets.y) {
		pssm_coord = directional_lights.data[index].shadow_matrix2 * v;
		z_range = directional_lights.data[index].shadow_z_range.y;
	} else if (depth_z < directional_lights.data[index].shadow_split_offsets.z) {
		pssm_coord = directional_lights.data[index].shadow_matrix3 * v;
		z_range = directional_lights.data[index].shadow_z_range.z;
	} else {
		pssm_coord = directional_lights.data[index].shadow_matrix4 * v;
		z_range = directional_lights.data[index].shadow_z_range.w;
	}
	pssm_coord /= pssm_coord.w;

	float depth = texture_linear_depth(directional_shadow_depth_atlas, pssm_coord.xy);
	float shadow = exp(min(0.0, pssm_coord.z - depth) * z_range * INV_FOG_FADE);
	shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[index].fade_from, directional_lights.data[index].fade_to, view_pos.z));
	return mix(1.0 - opacity, 1.0, shadow);
}
#endif // SHAFTS

#ifndef MODE_TRANSMITTANCE
layout(set = 2, binding = 0) uniform sampler2D transmittance_lut;
#ifndef MODE_MULTISCATTER
layout(set = 2, binding = 1) uniform sampler2D multiscatter_lut;
#endif
#endif

// The nearest intersection in front of o, or -1.
float ray_sphere_nearest(vec3 o, vec3 d, float radius) {
	float b = dot(o, d);
	float c = dot(o, o) - radius * radius;
	float disc = b * b - c;
	if (disc < 0.0) {
		return -1.0;
	}
	float s = sqrt(disc);
	float t0 = -b - s;
	float t1 = -b + s;
	if (t0 > 0.0) {
		return t0;
	}
	if (t1 > 0.0) {
		return t1;
	}
	return -1.0;
}

// How much of the sun's disc shows over the planet's limb from a point p: 1 in the open, 0 in the planet's shadow, and a
// penumbra as wide as the disc is at that distance. atm.steps.z is the disc's angular radius.
float planet_sun_visibility(vec3 p, vec3 sun_dir) {
	float t_closest = -dot(p, sun_dir);
	if (t_closest <= 0.0) {
		return 1.0;
	}
	float d = sqrt(max(dot(p, p) - t_closest * t_closest, 0.0));
	float bottom = BOTTOM_RADIUS;
	float w = max(t_closest * atm.steps.z, 1e-4);
	return smoothstep(bottom - w, bottom + w, d);
}

struct MediumSample {
	vec3 scattering_rayleigh;
	vec3 scattering_mie;
	vec3 scattering;
	vec3 extinction;
};

MediumSample sample_medium(float height) {
	float density_rayleigh = exp(atm.rayleigh_scattering.a * height);
	float density_mie = exp(atm.mie_scattering.a * height);
	// The ozone layer: a tent from 10 km to 40 km, peaking at 25 km.
	float density_ozone = clamp(height < 25.0 ? height / 15.0 - 2.0 / 3.0 : -height / 15.0 + 8.0 / 3.0, 0.0, 1.0);

	MediumSample m;
	m.scattering_rayleigh = atm.rayleigh_scattering.rgb * density_rayleigh;
	m.scattering_mie = atm.mie_scattering.rgb * density_mie;
	m.scattering = m.scattering_rayleigh + m.scattering_mie;
	m.extinction = m.scattering_rayleigh + atm.mie_extinction.rgb * density_mie + atm.ozone_extinction.rgb * density_ozone;
	return m;
}

#ifdef MODE_TRANSMITTANCE

void main() {
	ivec2 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size)))) {
		return;
	}

	vec2 uv = (vec2(gl_GlobalInvocationID.xy) + 0.5) / vec2(size);
	float bottom = BOTTOM_RADIUS;
	float top = TOP_RADIUS;

	// Bruneton's parametrization: x is the distance to the top, y the height, both stretched toward the horizon.
	float h = sqrt(top * top - bottom * bottom);
	float rho = h * uv.y;
	float r = sqrt(rho * rho + bottom * bottom);
	float d_min = top - r;
	float d_max = rho + h;
	float d = d_min + uv.x * (d_max - d_min);
	float mu = d == 0.0 ? 1.0 : clamp((h * h - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);

	vec3 origin = vec3(0.0, r, 0.0);
	vec3 dir = vec3(sqrt(max(0.0, 1.0 - mu * mu)), mu, 0.0);
	float t_top = ray_sphere_nearest(origin, dir, top);

	const int STEPS = 40;
	vec3 optical_depth = vec3(0.0);
	float dt = max(t_top, 0.0) / float(STEPS);
	for (int i = 0; i < STEPS; i++) {
		vec3 p = origin + dir * ((float(i) + 0.3) * dt);
		optical_depth += sample_medium(max(length(p) - bottom, 0.0)).extinction * dt;
	}

	imageStore(dest, ivec2(gl_GlobalInvocationID.xy), vec4(exp(-optical_depth), 1.0));
}

#else // not MODE_TRANSMITTANCE

vec3 sample_transmittance(float r, float mu) {
	float bottom = BOTTOM_RADIUS;
	float top = TOP_RADIUS;
	r = clamp(r, bottom, top);
	float h = sqrt(top * top - bottom * bottom);
	float rho = sqrt(max(0.0, r * r - bottom * bottom));
	float disc = r * r * (mu * mu - 1.0) + top * top;
	float d = max(0.0, -r * mu + sqrt(max(0.0, disc)));
	float d_min = top - r;
	float d_max = rho + h;
	vec2 uv = vec2((d - d_min) / max(d_max - d_min, 1e-6), rho / h);
	return textureLod(transmittance_lut, uv, 0.0).rgb;
}

// Integrates the in-scattered light along dir from t0 to t1, adding to L and attenuating T. In multiple scattering
// mode the phase is isotropic, there is no multiple scattering term, and ms1 collects the second order factor.
void march(vec3 origin, vec3 dir, vec3 sun_dir, float t0, float t1, int steps, bool ms_mode, inout vec3 L, inout vec3 T, inout vec3 ms1) {
	float bottom = BOTTOM_RADIUS;
	float top = TOP_RADIUS;

	float cos_theta = dot(dir, sun_dir);
	float phase_rayleigh = 3.0 / (16.0 * PI) * (1.0 + cos_theta * cos_theta);
	float g = atm.mie_extinction.a;
	float k = 3.0 / (8.0 * PI) * (1.0 - g * g) / (2.0 + g * g);
	float phase_mie = k * (1.0 + cos_theta * cos_theta) / pow(max(1.0 + g * g - 2.0 * g * cos_theta, 1e-4), 1.5);

	float dt = (t1 - t0) / float(steps);
	for (int i = 0; i < steps; i++) {
		float t = t0 + (float(i) + 0.3) * dt;
		vec3 p = origin + dir * t;
		float r = clamp(length(p), bottom, top);
		MediumSample m = sample_medium(r - bottom);
		vec3 step_transmittance = exp(-m.extinction * dt);

		float mu_sun = dot(p / r, sun_dir);
		vec3 sun_transmittance = sample_transmittance(r, mu_sun);
		// The planet's shadow, with the penumbra the sun's disc makes.
		float lit = planet_sun_visibility(p, sun_dir);

		vec3 phase_scattering = ms_mode ? m.scattering * (1.0 / (4.0 * PI)) : m.scattering_rayleigh * phase_rayleigh + m.scattering_mie * phase_mie;
		vec3 S = lit * sun_transmittance * phase_scattering;
#ifdef SHAFTS
		// Light shafts: what the sun's shadow map takes from the direct light at this point of the air; the multiple
		// scattering below is the sky's and stays.
		if (!ms_mode && atm.steps.w > 0.0 && lit > 0.0) {
			S *= clamp(mix(1.0, sun_shadow(p), atm.steps.w), 0.0, 1.0);
		}
#endif
		if (!ms_mode) {
#ifndef MODE_MULTISCATTER
			vec2 ms_uv = vec2(clamp(mu_sun * 0.5 + 0.5, 0.0, 1.0), clamp((r - bottom) / (top - bottom), 0.0, 1.0));
			S += textureLod(multiscatter_lut, ms_uv, 0.0).rgb * m.scattering;
#endif
		}

		vec3 inv_extinction = 1.0 / max(m.extinction, vec3(1e-9));
		L += T * (S - S * step_transmittance) * inv_extinction;
		if (ms_mode) {
			ms1 += T * (m.scattering - m.scattering * step_transmittance) * inv_extinction;
		}
		T *= step_transmittance;
	}
}

#ifdef MODE_MULTISCATTER

void main() {
	ivec2 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size)))) {
		return;
	}
	float bottom = BOTTOM_RADIUS;
	float top = TOP_RADIUS;

	vec2 uv = (vec2(gl_GlobalInvocationID.xy) + 0.5) / vec2(size);
	float mu_sun = uv.x * 2.0 - 1.0;
	float r = clamp(bottom + uv.y * (top - bottom), bottom + 0.0005, top - 0.0005);

	vec3 sun_dir = vec3(sqrt(max(0.0, 1.0 - mu_sun * mu_sun)), mu_sun, 0.0);
	vec3 origin = vec3(0.0, r, 0.0);

	vec3 lum_total = vec3(0.0);
	vec3 fms_total = vec3(0.0);
	for (int i = 0; i < 8; i++) {
		for (int j = 0; j < 8; j++) {
			float cos_t = 1.0 - 2.0 * (float(i) + 0.5) / 8.0;
			float sin_t = sqrt(max(0.0, 1.0 - cos_t * cos_t));
			float phi = 2.0 * PI * (float(j) + 0.5) / 8.0;
			vec3 dir = vec3(sin_t * cos(phi), cos_t, sin_t * sin(phi));

			float t_bottom = ray_sphere_nearest(origin, dir, bottom);
			float t_top = ray_sphere_nearest(origin, dir, top);
			float t_max = t_bottom > 0.0 ? t_bottom : t_top;

			vec3 L = vec3(0.0);
			vec3 T = vec3(1.0);
			vec3 ms1 = vec3(0.0);
			march(origin, dir, sun_dir, 0.0, max(t_max, 0.0), 20, true, L, T, ms1);

			if (t_bottom > 0.0) {
				vec3 pg = origin + dir * t_bottom;
				vec3 n = normalize(pg);
				float ndl = clamp(dot(n, sun_dir), 0.0, 1.0);
				L += T * sample_transmittance(bottom, dot(n, sun_dir)) * ndl * atm.ground_albedo.rgb / PI;
			}
			lum_total += L;
			fms_total += ms1;
		}
	}
	// Each of the 64 directions covers 4 pi / 64 of the sphere and the phase is 1 / (4 pi).
	lum_total *= 1.0 / 64.0;
	fms_total *= 1.0 / 64.0;

	// The geometric series of every higher order of scattering (equation 9).
	vec3 result = lum_total / (1.0 - fms_total);
	imageStore(dest, ivec2(gl_GlobalInvocationID.xy), vec4(result, 1.0));
}

#endif // MODE_MULTISCATTER

#ifdef MODE_SKYVIEW

void sky_uv_to_params(vec2 uv, float r, out float view_cos, out float light_view_cos) {
	float bottom = BOTTOM_RADIUS;
	float horizon = sqrt(max(r * r - bottom * bottom, 0.0));
	float cos_beta = horizon / r;
	float beta = acos(cos_beta);
	float zenith_horizon_angle = PI - beta;

	if (uv.y < 0.5) {
		float coord = 1.0 - 2.0 * uv.y;
		coord = 1.0 - coord * coord;
		view_cos = cos(zenith_horizon_angle * coord);
	} else {
		float coord = uv.y * 2.0 - 1.0;
		coord *= coord;
		view_cos = cos(zenith_horizon_angle + beta * coord);
	}
	light_view_cos = 1.0 - 2.0 * uv.x * uv.x;
}

void main() {
	ivec2 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size)))) {
		return;
	}
	float bottom = BOTTOM_RADIUS;
	float top = TOP_RADIUS;

	vec2 uv = (vec2(gl_GlobalInvocationID.xy) + 0.5) / vec2(size);
	float r = atm.sun.w;

	float view_cos;
	float light_view_cos;
	sky_uv_to_params(uv, r, view_cos, light_view_cos);

	// The sun in the LUT's frame: azimuth zero, the zenith angle of the real sun.
	float sun_cos = clamp(atm.sun.y, -1.0, 1.0);
	vec3 sun_dir = vec3(sqrt(max(0.0, 1.0 - sun_cos * sun_cos)), sun_cos, 0.0);
	float view_sin = sqrt(max(0.0, 1.0 - view_cos * view_cos));
	vec3 dir = vec3(view_sin * light_view_cos, view_cos, view_sin * sqrt(max(0.0, 1.0 - light_view_cos * light_view_cos)));

	vec3 origin = vec3(0.0, r, 0.0);
	float t_bottom = ray_sphere_nearest(origin, dir, bottom);
	float t_top = ray_sphere_nearest(origin, dir, top);
	float t_max = t_bottom > 0.0 ? t_bottom : t_top;

	vec3 L = vec3(0.0);
	vec3 T = vec3(1.0);
	vec3 ms1 = vec3(0.0);
	march(origin, dir, sun_dir, 0.0, max(t_max, 0.0), int(atm.steps.x), false, L, T, ms1);

	float visible_space = 1.0;
	if (t_bottom > 0.0) {
		vec3 pg = origin + dir * t_bottom;
		vec3 n = normalize(pg);
		float ndl = clamp(dot(n, sun_dir), 0.0, 1.0);
		L += T * sample_transmittance(bottom, dot(n, sun_dir)) * ndl * atm.ground_albedo.rgb / PI;
		visible_space = 0.0;
	}

	// The alpha is how much of what lies beyond the atmosphere shows through.
	imageStore(dest, ivec2(gl_GlobalInvocationID.xy), vec4(L, visible_space * dot(T, vec3(1.0 / 3.0))));
}

#endif // MODE_SKYVIEW

#ifdef MODE_AERIAL

// The view ray of one column of the volume, in the world, and how far along it a slice reaches.
void aerial_column(uvec2 p_xy, uvec2 p_size, out vec3 r_dir, out float r_to_distance) {
	vec2 uv = (vec2(p_xy) + 0.5) / vec2(p_size);
	// The same unprojection the sky uses: uv is top left first, clip y runs down.
	vec4 unprojected = atm.view_inv_projection * vec4(uv * 2.0 - 1.0, 0.0, 1.0);
	vec3 view_dir = normalize(unprojected.xyz / unprojected.w);
	r_dir = normalize(view_dir.x * atm.cam_right.xyz + view_dir.y * atm.cam_up.xyz + view_dir.z * atm.cam_back.xyz);
	// A slice is a plane at a view depth, so a ray reaches it 1 / cos(angle to the view axis) further.
	r_to_distance = atm.cam_right.w / max(-view_dir.z, 1e-3);
}

// How far along the ray slice k ends: its depth, cut where the ray meets the planet.
float aerial_slice_end(int k, int p_slices, float p_to_distance, float p_t_bottom) {
	float w = (float(k) + 0.5) / float(p_slices);
	float t = atm.cam_up.w * pow(w, 1.0 / atm.cam_back.w) * p_to_distance;
	return p_t_bottom > 0.0 ? min(t, p_t_bottom) : t;
}

#ifdef COMBINE

// The second half of the shafts' volume: the segments of every slice, each marched on its own, laid end to end.
layout(set = 1, binding = 1, rgba16f) uniform restrict readonly image3D segment_scattering;
layout(set = 1, binding = 2, rgba16f) uniform restrict readonly image3D segment_transmittance;

void main() {
	ivec3 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size.xy)))) {
		return;
	}
	vec3 L = vec3(0.0);
	vec3 T = vec3(1.0);
	for (int k = 0; k < size.z; k++) {
		ivec3 pos = ivec3(gl_GlobalInvocationID.xy, k);
		L += T * imageLoad(segment_scattering, pos).rgb;
		T *= imageLoad(segment_transmittance, pos).rgb;
		imageStore(dest, pos, vec4(L, dot(T, vec3(1.0 / 3.0))));
	}
}

#elif defined(SEGMENTS)

// The first half of the shafts' volume: one thread for each slice of each column, so the long chain of dependent
// shadow map reads that marching a whole column in one thread made is a few steps long instead.
layout(set = 1, binding = 1, rgba16f) uniform restrict writeonly image3D segment_transmittance;

void main() {
	ivec3 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID, uvec3(size)))) {
		return;
	}
	vec3 dir;
	float to_distance;
	aerial_column(gl_GlobalInvocationID.xy, uvec2(size.xy), dir, to_distance);
	vec3 origin = vec3(0.0, atm.sun.w, 0.0);
	float t_bottom = ray_sphere_nearest(origin, dir, BOTTOM_RADIUS);

	int k = int(gl_GlobalInvocationID.z);
	float t = aerial_slice_end(k, size.z, to_distance, t_bottom);
	float t_prev = k == 0 ? 0.0 : aerial_slice_end(k - 1, size.z, to_distance, t_bottom);

	vec3 L = vec3(0.0);
	vec3 T = vec3(1.0);
	vec3 ms1 = vec3(0.0);
	if (t > t_prev) {
		// A shadow edge in the haze is thin: more steps through each slice than the plain volume takes.
		march(origin, dir, atm.sun.xyz, t_prev, t, max(int(atm.steps.y), 6), false, L, T, ms1);
	}
	imageStore(dest, ivec3(gl_GlobalInvocationID), vec4(L, 1.0));
	imageStore(segment_transmittance, ivec3(gl_GlobalInvocationID), vec4(T, 1.0));
}

#else

void main() {
	ivec3 size = imageSize(dest);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size.xy)))) {
		return;
	}
	vec3 dir;
	float to_distance;
	aerial_column(gl_GlobalInvocationID.xy, uvec2(size.xy), dir, to_distance);

	vec3 sun_dir = atm.sun.xyz;
	vec3 origin = vec3(0.0, atm.sun.w, 0.0);
	float t_bottom = ray_sphere_nearest(origin, dir, BOTTOM_RADIUS);

	vec3 L = vec3(0.0);
	vec3 T = vec3(1.0);
	vec3 ms1 = vec3(0.0);
	float t_prev = 0.0;
	for (int k = 0; k < size.z; k++) {
		float t = aerial_slice_end(k, size.z, to_distance, t_bottom);
		if (t > t_prev) {
			march(origin, dir, sun_dir, t_prev, t, int(atm.steps.y), false, L, T, ms1);
			t_prev = t;
		}
		imageStore(dest, ivec3(gl_GlobalInvocationID.xy, k), vec4(L, dot(T, vec3(1.0 / 3.0))));
	}
}

#endif // COMBINE, SEGMENTS

#endif // MODE_AERIAL

#endif // not MODE_TRANSMITTANCE
