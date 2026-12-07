#[compute]

#version 450

#VERSION_DEFINES

// Builds the hierarchical depth buffer the shadow culling of GPU-driven rendering tests against (TASKS.md 2.76): one
// shadow map's region of the atlas, reduced to a power of two pyramid whose texels keep the farthest depth of the texels
// below them. Depth is reversed (1 near, 0 far), so farthest is the smallest value. Mip 0 reads the region of the atlas
// (source_offset, source_size) and may take several atlas texels to one of its own, which keeps the whole chain short.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(r32f, set = 1, binding = 0) uniform restrict writeonly image2D dest;

layout(push_constant, std430) uniform Params {
	ivec2 dest_size;
	ivec2 source_size;
	ivec2 source_offset; // only mip 0: where the shadow map starts in the atlas
	uint copy; // 1 for mip 0, which reads the atlas
	uint pad0;
}
params;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, params.dest_size))) {
		return;
	}
	float farthest = 1.0;
	if (params.copy == 1u) {
		// Every texel of the region this texel touches (the region's sides need not be powers of two; the pyramid's are, so
		// that a texel of any mip covers the same part of the map at every level).
		ivec2 c0 = (p * params.source_size) / params.dest_size;
		ivec2 c1 = max(((p + 1) * params.source_size + params.dest_size - 1) / params.dest_size - 1, c0);
		c1 = min(c1, params.source_size - 1);
		for (int y = c0.y; y <= c1.y; y++) {
			for (int x = c0.x; x <= c1.x; x++) {
				farthest = min(farthest, texelFetch(source, params.source_offset + ivec2(x, y), 0).x);
			}
		}
	} else {
		ivec2 s0 = p * 2;
		ivec2 s1 = min(s0 + ivec2(1), params.source_size - 1);
		for (int y = s0.y; y <= s1.y; y++) {
			for (int x = s0.x; x <= s1.x; x++) {
				farthest = min(farthest, texelFetch(source, ivec2(x, y), 0).x);
			}
		}
	}
	imageStore(dest, p, vec4(farthest));
}
