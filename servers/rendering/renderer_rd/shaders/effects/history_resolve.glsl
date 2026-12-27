#[compute]

#version 450

#VERSION_DEFINES

// Filters a temporal upscaler's oversized history down to the window: each output pixel is the area average of the
// history texels under it. The history is at most twice the window each way, so that is at most three texels along each
// axis, and neighbouring pairs are read with one linear fetch: one fetch at a history scale of 2.0, four or fewer below.
// Measured against Mitchell-Netravali and Catmull-Rom filters (linear, weighted and square root averaging), the plain
// area average stayed closest to a 32 sample reference and kept the most detail.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source_history;
layout(rgba16f, set = 0, binding = 1) uniform restrict writeonly image2D dest_image;

layout(push_constant, std430) uniform Params {
	ivec2 dest_size;
	ivec2 source_size;
}
params;

// The fetches along one axis for the output pixel covering `ratio` history texels from `start` (in texel coordinates,
// where texel i covers i to i + 1). Returns how many: one or two.
int axis_fetches(float start, float ratio, out vec2 positions, out vec2 weights) {
	float end = start + ratio;
	float first = floor(start);
	// The coverage of three texels; a ratio of at most 2 never touches a fourth.
	vec3 w = max(vec3(0.0), min(vec3(first + 1.0, first + 2.0, first + 3.0), vec3(end)) - max(vec3(first, first + 1.0, first + 2.0), vec3(start))) / ratio;
	// The first two in one linear fetch.
	weights.x = w.x + w.y;
	positions.x = first + 0.5 + w.y / weights.x;
	weights.y = w.z;
	positions.y = first + 2.5;
	return w.z > 0.0 ? 2 : 1;
}

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, params.dest_size))) {
		return;
	}
	vec2 ratio = vec2(params.source_size) / vec2(params.dest_size);
	vec2 start = vec2(pixel) * ratio;

	vec2 x_positions;
	vec2 x_weights;
	vec2 y_positions;
	vec2 y_weights;
	int x_count = axis_fetches(start.x, ratio.x, x_positions, x_weights);
	int y_count = axis_fetches(start.y, ratio.y, y_positions, y_weights);

	vec2 texel = 1.0 / vec2(params.source_size);
	vec4 sum = vec4(0.0);
	for (int y = 0; y < y_count; y++) {
		for (int x = 0; x < x_count; x++) {
			sum += textureLod(source_history, vec2(x_positions[x], y_positions[y]) * texel, 0.0) * (x_weights[x] * y_weights[y]);
		}
	}

	imageStore(dest_image, pixel, sum);
}
