#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 2) uniform sampler2D depth_buffer;
layout(set = 0, binding = 3) uniform sampler2D normal_roughness_buffer;
layout(set = 0, binding = 5) uniform sampler2D last_frame_color;

// The noisy indirect light, in the form the scene shader takes screen space indirect lighting in: rgb is the light the
// surfaces around bounce onto this pixel, a how much of the ambient light they replace (what they hide of the sky).
// Rays that leave the scene, or hit something the last frame did not show, add nothing: the ambient light stands in.
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D output_noisy;

layout(push_constant, std430) uniform Params {
	float max_distance; // Metres a bounce ray looks for a surface.
	float bias;
	float intensity;
	float depth_tolerance;
	uint samples;
	uint frame;
	uint last_frame_valid;
	uint interleave;
	uint closest_hit; // 1: find the nearest surface along the ray; 0: any surface is good enough (several times cheaper).
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}

	if (!rt_pixel_traced(pixel, params.frame, params.interleave)) {
		return;
	}

	float depth = texelFetch(depth_buffer, pixel, 0).x;
	if (depth <= 0.0 || params.last_frame_valid == 0u) {
		imageStore(output_noisy, pixel, vec4(0.0));
		return;
	}

	vec2 uv = (vec2(pixel) + 0.5) * rt_scene.size.zw;
	vec3 view_pos = rt_view_position(uv, depth);
	vec3 world_pos = (rt_scene.view_to_world * vec4(view_pos, 1.0)).xyz;
	vec3 world_normal = normalize(mat3(rt_scene.view_to_world) * normalize(texelFetch(normal_roughness_buffer, pixel, 0).xyz * 2.0 - 1.0));

	float scaled_bias = params.bias * (1.0 + length(view_pos) * 0.02);
	vec3 origin = world_pos + world_normal * scaled_bias;
	mat3 basis = rt_basis(world_normal);

	vec3 color_sum = vec3(0.0);
	float weight_sum = 0.0;

	for (uint s = 0u; s < params.samples; s++) {
		vec3 direction = basis * rt_cosine_hemisphere(rt_random2(pixel, params.frame, s));

		rayQueryEXT ray_query;
		rayQueryInitializeEXT(ray_query, tlas, params.closest_hit != 0u ? gl_RayFlagsOpaqueEXT : (gl_RayFlagsOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT), 0x80u, origin, 0.0, direction, params.max_distance);
		while (rayQueryProceedEXT(ray_query)) {
		}

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			continue;
		}

		float t = rayQueryGetIntersectionTEXT(ray_query, true);
		vec3 hit_world = origin + direction * t;
		vec3 hit_view = (rt_scene.world_to_view * vec4(hit_world, 1.0)).xyz;

		vec4 hit_clip = rt_scene.projection * vec4(hit_view, 1.0);
		if (hit_clip.w <= 0.0) {
			continue;
		}
		vec2 hit_uv = (hit_clip.xy / hit_clip.w) * 0.5 + 0.5;
		if (any(lessThan(hit_uv, vec2(0.0))) || any(greaterThanEqual(hit_uv, vec2(1.0)))) {
			continue;
		}
		float stored_depth = texelFetch(depth_buffer, ivec2(hit_uv * rt_scene.size.xy), 0).x;
		if (stored_depth <= 0.0) {
			continue;
		}
		float hit_view_depth = -hit_view.z;
		if (abs(rt_view_depth(rt_view_position(hit_uv, stored_depth)) - hit_view_depth) > params.depth_tolerance * hit_view_depth + 0.05) {
			continue;
		}

		vec4 prev_clip = rt_scene.prev_world_to_clip * vec4(hit_world, 1.0);
		if (prev_clip.w <= 0.0) {
			continue;
		}
		vec2 prev_uv = (prev_clip.xy / prev_clip.w) * 0.5 + 0.5;
		if (any(lessThan(prev_uv, vec2(0.0))) || any(greaterThanEqual(prev_uv, vec2(1.0)))) {
			continue;
		}

		vec2 edge = min(prev_uv, 1.0 - prev_uv);
		float edge_fade = smoothstep(0.0, 0.08, min(edge.x, edge.y));
		// Closer surfaces bounce more light onto the pixel than distant ones.
		float distance_fade = 1.0 - smoothstep(0.5, 1.0, t / params.max_distance);

		vec3 hit_color = textureLod(last_frame_color, prev_uv, 0.0).rgb;
		// A bright light seen directly (the sun's glint) is not an indirect surface: keep it from flooding the neighbours.
		hit_color = min(hit_color, vec3(8.0));

		float w = edge_fade * distance_fade;
		color_sum += hit_color * w;
		weight_sum += w;
	}

	float inv_samples = 1.0 / float(params.samples);
	imageStore(output_noisy, pixel, vec4(color_sum * inv_samples * params.intensity, min(weight_sum * inv_samples, 1.0)));
}
