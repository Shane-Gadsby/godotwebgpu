#[compute]

#version 450

#VERSION_DEFINES

// Shades the strands the raster runs found, up to four samples a pixel (one a depth slice, front to back),
// into the hair's color (premultiplied, alpha = 1 - exp(-coverage)) and its surface (motion vector and depth),
// which the renderer composites over the scene.
//
// The hair model is written from the published papers:
//   Marschner et al., "Light Scattering from Human Hair Fibers", SIGGRAPH 2003: the factored R, TT and TRT
//     lobes, their longitudinal shifts and widths (table 1) and equations 1 and 8.
//   d'Eon et al., "An Energy-Conserving Hair Reflectance Model", EGSR 2011: background on the lobes'
//     attenuations per scattering event (A_p); M_p here stays a plain Gaussian.
//   Karis, "Physically Based Hair Shading in Unreal", SIGGRAPH 2016 course notes: the closed form
//     azimuthal terms.
//   Zinke et al., "Dual Scattering Approximation for Fast Multiple Scattering in Hair", SIGGRAPH 2008:
//     multiple scattering as a forward part, from the number of hairs the light has crossed, and a local
//     backscattering part.
// The hair count towards a light comes from a march through the groom's density grid, which also holds the
// head. The scene's lights are the renderer's: the directional lights, and the omni, spot and area lights of
// the pixel's cluster, as volumetric_fog_process.glsl walks them; ambient light is the environment's, or that
// of the reflection probes around. Their shadow maps tell about everything outside
// the grid's box: the lookup starts where the way to the light leaves it, so the groom does not shadow itself
// twice (the ribbons it replaces are in the shadow maps). Fog is scene_forward_clustered.glsl's.

#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS 8

#include "../../../servers/rendering/renderer_rd/shaders/cluster_data_inc.glsl"
#include "../../../servers/rendering/renderer_rd/shaders/light_data_inc.glsl"
#define GUIDE_BINDING 17
#define GEOMETRY_BINDING 0
#define INSTANCES_BINDING 2
#include "../../../servers/rendering/renderer_rd/shaders/oct_inc.glsl"
#include "metahuman_strand_inc.glsl"

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#define PI 3.14159265359
#define MARCH_STEPS 10
#define MARCH_FIRST_STEP 0.004
#define MARCH_GROWTH 1.3
// Zinke's forward and backward scattering density factors.
#define DENSITY_FORWARD 0.7
#define DENSITY_BACKWARD 0.7
// How fast a shadow map's shadow comes in behind its caster, per meter: hair shadows are sharper than fog's.
#define SHADOW_FADE 200.0
#define FLAG_FOG 1u
#define FLAG_DEPTH_FOG 2u
#define FLAG_VOLUMETRIC_FOG 4u

layout(set = 0, binding = 3, std430) restrict readonly buffer Front {
	uint data[];
}
front;
layout(set = 0, binding = 4, std430) restrict readonly buffer Layers {
	uint data[];
}
layers;
layout(set = 0, binding = 5, std430) restrict readonly buffer OmniLights {
	LightData data[];
}
omni_lights;
layout(set = 0, binding = 6, std430) restrict readonly buffer SpotLights {
	LightData data[];
}
spot_lights;
layout(set = 0, binding = 7, std430) restrict readonly buffer ClusterBuffer {
	uint data[];
}
cluster_buffer;
layout(set = 0, binding = 8, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;
// Everything here is in view space, as the lights are.
layout(set = 0, binding = 9, std140) uniform Frame {
	mat4 view_from_clip; // Clip space Y up, as drawn.
	mat4 world_from_view;
	vec4 ambient; // Linear; a: how much of it the sky gives.
	ivec2 size;
	uint instance_count;
	uint directional_light_count;
	vec2 depth_ab; // Scene depth d to 1 / w: (d + a) / b.
	uint cluster_shift;
	uint cluster_width;
	uint cluster_type_size;
	uint max_cluster_element_count_div_32;
	float inv_z_far;
	uint flags;
	vec4 fog_color_density; // Linear, energy included; a: density.
	vec4 fog_height; // Height, height density, depth fog begin and end.
	vec4 fog_shape; // Depth fog curve, sun scatter, volumetric fog's inverse length and detail spread.
	mat4 sky_from_view;
	vec4 sky; // Radiance energy, octahedral border.
	vec4 probes; // Reflection atlas: octahedral border (offset, scale), roughest mipmap.
}
params;
layout(set = 0, binding = 10, rgba16f) uniform restrict writeonly image2D color_image;
layout(set = 0, binding = 11, rgba32f) uniform restrict writeonly image2D surface_image;
layout(set = 0, binding = 12) uniform sampler3D density_atlas;
// "depth" in the names, and read through textureGather only: what lets the WebGPU driver bind depth textures.
layout(set = 0, binding = 13) uniform texture2D shadow_depth_atlas;
layout(set = 0, binding = 14) uniform texture2D directional_shadow_depth_atlas;
layout(set = 0, binding = 15) uniform sampler depth_sampler;
layout(set = 0, binding = 16) uniform sampler3D volumetric_fog;
layout(set = 0, binding = 18) uniform sampler2D sky_radiance; // The roughest level.
// The variants with area lights and reflection probes bind more; a frame without them runs without.
#ifdef MODE_AREA_LIGHTS
layout(set = 0, binding = 19, std430) restrict readonly buffer AreaLights {
	LightData data[];
}
area_lights;
layout(set = 0, binding = 20) uniform texture2D area_light_atlas;
layout(set = 0, binding = 21) uniform sampler area_light_sampler;
#include "../../../servers/rendering/renderer_rd/shaders/area_lights_inc.glsl"
#endif
#ifdef MODE_PROBES
layout(set = 0, binding = 22, std430) restrict readonly buffer Reflections {
	ReflectionData data[];
}
reflections;
// The frame's, as the atlas grows with the probes in use.
layout(set = 0, binding = 23) uniform texture2DArray reflection_atlas;
layout(set = 0, binding = 24) uniform sampler probe_sampler;
#endif

// Hairs crossed from obj_pos towards obj_dir, at most max_distance away.
float hair_count(Instance inst, vec3 obj_pos, vec3 obj_dir, float max_distance, float jitter) {
	float count = 0.0;
	float step_length = MARCH_FIRST_STEP;
	float t = step_length * (0.75 + jitter);
	for (int i = 0; i < MARCH_STEPS && t < max_distance; i++) {
		vec3 local = obj_pos + obj_dir * t - inst.grid_origin.xyz;
		if (any(lessThan(local, vec3(0.0))) || any(greaterThan(local, inst.grid_extent.xyz))) {
			break;
		}
		count += textureLod(density_atlas, inst.atlas_offset.xyz + local * inst.atlas_scale.xyz, 0.0).r * step_length;
		t += step_length;
		step_length *= MARCH_GROWTH;
	}
	return count;
}

float gaussian(float x, float width) {
	float u = x / width;
	return exp(-0.5 * u * u) / (width * sqrt(2.0 * PI));
}

// Schlick's Fresnel for an index of refraction of 1.55.
float fresnel(float cosine) {
	const float f0 = 0.04652;
	float m = 1.0 - clamp(cosine, 0.0, 1.0);
	return f0 + (1.0 - f0) * m * m * m * m * m;
}

// What one light from direction l adds, towards v, for a strand along u (root to tip) with n hairs between
// it and the light. light_variance is how much a light with a size spreads the longitudinal lobes.
vec3 hair_light(vec3 u, vec3 l, vec3 v, vec3 color, float roughness, float scatter, float n, float light_variance) {
	float sin_i = clamp(dot(u, l), -1.0, 1.0);
	float sin_r = clamp(dot(u, v), -1.0, 1.0);
	float theta_i = asin(sin_i);
	float theta_r = asin(sin_r);
	float theta_h = 0.5 * (theta_i + theta_r);
	float cos_d = max(cos(0.5 * (theta_r - theta_i)), 0.1);
	// The relative azimuth, from both directions projected on the normal plane.
	vec3 across_i = l - sin_i * u;
	vec3 across_r = v - sin_r * u;
	float cos_phi = clamp(dot(across_i, across_r) / sqrt(max(dot(across_i, across_i) * dot(across_r, across_r), 1e-6)), -1.0, 1.0);
	float cos_half_phi = sqrt(0.5 + 0.5 * cos_phi);

	// Azimuthal terms (Karis).
	float n_r = 0.25 * cos_half_phi * fresnel(sqrt(clamp(0.5 + 0.5 * dot(l, v), 0.0, 1.0)));
	float eta_prime = 1.19 / cos_d + 0.36 * cos_d;
	float a = 1.0 / eta_prime;
	float h_tt = (1.0 + a * (0.6 - 0.8 * cos_phi)) * cos_half_phi;
	float f_tt = fresnel(cos_d * sqrt(clamp(1.0 - h_tt * h_tt, 0.0, 1.0)));
	vec3 t_tt = pow(color, vec3(sqrt(clamp(1.0 - h_tt * h_tt * a * a, 0.0, 1.0)) / (2.0 * cos_d)));
	vec3 n_tt = (1.0 - f_tt) * (1.0 - f_tt) * exp(-3.65 * cos_phi - 3.98) * t_tt;
	const float h_trt = 0.8660254;
	float f_trt = fresnel(cos_d * sqrt(1.0 - h_trt * h_trt));
	vec3 n_trt = (1.0 - f_trt) * (1.0 - f_trt) * f_trt * exp(17.0 * cos_phi - 16.78) * pow(color, vec3(0.8 / cos_d));

	// Longitudinal shifts and widths (Marschner, table 1).
	float shift = radians(-7.5);
	float width = radians(mix(5.0, 10.0, clamp(roughness, 0.0, 1.0)));
	// Gaussians convolve by adding their variances (d'Eon et al. 2011, on M_p).
	width = sqrt(width * width + light_variance);
	// Marschner's equations 1 and 8: the lobes over cos^2 theta_d, under the light's cos theta_i.
	float projected = cos(theta_i) / (cos_d * cos_d);

	// Dual scattering (Zinke): the average attenuation of one forward (TT) and one backward (R and TRT)
	// scattering event, at this difference angle.
	float f_d = fresnel(cos_d);
	vec3 forward_attenuation = min((1.0 - f_d) * (1.0 - f_d) * pow(color, vec3(0.5 / cos_d)), vec3(0.98));
	vec3 backward_attenuation = vec3(f_d) + (1.0 - f_d) * (1.0 - f_d) * f_d * pow(color, vec3(1.6 / cos_d));

	float unshadowed = exp(-n);
	vec3 single_direct = (gaussian(theta_h - shift, width) * n_r + gaussian(theta_h + 0.5 * shift, 0.5 * width) * n_tt + gaussian(theta_h + 1.5 * shift, 2.0 * width) * n_trt) * projected;
	// Light that came through n hairs keeps the average attenuation of each and spreads by their widths.
	vec3 through = vec3(0.0);
	vec3 scattered = vec3(0.0);
	if (n > 0.01) {
		through = DENSITY_FORWARD * pow(forward_attenuation, vec3(n));
		float spread = n * 0.25 * width * width;
		scattered = (gaussian(theta_h - shift, sqrt(width * width + spread)) * n_r +
							gaussian(theta_h + 0.5 * shift, sqrt(0.25 * width * width + spread)) * n_tt +
							gaussian(theta_h + 1.5 * shift, sqrt(4.0 * width * width + spread)) * n_trt) *
				projected;
	}
	vec3 direct = unshadowed * single_direct + (1.0 - unshadowed) * through * scattered;

	// Local backscattering: one or three backward events among the neighbours (Zinke, A_b).
	vec3 f2 = forward_attenuation * forward_attenuation;
	vec3 rest = max(vec3(1.0) - f2, vec3(0.05));
	vec3 backscatter = backward_attenuation * f2 / rest + backward_attenuation * backward_attenuation * backward_attenuation * f2 / (rest * rest * rest);
	vec3 multiple = DENSITY_BACKWARD * backscatter * (2.0 / PI) * gaussian(theta_h, 2.0 * width) * projected *
			(unshadowed + (1.0 - unshadowed) * through) * (scatter / 0.35);

	return max(direct + multiple, vec3(0.0));
}

float omni_attenuation(float distance, float inv_range, float decay) {
	// The curve the engine's own lights use.
	float nd = distance * inv_range;
	nd *= nd;
	nd *= nd;
	nd = max(1.0 - nd, 0.0);
	nd *= nd;
	return nd * pow(max(distance, 0.0001), -decay);
}

// The four texels around p_uv and where p_uv lies between them: x = (u0, v1), y = (u1, v1), z = (u1, v0),
// w = (u0, v0).
vec4 shadow_texels(texture2D p_depth, vec2 p_uv, out vec2 r_between) {
	r_between = fract(p_uv * vec2(textureSize(sampler2D(p_depth, depth_sampler), 0)) - 0.5);
	return textureGather(sampler2D(p_depth, depth_sampler), p_uv, 0);
}

float between_texels(vec4 p_values, vec2 p_between) {
	return mix(mix(p_values.w, p_values.z, p_between.x), mix(p_values.x, p_values.y, p_between.x), p_between.y);
}

// Lit share at p_uv: of the four texels around it, those whose caster is not nearer the light than
// p_reference (shadow maps are reversed: larger is nearer), fading over the distance behind it, which
// p_scale turns into meters.
float shadow_lit(texture2D p_depth, vec2 p_uv, float p_reference, float p_scale) {
	vec2 between;
	vec4 g = shadow_texels(p_depth, p_uv, between);
	return between_texels(exp(min(vec4(0.0), (vec4(p_reference) - g) * p_scale * SHADOW_FADE)), between);
}

// How far along obj_dir from obj_pos the density grid's box ends.
float grid_exit(Instance inst, vec3 obj_pos, vec3 obj_dir) {
	vec3 local = obj_pos - inst.grid_origin.xyz;
	vec3 dir = mix(obj_dir, vec3(1e-6), lessThan(abs(obj_dir), vec3(1e-6)));
	vec3 exits = max(-local / dir, (inst.grid_extent.xyz - local) / dir);
	return max(min(exits.x, min(exits.y, exits.z)), 0.0);
}

float directional_shadow(uint i, vec3 view_pos) {
	float depth_z = -view_pos.z;
	mat4 split_matrix;
	float z_range;
	if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
		split_matrix = directional_lights.data[i].shadow_matrix1;
		z_range = directional_lights.data[i].shadow_z_range.x;
	} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
		split_matrix = directional_lights.data[i].shadow_matrix2;
		z_range = directional_lights.data[i].shadow_z_range.y;
	} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
		split_matrix = directional_lights.data[i].shadow_matrix3;
		z_range = directional_lights.data[i].shadow_z_range.z;
	} else {
		split_matrix = directional_lights.data[i].shadow_matrix4;
		z_range = directional_lights.data[i].shadow_z_range.w;
	}
	vec4 coord = split_matrix * vec4(view_pos, 1.0);
	coord /= coord.w;
	float shadow = shadow_lit(directional_shadow_depth_atlas, coord.xy, coord.z, z_range);
	shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, view_pos.z));
	return mix(1.0 - directional_lights.data[i].shadow_opacity, 1.0, shadow);
}

float omni_shadow(LightData light, vec3 view_pos) {
	vec4 uv_rect = light.atlas_rect;
	vec3 local = (light.shadow_matrix * vec4(view_pos, 1.0)).xyz;
	float len = max(length(local), 1e-6);
	vec3 sample_dir = local / len;
	// Two paraboloids side by side.
	if (sample_dir.z >= 0.0) {
		uv_rect.xy += light.direction.xy;
	}
	sample_dir.z = 1.0 + abs(sample_dir.z);
	vec2 uv = uv_rect.xy + (sample_dir.xy / sample_dir.z * 0.5 + 0.5) * uv_rect.zw;
	float reference = 1.0 - (len - light.shadow_bias) * light.inv_radius;
	return mix(1.0 - light.shadow_opacity, 1.0, shadow_lit(shadow_depth_atlas, uv, reference, 1.0 / light.inv_radius));
}

// The distance along a spot light's axis of a depth in its (reversed) shadow map, as the fog has it.
float spot_shadow_distance(float depth, float inv_range) {
	float range = 1.0 / inv_range;
	float near = min(0.025, range);
	return near * range / max(depth * (range - near) + near, 1e-6);
}

float spot_shadow(LightData light, vec3 view_pos) {
	vec4 plane = light.shadow_matrix * vec4(view_pos, 1.0);
	plane.z += light.shadow_bias;
	plane /= abs(plane.w) > 1e-6 ? plane.w : (plane.w >= 0.0 ? 1e-6 : -1e-6);
	vec2 uv = plane.xy * light.atlas_rect.zw + light.atlas_rect.xy;
	vec2 between;
	vec4 g = shadow_texels(shadow_depth_atlas, uv, between);
	float behind = spot_shadow_distance(between_texels(g, between), light.inv_radius) - spot_shadow_distance(plane.z, light.inv_radius);
	return mix(1.0 - light.shadow_opacity, 1.0, exp(min(0.0, behind) * SHADOW_FADE));
}

// Ambient light from view_dir, as the scene's surfaces take it from their normal.
vec3 environment_ambient_light(vec3 view_dir) {
	if (params.ambient.a <= 0.0) {
		return params.ambient.rgb;
	}
	vec3 direction = mat3(params.sky_from_view) * view_dir;
	vec2 uv = vec3_to_oct_with_border(direction, vec2(params.sky.y, 1.0 - params.sky.y * 2.0));
	return mix(params.ambient.rgb, textureLod(sky_radiance, uv, 0.0).rgb * params.sky.x, params.ambient.a);
}

// One strand sample, lit by one light: l towards it, max_distance away, energy its light there.
struct Strand {
	vec3 view_pos;
	vec3 obj_pos;
	vec3 tangent;
	vec3 to_camera;
	vec3 color;
	float root_light;
	float jitter;
};

vec3 light_strand(Instance inst, mat3 object_from_view, Strand strand, vec3 l, float max_distance, vec3 energy, float light_variance) {
	vec3 obj_light = normalize(object_from_view * l);
	float n = hair_count(inst, strand.obj_pos, obj_light, max_distance, strand.jitter);
	return hair_light(strand.tangent, l, strand.to_camera, strand.color, inst.grid_origin.w, inst.atlas_scale.w, n, light_variance) * energy * mix(1.0, strand.root_light, 1.0 - exp(-n));
}

// Where the shadow maps are read for a strand sample: out of the groom's box, short of the light.
vec3 shadow_start(Instance inst, mat3 object_from_view, Strand strand, vec3 l, float max_distance) {
	vec3 obj_light = normalize(object_from_view * l);
	// The box is in object units; instance scales are uniform.
	float scale = length(inst.view_from_object[0].xyz);
	return strand.view_pos + l * min(grid_exit(inst, strand.obj_pos, obj_light) * scale, max_distance * 0.9);
}

void cluster_get_item_range(uint p_offset, out uint item_min, out uint item_max, out uint item_from, out uint item_to) {
	uint item_min_max = cluster_buffer.data[p_offset];
	item_min = item_min_max & 0xFFFFu;
	item_max = item_min_max >> 16;
	item_from = item_min >> 5;
	item_to = (item_max == 0) ? 0 : ((item_max - 1) >> 5) + 1;
}

uint cluster_get_range_clip_mask(uint i, uint z_min, uint z_max) {
	int local_min = clamp(int(z_min) - int(i) * 32, 0, 31);
	int mask_width = min(int(z_max) - int(z_min), 32 - local_min);
	return bitfieldInsert(uint(0), uint(0xFFFFFFFF), local_min, mask_width);
}

#ifdef MODE_PROBES
// The environment's ambient light replaced by that of the reflection probes around view_pos, as
// reflection_process() and the end of its loop in scene_forward_clustered.glsl do for surfaces.
vec3 ambient_light(vec3 view_pos, vec3 view_dir, uint cluster_offset, uint cluster_z) {
	vec3 environment = environment_ambient_light(view_dir);
	uint offset = cluster_offset + params.cluster_type_size * 4u;
	uint item_min;
	uint item_max;
	uint item_from;
	uint item_to;
	cluster_get_item_range(offset + params.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);
	vec4 sum = vec4(0.0);
	for (uint i = item_from; i < item_to && sum.a < 1.0; i++) {
		uint mask = cluster_buffer.data[offset + i] & cluster_get_range_clip_mask(i, item_min, item_max);
		while (mask != 0u && sum.a < 1.0) {
			uint bit = uint(findMSB(mask));
			mask &= ~(1u << bit);
			uint index = 32u * i + bit;
			uint mode = reflections.data[index].ambient_mode;
			if (mode == REFLECTION_AMBIENT_DISABLED) {
				continue;
			}
			vec3 box_extents = reflections.data[index].box_extents;
			vec3 local_pos = (reflections.data[index].local_matrix * vec4(view_pos, 1.0)).xyz;
			if (any(greaterThan(abs(local_pos), box_extents))) {
				continue;
			}
			float blend = 1.0;
			if (reflections.data[index].blend_distance != 0.0) {
				vec3 axis_blend_distance = min(vec3(reflections.data[index].blend_distance), box_extents);
				vec3 blend_axes = clamp(1.0 - (abs(local_pos) - box_extents + axis_blend_distance) / axis_blend_distance, vec3(0.0), vec3(1.0));
				blend = pow(blend_axes.x * blend_axes.y * blend_axes.z, 2.0);
			}
			float amount = max(0.0, blend - sum.a) * reflections.data[index].intensity;
			vec3 color = reflections.data[index].ambient;
			if (mode == REFLECTION_AMBIENT_ENVIRONMENT) {
				vec3 local_dir = (reflections.data[index].local_matrix * vec4(view_dir, 0.0)).xyz;
				vec2 uv = vec3_to_oct_with_border(local_dir, params.probes.xy);
				color = textureLod(sampler2DArray(reflection_atlas, probe_sampler), vec3(uv, reflections.data[index].index), params.probes.z).rgb * reflections.data[index].exposure_normalization;
			}
			sum += vec4(color * amount, amount);
		}
	}
	if (sum.a < 1.0) {
		sum.rgb += environment * (1.0 - sum.a);
	}
	return sum.a > 0.0 ? sum.rgb : environment;
}
#endif

vec3 light_local(Instance inst, mat3 object_from_view, Strand strand, LightData light, bool is_spot) {
	vec3 relative = light.position - strand.view_pos;
	float distance = max(length(relative), 1e-4);
	if (distance * light.inv_radius >= 1.0) {
		return vec3(0.0);
	}
	vec3 l = relative / distance;
	vec3 energy = light.color * omni_attenuation(distance, light.inv_radius, light.attenuation);
	if (is_spot) {
		float cone = max(dot(-l, light.direction), light.cone_angle);
		energy *= 1.0 - pow(max(1e-4, (1.0 - cone) / (1.0 - light.cone_angle)), light.cone_attenuation);
	}
	if (max(energy.r, max(energy.g, energy.b)) <= 1e-4) {
		return vec3(0.0);
	}
	if (light.shadow_opacity > 0.001) {
		vec3 from = shadow_start(inst, object_from_view, strand, l, distance);
		energy *= is_spot ? spot_shadow(light, from) : omni_shadow(light, from);
	}
	return light_strand(inst, object_from_view, strand, l, distance, energy, 0.0);
}

#ifdef MODE_AREA_LIGHTS
// An area light's shadow: one paraboloid, as scene_forward_lights_inc.glsl lays it out.
float area_shadow(LightData light, vec3 view_pos) {
	vec3 local = (light.shadow_matrix * vec4(view_pos, 1.0)).xyz;
	float len = max(length(local), 1e-6);
	vec3 sample_dir = local / len;
	vec2 uv = light.atlas_rect.xy + (sample_dir.xy / (1.0 + abs(sample_dir.z)) * 0.5 + 0.5) * light.atlas_rect.zw;
	float inv_center_range = light.cone_attenuation;
	float reference = 1.0 - (len - light.shadow_bias) * inv_center_range;
	return mix(1.0 - light.shadow_opacity, 1.0, shadow_lit(shadow_depth_atlas, uv, reference, 1.0 / inv_center_range));
}

// An area light as one direction and a size: the rectangle's vector irradiance (Lambert's formula, as
// Heitz et al., "Real-Time Polygonal-Light Shading with Linearly Transformed Cosines", SIGGRAPH 2016, sum it
// with Hill's approximation) gives the direction, and its length stands for both the light that arrives
// (that of a surface facing it, so strands and surfaces agree) and the light's solid angle, which widens the
// hair's longitudinal lobes: a disc of angular radius a has a form factor of sin^2 a, and spreads a lobe by a
// variance of a^2 / 4.
vec3 light_area(Instance inst, mat3 object_from_view, Strand strand, LightData light) {
	vec3 relative = strand.view_pos - light.position;
	vec3 width = vec3(light.area_width);
	vec3 height = vec3(light.area_height);
	float width_squared = dot(width, width);
	float height_squared = dot(height, height);
	// Behind the light, or no area.
	if (dot(light.direction, relative) <= 0.0 || width_squared < 1e-7 || height_squared < 1e-7) {
		return vec3(0.0);
	}
	// The distance to the nearest point of the rectangle, for the light's range.
	vec2 half_size = vec2(sqrt(width_squared), sqrt(height_squared)) * 0.5;
	vec2 across = vec2(dot(relative, width), dot(relative, height)) / (2.0 * half_size);
	vec2 beside = across - clamp(across, -half_size, half_size);
	float depth = dot(relative, light.direction);
	float distance = max(sqrt(dot(beside, beside) + depth * depth), 1e-4);
	if (distance * light.inv_radius >= 1.0) {
		return vec3(0.0);
	}
	vec3 corners[4];
	corners[0] = -relative - 0.5 * width - 0.5 * height;
	corners[1] = -relative + 0.5 * width - 0.5 * height;
	corners[2] = -relative + 0.5 * width + 0.5 * height;
	corners[3] = -relative - 0.5 * width + 0.5 * height;
	vec3 n0 = normalize(corners[0]);
	vec3 n1 = normalize(corners[1]);
	vec3 n2 = normalize(corners[2]);
	vec3 n3 = normalize(corners[3]);
	vec3 form = (integrate_edge_hill(n0, n1) + integrate_edge_hill(n1, n2) + integrate_edge_hill(n2, n3) + integrate_edge_hill(n3, n0)) / (2.0 * PI);
	float amount = length(form);
	if (amount < 1e-6) {
		return vec3(0.0);
	}
	vec3 l = form / (dot(form, relative) > 0.0 ? -amount : amount);
	// The engine's area lights: the solid angle already falls with the square of the distance. PI makes it the
	// energy of a point light that would light a surface facing it the same (a point light's color holds PI, and
	// the engine divides it out again in the diffuse term, which an area light's does not go through).
	vec3 energy = PI * light.color * omni_attenuation(distance, light.inv_radius, light.attenuation) * distance * distance * min(amount, 1.0);
	if (light.projector_rect != vec4(0.0)) {
		energy *= fetch_ltc_filtered_texture_with_form_factor(light.projector_rect, corners, light.cone_angle, area_light_atlas, area_light_sampler);
	}
	if (max(energy.r, max(energy.g, energy.b)) <= 1e-4) {
		return vec3(0.0);
	}
	float to_center = length(relative);
	if (light.shadow_opacity > 0.001) {
		energy *= area_shadow(light, shadow_start(inst, object_from_view, strand, l, to_center));
	}
	return light_strand(inst, object_from_view, strand, l, to_center, energy, 0.25 * min(amount, 1.0));
}

vec3 area_light_cluster(Instance inst, mat3 object_from_view, Strand strand, uint cluster_offset, uint cluster_z) {
	uint offset = cluster_offset + params.cluster_type_size * 2u;
	uint item_min;
	uint item_max;
	uint item_from;
	uint item_to;
	cluster_get_item_range(offset + params.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);
	vec3 sum = vec3(0.0);
	for (uint i = item_from; i < item_to; i++) {
		uint mask = cluster_buffer.data[offset + i] & cluster_get_range_clip_mask(i, item_min, item_max);
		while (mask != 0u) {
			uint bit = uint(findMSB(mask));
			mask &= ~(1u << bit);
			sum += light_area(inst, object_from_view, strand, area_lights.data[32u * i + bit]);
		}
	}
	return sum;
}
#endif

vec3 light_cluster(Instance inst, mat3 object_from_view, Strand strand, uint cluster_offset, uint cluster_z, bool is_spot) {
	uint offset = cluster_offset + (is_spot ? params.cluster_type_size : 0u);
	uint item_min;
	uint item_max;
	uint item_from;
	uint item_to;
	cluster_get_item_range(offset + params.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);
	vec3 sum = vec3(0.0);
	for (uint i = item_from; i < item_to; i++) {
		uint mask = cluster_buffer.data[offset + i] & cluster_get_range_clip_mask(i, item_min, item_max);
		while (mask != 0u) {
			uint bit = uint(findMSB(mask));
			mask &= ~(1u << bit);
			uint index = 32u * i + bit;
			if (is_spot) {
				sum += light_local(inst, object_from_view, strand, spot_lights.data[index], true);
			} else {
				sum += light_local(inst, object_from_view, strand, omni_lights.data[index], false);
			}
		}
	}
	return sum;
}

// The fog between the camera and view_pos: its light (rgb) and what it lets through (a).
vec4 fog_at(vec3 view_pos, vec2 screen_uv) {
	vec4 fog = vec4(0.0, 0.0, 0.0, 1.0);
	if ((params.flags & FLAG_FOG) != 0u) {
		vec3 color = params.fog_color_density.rgb;
		if (params.fog_shape.y > 0.001) {
			vec3 view = normalize(view_pos);
			for (uint i = 0u; i < params.directional_light_count; i++) {
				color += directional_lights.data[i].color * directional_lights.data[i].energy * pow(max(dot(view, directional_lights.data[i].direction), 0.0), 8.0) * params.fog_shape.y;
			}
		}
		float amount;
		if ((params.flags & FLAG_DEPTH_FOG) != 0u) {
			amount = pow(smoothstep(params.fog_height.z, params.fog_height.w, length(view_pos)), params.fog_shape.x) * params.fog_color_density.a;
		} else {
			amount = 1.0 - exp(min(0.0, -length(view_pos) * params.fog_color_density.a));
		}
		if (abs(params.fog_height.y) >= 0.0001) {
			float height = (params.world_from_view * vec4(view_pos, 1.0)).y - params.fog_height.x;
			amount = max(1.0 - exp(min(0.0, height * params.fog_height.y)), amount);
		}
		fog = vec4(color * amount, 1.0 - amount);
	}
	if ((params.flags & FLAG_VOLUMETRIC_FOG) != 0u) {
		vec3 at = vec3(screen_uv, -view_pos.z * params.fog_shape.z);
		if (at.z >= 0.0) {
			if (at.z < 1.0) {
				at.z = pow(at.z, params.fog_shape.w);
			}
			vec4 volume = textureLod(volumetric_fog, at, 0.0);
			fog = vec4(fog.rgb * volume.a + volume.rgb, fog.a * volume.a);
		}
	}
	return fog;
}

void main() {
	ivec2 pix = ivec2(gl_GlobalInvocationID.xy);
	if (pix.x >= params.size.x || pix.y >= params.size.y) {
		return;
	}
	uint pixel = uint(pix.y * params.size.x + pix.x);
	// The front run walks half the strands: a pixel may hold others only, all in the first slice.
	if (front.data[pixel] == 0u && layers.data[pixel * uint(SLICES * 2)] == 0u) {
		imageStore(color_image, pix, vec4(0.0));
		return;
	}
	vec2 ndc = vec2((float(pix.x) + 0.5) / float(params.size.x) * 2.0 - 1.0, 1.0 - (float(pix.y) + 0.5) / float(params.size.y) * 2.0);
	vec4 unprojected = params.view_from_clip * vec4(ndc, 0.5, 1.0);
	// The camera is the origin.
	vec3 ray = normalize(unprojected.xyz / unprojected.w);
	float jitter = 0.25 * fract(52.9829189 * fract(dot(vec2(pix), vec2(0.06711056, 0.00583715))));

	vec3 sum = vec3(0.0);
	float transmittance = 1.0;
	// Where the frontmost hair was last frame, and its nearness.
	vec2 motion = vec2(0.0);
	float nearness = uintBitsToFloat(front.data[pixel]);
	bool surface_found = false;
	float fade = 1.0;
	vec3 surface_pos = vec3(0.0);
	uvec2 cluster_pos = uvec2(pix) >> params.cluster_shift;
	uint cluster_offset = (params.cluster_width * cluster_pos.y + cluster_pos.x) * (params.max_cluster_element_count_div_32 + 32u);
	for (int k = 0; k < SLICES; k++) {
		uint base = (pixel * uint(SLICES) + uint(k)) * 2u;
		float coverage = float(layers.data[base]) / 4096.0;
		if (coverage <= 0.0) {
			continue;
		}
		float alpha = 1.0 - exp(-coverage);
		uint id = layers.data[base + 1u] & 0xffffffu;
		// Segment ids are handed out instance by instance, in order.
		uint low = 0u;
		uint high = params.instance_count - 1u;
		while (low < high) {
			uint middle = (low + high + 1u) / 2u;
			if (instances.data[middle].ids.y <= id) {
				low = middle;
			} else {
				high = middle - 1u;
			}
		}
		Instance inst = instances.data[low];
		uint j = inst.ids.x + (id - inst.ids.y);
		vec3 a = strand_point(j).xyz;
		vec3 b = strand_point(j + 1u).xyz;
		// Where the simulation has moved the segment, and where it had it last frame.
		vec3 moved_a = vec3(0.0);
		vec3 moved_b = vec3(0.0);
		vec3 before_a = vec3(0.0);
		vec3 before_b = vec3(0.0);
		if (inst.guides.z > 1u) {
			float t_a = float(strand_attribute(inst, j) & 0xfffu) / 4095.0;
			float t_b = float(strand_attribute(inst, j + 1u) & 0xfffu) / 4095.0;
			uint word_a = strand_attribute(inst, j + inst.guides.w);
			uint word_b = strand_attribute(inst, j + 1u + inst.guides.w);
			moved_a = guide_offset(inst.guides, word_a, t_a, inst.guides.x);
			moved_b = guide_offset(inst.guides, word_b, t_b, inst.guides.x);
			before_a = guide_offset(inst.guides, word_a, t_a, inst.guides.y);
			before_b = guide_offset(inst.guides, word_b, t_b, inst.guides.y);
			a += moved_a;
			b += moved_b;
		}
		vec3 view_a = (inst.view_from_object * vec4(a, 1.0)).xyz;
		vec3 view_b = (inst.view_from_object * vec4(b, 1.0)).xyz;
		// The point of the segment nearest the view ray.
		vec3 segment = view_b - view_a;
		float along_ray = dot(segment, ray);
		float length_squared = dot(segment, segment);
		float denominator = length_squared - along_ray * along_ray;
		float s = denominator > 1e-12 ? clamp((along_ray * dot(view_a, ray) - dot(segment, view_a)) / denominator, 0.0, 1.0) : 0.5;
		vec3 view_pos = view_a + segment * s;
		vec3 obj_pos = mix(a, b, s);
		if (!surface_found) {
			surface_found = true;
			surface_pos = view_pos;
			// All of the pixel's hair fades with the head the frontmost of it belongs to: fading each sample on its
			// own would leave dense hair solid until the end.
			fade = uintBitsToFloat(inst.store.y);
			vec4 now = inst.motion_from_object * vec4(obj_pos, 1.0);
			vec4 before = inst.previous_motion_from_object * vec4(obj_pos + mix(before_a - moved_a, before_b - moved_b, s), 1.0);
			motion = (before.xy / before.w - now.xy / now.w) * vec2(0.5, -0.5);
			if (nearness <= 0.0) {
				nearness = 1.0 / (inst.clip_from_object * vec4(obj_pos, 1.0)).w;
			}
		}
		uint a0 = strand_attribute(inst, j);
		float t = mix(float(a0 & 0xfffu), float(strand_attribute(inst, j + 1u) & 0xfffu), s) / 4095.0;
		float seed = float((a0 >> 12u) & 1023u) / 1023.0;

		vec3 color = mix(inst.root_color.rgb, inst.tip_color.rgb, t) + mix(inst.variation_a.rgb, inst.variation_b.rgb, seed) - inst.hair_color.rgb;
		// A second random per strand, so greying does not follow the variation ramp.
		if (fract(seed * 617.0 + 0.37) < inst.head_center.w) {
			color = inst.white_color.rgb;
		}
		color = max(color, vec3(1e-5));
		float root_light = mix(inst.atlas_offset.w, 1.0, smoothstep(0.0, 0.35, t));
		vec3 tangent = length_squared > 1e-14 ? segment * inversesqrt(length_squared) : vec3(0.0, -1.0, 0.0);
		mat3 object_from_view = transpose(mat3(inst.view_from_object));
		float scatter = inst.atlas_scale.w;
		Strand strand = Strand(view_pos, obj_pos, tangent, -ray, color, root_light, jitter);

		// Ambient light, dimmed by the hair between the point and the outside of the head.
		vec3 outward = obj_pos - inst.head_center.xyz;
		outward = dot(outward, outward) > 1e-10 ? normalize(outward) : vec3(0.0, 1.0, 0.0);
		float occlusion = exp(-0.25 * hair_count(inst, obj_pos, outward, 1.0, jitter));
		vec3 view_outward = normalize(mat3(inst.view_from_object) * outward);
		uint cluster_z = uint(clamp(-view_pos.z * params.inv_z_far * 32.0, 0.0, 31.0));
#ifdef MODE_PROBES
		vec3 ambient = ambient_light(view_pos, view_outward, cluster_offset, cluster_z);
#else
		vec3 ambient = environment_ambient_light(view_outward);
#endif
		vec3 lit = sqrt(color) * scatter * ambient * occlusion * root_light;

		for (uint l = 0u; l < params.directional_light_count; l++) {
			vec3 to_light = directional_lights.data[l].direction;
			vec3 energy = directional_lights.data[l].color * directional_lights.data[l].energy;
			if (directional_lights.data[l].shadow_opacity > 0.001) {
				energy *= directional_shadow(l, shadow_start(inst, object_from_view, strand, to_light, 1000.0));
			}
			lit += light_strand(inst, object_from_view, strand, to_light, 1.0, energy, 0.0);
		}
		lit += light_cluster(inst, object_from_view, strand, cluster_offset, cluster_z, false);
		lit += light_cluster(inst, object_from_view, strand, cluster_offset, cluster_z, true);
#ifdef MODE_AREA_LIGHTS
		lit += area_light_cluster(inst, object_from_view, strand, cluster_offset, cluster_z);
#endif

		sum += transmittance * alpha * lit;
		transmittance *= 1.0 - alpha;
		if (transmittance < 0.004) {
			transmittance = 0.0;
			break;
		}
	}
	// Fog at the frontmost hair, for all of the pixel's hair.
	float alpha = 1.0 - transmittance;
	if (surface_found) {
		vec4 fog = fog_at(surface_pos, (vec2(pix) + 0.5) / vec2(params.size));
		sum = sum * fog.a + fog.rgb * alpha;
	}
	imageStore(color_image, pix, vec4(sum, alpha) * fade);
	imageStore(surface_image, pix, vec4(motion, nearness * params.depth_ab.y - params.depth_ab.x, 0.0));
}
