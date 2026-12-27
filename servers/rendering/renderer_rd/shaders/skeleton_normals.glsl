#[compute]

#version 450

#VERSION_DEFINES

// The second skinning pass, for surfaces with ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS. A skinned normal only turns with
// its bones, so where vertices move without turning (a face, moved by joint translation) it ends up wrong. This turns
// the skinned normal and tangent by as much as the triangles around the vertex turned beyond what the bones did. The
// rest pose comes out as authored. See SkinnedNormals for the buffer of triangles.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Positions are read, normals and tangents written.
layout(set = 0, binding = 0, std430) buffer restrict DstVertexData {
	uint data[];
}
dst_vertices;

layout(set = 1, binding = 0, std430) buffer restrict readonly SrcVertexData {
	uint data[];
}
src_vertices;

layout(set = 1, binding = 1, std430) buffer restrict readonly BoneWeightData {
	uint data[];
}
src_bone_weights;

// Per vertex: first triangle entry, entry count, rest normal. Then an entry per triangle around a vertex: the other two
// corners, in winding order, as two uints or packed into one.
layout(set = 1, binding = 2, std430) buffer restrict readonly TriangleData {
	uint data[];
}
triangles;

layout(set = 2, binding = 0, std430) buffer restrict readonly SkeletonData {
	vec4 data[];
}
bone_transforms;

layout(push_constant, std430) uniform Params {
	uint vertex_count;
	uint skin_stride;
	uint skin_weight_offset;
	uint bone_offset;

	uint normal_tangent_stride;
	bool has_tangent;
	bool has_skeleton;
	bool packed_neighbors;
}
params;

#include "skeleton_encoding_inc.glsl"

vec3 position(uint p_vertex) {
	uint offset = p_vertex * 3;
	return uintBitsToFloat(uvec3(dst_vertices.data[offset], dst_vertices.data[offset + 1], dst_vertices.data[offset + 2]));
}

// The rows of the four bone matrices named at p_offset, weighted.
mat4 bone_matrix(uint p_offset) {
	uvec2 bones = uvec2(src_bone_weights.data[p_offset], src_bone_weights.data[p_offset + 1]);
	uvec4 bone = uvec4(bones.x & 0xFFFF, bones.x >> 16, bones.y & 0xFFFF, bones.y >> 16) * 3 + params.bone_offset;
	uint weights_offset = p_offset + params.skin_weight_offset;
	vec4 weights = vec4(unpackUnorm2x16(src_bone_weights.data[weights_offset]), unpackUnorm2x16(src_bone_weights.data[weights_offset + 1]));

	mat4 m = mat4(0.0);
	for (uint i = 0; i < 4; i++) {
		m += mat4(bone_transforms.data[bone[i]], bone_transforms.data[bone[i] + 1], bone_transforms.data[bone[i] + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weights[i];
	}
	return m;
}

// p_vector, rotated as p_from has to be to reach p_to. Both of unit length, and not opposite.
vec3 turn(vec3 p_vector, vec3 p_from, vec3 p_to) {
	float c = dot(p_from, p_to);
	vec3 k = cross(p_from, p_to);
	return p_vector * c + cross(k, p_vector) + k * (dot(k, p_vector) / (1.0 + c));
}

void main() {
	uint index = gl_GlobalInvocationID.x;
	if (index >= params.vertex_count) {
		return;
	}

	uint first = triangles.data[index * 3];
	uint count = triangles.data[index * 3 + 1];
	vec3 rest_surface = decode_uint_oct_to_norm(triangles.data[index * 3 + 2]);

	vec3 origin = position(index);
	vec3 sum = vec3(0.0);
	for (uint i = 0; i < count; i++) {
		uvec2 others;
		if (params.packed_neighbors) {
			uint both = triangles.data[first + i];
			others = uvec2(both & 0xFFFF, both >> 16);
		} else {
			others = uvec2(triangles.data[first + i * 2], triangles.data[first + i * 2 + 1]);
		}
		// Area weighted. Front faces are clockwise.
		sum += cross(position(others.y) - origin, position(others.x) - origin);
	}

	// Millimeter triangles give tiny cross products: compare with zero, not with an epsilon.
	float length_squared = dot(sum, sum);
	if (!(length_squared > 0.0)) {
		return;
	}
	vec3 posed_surface = sum * inversesqrt(length_squared);

	mat4 m = mat4(1.0);
	if (params.has_skeleton) {
		uint skin_offset = params.skin_stride * index;
		m = bone_matrix(skin_offset);
		if (params.skin_weight_offset == 4) {
			m += bone_matrix(skin_offset + 2);
		}
	}

	// The authored normal as the bones alone take it (blend shape normals are not used here).
	uint src_normal = params.vertex_count * 3 + index * params.normal_tangent_stride;
	uint dst_normal = src_normal;
	vec3 expected = (vec4(rest_surface, 0.0) * m).xyz;
	if (!(dot(expected, expected) > 0.0)) {
		return;
	}
	expected = normalize(expected);
	vec3 authored = decode_uint_oct_to_norm(src_vertices.data[src_normal]);
	vec3 normal = normalize((vec4(authored, 0.0) * m).xyz);
	// Half a turn has no axis of its own.
	bool reversed = dot(expected, posed_surface) < -0.999;
	normal = reversed ? posed_surface : normalize(turn(normal, expected, posed_surface));
	// An authored normal far from its own triangles (in the crease of a closed fold) says nothing about the surface
	// once that opens out: go over to the triangles' normal there as they turn (fully from about 30 degrees).
	float unrelated = 1.0 - smoothstep(0.7, 0.9, dot(authored, rest_surface));
	float turned = clamp((1.0 - dot(expected, posed_surface)) * 8.0, 0.0, 1.0);
	normal = normalize(mix(normal, posed_surface, unrelated * turned));
	dst_vertices.data[dst_normal] = encode_norm_to_uint_oct(normal);

	if (params.has_tangent) {
		vec4 tangent = decode_uint_oct_to_tang(src_vertices.data[src_normal + 1]);
		vec3 t = normalize((vec4(tangent.xyz, 0.0) * m).xyz);
		t = reversed ? t : turn(t, expected, posed_surface);
		t -= normal * dot(t, normal) * max(unrelated * turned, float(reversed));
		dst_vertices.data[dst_normal + 1] = encode_tang_to_uint_oct(vec4(normalize(t), tangent.w));
	}
}
