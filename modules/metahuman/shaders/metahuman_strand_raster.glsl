#[compute]

#version 450

#VERSION_DEFINES

// Draws hair strands at their true width in compute. One thread takes one segment, walks the pixels it
// crosses along its longer axis and adds the share of each pixel the strand covers to storage buffers
// with atomics (WebGPU has no atomics on textures). Three runs:
//   MODE_FRONT  the nearest hair depth of each pixel, from every other strand;
//   MODE_NEAR   coverage and the nearest segment in the two depth slices just behind it;
//   MODE_FAR    the same for the two deeper slices, from every fourth strand, skipping what the near ones
//               already made solid.
// The low tier runs MODE_NEAR alone, into one slice.
// Close to the camera these runs are bound by their atomics, which the thinner runs cut without a visible
// change (card 1121).

#define GUIDE_BINDING 7
#define GEOMETRY_BINDING 0
#define INSTANCES_BINDING 2
#include "metahuman_strand_inc.glsl"

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#define MAX_STEPS 768
// Coverage is fixed point with this many steps to a pixel.
#define COVERAGE_ONE 4096.0
// The far slices are seen through the near ones only, so their run walks every fourth strand (the caller
// quarters its points; the strands are sorted so that a prefix is spread over the head) at four times the
// weight.
#ifdef MODE_FAR
#define COVERAGE_WEIGHT 4.0
#else
#define COVERAGE_WEIGHT 1.0
#endif

// Written by the front run alone. The other runs declare it read only, which lets the card cache it: that took a
// sixth off the far run.
layout(set = 0, binding = 3, std430) restrict
#ifndef MODE_FRONT
		readonly
#endif
		buffer Front {
	uint data[];
}
front;
layout(set = 0, binding = 4, std430) restrict buffer Layers {
	uint data[];
}
layers;
layout(set = 0, binding = 5) uniform sampler2D scene_depth;
#ifdef MODE_FAR
// A bit a pixel whose near slices are solid (metahuman_strand_solid.glsl).
layout(set = 0, binding = 6, std430) restrict readonly buffer Solid {
	uint data[];
}
solid_bits;
#endif

layout(push_constant, std430) uniform Params {
	uint instance;
	uint count; // Points of this instance to walk.
	uint row; // Threads in a row of workgroups.
	float pixels_per_meter; // At view depth 1.
	ivec2 size;
	vec2 depth_ab; // Scene depth d to 1 / w: (d + a) / b.
	vec4 slices; // Depth behind the front where each slice ends, meters; w: least coverage drawn.
	uint pixel_scale; // Screen pixels to a hair pixel, along each axis.
	uint low; // The low tier: no front run has been, and the depth behind comes from three texels.
	float nearest_depth; // Of the instance, meters.
	float depth_range;
}
params;

// The scene depth behind hair pixel pix: of the screen pixels it covers, the farthest (reverse depth: the
// least), so that hair seen through any of them is drawn. The upsample then keeps it off the others.
float depth_behind(ivec2 pix) {
	if (params.pixel_scale == 1u) {
		return texelFetch(scene_depth, pix, 0).r;
	}
	ivec2 last = textureSize(scene_depth, 0) - 1;
	float depth = 1.0;
	if (params.low != 0u) {
		// Three texels of a hair pixel's diagonal: reading them all for every strand took over a third of this run.
		for (uint i = 0u; i < 3u; i++) {
			ivec2 at = pix * int(params.pixel_scale) + ivec2(int(i * (params.pixel_scale - 1u) / 2u));
			depth = min(depth, texelFetch(scene_depth, min(at, last), 0).r);
		}
		return depth;
	}
	for (uint y = 0u; y < params.pixel_scale; y++) {
		for (uint x = 0u; x < params.pixel_scale; x++) {
			depth = min(depth, texelFetch(scene_depth, min(pix * int(params.pixel_scale) + ivec2(x, y), last), 0).r);
		}
	}
	return depth;
}

uint hash(uint x) {
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

#ifdef MODE_FAR
bool solid(uint pixel) {
	return (solid_bits.data[pixel >> 5u] & (1u << (pixel & 31u))) != 0u;
}
#endif

#ifndef MODE_FRONT
// Whether the point at screen position s with nearness q can add anything to the slices of this run.
bool may_contribute(vec2 s, float q, float slice_scale) {
	ivec2 p = clamp(ivec2(floor(s)), ivec2(0), params.size - 1);
	uint pixel = uint(p.y * params.size.x + p.x);
	float front_q = uintBitsToFloat(front.data[pixel]);
	if (front_q <= 0.0) {
		return true;
	}
	float behind = 1.0 / q - 1.0 / front_q;
#ifdef MODE_NEAR
	return behind <= params.slices.y * slice_scale;
#else
	return behind > params.slices.y * slice_scale && !solid(pixel);
#endif
}
#endif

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
	vec4 c0 = inst.clip_from_object * vec4(p0.xyz, 1.0);
	vec4 c1 = inst.clip_from_object * vec4(p1.xyz, 1.0);
	const float near = 0.02;
	if (c0.w < near && c1.w < near) {
		return;
	}
	if (c0.w < near) {
		c0 = mix(c0, c1, (near - c0.w) / (c1.w - c0.w));
	} else if (c1.w < near) {
		c1 = mix(c1, c0, (near - c1.w) / (c0.w - c1.w));
	}
	vec2 n0 = c0.xy / c0.w;
	vec2 n1 = c1.xy / c1.w;
	if (max(n0.x, n1.x) < -1.0 || min(n0.x, n1.x) > 1.0 || max(n0.y, n1.y) < -1.0 || min(n0.y, n1.y) > 1.0) {
		return;
	}
	// The screen in hair pixels, not quite params.size where the screen's size does not divide.
	vec2 viewport = vec2(textureSize(scene_depth, 0)) / float(params.pixel_scale);
	vec2 s0 = vec2(n0.x * 0.5 + 0.5, 0.5 - n0.y * 0.5) * viewport;
	vec2 s1 = vec2(n1.x * 0.5 + 0.5, 0.5 - n1.y * 0.5) * viewport;
	// Nearness, 1 / w: linear across the screen.
	float q0 = 1.0 / c0.w;
	float q1 = 1.0 / c1.w;
	float slice_scale = inst.shape.y;
#ifndef MODE_FRONT
	// Three points of the segment: if none can add to these slices, do not walk it at all.
	if (!may_contribute(s0, q0, slice_scale) && !may_contribute(0.5 * (s0 + s1), 0.5 * (q0 + q1), slice_scale) && !may_contribute(s1, q1, slice_scale)) {
		return;
	}
#endif
	float t0 = float(a0 & 0xfffu) / 4095.0;
	float t1 = float(a1 & 0xfffu) / 4095.0;
	// Widths in pixels.
	float w0 = p0.w * inst.shape.x * mix(inst.shape.z, inst.shape.w, t0) * params.pixels_per_meter * q0;
	float w1 = p1.w * inst.shape.x * mix(inst.shape.z, inst.shape.w, t1) * params.pixels_per_meter * q1;

	vec2 d = s1 - s0;
	vec2 ad = abs(d);
	bool x_major = ad.x >= ad.y;
	float major = max(ad.x, ad.y);
	int steps = int(clamp(ceil(major), 1.0, float(MAX_STEPS)));
	float len = length(d);
	float per_step = max(major, 1e-4) / float(steps);
	float slope = len / max(major, 1e-4); // How much taller the line is in a column than its width.
	uint id = inst.ids.y + local_index;
	uint random = hash(id);

	for (int i = 0; i < steps; i++) {
		float t = (float(i) + 0.5) / float(steps);
		vec2 s = s0 + d * t;
		float q = mix(q0, q1, t);
		float width = mix(w0, w1, t);
		float h = max(major < 1.0 ? width : width * slope, 1e-5);
		float column = major < 1.0 ? len : per_step;
		float minor = x_major ? s.y : s.x;
		int major_pixel = int(floor(x_major ? s.x : s.y));
		float low = minor - h * 0.5;
		float high = minor + h * 0.5;
		int first = int(floor(low));
		int last = min(int(floor(high)), first + 7);
		for (int m = first; m <= last; m++) {
			float coverage = (min(high, float(m + 1)) - max(low, float(m))) * column;
			if (coverage < params.slices.w) {
				continue;
			}
			ivec2 pix = x_major ? ivec2(major_pixel, m) : ivec2(m, major_pixel);
			if (any(lessThan(pix, ivec2(0))) || any(greaterThanEqual(pix, params.size))) {
				continue;
			}
			uint pixel = uint(pix.y * params.size.x + pix.x);
			// Behind the opaque scene (reverse depth: nearer is larger).
			if (q <= (depth_behind(pix) + params.depth_ab.x) / params.depth_ab.y) {
				continue;
			}
#ifdef MODE_FRONT
			atomicMax(front.data[pixel], floatBitsToUint(q));
#else
			float behind = 1.0 / q - 1.0 / max(uintBitsToFloat(front.data[pixel]), 1e-9);
			vec3 ends = params.slices.xyz * slice_scale;
			int k = int(behind > ends.x) + int(behind > ends.y) + int(behind > ends.z);
#ifdef MODE_NEAR
			if (params.low != 0u) {
				// No front depth: one slice, ordered from the head's near side.
				k = 0;
				behind = 1.0 / q - params.nearest_depth;
			}
			if (k >= 2) {
				continue;
			}
#else
			if (k < 2 || solid(pixel)) {
				continue;
			}
#endif
			// Dithered rounding, so that thin coverage adds up to the right total.
			random = hash(random);
			uint fixed_coverage = uint(coverage * COVERAGE_WEIGHT * COVERAGE_ONE + float(random & 0xffffu) / 65536.0);
			if (fixed_coverage == 0u) {
				continue;
			}
			uint base = (pixel * uint(SLICES) + uint(k)) * 2u;
			atomicAdd(layers.data[base], fixed_coverage);
			float from = k == 0 ? 0.0 : (k == 1 ? ends.x : (k == 2 ? ends.y : ends.z));
			float to = k == 0 ? ends.x : (k == 1 ? ends.y : (k == 2 ? ends.z : ends.z * 4.0));
			// The reduced tier's second slice has no far end: order its segments over the first stretch of it.
			if (ends.y > 100.0) {
				to = min(to, from + 0.08);
			}
			if (params.low != 0u) {
				to = params.depth_range;
			}
			uint nearness = uint(255.0 * (1.0 - clamp((behind - from) / (to - from), 0.0, 1.0)));
			atomicMax(layers.data[base + 1u], (nearness << 24) | (id & 0xffffffu));
#endif
		}
	}
}
