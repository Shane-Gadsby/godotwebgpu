#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Updates the cells of the world space radiance cache (rt_world_cache_inc.glsl) asked for since the last update: the lights
// on each, with shadow rays, and a few cosine weighted rays around its normal that read the cache where they land (a
// surface with no value yet sends back its direct light, and is marked wanted) or the sky where they leave the scene.
//
// Two dispatches over the same list: the first works each cell out and writes the result aside, reading the cache as the
// last update left it, the second (apply) copies the results into the cells. Nothing depends on the order of the threads.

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

struct RTCacheResult {
	vec3 direct;
	uint count; // 0: no result (the cell is in the list twice, and the other entry had its point).
	vec3 indirect;
	uint pad;
};

layout(set = 0, binding = 3, std430) restrict buffer RTCacheResults {
	RTCacheResult data[];
}
results;

#define RT_HIT_NO_SCREEN
#define RT_CACHE_UPDATE_PASS
#include "rt_hit_inc.glsl"

layout(push_constant, std430) uniform Params {
	float max_distance;
	float bias;
	uint rays;
	uint max_count; // Updates a cell's average runs over at most.
	uint alpha_test;
	uint apply; // 1: copy the results into the cells.
	uint pad0;
	uint pad1;
}
params;

void main() {
	if (gl_GlobalInvocationID.x >= min(work.count, rt_hit_lighting.cache.z)) {
		return;
	}
	uint slot = work.cells[gl_GlobalInvocationID.x];
	uint frame = rt_hit_lighting.cache.x;
	if (params.apply != 0u) {
		RTCacheResult result = results.data[gl_GlobalInvocationID.x];
		if (result.count != 0u) {
			rt_cache.data[slot].direct = result.direct;
			rt_cache.data[slot].indirect = result.indirect;
			rt_cache.data[slot].count = result.count;
			rt_cache.data[slot].updated = frame;
			// What the update's own rays offered for the next update was compared under the mask from before this one.
			rt_cache.data[slot].pick[(frame + 1u) & 1u] = 0u;
		}
		return;
	}
	results.data[gl_GlobalInvocationID.x].count = 0u;
	// With more cells asked for than an update works out, each takes a turn by its key and the frame: the same ones
	// whatever order the list came out in, and no cell is left out for good. One passed over keeps its offers.
	float share = float(rt_hit_lighting.cache.w) / float(min(work.count, rt_hit_lighting.cache.z));
	if (share < 1.0 && float(rt_pcg(rt_cache.data[slot].key ^ rt_pcg(frame))) >= share * 4294967296.0) {
		return;
	}
	// The point offered this frame: whoever takes it first does the cell's work.
	uint mask_of_point = rt_cache_mask(slot);
	uint offer = atomicExchange(rt_cache.data[slot].pick[frame & 1u], 0u);
	if (offer == 0u) {
		return;
	}
	vec3 position;
	vec3 normal;
	rt_cache_unpack_point((offer ^ mask_of_point) & 0x7FFFFFFFu, rt_cache.data[slot].cell, rt_cache.data[slot].level_face, position, normal);
	float bias = params.bias * (1.0 + length(position - rt_scene.camera_world.xyz) * 0.02);
	vec3 origin = position + normal * bias;
	uint mask = params.alpha_test != 0u ? 0xC0u : 0x80u;

	vec3 direct = rt_hit_direct_light(origin, position, normal, bias);

	mat3 basis = rt_basis(normal);
	vec3 indirect = vec3(0.0);
	// The rays' directions follow the R2 sequence (Roberts, "The unreasonable effectiveness of quasirandom sequences",
	// 2018) over the frames, turned by an amount of the cell's own: it covers the hemisphere more evenly than random
	// numbers, so cells differ less from their neighbours. From the cell's key, not its slot, which can differ between runs.
	uint seed = rt_cache.data[slot].key;
	uvec2 turned = uvec2(rt_pcg(seed), rt_pcg(seed ^ 0x9e3779b9u));
	for (uint s = 0u; s < params.rays; s++) {
		vec3 direction = basis * rt_cosine_hemisphere(vec2((turned + uvec2(3242174889u, 2447445414u) * (frame * params.rays + s)) >> 8u) * (1.0 / 16777216.0));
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

	// A value nobody has refreshed for a while may be from other lighting: its average starts over.
	uint count = frame - rt_cache.data[slot].updated > RT_CACHE_STALE_FRAMES ? 0u : rt_cache.data[slot].count;
	count = min(count + 1u, params.max_count);
	float blend = 1.0 / float(max(count, 1u));
	// A NaN or infinity would stay in the average, and spread.
	if (any(isnan(direct)) || any(isinf(direct)) || any(isnan(indirect)) || any(isinf(indirect))) {
		return;
	}
	results.data[gl_GlobalInvocationID.x].direct = mix(rt_cache.data[slot].direct, direct, blend);
	results.data[gl_GlobalInvocationID.x].indirect = mix(rt_cache.data[slot].indirect, min(indirect, vec3(64.0)), blend);
	results.data[gl_GlobalInvocationID.x].count = count;
}
