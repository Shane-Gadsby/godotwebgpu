// The world space radiance cache of the ray traced GI and reflections (off by default: project setting
// rendering/raytracing/world_radiance_cache, rt_hit_inc.glsl reads it). A hash grid over the surfaces rays have hit:
// each cell holds the light arriving at one surface of one cube of the world, gathered over many frames by
// rt_world_cache_update.glsl, whose own rays read the cache where they land, so each update adds one bounce.
//
// From published work: hashing a quantised position and normal into a flat table, with a second hash kept in the entry to
// tell cells apart and linear probing (Binder, Fricke, Dachsbacher, "Fast path space filtering by jittered spatial
// hashing", SIGGRAPH 2018 talks; Gautron, "Real-time ray-traced ambient occlusion of complex scenes using spatial
// hashing", SIGGRAPH 2020 talks); a cell size that doubles with each doubling of the distance to the camera and eviction of
// cells nothing has asked for (NVIDIA, SHaRC, the RTXGI SDK's documentation; Boisse et al., "GI-1.0", AMD, 2023); the PCG
// hash (Jarzynski, Olano, "Hash functions for GPU rendering", JCGT 2020). The buffers are plain words: nothing here needs
// hardware ray tracing.

#define RT_CACHE_PROBES 4u
#define RT_CACHE_BASE_CELL 0.125 // Metres, out to RT_CACHE_BASE_DISTANCE from the camera.
#define RT_CACHE_BASE_DISTANCE 8.0
#define RT_CACHE_STALE_FRAMES 60u // A cell asked for again after this long starts its average over.
#define RT_CACHE_EVICT_FRAMES 600u // A cell nobody asked for this long may be taken by another.
#define RT_CACHE_NONE 0xFFFFFFFFu

struct RTCacheCell {
	uint key; // The cell's second hash; 0: free.
	uint last_frame; // The frame it was last asked for.
	uint count; // Updates averaged so far; 0: no value yet.
	uint normal; // oct encoded, packSnorm2x16.
	vec3 position; // A point of the surface, where the update's rays start.
	uint albedo; // Diffuse reflectance, square rooted, packUnorm4x8.
	vec3 direct; // The lights' share of the light arriving (scaled as rt_hit_direct_light() returns it).
	uint emission_rg; // packHalf2x16.
	vec3 indirect; // The cosine weighted mean radiance arriving from the other surfaces and the sky.
	uint emission_b;
};

layout(set = 1, binding = 5, std430) restrict buffer RTCacheCells {
	RTCacheCell data[];
}
rt_cache;

// The cells asked for since the last update: the first three words are the update's indirect dispatch.
layout(set = 1, binding = 6, std430) restrict buffer RTCacheList {
	uint groups_x;
	uint groups_y;
	uint groups_z;
	uint count;
	uint cells[];
}
rt_cache_list;

uint rt_cache_hash(uvec4 p_key, uint p_seed) {
	return rt_pcg(p_key.x + rt_pcg(p_key.y + rt_pcg(p_key.z + rt_pcg(p_key.w + rt_pcg(p_seed)))));
}

// The side of the cells at p_position, which doubles with each doubling of its distance to the camera.
float rt_cache_cell_size(vec3 p_position, out uint r_level) {
	float distance = length(p_position - rt_scene.camera_world.xyz);
	r_level = uint(clamp(ceil(log2(max(distance, 0.001) / RT_CACHE_BASE_DISTANCE)), 0.0, 15.0));
	return RT_CACHE_BASE_CELL * float(1u << r_level);
}

// The slot of the cell holding the surface at p_position facing p_normal, taking a free or long forgotten one where it has
// none yet and p_insert is true. RT_CACHE_NONE: not there, and no room.
uint rt_cache_find(vec3 p_position, vec3 p_normal, bool p_insert) {
	uint level;
	float size = rt_cache_cell_size(p_position, level);
	// Stepped off the surface, so a face lying on a cell boundary does not flicker between two cells.
	ivec3 cell = ivec3(floor((p_position + p_normal * (size * 0.25)) / size));
	// The face of the cube the normal points through: the two sides of a thin wall never share a cell.
	vec3 a = abs(p_normal);
	uint axis = a.x >= a.y && a.x >= a.z ? 0u : (a.y >= a.z ? 1u : 2u);
	uint face = axis * 2u + (p_normal[axis] < 0.0 ? 1u : 0u);
	uvec4 key = uvec4(uvec3(cell), level * 8u + face);
	uint mask = rt_hit_lighting.cache.y;
	uint home = rt_cache_hash(key, 0u);
	uint check = max(rt_cache_hash(key, 0x9e3779b9u), 1u);
	for (uint i = 0u; i < RT_CACHE_PROBES; i++) {
		uint slot = (home + i) & mask;
		if (rt_cache.data[slot].key == check) {
			return slot;
		}
	}
	if (!p_insert) {
		return RT_CACHE_NONE;
	}
	uint frame = rt_hit_lighting.cache.x;
	for (uint i = 0u; i < RT_CACHE_PROBES; i++) {
		uint slot = (home + i) & mask;
		uint old = rt_cache.data[slot].key;
		if (old != 0u && old != check && frame - rt_cache.data[slot].last_frame <= RT_CACHE_EVICT_FRAMES) {
			continue;
		}
		uint previous = atomicCompSwap(rt_cache.data[slot].key, old, check);
		if (previous == old) {
			if (old != check) {
				rt_cache.data[slot].count = 0u;
				rt_cache.data[slot].last_frame = 0u;
			}
			return slot;
		}
		if (previous == check) {
			return slot;
		}
	}
	return RT_CACHE_NONE;
}

// Marks the surface's cell wanted, so the next update works on it, and returns its light where it has any yet. The first
// to ask in a frame leaves its own point and material there: over the frames the cell averages the surface it covers.
// p_albedo: the diffuse reflectance; p_emission: the emitted radiance.
bool rt_cache_request(vec3 p_position, vec3 p_normal, vec3 p_albedo, vec3 p_emission, out vec3 r_direct, out vec3 r_indirect) {
	r_direct = vec3(0.0);
	r_indirect = vec3(0.0);
	uint slot = rt_cache_find(p_position, p_normal, true);
	if (slot == RT_CACHE_NONE) {
		return false;
	}
	uint frame = rt_hit_lighting.cache.x;
	uint last = atomicExchange(rt_cache.data[slot].last_frame, frame);
	if (last != frame) {
		rt_cache.data[slot].position = p_position;
		rt_cache.data[slot].normal = packUnorm2x16(vec3_to_oct(p_normal));
		rt_cache.data[slot].albedo = packUnorm4x8(vec4(sqrt(clamp(p_albedo, 0.0, 1.0)), 0.0));
		rt_cache.data[slot].emission_rg = packHalf2x16(p_emission.rg);
		rt_cache.data[slot].emission_b = packHalf2x16(vec2(p_emission.b, 0.0));
		if (frame - last > RT_CACHE_STALE_FRAMES) {
			rt_cache.data[slot].count = 0u;
		}
		uint at = atomicAdd(rt_cache_list.count, 1u);
		if (at < rt_hit_lighting.cache.z) {
			rt_cache_list.cells[at] = slot;
			atomicMax(rt_cache_list.groups_x, at / 64u + 1u);
		}
	}
	if (rt_cache.data[slot].count == 0u) {
		return false;
	}
	// Read from a random point up to half a cell away along the surface, where that has a value: over the pixels and frames
	// the cells blend into each other in place of showing their squares (the jitter of Binder et al.). Only the read moves:
	// the cell asked for and the point left in it stay the hit's own, which is on the surface for certain.
	uint level;
	float size = rt_cache_cell_size(p_position, level);
	uint seed = rt_pcg(floatBitsToUint(p_position.x) + rt_pcg(floatBitsToUint(p_position.y) + rt_pcg(floatBitsToUint(p_position.z) + rt_pcg(frame))));
	vec2 jitter = vec2(float(seed & 0xFFFFu), float(seed >> 16u)) * (1.0 / 65536.0) - 0.5;
	mat3 basis = rt_basis(p_normal);
	uint near = rt_cache_find(p_position + (basis[0] * jitter.x + basis[1] * jitter.y) * size, p_normal, false);
	if (near != RT_CACHE_NONE && rt_cache.data[near].count != 0u) {
		slot = near;
	}
	r_direct = rt_cache.data[slot].direct;
	r_indirect = rt_cache.data[slot].indirect;
	return true;
}
