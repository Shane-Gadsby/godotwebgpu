#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Updates the cells of the world space radiance cache (rt_world_cache_inc.glsl) asked for since the last update: the lights
// on each, with shadow rays, and a few cosine weighted rays around its normal that read the cache where they land (a
// surface with no value yet sends back its direct light, and is marked wanted) or the sky where they leave the scene.

// Alpha tested surfaces (leaves, fences): set 2, since set 1 is the hit table.
#define RT_ALPHA_SET 2
#include "rt_alpha_inc.glsl"
#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform accelerationStructureEXT tlas;

// The list the trace passes filled, copied aside: this pass's own rays fill the next one.
layout(set = 0, binding = 2, std430) restrict readonly buffer RTCacheWork {
	uint groups_x;
	uint groups_y;
	uint groups_z;
	uint count;
	uint cells[];
}
work;

#define RT_HIT_NO_SCREEN
#include "rt_hit_inc.glsl"

layout(push_constant, std430) uniform Params {
	float max_distance;
	float bias;
	uint rays;
	uint max_count; // Updates a cell's average runs over at most.
	uint alpha_test;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

void main() {
	if (gl_GlobalInvocationID.x >= min(work.count, rt_hit_lighting.cache.z)) {
		return;
	}
	uint slot = work.cells[gl_GlobalInvocationID.x];
	vec3 position = rt_cache.data[slot].position;
	vec3 normal = oct_to_vec3(unpackUnorm2x16(rt_cache.data[slot].normal) * 2.0 - 1.0);
	float bias = params.bias * (1.0 + length(position - rt_scene.camera_world.xyz) * 0.02);
	vec3 origin = position + normal * bias;
	uint mask = params.alpha_test != 0u ? 0xC0u : 0x80u;

	vec3 direct = rt_hit_direct_light(origin, position, normal, bias);

	mat3 basis = rt_basis(normal);
	vec3 indirect = vec3(0.0);
	for (uint s = 0u; s < params.rays; s++) {
		vec3 direction = basis * rt_cosine_hemisphere(rt_random2(ivec2(slot & 0xFFFFu, slot >> 16u), rt_hit_lighting.cache.x, s));
		rayQueryEXT ray_query;
		rayQueryInitializeEXT(ray_query, tlas, params.alpha_test != 0u ? gl_RayFlagsNoneEXT : gl_RayFlagsOpaqueEXT, mask, origin, 0.0, direction, params.max_distance);
		RT_ALPHA_TRACE(ray_query)
		if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			indirect += rt_hit_ambient(direction);
			continue;
		}
		float t = rayQueryGetIntersectionTEXT(ray_query, true);
		indirect += rt_hit_cached_radiance(rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(ray_query, true), rayQueryGetIntersectionPrimitiveIndexEXT(ray_query, true), rayQueryGetIntersectionObjectToWorldEXT(ray_query, true), origin + direction * t, direction, bias + t * 0.001, params.max_distance, mask);
	}
	indirect /= float(max(params.rays, 1u));

	uint count = min(rt_cache.data[slot].count + 1u, params.max_count);
	float blend = 1.0 / float(max(count, 1u));
	// A NaN or infinity would stay in the average, and spread.
	if (any(isnan(direct)) || any(isinf(direct)) || any(isnan(indirect)) || any(isinf(indirect))) {
		return;
	}
	rt_cache.data[slot].direct = mix(rt_cache.data[slot].direct, direct, blend);
	rt_cache.data[slot].indirect = mix(rt_cache.data[slot].indirect, min(indirect, vec3(64.0)), blend);
	rt_cache.data[slot].count = count;
}
