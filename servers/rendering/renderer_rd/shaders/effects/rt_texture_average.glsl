#[compute]

#version 450

#VERSION_DEFINES

// Native Vulkan ray tracing: what the hit table's off-screen shading (rt_hit_inc.glsl) knows of an albedo texture, once per
// texture.
//
// The average colour (the default mode): 16 x 16 samples at the mip level where each covers about one texel, summed in
// one workgroup. Weighted by alpha, so a leaf texture averages to its leaves' colour, not to what its cut out texels happen
// to hold.
//
// MODE_DETAIL: one mip of the texture's small copy (a layer of RaytracingScene's hit detail array), each texel four
// samples of the source at the mip where each covers about one source texel, weighted by alpha the same way. rgb goes in
// as the square root of the linear colour, so an 8 bit texel keeps its darks.

#ifdef MODE_DETAIL
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#else
layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;
#endif

layout(set = 0, binding = 0) uniform sampler2D source;

#ifdef MODE_DETAIL
layout(rgba8, set = 0, binding = 1) uniform restrict writeonly image2D detail;
#else
layout(set = 0, binding = 1, std430) restrict buffer Averages {
	vec4 data[];
}
averages;
#endif

layout(push_constant, std430) uniform Params {
	uint slot; // The average's slot.
	float lod; // The source mip the samples read.
	uint size; // MODE_DETAIL: the width and height of the mip written.
	uint pad1;
}
params;

#ifdef MODE_DETAIL

void main() {
	ivec2 texel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(texel, ivec2(params.size)))) {
		return;
	}
	float inv_size = 1.0 / float(params.size);
	vec2 center = (vec2(texel) + 0.5) * inv_size;
	vec3 sum = vec3(0.0);
	float weight_sum = 0.0;
	float alpha_sum = 0.0;
	for (int k = 0; k < 4; k++) {
		vec2 offset = (vec2(float(k & 1), float(k >> 1)) - 0.5) * 0.5 * inv_size;
		vec4 sample_color = textureLod(source, center + offset, params.lod);
		float weight = sample_color.a + 0.001;
		sum += sample_color.rgb * weight;
		weight_sum += weight;
		alpha_sum += sample_color.a;
	}
	imageStore(detail, texel, vec4(sqrt(max(sum / weight_sum, vec3(0.0))), alpha_sum * 0.25));
}

#else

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

#endif
