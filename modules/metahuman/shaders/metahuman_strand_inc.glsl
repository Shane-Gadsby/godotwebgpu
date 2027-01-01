// Shared by the strand raster and resolve shaders (MetaHumanStrandEffect, which fills these).

#define SLICES 4
// Near coverage that hides what is behind it: 1 - exp(-4.6) is 99%, in steps of 1 / 4096 of a pixel.
#define SOLID_COVERAGE 18842u

// One head's hair on screen.
struct Instance {
	mat4 clip_from_object; // Y up, w the view depth.
	mat4 view_from_object;
	mat4 motion_from_object; // Clip without the jitter, Y up, this frame and last.
	mat4 previous_motion_from_object;
	uvec4 ids; // First point of its groom, first segment id, points drawn, points of the groom.
	vec4 shape; // Width scale (decimation included), slice depth scale, root width scale, tip width scale.
	vec4 atlas_offset; // Density atlas uvw of the grid's origin; w: root darkening.
	vec4 atlas_scale; // Density atlas uvw per object unit; w: scatter.
	vec4 grid_origin; // Object space; w: roughness.
	vec4 grid_extent; // w: specular.
	vec4 head_center; // Object space; w: share of greyed strands.
	vec4 root_color; // Linear, as are the colors below.
	vec4 tip_color;
	vec4 variation_a;
	vec4 variation_b;
	vec4 hair_color;
	vec4 white_color;
	// Simulation: first row of the guide texture this frame and last, points a guide (0: none), and where the
	// groom's guide words are after its attributes.
	uvec4 guides;
	// x: where the attribute words start in the geometry buffer, in uvec4s. y: the hair's fade, as float bits.
	// z: 1 for a face groom.
	uvec4 store;
};

#define MAX_INSTANCES 128

#ifdef GEOMETRY_BINDING
// The grooms' points (position, width), one uvec4 each, and after them their attribute words and guide words,
// four to a uvec4: in one buffer, as WebGPU allows a compute shader 8 storage buffers.
layout(set = 0, binding = GEOMETRY_BINDING, std430) restrict readonly buffer Geometry {
	uvec4 data[];
}
geometry;

vec4 strand_point(uint i) {
	return uintBitsToFloat(geometry.data[i]);
}

uint strand_attribute(Instance inst, uint i) {
	return geometry.data[inst.store.x + (i >> 2u)][i & 3u];
}

// A uniform buffer, for the same reason.
layout(set = 0, binding = INSTANCES_BINDING, std140) uniform Instances {
	Instance data[MAX_INSTANCES];
}
instances;
#endif

#ifdef GUIDE_BINDING
// Per guide (row) and point, how far MetaHumanHairSimulator has moved it, in the groom's space.
layout(set = 0, binding = GUIDE_BINDING) uniform sampler2D guide_offsets;

// A texture is at most 8192 rows everywhere (WebGPU's limit): the rows past that go into further blocks of
// columns beside the first, each "block" texels wide (guides.z above its low 16 bits).
ivec2 guide_texel(uint x, uint row, uint block) {
	return ivec2(int(x + (row / 8192u) * block), int(row % 8192u));
}

vec3 one_guide_offset(uint row, int points, float t, uint block) {
	float x = clamp(t, 0.0, 1.0) * float(points - 1);
	int i = int(x);
	vec3 a = texelFetch(guide_offsets, guide_texel(uint(i), row, block), 0).xyz;
	vec3 b = texelFetch(guide_offsets, guide_texel(uint(min(i + 1, points - 1)), row, block), 0).xyz;
	return mix(a, b, x - float(i));
}

// What moves the point p (rest), t along a strand with guide word "word" (two guides of 12 bits, the first
// one's share in 8), as the ribbons' shader has it. first_row: guides.x, or .y for last frame's.
vec3 guide_offset(uvec4 guides, uint word, float t, uint first_row, vec3 p) {
	int points = int(guides.z & 0xffffu);
	uint block = guides.z >> 16u;
	if (points == 1) {
		// A skinned groom: the word is the strand's cluster, four texels each, filling the block's width
		// (MetaHumanStrandData::get_skin_offsets()), the cluster's root in their alphas.
		uint a_row = block / 4u;
		ivec2 at = guide_texel((word % a_row) * 4u, first_row + word / a_row, block);
		vec4 offset = texelFetch(guide_offsets, at, 0);
		vec4 x = texelFetch(guide_offsets, at + ivec2(1, 0), 0);
		vec4 y = texelFetch(guide_offsets, at + ivec2(2, 0), 0);
		vec4 z = texelFetch(guide_offsets, at + ivec2(3, 0), 0);
		return offset.xyz + mat3(x.xyz, y.xyz, z.xyz) * (p - vec3(x.w, y.w, z.w));
	}
	vec3 a = one_guide_offset(first_row + (word & 0xfffu), points, t, block);
	vec3 b = one_guide_offset(first_row + ((word >> 12u) & 0xfffu), points, t, block);
	return mix(b, a, float(word >> 24u) / 255.0);
}
#endif
