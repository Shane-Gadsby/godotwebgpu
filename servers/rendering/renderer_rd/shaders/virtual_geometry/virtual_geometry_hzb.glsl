#[compute]

#version 450

#VERSION_DEFINES

// Builds the hierarchical depth buffer virtual geometry culls against: mip 0 is the depth of the previous frame and
// every further mip keeps the farthest depth of the four texels below it, so one texel says how far away the
// farthest thing seen in that area is. Depth is reversed (1 near, 0 far), so farthest is the smallest value.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(r32f, set = 1, binding = 0) uniform restrict writeonly image2D dest;

layout(push_constant, std430) uniform Params {
	ivec2 dest_size;
	ivec2 source_size;
	uint copy; // 1 for mip 0, which takes the depth as it is
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, params.dest_size))) {
		return;
	}
	if (params.copy == 1u) {
		// The pyramid's sides are powers of two, so that a texel of any mip covers the same part of the screen at every
		// level (a half-and-round chain drifts on other sizes, and the culling would not be conservative). This level
		// takes the farthest depth of every depth texel its texel touches.
		ivec2 c0 = (p * params.source_size) / params.dest_size;
		ivec2 c1 = max(((p + 1) * params.source_size + params.dest_size - 1) / params.dest_size - 1, c0);
		float nearest_to_far = 1.0;
		for (int y = c0.y; y <= min(c1.y, params.source_size.y - 1); y++) {
			for (int x = c0.x; x <= min(c1.x, params.source_size.x - 1); x++) {
				nearest_to_far = min(nearest_to_far, texelFetch(source, ivec2(x, y), 0).x);
			}
		}
		imageStore(dest, p, vec4(nearest_to_far));
		return;
	}

	ivec2 s0 = p * 2;
	ivec2 s1 = s0 + ivec2(1);
	// An odd source size leaves a row or column over: the last texel takes it in.
	if (p.x == params.dest_size.x - 1 && s1.x < params.source_size.x - 1) {
		s1.x = params.source_size.x - 1;
	}
	if (p.y == params.dest_size.y - 1 && s1.y < params.source_size.y - 1) {
		s1.y = params.source_size.y - 1;
	}

	float d = 1.0;
	for (int y = s0.y; y <= s1.y; y++) {
		for (int x = s0.x; x <= s1.x; x++) {
			d = min(d, texelFetch(source, min(ivec2(x, y), params.source_size - 1), 0).x);
		}
	}
	imageStore(dest, p, vec4(d));
}
