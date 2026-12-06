#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "rt_common_inc.glsl"
#include "rt_alpha_inc.glsl"

layout(set = 0, binding = 1) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 2) uniform sampler2D depth_buffer;
layout(set = 0, binding = 3) uniform sampler2D normal_roughness_buffer;

// The noisy signal, for the denoiser: r is the ambient light reaching the pixel (1 open, 0 closed) with the Environment's
// intensity, power and fade applied, g the mean distance to the occluders the rays met in metres, 0 when they met none.
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D output_noisy;

layout(push_constant, std430) uniform Params {
	float radius; // The Environment's SSAO radius: occluders farther than this do not count.
	float intensity; // Relative to the Environment's default of 2.
	float power; // Relative to the Environment's default of 1.5.
	float bias;
	float fade_mul; // Distance fade, as the SSAO passes: clamp(view_depth * fade_mul + fade_add, 0, 1).
	float fade_add;
	uint samples;
	uint frame;
	uint interleave;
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
		imageStore(output_noisy, pixel, vec4(1.0, 0.0, 0.0, 0.0));
		return;
	}

	vec2 uv = (vec2(pixel) + 0.5) * rt_scene.size.zw;
	vec3 view_pos = rt_view_position(uv, depth);
	vec3 world_pos = (rt_scene.view_to_world * vec4(view_pos, 1.0)).xyz;

	vec3 view_normal = normalize(texelFetch(normal_roughness_buffer, pixel, 0).xyz * 2.0 - 1.0);
	vec3 world_normal = normalize(mat3(rt_scene.view_to_world) * view_normal);

	float view_depth = rt_view_depth(view_pos);
	float fade = clamp(view_depth * params.fade_mul + params.fade_add, 0.0, 1.0);
	if (fade <= 0.0) {
		imageStore(output_noisy, pixel, vec4(1.0, 0.0, 0.0, 0.0));
		return;
	}

	float scaled_bias = params.bias * (1.0 + view_depth * 0.02);
	vec3 origin = world_pos + world_normal * scaled_bias;
	mat3 basis = rt_basis(world_normal);

	float open = 0.0;
	float hit_distance = 0.0;
	float hits = 0.0;

	for (uint s = 0u; s < params.samples; s++) {
		vec2 xi = rt_random2(pixel, params.frame, s);
		vec3 direction = basis * rt_cosine_hemisphere(xi);

		rayQueryEXT ray_query;
		// Only what the scene shows occludes ambient light: MASK_GEOMETRY (0x80) and MASK_ALPHA (0x40), whose triangles are tested.
		rayQueryInitializeEXT(ray_query, tlas, gl_RayFlagsTerminateOnFirstHitEXT, 0xC0u, origin, 0.0, direction, params.radius);
		RT_ALPHA_TRACE(ray_query)

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			open += 1.0;
		} else {
			float t = rayQueryGetIntersectionTEXT(ray_query, true);
			float k = clamp(t / params.radius, 0.0, 1.0);
			// Occluders near the end of the ray count for less: the falloff the screen space passes have at their radius.
			open += k * k;
			hit_distance += t;
			hits += 1.0;
		}
	}

	float visibility = open / float(params.samples);
	visibility = pow(max(visibility, 0.0), params.power);
	float obscurance = clamp((1.0 - visibility) * params.intensity, 0.0, 0.98) * fade;

	imageStore(output_noisy, pixel, vec4(1.0 - obscurance, hits > 0.0 ? hit_distance / hits : 0.0, 0.0, 0.0));
}
