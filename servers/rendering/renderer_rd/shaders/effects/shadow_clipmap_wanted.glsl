#[compute]

#version 450

#VERSION_DEFINES

// Which near levels of the shadow clipmap the picture can use (board task 1130): every 8th pixel of the depth pre-pass
// marks the levels within reach of its distance, and the CPU stops drawing the ones nobody marks. The aim is that of
// Lauritzen et al., "Sample Distribution Shadow Maps", I3D 2011: fit the shadow maps to what is seen.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef USE_MSAA
layout(set = 0, binding = 0) uniform sampler2DMS depth_texture;
#else
layout(set = 0, binding = 0) uniform sampler2D depth_texture;
#endif

layout(set = 0, binding = 1, std430) restrict buffer Wanted {
	uint mask;
}
wanted;

layout(push_constant, std430) uniform Params {
	mat4 inv_projection;
	ivec2 size;
	float inner_radius; // The reach of level 0.
	float lens; // The factor the scene shader multiplies distances by.
	uint near_count;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

#define STEP 8

// The level scene_forward_clustered.glsl starts at for a distance (the same sum, see there).
uint first_level(float p_distance) {
	uint exponent = uint(clamp(ceil(log2(max(p_distance / params.inner_radius, 1.0))), 0.0, 31.0));
	uint skipped = 4u - params.near_count; // Only run with near levels.
	return exponent < params.near_count ? exponent : max(exponent, params.near_count + skipped) - skipped;
}

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) * STEP + STEP / 2;
	if (any(greaterThanEqual(pixel, params.size))) {
		return;
	}
	float depth = texelFetch(depth_texture, pixel, 0).r; // Sample 0 of a multisampled buffer.
	if (depth <= 0.0) {
		return; // Nothing there (reversed depth).
	}
	vec2 uv = (vec2(pixel) + 0.5) / vec2(params.size);
	vec4 view = params.inv_projection * vec4(uv * 2.0 - 1.0, depth, 1.0);
	float seen = length(view.xyz / view.w) * params.lens;
	// Margins: what comes nearer is noticed before it gets there, and the blend into the next level has its level.
	uint low = first_level(seen / 1.5);
	uint high = min(first_level(seen * 1.25), params.near_count);
	uint mask = 0u;
	for (uint l = low; l < high + 1u && l < params.near_count; l++) {
		mask |= 1u << l;
	}
	if (mask != 0u) {
		atomicOr(wanted.mask, mask);
	}
}
