/* clang-format off */
#[modes]

mode_light =
mode_shadowed_light = #define MODE_SHADOWED_LIGHT
mode_filter = #define MODE_FILTER
mode_integrate = #define MODE_INTEGRATE

#[specializations]

USE_VOLUMES = false
USE_SHADOW_ACCUM = false
USE_DIRECTIONAL_SHADOW = false
USE_SKY_AMBIENT = false
USE_AREA_LIGHTS = false
SHADOW_OMNI = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

void main() {
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

// The Compatibility renderer's volumetric fog (GLES3::VolumetricFog), after Forward+'s volumetric_fog_process.glsl.
// mode_light writes, for every cell of the grid, the light it scatters toward the camera (rgb) and its density (a), and
// blends it with the last frame's. mode_shadowed_light adds one shadowed omni or spot light's share first, mode_filter
// blurs one axis, and mode_integrate sums the cells from the camera outwards: rgb is the light gathered up to the cell,
// a the share of what is behind it that still arrives.

#include "../volumetric_fog_inc.glsl"

#define M_PI 3.14159265359

layout(location = 0) out highp vec4 frag_color;

#if defined(MODE_FILTER) || defined(MODE_INTEGRATE)

uniform highp sampler2D source_cells; // texunit:7

#ifdef MODE_FILTER
uniform highp int filter_axis;
#endif

#else // Lighting.

#define MAX_FOG_LIGHTS 128
#define INV_FOG_FADE 10.0

struct FogLight {
	highp vec4 position_inv_radius;
	mediump vec4 color_attenuation; // With the light's volumetric fog energy.
	mediump vec4 direction_spot_attenuation;
	mediump vec4 cos_angle_shadow_opacity;
};

layout(std140) uniform VolumetricFogOmniLights { // ubo:20
	FogLight omni_lights[MAX_FOG_LIGHTS];
};

layout(std140) uniform VolumetricFogSpotLights { // ubo:21
	FogLight spot_lights[MAX_FOG_LIGHTS];
};

struct FogDirectionalLight {
	mediump vec4 direction_shadow_opacity;
	mediump vec4 color_shadow_index; // The index into the sun shadows, or negative.
};

layout(std140) uniform VolumetricFogDirectionalLights { // ubo:22
	FogDirectionalLight directional_lights[MAX_FOG_DIRECTIONAL_LIGHTS];
};

#ifdef USE_VOLUMES
uniform highp sampler2D volume_scattering; // texunit:0
uniform highp sampler2D volume_emission; // texunit:1
#endif

// The global fog and the FogVolumes of a cell: the density, and what of the light is scattered and given off.
void fog_cell_medium(ivec3 p_cell, out float r_density, out vec3 r_scattering, out vec3 r_emission) {
	r_density = fog_params.base_emission_density.w;
	r_scattering = fog_params.base_scattering_ambient.rgb * fog_params.base_emission_density.w;
	r_emission = fog_params.base_emission_density.rgb * fog_params.base_emission_density.w;
#ifdef USE_VOLUMES
	ivec2 texel = fog_cell_texel(p_cell);
	vec4 scattering = texelFetch(volume_scattering, texel, 0);
	r_density += scattering.a;
	r_scattering += clamp(scattering.rgb, vec3(0.0), vec3(1.0));
	r_emission += max(texelFetch(volume_emission, texel, 0).rgb, vec3(0.0));
#endif
	r_density = max(r_density, 0.0);
}

float get_omni_attenuation(float p_distance, float p_inv_range, float p_decay) {
	float nd = p_distance * p_inv_range;
	nd *= nd;
	nd *= nd; // nd^4
	nd = max(1.0 - nd, 0.0);
	nd *= nd; // nd^2
	return nd * pow(max(p_distance, 0.0001), -p_decay);
}

float henyey_greenstein(float p_cos_theta, float p_g) {
	const float k = 0.0795774715459; // 1 / (4 * PI)
	return k * (1.0 - p_g * p_g) / (pow(1.0 + p_g * p_g - 2.0 * p_g * p_cos_theta, 1.5));
}

vec3 safe_normalize(vec3 p_v) {
	float length_squared = dot(p_v, p_v);
	return (length_squared > 1e-12) ? p_v * inversesqrt(length_squared) : vec3(0.0);
}

// What a positional light sends the cell, before shadows.
vec3 positional_light(FogLight p_light, bool p_spot, vec3 p_view_pos) {
	vec3 to_light = p_light.position_inv_radius.xyz - p_view_pos;
	float d = length(to_light);
	if (d * p_light.position_inv_radius.w >= 1.0) {
		return vec3(0.0);
	}
	float attenuation = get_omni_attenuation(d, p_light.position_inv_radius.w, p_light.color_attenuation.w);
	vec3 light_dir = safe_normalize(to_light);
	if (p_spot) {
		float cone_angle = p_light.cos_angle_shadow_opacity.x;
		float scos = max(dot(-light_dir, p_light.direction_spot_attenuation.xyz), cone_angle);
		float spot_rim = max(0.0001, (1.0 - scos) / (1.0 - cone_angle));
		attenuation *= 1.0 - pow(spot_rim, p_light.direction_spot_attenuation.w);
	}
	return p_light.color_attenuation.rgb * attenuation * henyey_greenstein(dot(light_dir, safe_normalize(p_view_pos)), fog_params.fog_z.w);
}

#ifdef MODE_SHADOWED_LIGHT

struct PositionalShadowData {
	highp mat4 shadow_matrix;
	highp vec3 light_position;
	highp float shadow_normal_bias;
	vec3 pad;
	highp float shadow_filter_step;
};

layout(std140) uniform PositionalShadows { // ubo:10
	PositionalShadowData positional_shadows[MAX_LIGHT_DATA_STRUCTS];
};

#ifdef SHADOW_OMNI
uniform highp samplerCubeShadow omni_shadow_map; // texunit:6
#else
uniform highp sampler2DShadow spot_shadow_map; // texunit:6
#endif

uniform highp int light_index;
uniform highp int shadow_index;

void main() {
	ivec3 cell;
	if (!fog_fragment_cell(cell)) {
		discard;
	}
	float density;
	vec3 scattering;
	vec3 emission;
	fog_cell_medium(cell, density, scattering, emission);
	if (density <= 0.00005) {
		discard;
	}
	vec3 prev;
	bool reproject;
	vec3 view_pos = fog_cell_view_pos(cell, prev, reproject);

#ifdef SHADOW_OMNI
	FogLight light = omni_lights[light_index];
	vec3 received = positional_light(light, false, view_pos);
#else
	FogLight light = spot_lights[light_index];
	vec3 received = positional_light(light, true, view_pos);
#endif
	if (received == vec3(0.0)) {
		discard;
	}
#ifdef SHADOW_OMNI
	vec3 ray = (positional_shadows[shadow_index].shadow_matrix * vec4(view_pos, 1.0)).xyz;
	float shadow = texture(omni_shadow_map, vec4(ray, 1.0 - length(ray) * light.position_inv_radius.w));
#else
	vec4 coord = positional_shadows[shadow_index].shadow_matrix * vec4(view_pos, 1.0);
	float shadow = coord.w > 0.0 ? texture(spot_shadow_map, coord.xyz / coord.w) : 1.0;
#endif
	shadow = mix(1.0, shadow, light.cos_angle_shadow_opacity.y);
	frag_color = vec4(received * shadow * scattering, 0.0);
}

#else // !MODE_SHADOWED_LIGHT

uniform highp sampler2D history_cells; // texunit:3

#ifdef USE_AREA_LIGHTS
#include "../area_lights_inc.glsl"

struct FogAreaLight {
	highp vec4 position_inv_radius;
	highp vec4 color_attenuation;
	highp vec4 direction_inv_center_range;
	highp vec4 width;
	highp vec4 height;
};

layout(std140) uniform VolumetricFogAreaLights { // ubo:23
	FogAreaLight area_lights[MAX_FOG_LIGHTS];
};

// How much of the light's rectangle a surface facing p_normal would see: Forward+'s ltc_evaluate_diff, without a texture
// (which the Compatibility renderer's area lights do not have).
float area_light_integral(vec3 p_normal, vec3 p_points[4]) {
	vec3 eye_vec = abs(p_normal.z) < 0.7 ? vec3(0.0, 0.0, -1.0) : vec3(1.0, 0.0, 0.0);
	vec3 z = -normalize(eye_vec - p_normal * dot(eye_vec, p_normal));
	mat3 to_local = transpose(mat3(cross(p_normal, z), p_normal, z));

	vec3 L[5];
	for (int i = 0; i < 4; i++) {
		L[i] = to_local * p_points[i];
	}
	L[4] = vec3(0.0);
	int count;
	clip_quad_to_horizon(L, count);
	if (count == 0) {
		return 0.0;
	}
	vec3 L_proj[5];
	for (int i = 0; i < 5; i++) {
		L_proj[i] = safe_normalize(L[i]);
	}
	// A cell in the light's plane.
	if (abs(dot(safe_normalize(cross(L_proj[0] - L_proj[1], L_proj[2] - L_proj[1])), L_proj[0])) < 1e-10) {
		return 0.0;
	}
	return ltc_integrate_clipped_quad(L, L_proj, count);
}

// As in Forward+'s volumetric_fog_process.glsl.
vec3 area_light(FogAreaLight p_light, vec3 p_view_pos) {
	vec3 area_width = p_light.width.xyz;
	vec3 area_height = p_light.height.xyz;
	if (dot(area_width, area_width) <= 1e-4 || dot(area_height, area_height) <= 1e-4) {
		return vec3(0.0);
	}
	vec3 center = p_light.position_inv_radius.xyz;
	vec3 area_direction = p_light.direction_inv_center_range.xyz;
	vec3 width_norm = normalize(area_width);
	vec3 height_norm = normalize(area_height);
	vec2 half_size = vec2(length(area_width), length(area_height)) / 2.0;
	vec3 to_cell = p_view_pos - center;
	vec2 closest = clamp(vec2(dot(to_cell, width_norm), dot(to_cell, height_norm)), -half_size, half_size);
	vec3 light_rel_vec = center + closest.x * width_norm + closest.y * height_norm - p_view_pos;
	float d = length(light_rel_vec);
	vec3 light_vec = d < 1e-4 ? area_direction : light_rel_vec / d;
	// Never nearer than 1, or the jittered cells that touch the light flicker (Forward+).
	d = max(d, 1.0);
	if (d * p_light.direction_inv_center_range.w >= 1.0) {
		return vec3(0.0);
	}
	float cutoff = smoothstep(0.0, 0.1, dot(area_direction, to_cell)); // Only in front of the light.
	if (cutoff <= 0.0) {
		return vec3(0.0);
	}
	vec3 points[4];
	points[0] = -to_cell - area_width / 2.0 - area_height / 2.0;
	points[1] = -to_cell + area_width / 2.0 - area_height / 2.0;
	points[2] = -to_cell + area_width / 2.0 + area_height / 2.0;
	points[3] = -to_cell - area_width / 2.0 + area_height / 2.0;
	float attenuation = get_omni_attenuation(d, p_light.position_inv_radius.w, p_light.color_attenuation.w - 1.0);
	attenuation *= area_light_integral(light_vec, points) * cutoff;
	return p_light.color_attenuation.rgb * attenuation * henyey_greenstein(dot(safe_normalize(light_rel_vec), safe_normalize(p_view_pos)), fog_params.fog_z.w);
}
#endif // USE_AREA_LIGHTS

#ifdef USE_SHADOW_ACCUM
uniform highp sampler2D shadowed_lights; // texunit:2
#endif

#ifdef USE_DIRECTIONAL_SHADOW
struct DirectionalShadowData {
	highp vec3 direction;
	highp float shadow_filter_step;
	highp vec4 shadow_normal_bias;
	highp vec4 shadow_split_offsets;
	highp mat4 shadow_matrix1;
	highp mat4 shadow_matrix2;
	highp mat4 shadow_matrix3;
	highp mat4 shadow_matrix4;
	mediump float fade_from;
	mediump float fade_to;
	mediump vec2 pad;
};

layout(std140) uniform DirectionalShadows { // ubo:11
	DirectionalShadowData directional_shadows[MAX_FOG_DIRECTIONAL_LIGHTS];
};

uniform highp sampler2DShadow directional_shadow_map; // texunit:4

float sun_shadow(int p_index, vec3 p_view_pos) {
	float depth = -p_view_pos.z;
	vec4 v = vec4(p_view_pos, 1.0);
	vec4 offsets = directional_shadows[p_index].shadow_split_offsets;
	vec4 coord;
	if (depth < offsets.x) {
		coord = directional_shadows[p_index].shadow_matrix1 * v;
	} else if (depth < offsets.y) {
		coord = directional_shadows[p_index].shadow_matrix2 * v;
	} else if (depth < offsets.z) {
		coord = directional_shadows[p_index].shadow_matrix3 * v;
	} else {
		coord = directional_shadows[p_index].shadow_matrix4 * v;
	}
	float shadow = textureLod(directional_shadow_map, coord.xyz / coord.w, 0.0);
	return mix(shadow, 1.0, smoothstep(directional_shadows[p_index].fade_from, directional_shadows[p_index].fade_to, p_view_pos.z));
}
#endif // USE_DIRECTIONAL_SHADOW

#ifdef USE_SKY_AMBIENT
uniform highp samplerCube radiance_cube; // texunit:5
uniform highp float radiance_max_lod;

#include "../radiance_inc.glsl"
#endif

void main() {
	ivec3 cell;
	if (!fog_fragment_cell(cell)) {
		discard;
	}
	float density;
	vec3 scattering;
	vec3 emission;
	fog_cell_medium(cell, density, scattering, emission);
	vec3 prev;
	bool reproject;
	vec3 view_pos = fog_cell_view_pos(cell, prev, reproject);

	vec3 total_light = vec3(0.0);
	if (density > 0.00005) {
		float g = fog_params.fog_z.w;
		vec3 view_dir = safe_normalize(view_pos);
		for (uint i = 0u; i < fog_params.light_counts.z; i++) {
			FogDirectionalLight light = directional_lights[i];
			float attenuation = 1.0;
#ifdef USE_DIRECTIONAL_SHADOW
			if (light.color_shadow_index.w >= 0.0) {
				attenuation = mix(1.0 - light.direction_shadow_opacity.w, 1.0, sun_shadow(int(light.color_shadow_index.w), view_pos));
			}
#endif
			total_light += light.color_shadow_index.rgb * attenuation * henyey_greenstein(dot(view_dir, safe_normalize(light.direction_shadow_opacity.xyz)), g);
		}

		if (fog_params.base_scattering_ambient.w > 0.0) {
			vec3 ambient = fog_params.ambient_color_sky.rgb;
#ifdef USE_SKY_AMBIENT
			float lod = min(2.0 + density * 6.0, radiance_max_lod);
			vec3 isotropic = radiance_decode(textureLod(radiance_cube, mat3(fog_params.radiance_basis) * vec3(0.0, 1.0, 0.0), lod).rgb);
			vec3 anisotropic = radiance_decode(textureLod(radiance_cube, mat3(fog_params.radiance_basis) * view_dir * sign(g), lod).rgb);
			ambient = mix(ambient, mix(isotropic, anisotropic, abs(g)), fog_params.ambient_color_sky.w);
#endif
			total_light += ambient * fog_params.base_scattering_ambient.w;
		}

		for (uint i = 0u; i < fog_params.light_counts.x; i++) {
			total_light += positional_light(omni_lights[i], false, view_pos);
		}
		for (uint i = 0u; i < fog_params.light_counts.y; i++) {
			total_light += positional_light(spot_lights[i], true, view_pos);
		}
#ifdef USE_AREA_LIGHTS
		for (uint i = 0u; i < fog_params.area_light_count.x; i++) {
			total_light += area_light(area_lights[i], view_pos);
		}
#endif
	}

	vec3 lit = total_light * scattering + emission;
#ifdef USE_SHADOW_ACCUM
	lit += texelFetch(shadowed_lights, fog_cell_texel(cell), 0).rgb;
#endif
	vec4 result = vec4(lit, density);
	if (reproject) {
		vec4 history = fog_atlas_sample(history_cells, prev);
		result = mix(result, history, fog_params.fog_z.z);
	}
	// A cell which is not a number would stay one through history.
	if (!(dot(result, result) < 1e12)) {
		result = vec4(0.0);
	}
	frag_color = result;
}

#endif // MODE_SHADOWED_LIGHT

#endif // Lighting.

#ifdef MODE_FILTER

void main() {
	ivec3 cell;
	if (!fog_fragment_cell(cell)) {
		discard;
	}
	const float gauss[7] = float[](0.071303, 0.131514, 0.189879, 0.214607, 0.189879, 0.131514, 0.071303);
	ivec3 offset = filter_axis == 0 ? ivec3(1, 0, 0) : ivec3(0, 1, 0);
	ivec3 last = ivec3(fog_params.fog_grid.xyz) - 1;
	vec4 accum = vec4(0.0);
	for (int i = -3; i <= 3; i++) {
		accum += texelFetch(source_cells, fog_cell_texel(clamp(cell + offset * i, ivec3(0), last)), 0) * gauss[i + 3];
	}
	frag_color = accum;
}

#endif // MODE_FILTER

#ifdef MODE_INTEGRATE

void main() {
	ivec3 cell;
	if (!fog_fragment_cell(cell)) {
		discard;
	}
	vec3 light = vec3(0.0);
	float transmittance = 1.0;
	float previous_depth = 0.0;
	float cell_depth = 1.0 / fog_params.fog_grid.z;
	for (int i = 0; i <= cell.z; i++) {
		vec4 fog = texelFetch(source_cells, fog_cell_texel(ivec3(cell.xy, i)), 0);
		float depth = pow((float(i) + 0.5) * cell_depth, fog_params.fog_z.y) * fog_params.fog_z.x;
		float step_transmittance = exp(-(depth - previous_depth) * fog.a);
		light += ((fog.rgb - fog.rgb * step_transmittance) / max(fog.a, 0.00001)) * transmittance;
		transmittance *= step_transmittance;
		previous_depth = depth;
	}
	frag_color = vec4(min(light, vec3(65000.0)), transmittance);
}

#endif // MODE_INTEGRATE
