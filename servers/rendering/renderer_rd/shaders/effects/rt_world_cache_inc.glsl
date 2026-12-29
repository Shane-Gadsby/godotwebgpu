// The world space radiance cache of the ray traced GI and reflections (off by default: project setting
// rendering/raytracing/world_radiance_cache, rt_hit_inc.glsl reads it). A hash grid over the surfaces rays have hit:
// each cell holds the light arriving at one surface of one cube of the world, gathered over many frames by
// rt_world_cache_update.glsl, whose own rays read the cache where they land, so each update adds one bounce.
//
// The result does not depend on the order the card runs things in. Every ray that asks for a cell in a frame offers the
// point it hit, and atomicMax keeps the one that compares highest under that update's random mask (XOR with a hash of
// the cell and its last update's frame), which is the same one whatever order they come in and a different part of the
// surface each update, so the cell averages over the surface it covers. The update reads the cells as the frame's last
// update left them, writes its results aside and copies them over afterwards (Jacobi, not Gauss-Seidel). Only the two
// limits can still depend on the order: a full probe run, and more cells asked for than a frame's list holds.
//
// From published work: hashing a quantised position and normal into a flat table, with a second hash kept in the entry to
// tell cells apart and linear probing (Binder, Fricke, Dachsbacher, "Fast path space filtering by jittered spatial
// hashing", SIGGRAPH 2018 talks; Gautron, "Real-time ray-traced ambient occlusion of complex scenes using spatial
// hashing", SIGGRAPH 2020 talks); a cell size that doubles with each doubling of the distance to the camera and eviction of
// cells nothing has asked for (NVIDIA, SHaRC, the RTXGI SDK's documentation; Boisse et al., "GI-1.0", AMD, 2023); the PCG
// hash (Jarzynski, Olano, "Hash functions for GPU rendering", JCGT 2020). The buffers are plain words: nothing here needs
// hardware ray tracing.

#define RT_CACHE_PROBES 8u // A cell that finds no room is left out by whichever came last, so rarely.
#define RT_CACHE_BASE_CELL 0.125 // Metres, out to RT_CACHE_BASE_DISTANCE from the camera.
#define RT_CACHE_BASE_DISTANCE 8.0
#define RT_CACHE_STALE_FRAMES 60u // A cell asked for again after this long starts its average over.
#define RT_CACHE_EVICT_FRAMES 600u // A cell nobody asked for this long may be taken by another.
#define RT_CACHE_NONE 0xFFFFFFFFu

struct RTCacheCell {
	uint key; // The cell's second hash; 0: free.
	uint last_frame; // The frame it was last asked for.
	uint pick[2]; // The point offered for the update of an even and of an odd frame (rt_cache_pack_point()); 0: none.
	ivec3 cell; // The cell's place in its grid: the same for every point in it, so any of them may write it.
	uint level_face; // Cell size level * 8 + the face of the cube the surface's normal points through.
	vec3 direct; // The lights' share of the light arriving (scaled as rt_hit_direct_light() returns it).
	uint count; // Updates averaged so far; 0: no value yet.
	vec3 indirect; // The cosine weighted mean radiance arriving from the other surfaces and the sky.
	uint updated; // The frame of its last update.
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

// The face of the cube p_normal points through: 0 to 5 for +x, -x, +y, -y, +z, -z.
uint rt_cache_face(vec3 p_normal) {
	vec3 a = abs(p_normal);
	uint axis = a.x >= a.y && a.x >= a.z ? 0u : (a.y >= a.z ? 1u : 2u);
	return axis * 2u + (p_normal[axis] < 0.0 ? 1u : 0u);
}

// The cell of the surface point. Stepped off the surface, so a face lying on a cell boundary does not flicker between two.
ivec3 rt_cache_cell(vec3 p_position, vec3 p_normal, float p_size) {
	return ivec3(floor((p_position + p_normal * (p_size * 0.25)) / p_size));
}

// A surface point of a cell in 31 bits: where in the cell (7 bits an axis, over -0.25 to 1.25 of its side, interleaved so
// that comparing under a random mask picks evenly from all over the cell) and its normal (the two smaller components over
// the face's, 31 steps each, so an axis aligned one stays exact).
uint rt_cache_pack_point(vec3 p_position, vec3 p_normal, ivec3 p_cell, float p_size) {
	uvec3 q = uvec3(clamp((p_position / p_size - vec3(p_cell) + 0.25) / 1.5, 0.0, 1.0) * 127.0 + 0.5);
	uint place = 0u;
	for (uint bit = 0u; bit < 7u; bit++) {
		place |= ((q.x >> bit) & 1u) << (bit * 3u + 2u);
		place |= ((q.y >> bit) & 1u) << (bit * 3u + 1u);
		place |= ((q.z >> bit) & 1u) << (bit * 3u);
	}
	uint axis = rt_cache_face(p_normal) / 2u;
	float major = max(abs(p_normal[axis]), 1e-6);
	uvec2 n = uvec2(clamp(vec2(p_normal[(axis + 1u) % 3u], p_normal[(axis + 2u) % 3u]) / major, -1.0, 1.0) * 15.0 + 15.5);
	return (place << 10u) | (n.x << 5u) | n.y;
}

void rt_cache_unpack_point(uint p_point, ivec3 p_cell, uint p_level_face, out vec3 r_position, out vec3 r_normal) {
	uvec3 q = uvec3(0u);
	uint place = p_point >> 10u;
	for (uint bit = 0u; bit < 7u; bit++) {
		q.x |= ((place >> (bit * 3u + 2u)) & 1u) << bit;
		q.y |= ((place >> (bit * 3u + 1u)) & 1u) << bit;
		q.z |= ((place >> (bit * 3u)) & 1u) << bit;
	}
	float size = RT_CACHE_BASE_CELL * float(1u << (p_level_face / 8u));
	r_position = (vec3(p_cell) + vec3(q) * (1.5 / 127.0) - 0.25) * size;
	uint face = p_level_face % 8u;
	uint axis = face / 2u;
	vec2 n = (vec2(float((p_point >> 5u) & 31u), float(p_point & 31u)) - 15.0) / 15.0;
	vec3 normal = vec3(0.0);
	normal[axis] = (face & 1u) != 0u ? -1.0 : 1.0;
	normal[(axis + 1u) % 3u] = n.x;
	normal[(axis + 2u) % 3u] = n.y;
	r_normal = normalize(normal);
}

// What a cell's points are compared under until its next update: every one who offers a point and the update that takes
// it see the same, since only an update changes it.
uint rt_cache_mask(uint p_slot) {
	// The key read atomically: another thread may only just have put it there.
	return rt_pcg(atomicOr(rt_cache.data[p_slot].key, 0u) ^ rt_pcg(rt_cache.data[p_slot].updated)) & 0x7FFFFFFFu;
}

// The slot of the cell holding the surface at p_position facing p_normal, taking a free or long forgotten one where it has
// none yet and p_insert is true. RT_CACHE_NONE: not there, and no room.
uint rt_cache_find(vec3 p_position, vec3 p_normal, bool p_insert) {
	uint level;
	float size = rt_cache_cell_size(p_position, level);
	// With the face in the key the two sides of a thin wall never share a cell.
	uvec4 key = uvec4(uvec3(rt_cache_cell(p_position, p_normal, size)), level * 8u + rt_cache_face(p_normal));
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
		// What an evicted cell left behind is older than RT_CACHE_STALE_FRAMES, so nobody reads it as the new one's.
		if (previous == old || previous == check) {
			return slot;
		}
	}
	return RT_CACHE_NONE;
}

// Whether the cell has a value: updated at least once, and not so long ago that it may be out of date.
bool rt_cache_valid(uint p_slot) {
	return rt_cache.data[p_slot].count != 0u && rt_hit_lighting.cache.x - rt_cache.data[p_slot].updated <= RT_CACHE_STALE_FRAMES;
}

// Marks the surface's cell wanted, so the next update works on it, offers the point for that update, and returns the
// cell's light where it has any yet.
bool rt_cache_request(vec3 p_position, vec3 p_normal, out vec3 r_direct, out vec3 r_indirect) {
	r_direct = vec3(0.0);
	r_indirect = vec3(0.0);
	uint slot = rt_cache_find(p_position, p_normal, true);
	if (slot == RT_CACHE_NONE) {
		return false;
	}
	uint level;
	float size = rt_cache_cell_size(p_position, level);
	ivec3 cell = rt_cache_cell(p_position, p_normal, size);
	uint frame = rt_hit_lighting.cache.x;
	// The update's own rays ask for the frame after: this frame's update is under way.
#ifdef RT_CACHE_UPDATE_PASS
	uint turn = (frame + 1u) & 1u;
#else
	uint turn = frame & 1u;
#endif
	atomicMax(rt_cache.data[slot].pick[turn], 0x80000000u | (rt_cache_pack_point(p_position, p_normal, cell, size) ^ rt_cache_mask(slot)));
	if (atomicExchange(rt_cache.data[slot].last_frame, frame) != frame) {
		rt_cache.data[slot].cell = cell;
		rt_cache.data[slot].level_face = level * 8u + rt_cache_face(p_normal);
		uint at = atomicAdd(rt_cache_list.count, 1u);
		if (at < rt_hit_lighting.cache.z) {
			rt_cache_list.cells[at] = slot;
			atomicMax(rt_cache_list.groups_x, at / 64u + 1u);
		}
	}
	if (!rt_cache_valid(slot)) {
		return false;
	}
	// Read from a random point up to half a cell away along the surface, where that has a value: over the pixels and frames
	// the cells blend into each other in place of showing their squares (the jitter of Binder et al.). Only the read moves:
	// the cell asked for and the point offered stay the hit's own, which is on the surface for certain.
	uint seed = rt_pcg(floatBitsToUint(p_position.x) + rt_pcg(floatBitsToUint(p_position.y) + rt_pcg(floatBitsToUint(p_position.z) + rt_pcg(frame))));
	vec2 jitter = vec2(float(seed & 0xFFFFu), float(seed >> 16u)) * (1.0 / 65536.0) - 0.5;
	mat3 basis = rt_basis(p_normal);
	uint near = rt_cache_find(p_position + (basis[0] * jitter.x + basis[1] * jitter.y) * size, p_normal, false);
	if (near != RT_CACHE_NONE && rt_cache_valid(near)) {
		slot = near;
	}
	r_direct = rt_cache.data[slot].direct;
	r_indirect = rt_cache.data[slot].indirect;
	return true;
}
