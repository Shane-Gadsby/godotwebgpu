#[compute]

#version 450

#VERSION_DEFINES

// Native Vulkan ray tracing: turns the instances of a MultiMesh into top level acceleration structure instances
// (VkAccelerationStructureInstanceKHR, 64 bytes each) on the GPU, so the transforms never have to leave it. One dispatch
// per multimesh surface; an instance that is too far from the camera is written as inactive (a null structure reference).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std430) restrict readonly buffer MultiMeshData {
	vec4 data[];
}
multimesh;

layout(set = 0, binding = 1, std430) restrict writeonly buffer InstanceData {
	// Four uvec4 per instance: the 3x4 row major transform is the first three, the fourth is
	// (custom index | mask << 24, sbt offset | flags << 24, structure address low, structure address high).
	uvec4 data[];
}
instances;

layout(push_constant, std430) uniform Params {
	vec4 model0; // The node's transform, three rows of a 3x4 matrix.
	vec4 model1;
	vec4 model2;
	vec4 aabb_position; // xyz: position of the surface's AABB, w: how far from the camera an instance is still traced, squared (0: no limit).
	vec4 aabb_size; // xyz: size of the surface's AABB when its positions are compressed (they are unorm16 inside it), (1, 1, 1) otherwise.
	vec4 camera; // xyz: camera position in world space.
	uint count; // Instances of the multimesh to write.
	uint stride; // vec4s per multimesh instance.
	uint first; // vec4 index of the multimesh's first instance.
	uint out_first; // Index of the first instance record this dispatch writes.
	uint address_low;
	uint address_high;
	uint custom_mask; // instanceCustomIndex | mask << 24, the same for every instance.
	uint flags; // Instance flags, already shifted into the top eight bits, | the shader binding table offset (the hit table entry).
}
params;

// The product of two 3x4 matrices (each treated as a 4x4 with the last row 0 0 0 1).
void mul34(vec4 a0, vec4 a1, vec4 a2, vec4 b0, vec4 b1, vec4 b2, out vec4 r0, out vec4 r1, out vec4 r2) {
	vec3 last = vec3(b0.w, b1.w, b2.w);
	r0 = vec4(a0.x * b0.xyz + a0.y * b1.xyz + a0.z * b2.xyz, dot(a0.xyz, last) + a0.w);
	r1 = vec4(a1.x * b0.xyz + a1.y * b1.xyz + a1.z * b2.xyz, dot(a1.xyz, last) + a1.w);
	r2 = vec4(a2.x * b0.xyz + a2.y * b1.xyz + a2.z * b2.xyz, dot(a2.xyz, last) + a2.w);
}

void main() {
	uint i = gl_GlobalInvocationID.x;
	if (i >= params.count) {
		return;
	}

	uint at = params.first + i * params.stride;
	vec4 m0 = multimesh.data[at + 0u];
	vec4 m1 = multimesh.data[at + 1u];
	vec4 m2 = multimesh.data[at + 2u];

	// node * multimesh instance * the AABB scale and offset compressed positions need.
	vec4 n0, n1, n2;
	mul34(params.model0, params.model1, params.model2, m0, m1, m2, n0, n1, n2);

	vec4 c0 = vec4(params.aabb_size.x, 0.0, 0.0, params.aabb_position.x);
	vec4 c1 = vec4(0.0, params.aabb_size.y, 0.0, params.aabb_position.y);
	vec4 c2 = vec4(0.0, 0.0, params.aabb_size.z, params.aabb_position.z);
	vec4 f0, f1, f2;
	mul34(n0, n1, n2, c0, c1, c2, f0, f1, f2);

	// Where the instance's origin sits, for the distance cut off; the surface's own offset is part of f.
	vec3 origin = vec3(n0.w, n1.w, n2.w);
	vec3 to_camera = origin - params.camera.xyz;
	bool traced = params.aabb_position.w <= 0.0 || dot(to_camera, to_camera) <= params.aabb_position.w;
	// A hidden instance has a zero basis, and a dead particle also sits at -infinity (particles_copy.glsl): either would
	// put a degenerate or infinite box into the structure, so it is written inactive instead.
	vec3 instance_origin = vec3(m0.w, m1.w, m2.w);
	bool degenerate = dot(abs(m0.xyz) + abs(m1.xyz) + abs(m2.xyz), vec3(1.0)) == 0.0;
	traced = traced && !degenerate && !any(isinf(instance_origin)) && !any(isnan(instance_origin));
	if (!traced) {
		f0 = vec4(0.0);
		f1 = vec4(0.0);
		f2 = vec4(0.0);
	}

	uint out_index = (params.out_first + i) * 4u;
	instances.data[out_index + 0u] = uvec4(floatBitsToUint(f0.x), floatBitsToUint(f0.y), floatBitsToUint(f0.z), floatBitsToUint(f0.w));
	instances.data[out_index + 1u] = uvec4(floatBitsToUint(f1.x), floatBitsToUint(f1.y), floatBitsToUint(f1.z), floatBitsToUint(f1.w));
	instances.data[out_index + 2u] = uvec4(floatBitsToUint(f2.x), floatBitsToUint(f2.y), floatBitsToUint(f2.z), floatBitsToUint(f2.w));
	instances.data[out_index + 3u] = uvec4(params.custom_mask, params.flags, traced ? params.address_low : 0u, traced ? params.address_high : 0u);
}
