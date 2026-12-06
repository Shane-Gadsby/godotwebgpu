#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform sampler2D depth_buffer;
layout(set = 0, binding = 2) uniform sampler2D normal_roughness_buffer;

// Guide buffers for an external denoiser (DLSS Ray Reconstruction): the renderer's own buffers, put in the layout it asks for.
// World space normals in xyz and linear roughness in w, both 0 where there is sky (the guide's default for it).
layout(rgba16f, set = 1, binding = 0) uniform restrict writeonly image2D output_normals;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}

	float depth = texelFetch(depth_buffer, pixel, 0).x;
	if (depth <= 0.0) {
		imageStore(output_normals, pixel, vec4(0.0));
		return;
	}

	vec4 stored = texelFetch(normal_roughness_buffer, pixel, 0);
	vec3 view_normal = normalize(stored.xyz * 2.0 - 1.0);
	vec3 world_normal = normalize(mat3(rt_scene.view_to_world) * view_normal);
	imageStore(output_normals, pixel, vec4(world_normal, clamp(rt_decode_roughness(stored.w), 0.0, 1.0)));
}
