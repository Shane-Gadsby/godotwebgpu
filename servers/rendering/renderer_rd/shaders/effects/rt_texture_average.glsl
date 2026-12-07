#[compute]

#version 450

#VERSION_DEFINES

// Native Vulkan ray tracing: the average colour of an albedo texture, once per texture, for the hit table's off-screen
// shading (rt_hit_inc.glsl). 16 x 16 samples at the mip level where each covers about one texel, summed in one workgroup.
// Weighted by alpha, so a leaf texture averages to its leaves' colour, not to what its cut out texels happen to hold.

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source;

layout(set = 0, binding = 1, std430) restrict buffer Averages {
	vec4 data[];
}
averages;

layout(push_constant, std430) uniform Params {
	uint slot;
	float lod;
	uint pad0;
	uint pad1;
}
params;

shared vec4 sums[256];

void main() {
	uint i = gl_LocalInvocationIndex;
	vec2 uv = (vec2(float(i % 16u), float(i / 16u)) + 0.5) / 16.0;
	vec4 texel = textureLod(source, uv, params.lod);
	// A small floor under the weight: a texture with no alpha anywhere is averaged as it is.
	float weight = texel.a + 0.001;
	sums[i] = vec4(texel.rgb * weight, weight);
	barrier();
	for (uint step = 128u; step > 0u; step >>= 1u) {
		if (i < step) {
			sums[i] += sums[i + step];
		}
		barrier();
	}
	if (i == 0u) {
		averages.data[params.slot] = vec4(sums[0].rgb / sums[0].a, 1.0);
	}
}
