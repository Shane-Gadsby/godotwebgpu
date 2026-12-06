#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "rt_alpha_inc.glsl"
#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 2) uniform sampler2D depth_buffer;
layout(set = 0, binding = 3) uniform sampler2D normal_roughness_buffer;

// The noisy signal, for the denoiser: r is the visibility of the light, 1 for lit and 0 for shadowed, g the mean distance
// from the surface to the occluder in metres (0 when nothing occludes), the guide a penumbra aware filter or a learned
// denoiser needs. Its layer is the light's.
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D output_noisy;

layout(push_constant, std430) uniform Params {
	// Directional: xyz is the direction towards the light in world space, w the tangent of the light's half angle (0 for a
	// hard shadow). Positional: xyz is the light's position in world space, w the radius of the light's disk in metres.
	vec4 light;
	float bias; // Metres, scaled up with the distance to the camera.
	float normal_bias; // Metres, along the surface normal.
	float max_distance; // Directional: how far a ray looks for an occluder. Positional: the light's range.
	uint cull_mask; // Instance mask rays see: the light's shadow caster mask folded onto 7 bits.
	uint samples; // Rays per pixel and frame.
	uint frame;
	ivec2 rect_offset; // Pixels the dispatch starts at.
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + params.rect_offset;
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}

	float depth = texelFetch(depth_buffer, pixel, 0).x;
	if (depth <= 0.0) {
		// The sky: nothing to shadow.
		imageStore(output_noisy, pixel, vec4(1.0, 0.0, 0.0, 0.0));
		return;
	}

	vec2 uv = (vec2(pixel) + 0.5) * rt_scene.size.zw;
	vec3 view_pos = rt_view_position(uv, depth);
	vec3 world_pos = (rt_scene.view_to_world * vec4(view_pos, 1.0)).xyz;

	vec3 view_normal = normalize(texelFetch(normal_roughness_buffer, pixel, 0).xyz * 2.0 - 1.0);
	vec3 world_normal = normalize(mat3(rt_scene.view_to_world) * view_normal);

	float distance_to_camera = length(view_pos);
	float scaled_bias = params.bias * (1.0 + distance_to_camera * 0.02);

#ifdef MODE_DIRECTIONAL
	vec3 to_light = params.light.xyz;
	float light_distance = params.max_distance;
	vec3 origin = world_pos + world_normal * (params.normal_bias * (1.0 + distance_to_camera * 0.02)) + to_light * scaled_bias;
#else
	vec3 to_light_full = params.light.xyz - world_pos;
	float light_distance = length(to_light_full);
	if (light_distance > params.max_distance) {
		imageStore(output_noisy, pixel, vec4(1.0, 0.0, 0.0, 0.0));
		return;
	}
	vec3 to_light = to_light_full / light_distance;
	vec3 origin = world_pos + world_normal * (params.normal_bias * (1.0 + distance_to_camera * 0.02)) + to_light * scaled_bias;
#endif

	float visibility = 0.0;
	float occluder_distance = 0.0;
	float occluded_count = 0.0;

	for (uint s = 0u; s < params.samples; s++) {
		vec3 direction;
		float tmax;
#ifdef MODE_DIRECTIONAL
		if (params.light.w > 0.0) {
			vec2 xi = rt_random2(pixel, params.frame, s);
			direction = normalize(rt_basis(to_light) * rt_cone_direction(xi, params.light.w));
		} else {
			direction = to_light;
		}
		tmax = light_distance;
#else
		if (params.light.w > 0.0) {
			// A point on the light's disk, facing the shaded point.
			vec2 xi = rt_random2(pixel, params.frame, s);
			vec3 disk = rt_basis(to_light) * vec3(rt_disk(xi) * params.light.w, 0.0);
			vec3 target = params.light.xyz + disk;
			vec3 delta = target - origin;
			tmax = length(delta);
			direction = delta / tmax;
		} else {
			vec3 delta = params.light.xyz - origin;
			tmax = length(delta);
			direction = delta / tmax;
		}
		tmax -= scaled_bias;
#endif

		rayQueryEXT ray_query;
		rayQueryInitializeEXT(ray_query, tlas, gl_RayFlagsTerminateOnFirstHitEXT, params.cull_mask, origin, 0.0, direction, max(tmax, 0.001));
		// Opaque surfaces commit on their own; the triangles of an alpha tested one are tested here.
		RT_ALPHA_TRACE(ray_query)

		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			visibility += 1.0;
		} else {
			occluder_distance += rayQueryGetIntersectionTEXT(ray_query, true);
			occluded_count += 1.0;
		}
	}

	visibility /= float(params.samples);
	float mean_occluder = occluded_count > 0.0 ? occluder_distance / occluded_count : 0.0;

	imageStore(output_noisy, pixel, vec4(visibility, mean_occluder, 0.0, 0.0));
}
