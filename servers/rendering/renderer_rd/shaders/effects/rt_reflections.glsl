#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// Alpha tested surfaces (leaves, fences): set 2, since set 1 is the hit table.
#define RT_ALPHA_SET 2
#include "rt_alpha_inc.glsl"
#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 2) uniform sampler2D depth_buffer;
layout(set = 0, binding = 3) uniform sampler2D normal_roughness_buffer;
layout(set = 0, binding = 5) uniform sampler2D last_frame_color;

#include "rt_hit_inc.glsl"

// The noisy reflection, premultiplied the way the scene shader composites screen space reflections: rgb is the colour
// seen along the reflected ray times how much of the pixel the ray accounts for (a), which is 0 where the ray left the
// scene; there the scene shader falls back to the reflection probe or sky. A surface the last frame did not show is
// shaded from the hit table (rt_hit_inc.glsl), or with that off (GODOT_RT_SKIP=offscreen) left to the probe too.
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
	uint alpha_test; // 1: alpha tested surfaces are in the scene and tested (mask 0xC0); 0: left out (mask 0x80).
	uint pad1;
	uint pad2;
}
params;

void main() {
	ivec2 pixel;
	if (!rt_trace_pixel(gl_GlobalInvocationID.xy, params.frame, params.interleave, pixel) || any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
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
	vec4 shared_visibility = vec4(-1.0); // RT_HIT_SHADOWS_SHARED: the directional lights' visibility, once per pixel.
	float nearest_hit = 65504.0;
	// The angle one pixel spans, and the reflected ray's footprint where it leaves the surface: a cone that widens by the
	// pixel's angle (a mirror shows the hit as a camera at the mirrored position would) plus a share of the GGX lobe's,
	// whose spread the samples and the filter average anyway. Picks the mip of an off screen hit's texture.
	float pixel_angle = 2.0 / (rt_scene.projection[1][1] * rt_scene.size.y);
	float cone_start = length(view_pos) * pixel_angle;
	float cone_spread = pixel_angle + alpha * 0.5;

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
		uint ray_flags = params.closest_hit != 0u ? gl_RayFlagsNoneEXT : gl_RayFlagsTerminateOnFirstHitEXT;
		rayQueryInitializeEXT(ray_query, tlas, params.alpha_test != 0u ? ray_flags : (ray_flags | gl_RayFlagsOpaqueEXT), params.alpha_test != 0u ? 0xC0u : 0x80u, origin, 0.0, reflected, params.max_distance);
		// Opaque surfaces commit on their own; the triangles of an alpha tested one are tested here.
		RT_ALPHA_TRACE(ray_query)

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			continue; // The sky or the probe reflects there.
		}

		float t = rayQueryGetIntersectionTEXT(ray_query, true);
		nearest_hit = min(nearest_hit, t);
		vec3 hit_world = origin + reflected * t;

		// The last frame's picture where it shows the hit point, faded towards its edge, where it runs out.
		vec3 screen_color = vec3(0.0);
		float edge_fade = rt_last_frame_lookup(hit_world, params.depth_tolerance, params.last_frame_valid != 0u, screen_color);

		vec3 hit_color;
		float weight;
		if (edge_fade < 1.0 && rt_hit_shading_enabled()) {
			// Off screen, behind something nearer, or no last frame yet: the surface's own colour, lit as rt_hit_inc.glsl does.
			vec3 shaded = rt_hit_shade(rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(ray_query, true), rayQueryGetIntersectionPrimitiveIndexEXT(ray_query, true), rayQueryGetIntersectionBarycentricsEXT(ray_query, true), rayQueryGetIntersectionObjectToWorldEXT(ray_query, true), hit_world, reflected, scaled_bias + t * 0.001, cone_start + t * cone_spread, rt_random2(pixel, params.frame, s + 8u), params.max_distance, params.alpha_test != 0u ? 0xC0u : 0x80u, shared_visibility);
			hit_color = mix(shaded, screen_color, edge_fade);
			weight = 1.0;
		} else {
			hit_color = screen_color;
			weight = edge_fade;
		}
		// A lamp's bulb or the sun's disc seen in a rough surface is hit by one ray in a few hundred; capped, it still
		// reads as pure white once tonemapped, and it can't leave a speckle.
		hit_color = min(hit_color, vec3(16.0));
		color_sum += hit_color * weight;
		weight_sum += weight;
	}

	// Rougher surfaces fade to the probe reflection before the cutoff.
	float roughness_fade = 1.0 - smoothstep(params.roughness_cutoff - 0.1, params.roughness_cutoff, roughness);
	float inv_samples = 1.0 / float(params.samples);
	imageStore(output_noisy, pixel, vec4(color_sum * inv_samples * roughness_fade, weight_sum * inv_samples * roughness_fade));
	STORE_HIT_DISTANCE(pixel, nearest_hit);
}
