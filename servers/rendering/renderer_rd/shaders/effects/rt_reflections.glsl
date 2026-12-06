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

// The noisy reflection, premultiplied the way the scene shader composites screen space reflections: rgb is the colour
// seen along the reflected ray times how much of the pixel the ray accounts for (a), which is 0 where the ray left the
// scene or found something the last frame did not show; there the scene shader falls back to the reflection probe or sky.
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D output_noisy;

#ifdef WRITE_HIT_DISTANCE
// For an external denoiser that works out where a reflection moves from (DLSS Ray Reconstruction): the distance from the
// surface to what the reflected ray hit, in metres, and 65504 (the largest half float) where it hit nothing, the sky's value.
layout(r16f, set = 0, binding = 6) uniform restrict writeonly image2D output_hit_distance;
#define STORE_HIT_DISTANCE(p_pixel, p_distance) imageStore(output_hit_distance, p_pixel, vec4(p_distance))
#else
#define STORE_HIT_DISTANCE(p_pixel, p_distance)
#endif

layout(push_constant, std430) uniform Params {
	float max_distance; // Metres the reflected ray looks for a surface.
	float bias;
	float roughness_cutoff; // Rougher surfaces than this get no ray traced reflection.
	float depth_tolerance; // Relative: how far a hit may be from the depth buffer's surface at its pixel and still count as seen.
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
	if (depth <= 0.0) {
		imageStore(output_noisy, pixel, vec4(0.0));
		STORE_HIT_DISTANCE(pixel, 65504.0);
		return;
	}

	vec4 normal_roughness = texelFetch(normal_roughness_buffer, pixel, 0);
	float roughness = rt_decode_roughness(normal_roughness.w);
	if (roughness >= params.roughness_cutoff) {
		imageStore(output_noisy, pixel, vec4(0.0));
		STORE_HIT_DISTANCE(pixel, 65504.0);
		return;
	}

	vec2 uv = (vec2(pixel) + 0.5) * rt_scene.size.zw;
	vec3 view_pos = rt_view_position(uv, depth);
	vec3 world_pos = (rt_scene.view_to_world * vec4(view_pos, 1.0)).xyz;
	vec3 world_normal = normalize(mat3(rt_scene.view_to_world) * normalize(normal_roughness.xyz * 2.0 - 1.0));

	vec3 view_dir = normalize(world_pos - rt_scene.camera_world.xyz);
	float scaled_bias = params.bias * (1.0 + length(view_pos) * 0.02);
	vec3 origin = world_pos + world_normal * scaled_bias;

	float alpha = max(roughness * roughness, 0.0001);
	mat3 basis = rt_basis(world_normal);

	vec3 color_sum = vec3(0.0);
	float weight_sum = 0.0;
	float nearest_hit = 65504.0;

	for (uint s = 0u; s < params.samples; s++) {
		vec3 reflected;
		if (alpha < 0.0005) {
			reflected = reflect(view_dir, world_normal);
		} else {
			// A half vector from the GGX distribution.
			vec2 xi = rt_random2(pixel, params.frame, s);
			float cos_theta = sqrt((1.0 - xi.x) / (1.0 + (alpha * alpha - 1.0) * xi.x));
			float sin_theta = sqrt(max(0.0, 1.0 - cos_theta * cos_theta));
			float phi = 6.28318530718 * xi.y;
			vec3 half_vector = basis * vec3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta);
			reflected = reflect(view_dir, half_vector);
		}
		if (dot(reflected, world_normal) <= 0.0) {
			// Below the surface: that sample has no reflection.
			continue;
		}

		rayQueryEXT ray_query;
		rayQueryInitializeEXT(ray_query, tlas, params.closest_hit != 0u ? gl_RayFlagsOpaqueEXT : (gl_RayFlagsOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT), 0x80u, origin, 0.0, reflected, params.max_distance);
		while (rayQueryProceedEXT(ray_query)) {
		}

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			continue; // The sky or the probe reflects there.
		}

		float t = rayQueryGetIntersectionTEXT(ray_query, true);
		nearest_hit = min(nearest_hit, t);
		vec3 hit_world = origin + reflected * t;
		vec3 hit_view = (rt_scene.world_to_view * vec4(hit_world, 1.0)).xyz;

		// Where the camera sees the hit point now.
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
		float stored_view_depth = rt_view_depth(rt_view_position(hit_uv, stored_depth));
		float hit_view_depth = -hit_view.z;
		if (abs(stored_view_depth - hit_view_depth) > params.depth_tolerance * hit_view_depth + 0.05) {
			continue; // Something else is in front of it on screen: the last frame did not show this surface.
		}

		if (params.last_frame_valid == 0u) {
			continue;
		}

		// The same point in the last frame's picture.
		vec4 prev_clip = rt_scene.prev_world_to_clip * vec4(hit_world, 1.0);
		if (prev_clip.w <= 0.0) {
			continue;
		}
		vec2 prev_uv = (prev_clip.xy / prev_clip.w) * 0.5 + 0.5;
		if (any(lessThan(prev_uv, vec2(0.0))) || any(greaterThanEqual(prev_uv, vec2(1.0)))) {
			continue;
		}

		// Fade out towards the screen edge, where the last frame's picture runs out.
		vec2 edge = min(prev_uv, 1.0 - prev_uv);
		float edge_fade = smoothstep(0.0, 0.08, min(edge.x, edge.y));

		vec3 hit_color = textureLod(last_frame_color, prev_uv, 0.0).rgb;
		// A lamp's bulb or the sun's disc seen in a rough surface is hit by one ray in a few hundred; capped, it still
		// reads as pure white once tonemapped, and it can't leave a speckle.
		hit_color = min(hit_color, vec3(16.0));
		color_sum += hit_color * edge_fade;
		weight_sum += edge_fade;
	}

	// Rougher surfaces fade to the probe reflection before the cutoff.
	float roughness_fade = 1.0 - smoothstep(params.roughness_cutoff - 0.1, params.roughness_cutoff, roughness);
	float inv_samples = 1.0 / float(params.samples);
	imageStore(output_noisy, pixel, vec4(color_sum * inv_samples * roughness_fade, weight_sum * inv_samples * roughness_fade));
	STORE_HIT_DISTANCE(pixel, nearest_hit);
}
