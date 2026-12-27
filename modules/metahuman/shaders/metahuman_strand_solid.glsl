#[compute]

#version 450

#VERSION_DEFINES

// Between the near and the far strand raster runs: a bit a pixel, set where the near slices already hide what
// is behind them, so that the far run skips it. The far run could read the near slices itself, but reading the
// buffer it is adding to costs far more than reading these bits (MetaHumanStrandEffect).

#include "metahuman_strand_inc.glsl"

// One thread makes one word.
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std430) restrict readonly buffer Layers {
	uint data[];
}
layers;
layout(set = 0, binding = 1, std430) restrict writeonly buffer Solid {
	uint data[];
}
solid_bits;

layout(push_constant, std430) uniform Params {
	uint pixels;
	uint row; // Threads in a row of workgroups.
	uint pad0;
	uint pad1;
}
params;

void main() {
	uint word = gl_GlobalInvocationID.x + gl_GlobalInvocationID.y * params.row;
	if (word * 32u >= params.pixels) {
		return;
	}
	uint bits = 0u;
	uint count = min(32u, params.pixels - word * 32u);
	for (uint i = 0u; i < count; i++) {
		uint pixel = word * 32u + i;
		if (layers.data[pixel * uint(SLICES * 2)] + layers.data[pixel * uint(SLICES * 2) + 2u] >= SOLID_COVERAGE) {
			bits |= 1u << i;
		}
	}
	solid_bits.data[word] = bits;
}
