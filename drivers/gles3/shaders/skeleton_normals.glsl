/* clang-format off */
#[modes]

mode_default =

#[specializations]

USE_SKELETON = false
USE_TANGENT = false
USE_EIGHT_WEIGHTS = false

#[vertex]

#include "stdlib_inc.glsl"

// The second skinning pass, for surfaces with ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS: the same maths as
// renderer_rd/shaders/skeleton_normals.glsl (task 1091), run by transform feedback. A skinned normal only turns with its
// bones, so this turns it (and the tangent) by as much as the triangles around the vertex turned beyond what the bones
// did. See SkinnedNormals (skinned_normals.h) for the triangle data.

// The source mesh's authored normal and tangent.
layout(location = 1) in highp vec2 in_normal;
#ifdef USE_TANGENT
layout(location = 2) in highp vec2 in_tangent;
#endif

#ifdef USE_SKELETON
#ifdef USE_EIGHT_WEIGHTS
layout(location = 10) in highp uvec4 in_bone_attrib;
layout(location = 11) in highp uvec4 in_bone_attrib2;
layout(location = 12) in highp vec4 in_weight_attrib;
layout(location = 13) in highp vec4 in_weight_attrib2;
#else
layout(location = 10) in highp uvec4 in_bone_attrib;
layout(location = 11) in highp vec4 in_weight_attrib;
#endif

uniform highp sampler2D skeleton_texture; // texunit:0
uniform highp uint skeleton_texel_offset;
#endif

// A copy of the first pass's output, a word a texel: position, normal and (with USE_TANGENT) tangent of each vertex. A
// vertex never straddles two rows.
uniform highp usampler2D posed_texture; // texunit:1
// Per vertex: first triangle entry, entry count, rest surface normal. Then the entries, one or two words each.
uniform highp usampler2D triangle_texture; // texunit:2
uniform bool packed_neighbors;

/* clang-format on */
out highp vec3 out_vertex; //tfb:
flat out highp uint out_normal; //tfb:
#ifdef USE_TANGENT
flat out highp uint out_tangent; //tfb:USE_TANGENT
#endif

#ifdef USE_TANGENT
#define VERTEX_WORDS 5u
#else
#define VERTEX_WORDS 4u
#endif

vec2 signNotZero(vec2 v) {
	return mix(vec2(-1.0), vec2(1.0), greaterThanEqual(v.xy, vec2(0.0)));
}

vec3 oct_to_vec3(vec2 oct) {
	oct = oct * 2.0 - 1.0;
	vec3 v = vec3(oct.xy, 1.0 - abs(oct.x) - abs(oct.y));
	if (v.z < 0.0) {
		v.xy = (1.0 - abs(v.yx)) * signNotZero(v.xy);
	}
	return normalize(v);
}

vec2 vec3_to_oct(vec3 e) {
	e /= abs(e.x) + abs(e.y) + abs(e.z);
	vec2 oct = e.z >= 0.0f ? e.xy : (vec2(1.0f) - abs(e.yx)) * signNotZero(e.xy);
	return oct * 0.5f + 0.5f;
}

uint word(highp usampler2D data, uint index) {
	uint width = uint(textureSize(data, 0).x);
	return texelFetch(data, ivec2(int(index % width), int(index / width)), 0).r;
}

vec3 position(uint vertex) {
	uint offset = vertex * VERTEX_WORDS;
	return uintBitsToFloat(uvec3(word(posed_texture, offset), word(posed_texture, offset + 1u), word(posed_texture, offset + 2u)));
}

// p_vector, rotated as p_from has to be to reach p_to. Both of unit length, and not opposite.
vec3 turn(vec3 p_vector, vec3 p_from, vec3 p_to) {
	float c = dot(p_from, p_to);
	vec3 k = cross(p_from, p_to);
	return p_vector * c + cross(k, p_vector) + k * (dot(k, p_vector) / (1.0 + c));
}

void main() {
	uint index = uint(gl_VertexID);
	uint base = index * VERTEX_WORDS;
	// What the first pass wrote stands wherever the triangles give nothing to go by.
	out_vertex = position(index);
	out_normal = word(posed_texture, base + 3u);
#ifdef USE_TANGENT
	out_tangent = word(posed_texture, base + 4u);
#endif

	uint first = word(triangle_texture, index * 3u);
	uint count = word(triangle_texture, index * 3u + 1u);
	vec3 rest_surface = oct_to_vec3(unpackUnorm2x16(word(triangle_texture, index * 3u + 2u)));

	vec3 sum = vec3(0.0);
	for (uint i = 0u; i < count; i++) {
		uvec2 others;
		if (packed_neighbors) {
			uint both = word(triangle_texture, first + i);
			others = uvec2(both & 0xFFFFu, both >> 16u);
		} else {
			others = uvec2(word(triangle_texture, first + i * 2u), word(triangle_texture, first + i * 2u + 1u));
		}
		// Area weighted. Front faces are clockwise.
		sum += cross(position(others.y) - out_vertex, position(others.x) - out_vertex);
	}

	// Millimeter triangles give tiny cross products: compare with zero, not with an epsilon.
	float length_squared = dot(sum, sum);
	if (!(length_squared > 0.0)) {
		return;
	}
	vec3 posed_surface = sum * inversesqrt(length_squared);

	mat4 m = mat4(1.0);
#ifdef USE_SKELETON
#define TEX(m) texelFetch(skeleton_texture, ivec2(m % 256u, m / 256u), 0)
#define GET_BONE_MATRIX(a, b, c, w) mat4(TEX(a), TEX(b), TEX(c), vec4(0.0, 0.0, 0.0, 1.0)) * w

	uvec4 bones = in_bone_attrib * uvec4(3) + uvec4(skeleton_texel_offset);
	uvec4 bones_a = bones + uvec4(1);
	uvec4 bones_b = bones + uvec4(2);

	m = GET_BONE_MATRIX(bones.x, bones_a.x, bones_b.x, in_weight_attrib.x);
	m += GET_BONE_MATRIX(bones.y, bones_a.y, bones_b.y, in_weight_attrib.y);
	m += GET_BONE_MATRIX(bones.z, bones_a.z, bones_b.z, in_weight_attrib.z);
	m += GET_BONE_MATRIX(bones.w, bones_a.w, bones_b.w, in_weight_attrib.w);

#ifdef USE_EIGHT_WEIGHTS
	bones = in_bone_attrib2 * uvec4(3) + uvec4(skeleton_texel_offset);
	bones_a = bones + uvec4(1);
	bones_b = bones + uvec4(2);

	m += GET_BONE_MATRIX(bones.x, bones_a.x, bones_b.x, in_weight_attrib2.x);
	m += GET_BONE_MATRIX(bones.y, bones_a.y, bones_b.y, in_weight_attrib2.y);
	m += GET_BONE_MATRIX(bones.z, bones_a.z, bones_b.z, in_weight_attrib2.z);
	m += GET_BONE_MATRIX(bones.w, bones_a.w, bones_b.w, in_weight_attrib2.w);
#endif
#endif // USE_SKELETON

	// The authored normal as the bones alone take it (blend shape normals are not used here).
	vec3 expected = (vec4(rest_surface, 0.0) * m).xyz;
	if (!(dot(expected, expected) > 0.0)) {
		return;
	}
	expected = normalize(expected);
	vec3 authored = oct_to_vec3(in_normal);
	vec3 normal = normalize((vec4(authored, 0.0) * m).xyz);
	// Half a turn has no axis of its own.
	bool reversed = dot(expected, posed_surface) < -0.999;
	normal = reversed ? posed_surface : normalize(turn(normal, expected, posed_surface));
	// An authored normal far from its own triangles (in the crease of a closed fold) says nothing about the surface
	// once that opens out: go over to the triangles' normal there as they turn (fully from about 30 degrees).
	float unrelated = 1.0 - smoothstep(0.7, 0.9, dot(authored, rest_surface));
	float turned = clamp((1.0 - dot(expected, posed_surface)) * 8.0, 0.0, 1.0);
	normal = normalize(mix(normal, posed_surface, unrelated * turned));
	out_normal = packUnorm2x16(vec3_to_oct(normal));

#ifdef USE_TANGENT
	// The binormal sign is which side of 0.5 the stored y lies on, and its distance from there the octahedral y.
	float signed_y = in_tangent.y * 2.0 - 1.0;
	float binormal_sign = signed_y >= 0.0 ? 1.0 : -1.0;
	vec3 tangent = oct_to_vec3(vec2(in_tangent.x, abs(signed_y)));
	vec3 t = normalize((vec4(tangent, 0.0) * m).xyz);
	t = reversed ? t : turn(t, expected, posed_surface);
	t -= normal * dot(t, normal) * max(unrelated * turned, float(reversed));
	vec2 oct = vec3_to_oct(normalize(t));
	oct.y = oct.y * 0.5 + 0.5;
	oct.y = binormal_sign >= 0.0 ? max(oct.y, 32768.0 / 65535.0) : min(1.0 - oct.y, 32767.0 / 65535.0);
	out_tangent = packUnorm2x16(oct);
#endif
}

/* clang-format off */
#[fragment]

void main() {

}
/* clang-format on */
