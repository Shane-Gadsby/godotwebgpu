#[compute]

#version 450

#VERSION_DEFINES

// Native Vulkan ray tracing: resamples the alpha channel of an albedo texture into one layer of the mask texture array the
// alpha test of ray traced surfaces reads (see rt_alpha_inc.glsl), at the mip level that matches the mask's size.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(r8, set = 0, binding = 1) uniform restrict writeonly image2DArray masks;

layout(push_constant, std430) uniform Params {
	uint layer;
	uint size; // The mask's width and height.
	float lod; // The source's mip level to read.
	float pad;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(params.size)))) {
		return;
	}
	vec2 uv = (vec2(pixel) + 0.5) / float(params.size);
	float alpha = textureLod(source, uv, params.lod).a;
	imageStore(masks, ivec3(pixel, int(params.layer)), vec4(alpha));
}
