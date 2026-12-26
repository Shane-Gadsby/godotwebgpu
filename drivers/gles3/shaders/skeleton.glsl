/* clang-format off */
#[modes]

mode_default =

#[specializations]

MODE_2D = true
USE_BLEND_SHAPES = false
USE_SKELETON = false
USE_NORMAL = false
USE_TANGENT = false
USE_EIGHT_WEIGHTS = false
USE_WEIGHT_TEXTURE = false

#[vertex]

#include "stdlib_inc.glsl"

#ifdef MODE_2D
#define VFORMAT vec2
#else
#define VFORMAT vec3
#endif

// These come from the source mesh.
layout(location = 0) in highp VFORMAT in_vertex;
#ifdef USE_NORMAL
layout(location = 1) in highp vec2 in_normal;
#endif
#ifdef USE_TANGENT
layout(location = 2) in highp vec2 in_tangent;
#endif

#ifdef USE_SKELETON
#ifdef USE_EIGHT_WEIGHTS
layout(location = 10) in highp uvec4 in_bone_attrib;
layout(location = 11) in highp uvec4 in_bone_attrib2;
layout(location = 12) in mediump vec4 in_weight_attrib;
layout(location = 13) in mediump vec4 in_weight_attrib2;
#else
layout(location = 10) in highp uvec4 in_bone_attrib;
layout(location = 11) in mediump vec4 in_weight_attrib;
#endif

uniform highp sampler2D skeleton_texture; // texunit:0
uniform highp uint skeleton_texel_offset;
#endif

#ifdef USE_BLEND_SHAPES
// Every shape of the surface. A shape's block holds a texel a vertex (the position's bits, then the normal as a static mesh
// stores it), followed by the tangents, four vertices to a texel.
uniform highp usampler2D blend_shape_texture; // texunit:1
uniform highp uint blend_shape_block;
uniform highp uint blend_shape_vertex_count;
uniform highp float blend_base_weight;
uniform highp uint blend_active_count;
#define MAX_BLEND_WEIGHT_VECTORS 128

// The shapes with a weight, two to a vector: index, weight, index, weight.
#ifdef USE_WEIGHT_TEXTURE
uniform highp sampler2D blend_weight_texture; // texunit:2
#define SHAPE_PAIR(i) texelFetch(blend_weight_texture, ivec2(int((i) % 256u), int((i) / 256u)), 0)
#else
uniform highp vec4 blend_weights[MAX_BLEND_WEIGHT_VECTORS];
#define SHAPE_PAIR(i) blend_weights[i]
#endif
#endif // USE_BLEND_SHAPES

/* clang-format on */
out highp VFORMAT out_vertex; //tfb:

// Each octahedral normal and tangent is written as two unorm16, as a static mesh stores them.
#ifdef USE_NORMAL
flat out highp uint out_normal; //tfb:USE_NORMAL
#endif
#ifdef USE_TANGENT
flat out highp uint out_tangent; //tfb:USE_TANGENT
#endif

#ifdef USE_SKELETON
uniform mediump vec2 skeleton_transform_x;
uniform mediump vec2 skeleton_transform_y;
uniform mediump vec2 skeleton_transform_offset;

uniform mediump vec2 inverse_transform_x;
uniform mediump vec2 inverse_transform_y;
uniform mediump vec2 inverse_transform_offset;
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

vec4 oct_to_tang(vec2 oct_sign_encoded) {
	// The binormal sign is which side of 0.5 the stored y lies on, and its distance from there the octahedral y.
	float signed_y = oct_sign_encoded.y * 2.0 - 1.0;
	return vec4(oct_to_vec3(vec2(oct_sign_encoded.x, abs(signed_y))), signed_y >= 0.0 ? 1.0 : -1.0);
}

vec2 tang_to_oct(vec4 base) {
	vec2 oct = vec3_to_oct(base.xyz);
	// Encode binormal sign in y component
	oct.y = oct.y * 0.5f + 0.5f;
	oct.y = base.w >= 0.0f ? oct.y : 1.0 - oct.y;
	return oct;
}

uint pack_oct(vec2 oct) {
	return packUnorm2x16(oct);
}

// The binormal sign is which side of 0.5 y lies on, so it must not round across it.
uint pack_oct_tangent(vec2 oct, float binormal_sign) {
	oct.y = binormal_sign >= 0.0 ? max(oct.y, 32768.0 / 65535.0) : min(oct.y, 32767.0 / 65535.0);
	return packUnorm2x16(oct);
}

#ifdef USE_BLEND_SHAPES
uvec4 shape_texel(uint index) {
	uint width = uint(textureSize(blend_shape_texture, 0).x);
	return texelFetch(blend_shape_texture, ivec2(int(index % width), int(index / width)), 0);
}

// Adds one shape to the sums. They hold the weighted base already.
void add_blend_shape(uint shape, float weight, inout VFORMAT vertex
#ifdef USE_NORMAL
		,
		inout vec3 normal
#endif
#ifdef USE_TANGENT
		,
		inout vec3 tangent
#endif
) {
	uint vertex_id = uint(gl_VertexID);
	uint first = shape * blend_shape_block;
	uvec4 data = shape_texel(first + vertex_id);
#ifdef MODE_2D
	vertex += uintBitsToFloat(data.xy) * weight;
#else
	vertex += uintBitsToFloat(data.xyz) * weight;
#endif
#ifdef USE_NORMAL
	normal += oct_to_vec3(unpackUnorm2x16(data.w)) * weight;
#endif
#ifdef USE_TANGENT
	uint packed_tangent = shape_texel(first + blend_shape_vertex_count + vertex_id / 4u)[vertex_id % 4u];
	tangent += oct_to_tang(unpackUnorm2x16(packed_tangent)).xyz * weight;
#endif
}
#endif // USE_BLEND_SHAPES

void main() {
	vec2 final_normal = vec2(0.0);
	vec2 final_tangent = vec2(0.0);
	float final_binormal_sign = 1.0;
	out_vertex = in_vertex;
#ifdef USE_NORMAL
	final_normal = in_normal;
#endif
#ifdef USE_TANGENT
	final_tangent = in_tangent;
	final_binormal_sign = in_tangent.y - 0.5;
#endif

#ifdef USE_BLEND_SHAPES
	out_vertex *= blend_base_weight;
#ifdef USE_NORMAL
	vec3 blended_normal = oct_to_vec3(in_normal) * blend_base_weight;
#endif
#ifdef USE_TANGENT
	vec4 base_tangent = oct_to_tang(in_tangent);
	vec3 blended_tangent = base_tangent.xyz * blend_base_weight;
	final_binormal_sign = base_tangent.w;
#endif
	for (uint i = 0u; i < blend_active_count; i++) {
		vec4 pair = SHAPE_PAIR(i / 2u);
		vec2 shape = (i & 1u) == 0u ? pair.xy : pair.zw;
		add_blend_shape(uint(shape.x), shape.y, out_vertex
#ifdef USE_NORMAL
				,
				blended_normal
#endif
#ifdef USE_TANGENT
				,
				blended_tangent
#endif
		);
	}
#ifdef USE_NORMAL
	final_normal = vec3_to_oct(normalize(blended_normal));
#endif
#ifdef USE_TANGENT
	final_tangent = tang_to_oct(vec4(normalize(blended_tangent), final_binormal_sign));
#endif
#endif // USE_BLEND_SHAPES

#ifdef MODE_2D

#ifdef USE_SKELETON

#define TEX(m) texelFetch(skeleton_texture, ivec2(m % 256u, m / 256u), 0)
#define GET_BONE_MATRIX(a, b, w) mat2x4(TEX(a), TEX(b)) * w

	uvec4 bones = in_bone_attrib * uvec4(2u) + uvec4(skeleton_texel_offset);
	uvec4 bones_a = bones + uvec4(1u);

	highp mat2x4 m = GET_BONE_MATRIX(bones.x, bones_a.x, in_weight_attrib.x);
	m += GET_BONE_MATRIX(bones.y, bones_a.y, in_weight_attrib.y);
	m += GET_BONE_MATRIX(bones.z, bones_a.z, in_weight_attrib.z);
	m += GET_BONE_MATRIX(bones.w, bones_a.w, in_weight_attrib.w);

	mat4 skeleton_matrix = mat4(vec4(skeleton_transform_x, 0.0, 0.0), vec4(skeleton_transform_y, 0.0, 0.0), vec4(0.0, 0.0, 1.0, 0.0), vec4(skeleton_transform_offset, 0.0, 1.0));
	mat4 inverse_matrix = mat4(vec4(inverse_transform_x, 0.0, 0.0), vec4(inverse_transform_y, 0.0, 0.0), vec4(0.0, 0.0, 1.0, 0.0), vec4(inverse_transform_offset, 0.0, 1.0));
	mat4 bone_matrix = mat4(m[0], m[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));

	bone_matrix = skeleton_matrix * transpose(bone_matrix) * inverse_matrix;

	out_vertex = (bone_matrix * vec4(out_vertex, 0.0, 1.0)).xy;
#endif // USE_SKELETON

#else // MODE_2D

#ifdef USE_SKELETON

#define TEX(m) texelFetch(skeleton_texture, ivec2(m % 256u, m / 256u), 0)
#define GET_BONE_MATRIX(a, b, c, w) mat4(TEX(a), TEX(b), TEX(c), vec4(0.0, 0.0, 0.0, 1.0)) * w

	uvec4 bones = in_bone_attrib * uvec4(3) + uvec4(skeleton_texel_offset);
	uvec4 bones_a = bones + uvec4(1);
	uvec4 bones_b = bones + uvec4(2);

	highp mat4 m;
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

	// Reverse order because its transposed.
	out_vertex = (vec4(out_vertex, 1.0) * m).xyz;
#ifdef USE_NORMAL
	vec3 vertex_normal = oct_to_vec3(final_normal);
	final_normal = vec3_to_oct(normalize((vec4(vertex_normal, 0.0) * m).xyz));
#endif // USE_NORMAL
#ifdef USE_TANGENT
	vec4 vertex_tangent = oct_to_tang(final_tangent);
	final_tangent = tang_to_oct(vec4(normalize((vec4(vertex_tangent.xyz, 0.0) * m).xyz), vertex_tangent.w));
	final_binormal_sign = vertex_tangent.w;
#endif // USE_TANGENT
#endif // USE_SKELETON
#endif // MODE_2D

#ifdef USE_NORMAL
	out_normal = pack_oct(final_normal);
#endif
#ifdef USE_TANGENT
	out_tangent = pack_oct_tangent(final_tangent, final_binormal_sign);
#endif
}

/* clang-format off */
#[fragment]

void main() {

}
/* clang-format on */
