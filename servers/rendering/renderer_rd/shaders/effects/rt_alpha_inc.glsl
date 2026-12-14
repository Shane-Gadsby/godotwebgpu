// The alpha test of ray traced surfaces whose material cuts holes in them (leaves, fences, hair cards). Native Vulkan only.
//
// An instance whose material has an alpha test is built without the opaque flag, so a ray query stops at each of its
// triangles as a candidate; rt_alpha_pass() decides whether the ray really hits it. What it needs is kept by RaytracingAlpha:
// a table with one entry for each (mesh surface, material), the mesh data the entries point into (indices and attributes,
// copied as they are), and one layer of a mask texture array for each distinct albedo texture (its alpha channel, resampled).
// The instance's custom index is its entry in the table.
//
// The set it sits in is 1 unless the including shader defines RT_ALPHA_SET first (the reflection and global
// illumination passes, whose set 1 is the hit table, put it in 2).

#ifndef RT_ALPHA_SET
#define RT_ALPHA_SET 1
#endif

struct RTAlphaEntry {
	uint index_offset; // Where the surface's indices start in the pool, in uints.
	uint index_flags; // 1: indexed, 2: the indices are 16 bit.
	uint attribute_offset; // Where its attribute buffer starts in the pool, in uints.
	uint attribute_stride; // The size of one vertex's attributes in uints.
	uint uv_offset; // Where the first UV set sits in a vertex's attributes, in uints.
	uint uv_flags; // 1: two unorm16 values decoded with uv_decode, 0: two floats. 2: clamp the mask UV to [0, 1].
	uint layer; // The layer of the mask texture holding the albedo texture's alpha.
	float threshold; // The alpha scissor threshold.
	vec4 uv_decode; // Compressed UVs: (value - 0.5) * xy, or the value itself when xy is 0.
	vec4 uv_material; // The material's UV scale (xy) and offset (zw).
	float albedo_alpha; // The material's albedo colour's alpha.
	float pad0;
	float pad1;
	float pad2;
};

layout(set = RT_ALPHA_SET, binding = 0, std430) restrict readonly buffer RTAlphaEntries {
	RTAlphaEntry data[];
}
rt_alpha_entries;

layout(set = RT_ALPHA_SET, binding = 1, std430) restrict readonly buffer RTAlphaPool {
	uint data[];
}
rt_alpha_pool;

layout(set = RT_ALPHA_SET, binding = 2) uniform sampler2DArray rt_alpha_masks;

uint rt_alpha_index(RTAlphaEntry p_entry, uint p_primitive, uint p_corner) {
	uint i = p_primitive * 3u + p_corner;
	if ((p_entry.index_flags & 1u) == 0u) {
		return i;
	}
	if ((p_entry.index_flags & 2u) != 0u) {
		uint word = rt_alpha_pool.data[p_entry.index_offset + (i >> 1u)];
		return (word >> ((i & 1u) * 16u)) & 0xFFFFu;
	}
	return rt_alpha_pool.data[p_entry.index_offset + i];
}

vec2 rt_alpha_uv(RTAlphaEntry p_entry, uint p_vertex) {
	uint at = p_entry.attribute_offset + p_vertex * p_entry.attribute_stride + p_entry.uv_offset;
	uint a = rt_alpha_pool.data[at];
	if ((p_entry.uv_flags & 1u) != 0u) {
		vec2 unorm = vec2(float(a & 0xFFFFu), float(a >> 16u)) * (1.0 / 65535.0);
		// A zero decode: the mesh kept UVs inside [0, 1] as they are, as the scene shader reads them.
		return p_entry.uv_decode.xy != vec2(0.0) ? (unorm - 0.5) * p_entry.uv_decode.xy : unorm;
	}
	return vec2(uintBitsToFloat(a), uintBitsToFloat(rt_alpha_pool.data[at + 1u]));
}

// Whether the candidate triangle a ray query stopped at is solid at the point the ray crosses it: the instance's custom
// index (its entry in the table), the triangle and the barycentric coordinates of the point (of vertices 1 and 2).
bool rt_alpha_pass(uint p_entry, uint p_primitive, vec2 p_barycentric) {
	RTAlphaEntry entry = rt_alpha_entries.data[p_entry];
	vec3 weights = vec3(1.0 - p_barycentric.x - p_barycentric.y, p_barycentric.x, p_barycentric.y);

	vec2 uv = rt_alpha_uv(entry, rt_alpha_index(entry, p_primitive, 0u)) * weights.x;
	uv += rt_alpha_uv(entry, rt_alpha_index(entry, p_primitive, 1u)) * weights.y;
	uv += rt_alpha_uv(entry, rt_alpha_index(entry, p_primitive, 2u)) * weights.z;
	uv = uv * entry.uv_material.xy + entry.uv_material.zw;
	if ((entry.uv_flags & 2u) != 0u) {
		// Half a texel in from the edges, so the repeating sampler never blends in the opposite edge.
		uv = clamp(uv, vec2(0.5 / 512.0), vec2(1.0 - 0.5 / 512.0));
	}

	float alpha = textureLod(rt_alpha_masks, vec3(uv, float(entry.layer)), 0.0).r * entry.albedo_alpha;
	return alpha >= entry.threshold;
}

// Runs the ray query q to its end, confirming the candidate triangles that pass the alpha test. A macro because a ray query
// cannot be passed to a function as an output.
#define RT_ALPHA_TRACE(q) \
	while (rayQueryProceedEXT(q)) { \
		if (rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT && \
				rt_alpha_pass(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false), uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)), rayQueryGetIntersectionBarycentricsEXT(q, false))) { \
			rayQueryConfirmIntersectionEXT(q); \
		} \
	}
