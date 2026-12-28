#[compute]

#version 450

#VERSION_DEFINES

// The nearest hair of each texel of a directional light's shadow cascade, from the strands themselves. A
// strand is far thinner than a texel, so it is written with a probability equal to the share of the texel it
// covers (stochastic transparency: Enderton, Sintorn, Shirley and Luebke, I3D 2010); the shadow filter then
// averages the texels into how much the hair there lets through. The renderer lays the result into the shadow
// map (StrandHairComposite::composite_shadow()).

#define GUIDE_BINDING 7
#define GEOMETRY_BINDING 0
#define INSTANCES_BINDING 2
#include "metahuman_strand_inc.glsl"

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#define MAX_STEPS 256

// 1 / w is not needed: the cascades are orthographic. Depth is reverse Z (nearer is larger), stored as float
// bits, which order as unsigned integers do.
layout(set = 0, binding = 3, std430) restrict buffer Depths {
	uint data[];
}
depths;

// The instances' view_from_object is world from object here.
layout(push_constant, std430) uniform Params {
	mat4 clip_from_world; // As the shadow map is drawn: Y down.
	uint instance;
	uint count; // Points of this instance to walk.
	uint row; // Threads in a row of workgroups.
	float texels_per_meter;
	ivec2 size;
	uint pad[2];
}
params;

uint hash(uint x) {
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

void main() {
	uint local_index = gl_GlobalInvocationID.x + gl_GlobalInvocationID.y * params.row;
	if (local_index >= params.count) {
		return;
	}
	Instance inst = instances.data[params.instance];
	uint j = inst.ids.x + local_index;
	uint a0 = strand_attribute(inst, j);
	if ((a0 & 0x80000000u) != 0u) {
		return; // The last point of its strand.
	}
	uint a1 = strand_attribute(inst, j + 1u);
	vec4 p0 = strand_point(j);
	vec4 p1 = strand_point(j + 1u);
	if (inst.guides.z > 0u) {
		p0.xyz += guide_offset(inst.guides, strand_attribute(inst, j + inst.guides.w), float(a0 & 0xfffu) / 4095.0, inst.guides.x, p0.xyz);
		p1.xyz += guide_offset(inst.guides, strand_attribute(inst, j + 1u + inst.guides.w), float(a1 & 0xfffu) / 4095.0, inst.guides.x, p1.xyz);
	}
	mat4 clip_from_object = params.clip_from_world * inst.view_from_object;
	vec4 c0 = clip_from_object * vec4(p0.xyz, 1.0);
	vec4 c1 = clip_from_object * vec4(p1.xyz, 1.0);
	vec2 size = vec2(params.size);
	vec2 s0 = (c0.xy * 0.5 + 0.5) * size;
	vec2 s1 = (c1.xy * 0.5 + 0.5) * size;
	if (any(greaterThan(min(s0, s1), size)) || any(lessThan(max(s0, s1), vec2(0.0)))) {
		return;
	}
	float t0 = float(a0 & 0xfffu) / 4095.0;
	float t1 = float(a1 & 0xfffu) / 4095.0;
	// Widths in texels.
	float w0 = p0.w * inst.shape.x * mix(inst.shape.z, inst.shape.w, t0) * params.texels_per_meter;
	float w1 = p1.w * inst.shape.x * mix(inst.shape.z, inst.shape.w, t1) * params.texels_per_meter;
	// One sample a texel crossed along the longer axis, each taking that column's share of the strand.
	vec2 d = s1 - s0;
	float major = max(abs(d.x), abs(d.y));
	int steps = int(clamp(ceil(major), 1.0, float(MAX_STEPS)));
	float per_step = length(d) / float(steps);
	uint random = hash(inst.ids.y + local_index + params.instance * 0x9e3779b9u);
	for (int i = 0; i < steps; i++) {
		float t = (float(i) + 0.5) / float(steps);
		vec2 s = s0 + d * t;
		// Jittered across the line, so that a strand lands in the texels it covers part of.
		random = hash(random);
		float width = mix(w0, w1, t);
		vec2 across = major > 0.0 ? vec2(-d.y, d.x) / length(d) : vec2(1.0, 0.0);
		s += across * width * (float(random >> 16) / 65536.0 - 0.5);
		if (float(random & 0xffffu) / 65536.0 >= width * per_step) {
			continue;
		}
		ivec2 pix = ivec2(floor(s));
		if (any(lessThan(pix, ivec2(0))) || any(greaterThanEqual(pix, params.size))) {
			continue;
		}
		// Casters nearer the light than the cascade's box are flattened onto it, as the pancake does.
		float depth = clamp(mix(c0.z, c1.z, t), 0.0, 1.0);
		atomicMax(depths.data[pix.y * params.size.x + pix.x], floatBitsToUint(depth));
	}
}
