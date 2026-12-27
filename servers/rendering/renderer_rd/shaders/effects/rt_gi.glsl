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

// The noisy indirect light, in the form the scene shader takes screen space indirect lighting in: rgb is the light the
// surfaces around bounce onto this pixel, a how much of the ambient light they replace (what they hide of the sky).
// Rays that leave the scene add nothing: the ambient light stands in. A surface the last frame did not show is shaded
// from the hit table (rt_hit_inc.glsl); with that off (GODOT_RT_SKIP=offscreen) it adds nothing either.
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
	if (depth <= 0.0 || (params.last_frame_valid == 0u && !rt_hit_shading_enabled())) {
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
	vec4 shared_visibility = vec4(-1.0); // RT_HIT_SHADOWS_SHARED: the directional lights' visibility, once per pixel.

	for (uint s = 0u; s < params.samples; s++) {
		vec3 direction = basis * rt_cosine_hemisphere(rt_random2(pixel, params.frame, s));

		rayQueryEXT ray_query;
		uint ray_flags = params.closest_hit != 0u ? gl_RayFlagsNoneEXT : gl_RayFlagsTerminateOnFirstHitEXT;
		rayQueryInitializeEXT(ray_query, tlas, params.alpha_test != 0u ? ray_flags : (ray_flags | gl_RayFlagsOpaqueEXT), params.alpha_test != 0u ? 0xC0u : 0x80u, origin, 0.0, direction, params.max_distance);
		// Opaque surfaces commit on their own; the triangles of an alpha tested one are tested here.
		RT_ALPHA_TRACE(ray_query)

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			continue;
		}

		float t = rayQueryGetIntersectionTEXT(ray_query, true);
		vec3 hit_world = origin + direction * t;

		vec3 screen_color = vec3(0.0);
		float edge_fade = rt_last_frame_lookup(hit_world, params.depth_tolerance, params.last_frame_valid != 0u, screen_color);
		vec3 hit_color = screen_color;
		if (edge_fade < 1.0 && rt_hit_shading_enabled()) {
			vec3 shaded = rt_hit_shade(rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(ray_query, true), rayQueryGetIntersectionPrimitiveIndexEXT(ray_query, true), rayQueryGetIntersectionBarycentricsEXT(ray_query, true), rayQueryGetIntersectionObjectToWorldEXT(ray_query, true), hit_world, direction, scaled_bias + t * 0.001, t, rt_random2(pixel, params.frame, s + 8u), params.max_distance, params.alpha_test != 0u ? 0xC0u : 0x80u, shared_visibility);
			hit_color = mix(shaded, screen_color, edge_fade);
			edge_fade = 1.0;
		}
		// Closer surfaces bounce more light onto the pixel than distant ones.
		float distance_fade = 1.0 - smoothstep(0.5, 1.0, t / params.max_distance);

		// A bright light seen directly (the sun's glint) is not an indirect surface: keep it from flooding the neighbours.
		hit_color = min(hit_color, vec3(8.0));

		float w = edge_fade * distance_fade;
		color_sum += hit_color * w;
		weight_sum += w;
	}

	float inv_samples = 1.0 / float(params.samples);
	imageStore(output_noisy, pixel, vec4(color_sum * inv_samples * params.intensity, min(weight_sum * inv_samples, 1.0)));
}
