/* clang-format off */
#[modes]

mode_default =

#[specializations]

DISABLE_LIGHTING = true
USE_RGBA_SHADOWS = false
USE_NINEPATCH = false
USE_PRIMITIVE = false
USE_ATTRIBUTES = false
USE_POLYGON_UNIFORMS = false
USE_INSTANCE_TEXTURE = false
USE_INSTANCING = false
USE_AMBIENT_OCCLUSION = false
USE_CONTACT_SHADOWS = false
USE_TILED_LIGHTS = false
USE_LINEAR_COLORS = false
USE_GI = false
USE_GI_CAPTURE = false
USE_PARTICLE_TRAILS = false
USE_MULTI_TEXTURE = false

#[vertex]

#ifdef USE_ATTRIBUTES
layout(location = 0) in vec2 vertex_attrib;
layout(location = 3) in vec4 color_attrib;
layout(location = 4) in vec2 uv_attrib;

#ifdef USE_INSTANCING

layout(location = 1) in highp vec4 instance_xform0;
layout(location = 2) in highp vec4 instance_xform1;
layout(location = 5) in highp uvec4 instance_color_custom_data; // Color packed into xy, custom_data packed into zw for compatibility with 3D

#ifdef USE_PARTICLE_TRAILS
// GPU particle trails: the mesh's vertices are blended between the particle's segments, which its bone weights name. The
// instances of all the particles are in this texture, every head first, then each further segment's. Trails are drawn with
// the draw data in uniforms, which leaves the bones their locations.
layout(location = 10) in uvec4 bone_attrib;
layout(location = 11) in vec4 weight_attrib;
uniform highp usampler2D particle_trail_data; // texunit:-14
uniform highp uint particle_trail_amount;
uniform highp uint particle_trail_per_row;

uvec4 particle_trail_texel(uint p_segment, int p_column) {
	uint record = p_segment * particle_trail_amount + uint(gl_InstanceID);
	ivec2 at = ivec2(int(record % particle_trail_per_row) * 3 + p_column, int(record / particle_trail_per_row));
	return texelFetch(particle_trail_data, at, 0);
}
#endif // USE_PARTICLE_TRAILS

#endif // USE_INSTANCING

#endif // USE_ATTRIBUTES

#include "stdlib_inc.glsl"
#include "matrix_store_inc.glsl"

#if defined(CUSTOM0_USED)
layout(location = 6) in highp vec4 custom0_attrib;
#endif

#if defined(CUSTOM1_USED)
layout(location = 7) in highp vec4 custom1_attrib;
#endif

#ifdef USE_POLYGON_UNIFORMS
// A polygon's draw data is two uniform arrays rather than eight constant attributes (the first 48 and
// the last 32 bytes of `InstanceData`). The polygon's own attributes stay attributes.
// A run of up to 32 polygons is one draw, and `polygon_index` says which of them a vertex belongs to. A polygon on its
// own leaves the attribute disabled, at 0.
uniform highp vec4 polygon_data_f[96];
uniform highp uvec4 polygon_data_u[64];
#ifdef USE_INSTANCING
#define polygon_index 0.0 // Trails: there is one, and location 1 is the instances'.
#else
layout(location = 1) in highp float polygon_index;
#endif

#define attrib_A polygon_data_f[int(polygon_index) * 3]
#define attrib_B polygon_data_f[int(polygon_index) * 3 + 1]
#define attrib_C polygon_data_f[int(polygon_index) * 3 + 2]
#define attrib_D vec4(0.0) // The ninepatch margins.
#define attrib_G polygon_data_u[int(polygon_index) * 2]
#define attrib_H polygon_data_u[int(polygon_index) * 2 + 1]
#elif defined(USE_INSTANCE_TEXTURE)
// Prototype (task 945): the `InstanceData` of every instance in a texture, 8 texels each, so that a batch of rects says
// where its instances start with one uniform instead of 8 attribute pointers. `main()` reads them.
uniform highp usampler2D instance_data_texture; //texunit:-10
uniform highp int instance_data_start;

highp vec4 attrib_A;
highp vec4 attrib_B;
highp vec4 attrib_C;
highp vec4 attrib_D;
highp vec4 attrib_E;
#ifdef USE_PRIMITIVE
highp uvec4 attrib_F;
#else
highp vec4 attrib_F;
#endif
highp uvec4 attrib_G;
highp uvec4 attrib_H;
#else
layout(location = 8) in highp vec4 attrib_A;
layout(location = 9) in highp vec4 attrib_B;
layout(location = 10) in highp vec4 attrib_C;
layout(location = 11) in highp vec4 attrib_D;
layout(location = 12) in highp vec4 attrib_E;
#ifdef USE_PRIMITIVE
layout(location = 13) in highp uvec4 attrib_F;
#else
layout(location = 13) in highp vec4 attrib_F;
#endif
layout(location = 14) in highp uvec4 attrib_G;
layout(location = 15) in highp uvec4 attrib_H;
#endif // USE_POLYGON_UNIFORMS

#define read_draw_data_world_x attrib_A.xy
#define read_draw_data_world_y attrib_A.zw
#define read_draw_data_world_ofs attrib_B.xy
#define read_draw_data_color_texture_pixel_size attrib_B.zw

#ifdef USE_PRIMITIVE

#define read_draw_data_point_a attrib_C.xy
#define read_draw_data_point_b attrib_C.zw
#define read_draw_data_point_c attrib_D.xy
#define read_draw_data_uv_a attrib_D.zw
#define read_draw_data_uv_b attrib_E.xy
#define read_draw_data_uv_c attrib_E.zw

#define read_draw_data_color_a_rg attrib_F.x
#define read_draw_data_color_a_ba attrib_F.y
#define read_draw_data_color_b_rg attrib_F.z
#define read_draw_data_color_b_ba attrib_F.w
#define read_draw_data_color_c_rg attrib_G.x
#define read_draw_data_color_c_ba attrib_G.y

#else

#define read_draw_data_modulation attrib_C
#define read_draw_data_ninepatch_margins attrib_D
#define read_draw_data_dst_rect attrib_E
#define read_draw_data_src_rect attrib_F

#endif

#define read_draw_data_flags attrib_G.z
#define read_draw_data_instance_offset attrib_G.w
#define read_draw_data_lights attrib_H

// Varyings so the per-instance info can be used in the fragment shader
flat out vec4 varying_A;
flat out vec2 varying_B;
#ifndef USE_PRIMITIVE
flat out vec4 varying_C;
#ifndef USE_ATTRIBUTES
#ifdef USE_NINEPATCH

flat out vec2 varying_D;
#endif
flat out vec4 varying_E;
#endif
#endif
flat out uvec2 varying_F;
flat out uvec4 varying_G;

// This needs to be outside clang-format so the ubo comment is in the right place
#ifdef MATERIAL_UNIFORMS_USED
layout(std140) uniform MaterialUniforms{ //ubo:3

#MATERIAL_UNIFORMS

};
#endif

uniform mediump uint batch_flags;

/* clang-format on */
#include "canvas_uniforms_inc.glsl"

out vec2 uv_interp;
out vec4 color_interp;
out vec2 vertex_interp;

#ifdef USE_NINEPATCH

out vec2 pixel_size_interp;

#endif

#GLOBALS

void main() {
#ifdef USE_INSTANCE_TEXTURE
	// 2048 texels to a row, which 8 divides, so an instance is on one row.
	int texel = (gl_InstanceID + instance_data_start) * 8;
	ivec2 at = ivec2(texel & 2047, texel >> 11);
	attrib_A = uintBitsToFloat(texelFetch(instance_data_texture, at, 0));
	attrib_B = uintBitsToFloat(texelFetch(instance_data_texture, at + ivec2(1, 0), 0));
	attrib_C = uintBitsToFloat(texelFetch(instance_data_texture, at + ivec2(2, 0), 0));
	attrib_D = uintBitsToFloat(texelFetch(instance_data_texture, at + ivec2(3, 0), 0));
	attrib_E = uintBitsToFloat(texelFetch(instance_data_texture, at + ivec2(4, 0), 0));
#ifdef USE_PRIMITIVE
	attrib_F = texelFetch(instance_data_texture, at + ivec2(5, 0), 0);
#else
	attrib_F = uintBitsToFloat(texelFetch(instance_data_texture, at + ivec2(5, 0), 0));
#endif
	attrib_G = texelFetch(instance_data_texture, at + ivec2(6, 0), 0);
	attrib_H = texelFetch(instance_data_texture, at + ivec2(7, 0), 0);
#endif // USE_INSTANCE_TEXTURE

	varying_A = vec4(read_draw_data_world_x, read_draw_data_world_y);
	varying_B = read_draw_data_color_texture_pixel_size;
#ifndef USE_PRIMITIVE
	varying_C = read_draw_data_ninepatch_margins;

#ifndef USE_ATTRIBUTES
#ifdef USE_NINEPATCH
	varying_D = vec2(read_draw_data_dst_rect.z, read_draw_data_dst_rect.w);
#endif // USE_NINEPATCH
	varying_E = read_draw_data_src_rect;
#endif // !USE_ATTRIBUTES
#endif // USE_PRIMITIVE

	varying_F = uvec2(read_draw_data_flags, read_draw_data_instance_offset);
	varying_G = read_draw_data_lights;

	vec4 instance_custom = vec4(0.0);

#if defined(CUSTOM0_USED)
	vec4 custom0 = vec4(0.0);
#endif
#if defined(CUSTOM1_USED)
	vec4 custom1 = vec4(0.0);
#endif

#ifdef USE_PRIMITIVE
	vec2 vertex;
	vec2 uv;
	vec4 color;

	if (gl_VertexID % 3 == 0) {
		vertex = read_draw_data_point_a;
		uv = read_draw_data_uv_a;
		color.xy = unpackHalf2x16(read_draw_data_color_a_rg);
		color.zw = unpackHalf2x16(read_draw_data_color_a_ba);
	} else if (gl_VertexID % 3 == 1) {
		vertex = read_draw_data_point_b;
		uv = read_draw_data_uv_b;
		color.xy = unpackHalf2x16(read_draw_data_color_b_rg);
		color.zw = unpackHalf2x16(read_draw_data_color_b_ba);
	} else {
		vertex = read_draw_data_point_c;
		uv = read_draw_data_uv_c;
		color.xy = unpackHalf2x16(read_draw_data_color_c_rg);
		color.zw = unpackHalf2x16(read_draw_data_color_c_ba);
	}

#elif defined(USE_ATTRIBUTES)
	vec2 vertex = vertex_attrib;
#ifdef USE_LINEAR_COLORS
	// HDR 2D: the modulation comes linear from the CPU, the vertex colors are decoded here.
	vec4 color = vec4(srgb_to_linear(color_attrib.rgb), color_attrib.a) * read_draw_data_modulation;
#else
	vec4 color = color_attrib * read_draw_data_modulation;
#endif
	vec2 uv = uv_attrib;

#ifdef USE_INSTANCING
	highp vec4 drawn_xform0 = instance_xform0;
	highp vec4 drawn_xform1 = instance_xform1;
	highp uvec4 drawn_color_custom_data = instance_color_custom_data;
#ifdef USE_PARTICLE_TRAILS
	if (particle_trail_amount > 0u) {
		highp vec4 xform0 = vec4(0.0);
		highp vec4 xform1 = vec4(0.0);
		vec4 blended = vec4(0.0);
		for (int i = 0; i < 4; i++) {
			float weight = weight_attrib[i];
			if (i > 0 && weight <= 0.001) {
				continue;
			}
			uint segment = bone_attrib[i];
			xform0 += uintBitsToFloat(particle_trail_texel(segment, 0)) * weight;
			xform1 += uintBitsToFloat(particle_trail_texel(segment, 1)) * weight;
			uvec4 color_texel = particle_trail_texel(segment, 2);
			blended += vec4(unpackHalf2x16(color_texel.x), unpackHalf2x16(color_texel.y)) * weight;
		}
		drawn_xform0 = xform0;
		drawn_xform1 = xform1;
		// The custom data is the head's.
		uvec4 head = particle_trail_texel(0u, 2);
		drawn_color_custom_data = uvec4(packHalf2x16(blended.rg), packHalf2x16(blended.ba), head.z, head.w);
	}
#endif // USE_PARTICLE_TRAILS
	if (bool(batch_flags & BATCH_FLAGS_INSTANCING_HAS_COLORS)) {
		vec4 instance_color;
		instance_color.xy = unpackHalf2x16(uint(drawn_color_custom_data.x));
		instance_color.zw = unpackHalf2x16(uint(drawn_color_custom_data.y));
		color *= instance_color;
	}
	if (bool(batch_flags & BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA)) {
		instance_custom.xy = unpackHalf2x16(drawn_color_custom_data.z);
		instance_custom.zw = unpackHalf2x16(drawn_color_custom_data.w);
	}
#endif // !USE_INSTANCING

#else // !USE_ATTRIBUTES

	// crash on Adreno 320/330
	//vec2 vertex_base_arr[6] = vec2[](vec2(0.0, 0.0), vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0), vec2(1.0, 1.0));
	//vec2 vertex_base = vertex_base_arr[gl_VertexID % 6];
	//-----------------------------------------
	// ID |  0  |  1  |  2  |  3  |  4  |  5  |
	//-----------------------------------------
	// X  | 0.0 | 0.0 | 1.0 | 1.0 | 0.0 | 1.0 |
	// Y  | 0.0 | 1.0 | 1.0 | 0.0 | 0.0 | 1.0 |
	//-----------------------------------------
	// no crash or freeze on all Adreno 3xx	with 'if / else if' and slightly faster!
	int vertex_id = gl_VertexID % 6;
	vec2 vertex_base;
	if (vertex_id == 0) {
		vertex_base = vec2(0.0, 0.0);
	} else if (vertex_id == 1) {
		vertex_base = vec2(0.0, 1.0);
	} else if (vertex_id == 2) {
		vertex_base = vec2(1.0, 1.0);
	} else if (vertex_id == 3) {
		vertex_base = vec2(1.0, 0.0);
	} else if (vertex_id == 4) {
		vertex_base = vec2(0.0, 0.0);
	} else if (vertex_id == 5) {
		vertex_base = vec2(1.0, 1.0);
	}

	vec2 uv = read_draw_data_src_rect.xy + abs(read_draw_data_src_rect.zw) * ((read_draw_data_flags & INSTANCE_FLAGS_TRANSPOSE_RECT) != uint(0) ? vertex_base.yx : vertex_base.xy);
	vec4 color = read_draw_data_modulation;
	vec2 vertex = read_draw_data_dst_rect.xy + abs(read_draw_data_dst_rect.zw) * mix(vertex_base, vec2(1.0, 1.0) - vertex_base, lessThan(read_draw_data_src_rect.zw, vec2(0.0, 0.0)));

#endif // USE_ATTRIBUTES

#if defined(CUSTOM0_USED)
	custom0 = custom0_attrib;
#endif

#if defined(CUSTOM1_USED)
	custom1 = custom1_attrib;
#endif

	mat4 model_matrix = mat4(vec4(read_draw_data_world_x, 0.0, 0.0), vec4(read_draw_data_world_y, 0.0, 0.0), vec4(0.0, 0.0, 1.0, 0.0), vec4(read_draw_data_world_ofs, 0.0, 1.0));

#ifdef USE_INSTANCING
	model_matrix = model_matrix * transpose(mat4(drawn_xform0, drawn_xform1, vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
#endif // USE_INSTANCING

	vec2 color_texture_pixel_size = read_draw_data_color_texture_pixel_size;

#ifdef USE_POINT_SIZE
	float point_size = 1.0;
#endif

#ifdef USE_WORLD_VERTEX_COORDS
	vertex = (model_matrix * vec4(vertex, 0.0, 1.0)).xy;
#endif
	{
#CODE : VERTEX
	}

#ifdef USE_NINEPATCH
	pixel_size_interp = abs(read_draw_data_dst_rect.zw) * vertex_base;
#endif

#if !defined(SKIP_TRANSFORM_USED) && !defined(USE_WORLD_VERTEX_COORDS)
	vertex = (model_matrix * vec4(vertex, 0.0, 1.0)).xy;
#endif

	color_interp = color;

	vertex = (canvas_transform * vec4(vertex, 0.0, 1.0)).xy;

	if (use_pixel_snap) {
		vertex = floor(vertex + 0.5);
		// precision issue on some hardware creates artifacts within texture
		// offset uv by a small amount to avoid
		uv += 1e-5;
	}

	vertex_interp = vertex;
	uv_interp = uv;

	gl_Position = screen_transform * vec4(vertex, 0.0, 1.0);

#ifdef USE_POINT_SIZE
	gl_PointSize = point_size;
#endif
}

#[fragment]

#include "canvas_uniforms_inc.glsl"
#include "matrix_store_inc.glsl"
#include "stdlib_inc.glsl"

// FRAGCOORD: gl_FragCoord as in the upside-down render target, whichever way up this one is drawn.
#define canvas_frag_coord vec4(gl_FragCoord.xy *vec2(1.0, frag_coord_transform.z) + frag_coord_transform.xy, gl_FragCoord.zw)

in vec2 uv_interp;
in vec2 vertex_interp;
in vec4 color_interp;

#ifdef USE_NINEPATCH

in vec2 pixel_size_interp;

#endif

// Can all be flat as they are the same for the whole batched instance
flat in vec4 varying_A;
flat in vec2 varying_B;
#define read_draw_data_world_x varying_A.xy
#define read_draw_data_world_y varying_A.zw
#define read_draw_data_color_texture_pixel_size varying_B

#ifndef USE_PRIMITIVE
flat in vec4 varying_C;
#define read_draw_data_ninepatch_margins varying_C

#ifndef USE_ATTRIBUTES
#ifdef USE_NINEPATCH

flat in vec2 varying_D;
#define read_draw_data_dst_rect_z varying_D.x
#define read_draw_data_dst_rect_w varying_D.y
#endif

flat in vec4 varying_E;
#define read_draw_data_src_rect varying_E
#endif // USE_ATTRIBUTES
#endif // USE_PRIMITIVE

flat in uvec2 varying_F;
flat in uvec4 varying_G;
#define read_draw_data_flags varying_F.x
#define read_draw_data_instance_offset varying_F.y
#define read_draw_data_lights varying_G

#ifndef DISABLE_LIGHTING
uniform sampler2D atlas_texture; //texunit:-2
uniform sampler2D shadow_atlas_texture; //texunit:-3
#endif // DISABLE_LIGHTING
uniform sampler2D color_buffer; //texunit:-4
uniform sampler2D sdf_texture; //texunit:-5
uniform sampler2D normal_texture; //texunit:-6
uniform sampler2D specular_texture; //texunit:-7
uniform sampler2D emission_texture; //texunit:-9

uniform sampler2D color_texture; //texunit:0
#ifdef USE_MULTI_TEXTURE
// Rects of the default material in one batch with up to 8 textures (board task 916), `color_texture` being slot 0; an
// instance says its own in the place of the instance uniform offset, which only a material's program reads.
uniform sampler2D color_texture_1; //texunit:1
uniform sampler2D color_texture_2; //texunit:2
uniform sampler2D color_texture_3; //texunit:3
uniform sampler2D color_texture_4; //texunit:4
uniform sampler2D color_texture_5; //texunit:5
uniform sampler2D color_texture_6; //texunit:6
uniform sampler2D color_texture_7; //texunit:7

// Level 0 by name, so that no sample needs derivatives inside a branch: a batch shares textures only under a filter
// without mipmaps, where every level of detail reads the same.
vec4 sample_batch_texture(vec2 p_uv) {
	uint slot = read_draw_data_instance_offset;
	if (slot < 4u) {
		if (slot < 2u) {
			return slot == 0u ? textureLod(color_texture, p_uv, 0.0) : textureLod(color_texture_1, p_uv, 0.0);
		}
		return slot == 2u ? textureLod(color_texture_2, p_uv, 0.0) : textureLod(color_texture_3, p_uv, 0.0);
	}
	if (slot < 6u) {
		return slot == 4u ? textureLod(color_texture_4, p_uv, 0.0) : textureLod(color_texture_5, p_uv, 0.0);
	}
	return slot == 6u ? textureLod(color_texture_6, p_uv, 0.0) : textureLod(color_texture_7, p_uv, 0.0);
}
#endif // USE_MULTI_TEXTURE
#ifdef USE_TILED_LIGHTS
// Tiled lights (board task 918): the screen tile light lists the RenderingDevice renderers read from a buffer
// (CanvasLighting2D::build_tile_lists()), four of its words to a texel, 256 texels to a row.
uniform highp usampler2D tiled_light_texture; //texunit:-11

uvec4 tiled_texel(uint p_texel) {
	return texelFetch(tiled_light_texture, ivec2(int(p_texel & 255u), int(p_texel >> 8u)), 0);
}
#endif

// 2D global illumination (board task 919): cascade 0 of the radiance cascades. A material whose textures leave no unit for it
// gets none.
#if defined(USE_GI) && !defined(NO_GI_UNIT)
#define GI_LIT
uniform highp sampler2D gi_texture; //texunit:-12
#endif

uniform mediump uint batch_flags;
uniform highp uint specular_shininess_in;
uniform highp float emission_energy_in;

layout(location = 0) out vec4 frag_color;

/* clang-format off */
// This needs to be outside clang-format so the ubo comment is in the right place
#ifdef MATERIAL_UNIFORMS_USED
layout(std140) uniform MaterialUniforms{ //ubo:3

#MATERIAL_UNIFORMS

};
#endif
/* clang-format on */

#GLOBALS

float vec4_to_float(vec4 p_vec) {
	return dot(p_vec, vec4(1.0 / (255.0 * 255.0 * 255.0), 1.0 / (255.0 * 255.0), 1.0 / 255.0, 1.0)) * 2.0 - 1.0;
}

vec2 screen_uv_to_sdf(vec2 p_uv) {
	return screen_to_sdf * p_uv;
}

float texture_sdf(vec2 p_sdf) {
	vec2 uv = p_sdf * sdf_to_tex.xy + sdf_to_tex.zw;
	float d = vec4_to_float(texture(sdf_texture, uv));
	d *= SDF_MAX_LENGTH;
	return d * tex_to_sdf;
}

vec2 texture_sdf_normal(vec2 p_sdf) {
	vec2 uv = p_sdf * sdf_to_tex.xy + sdf_to_tex.zw;

	const float EPSILON = 0.001;
	return normalize(vec2(
			vec4_to_float(texture(sdf_texture, uv + vec2(EPSILON, 0.0))) - vec4_to_float(texture(sdf_texture, uv - vec2(EPSILON, 0.0))),
			vec4_to_float(texture(sdf_texture, uv + vec2(0.0, EPSILON))) - vec4_to_float(texture(sdf_texture, uv - vec2(0.0, EPSILON)))));
}

vec2 sdf_to_screen_uv(vec2 p_sdf) {
	return p_sdf * sdf_to_screen;
}

#ifndef DISABLE_LIGHTING
#ifdef LIGHT_CODE_USED

vec4 light_compute(
		vec3 light_vertex,
		vec3 light_position,
		vec3 normal,
		vec4 light_color,
		float light_energy,
		vec4 specular_shininess,
		inout vec4 shadow_modulate,
		vec2 screen_uv,
		vec2 uv,
		vec4 color, bool is_directional) {
	vec4 light = vec4(0.0);
	vec3 light_direction = vec3(0.0);

	if (is_directional) {
		light_direction = normalize(mix(vec3(light_position.xy, 0.0), vec3(0, 0, 1), light_position.z));
		light_position = vec3(0.0);
	} else {
		light_direction = normalize(light_position - light_vertex);
	}

#CODE : LIGHT

	return light;
}

#endif

vec3 light_normal_compute(vec3 light_vec, vec3 normal, vec3 base_color, vec3 light_color, vec4 specular_shininess, bool specular_shininess_used) {
	float cNdotL = max(0.0, dot(normal, light_vec));

	if (specular_shininess_used) {
		//blinn
		vec3 view = vec3(0.0, 0.0, 1.0); // not great but good enough
		vec3 half_vec = normalize(view + light_vec);

		float cNdotV = max(dot(normal, view), 0.0);
		float cNdotH = max(dot(normal, half_vec), 0.0);
		float cVdotH = max(dot(view, half_vec), 0.0);
		float cLdotH = max(dot(light_vec, half_vec), 0.0);
		float shininess = exp2(15.0 * specular_shininess.a + 1.0) * 0.25;
		float blinn = pow(cNdotH, shininess);
		blinn *= (shininess + 8.0) * (1.0 / (8.0 * M_PI));
		float s = (blinn) / max(4.0 * cNdotV * cNdotL, 0.75);

		return specular_shininess.rgb * light_color * s + light_color * base_color * cNdotL;
	} else {
		return light_color * base_color * cNdotL;
	}
}

#ifdef USE_RGBA_SHADOWS

#define SHADOW_DEPTH(m_uv) (dot(textureLod(shadow_atlas_texture, (m_uv), 0.0), vec4(1.0 / (255.0 * 255.0 * 255.0), 1.0 / (255.0 * 255.0), 1.0 / 255.0, 1.0)) * 2.0 - 1.0)

#else

#define SHADOW_DEPTH(m_uv) (textureLod(shadow_atlas_texture, (m_uv), 0.0).r)

#endif

// The shadow test at (u, row, normalized depth): 1 behind an occluder. The same as the Forward+ texture_shadow(): the test is
// made on the two texels to the left of and at u's texel, and the two results are blended by how far u is into its texel. A linear
// filter on the depths would blend them before the test and move every edge. OpenGL ES 3.0 has no textureGather: two reads, each
// at a texel centre, so the atlas's linear filter returns that texel alone (and wraps around the atlas's ends).
float shadow_test(vec3 p) {
	float width = float(textureSize(shadow_atlas_texture, 0).x);
	float t = p.x * width;
	float i = floor(t);
	float left = step(SHADOW_DEPTH(vec2((i - 0.5) / width, p.y)), p.z);
	float right = step(SHADOW_DEPTH(vec2((i + 0.5) / width, p.y)), p.z);
	return mix(left, right, t - i);
}

/* clang-format off */
#define SHADOW_TEST(m_uv) { shadow += shadow_test(vec3((m_uv), shadow_uv.z / shadow_uv.w)); }
/* clang-format on */

#ifdef USE_CONTACT_SHADOWS
#include "canvas_shadow_contact_inc.glsl"
#endif

//float distance = length(shadow_pos);
vec4 light_shadow_compute(uint light_base, vec4 light_color, vec4 shadow_uv
#ifdef LIGHT_CODE_USED
		,
		vec3 shadow_modulate
#endif
) {
	float shadow = 0.0;
	uint shadow_mode = light_array[light_base].flags & LIGHT_FLAGS_FILTER_MASK;

	if (shadow_mode == LIGHT_FLAGS_SHADOW_NEAREST) {
		// One texel and no blend, the one Forward+ reads.
		float width = float(textureSize(shadow_atlas_texture, 0).x);
		float u = (floor(shadow_uv.x * width) + 0.5) / width;
		shadow = step(SHADOW_DEPTH(vec2(u, shadow_uv.y)), shadow_uv.z / shadow_uv.w);
#ifdef USE_CONTACT_SHADOWS
	} else if (shadow_mode == LIGHT_FLAGS_SHADOW_CONTACT) {
		shadow = contact_shadow(light_base, shadow_uv.xyz / shadow_uv.w);
#endif
	} else if (shadow_mode == LIGHT_FLAGS_SHADOW_PCF5) {
		vec2 shadow_pixel_size = vec2(light_array[light_base].shadow_pixel_size, 0.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 2.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size);
		SHADOW_TEST(shadow_uv.xy);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 2.0);
		shadow /= 5.0;
	} else { //PCF13
		vec2 shadow_pixel_size = vec2(light_array[light_base].shadow_pixel_size, 0.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 6.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 5.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 4.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 3.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size * 2.0);
		SHADOW_TEST(shadow_uv.xy - shadow_pixel_size);
		SHADOW_TEST(shadow_uv.xy);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 2.0);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 3.0);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 4.0);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 5.0);
		SHADOW_TEST(shadow_uv.xy + shadow_pixel_size * 6.0);
		shadow /= 13.0;
	}

	vec4 shadow_color = godot_unpackUnorm4x8(light_array[light_base].shadow_color);
#ifdef LIGHT_CODE_USED
	shadow_color.rgb *= shadow_modulate;
#endif

	shadow_color.a *= light_color.a; //respect light alpha

	return mix(light_color, shadow_color, shadow);
}

void light_blend_compute(uint light_base, vec4 light_color, inout vec3 color) {
	uint blend_mode = light_array[light_base].flags & LIGHT_FLAGS_BLEND_MASK;

	if (blend_mode == LIGHT_FLAGS_BLEND_MODE_ADD) {
		color.rgb += light_color.rgb * light_color.a;
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_SUB) {
		color.rgb -= light_color.rgb * light_color.a;
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_MIX) {
		color.rgb = mix(color.rgb, light_color.rgb, light_color.a);
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_LIGHTEN) {
		color.rgb = max(color.rgb, light_color.rgb * light_color.a);
	}
}

// With rendering/2d/lighting/order_independent_blend the lights are blended in an order that does not depend on how
// they are listed: Add and Subtract at once (they commute), Lighten as the largest of its lights applied after them,
// and Mix as the weighted average of its lights applied last (the same as a single Mix light). Without it, one light
// after the other in list order, as before. (Same as the Forward+ canvas.glsl.)
void light_blend_accumulate(uint light_base, vec4 light_color, inout vec3 color, inout vec3 lighten_acc, inout vec4 mix_acc) {
	if ((canvas_flags & CANVAS_FLAGS_LIGHT_BLEND_ORDER_INDEPENDENT) == 0u) {
		light_blend_compute(light_base, light_color, color);
		return;
	}
	uint blend_mode = light_array[light_base].flags & LIGHT_FLAGS_BLEND_MASK;

	if (blend_mode == LIGHT_FLAGS_BLEND_MODE_ADD) {
		color.rgb += light_color.rgb * light_color.a;
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_SUB) {
		color.rgb -= light_color.rgb * light_color.a;
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_MIX) {
		mix_acc += vec4(light_color.rgb * light_color.a, light_color.a);
	} else if (blend_mode == LIGHT_FLAGS_BLEND_MODE_LIGHTEN) {
		lighten_acc = max(lighten_acc, light_color.rgb * light_color.a);
	}
}

void light_blend_resolve(inout vec3 color, vec3 lighten_acc, vec4 mix_acc) {
	if ((canvas_flags & CANVAS_FLAGS_LIGHT_BLEND_ORDER_INDEPENDENT) == 0u) {
		return;
	}
	color.rgb = max(color.rgb, lighten_acc);
	if (mix_acc.a > 0.0) {
		color.rgb = mix(color.rgb, mix_acc.rgb / mix_acc.a, min(mix_acc.a, 1.0));
	}
}

#endif

#ifdef USE_NINEPATCH

float map_ninepatch_axis(float pixel, float draw_size, float tex_pixel_size, float margin_begin, float margin_end, int np_repeat, inout int draw_center) {
	float tex_size = 1.0 / tex_pixel_size;

	if (pixel < margin_begin) {
		return pixel * tex_pixel_size;
	} else if (pixel >= draw_size - margin_end) {
		return (tex_size - (draw_size - pixel)) * tex_pixel_size;
	} else {
		if (!bool(read_draw_data_flags & INSTANCE_FLAGS_NINEPATCH_DRAW_CENTER)) {
			draw_center--;
		}

		// np_repeat is passed as uniform using NinePatchRect::AxisStretchMode enum.
		if (np_repeat == 0) { // Stretch.
			// Convert to ratio.
			float ratio = (pixel - margin_begin) / (draw_size - margin_begin - margin_end);
			// Scale to source texture.
			return (margin_begin + ratio * (tex_size - margin_begin - margin_end)) * tex_pixel_size;
		} else if (np_repeat == 1) { // Tile.
			// Convert to offset.
			float ofs = mod((pixel - margin_begin), tex_size - margin_begin - margin_end);
			// Scale to source texture.
			return (margin_begin + ofs) * tex_pixel_size;
		} else if (np_repeat == 2) { // Tile Fit.
			// Calculate scale.
			float src_area = draw_size - margin_begin - margin_end;
			float dst_area = tex_size - margin_begin - margin_end;
			float scale = max(1.0, floor(src_area / max(dst_area, 0.0000001) + 0.5));
			// Convert to ratio.
			float ratio = (pixel - margin_begin) / src_area;
			ratio = mod(ratio * scale, 1.0);
			// Scale to source texture.
			return (margin_begin + ratio * dst_area) * tex_pixel_size;
		} else { // Shouldn't happen, but silences compiler warning.
			return 0.0;
		}
	}
}

#endif

#ifdef USE_AMBIENT_OCCLUSION
// LightingEnvironment2D's ambient occlusion (board task 543), as in the Forward+ canvas shader: how much of the ambient
// term (CanvasModulate) is left at a screen position, from the distance to the nearest occluder in the canvas SDF. Inside
// an occluder nothing is occluded. At distance d outside: mix(1, pow(smoothstep(0, radius, d), power), intensity).
float ambient_occlusion_factor(vec2 p_screen_pos) {
	float d = texture_sdf(screen_uv_to_sdf(p_screen_pos * screen_pixel_size));
	if (d < 0.0) {
		return 1.0;
	}
	float t = smoothstep(0.0, max(ambient_occlusion.x, 0.0001), d);
	return mix(1.0, pow(t, ambient_occlusion.z), ambient_occlusion.y);
}
#endif

#ifdef GI_LIT
// The indirect light from the 2D global illumination at a screen position, as in the Forward+ canvas shader: cascade 0 holds
// four direction bins per probe, one per quarter turn, in four tiles of the texture, with hardware bilinear between the probes
// of one tile. Without a normal the bins average; with one each bin is weighed by the normal against a light direction at 45
// degrees of height, scaled so that a flat normal gives the average.
vec3 gi_irradiance(vec2 p_screen_pos, vec3 p_normal, bool p_normal_used) {
	vec2 gi_size = vec2(textureSize(gi_texture, 0));
	vec2 probes = gi_size * 0.5;
	vec2 pp = clamp(p_screen_pos * (gi_params.y * 0.5), vec2(0.5), probes - 0.5);
	vec3 sum = vec3(0.0);
	for (int j = 0; j < 4; j++) {
		vec2 tile = vec2(float(j & 1), float(j >> 1));
		vec3 bin = textureLod(gi_texture, (tile * probes + pp) / gi_size, 0.0).rgb;
		float w = 0.25;
		if (p_normal_used) {
			vec2 sign_xy = vec2((j == 1 || j == 2) ? -0.5 : 0.5, j >= 2 ? -0.5 : 0.5);
			w = max(dot(p_normal, vec3(sign_xy, 0.70710678)), 0.0) * 0.35355339;
		}
		sum += bin * w;
	}
	return sum;
}
#endif

float msdf_median(float r, float g, float b) {
	return max(min(r, g), min(max(r, g), b));
}

void main() {
	vec4 color = color_interp;
	vec2 uv = uv_interp;
	vec2 vertex = vertex_interp;

#if !defined(USE_ATTRIBUTES) && !defined(USE_PRIMITIVE)
	vec4 region_rect = read_draw_data_src_rect;
#else
	vec4 region_rect = vec4(0.0, 0.0, 1.0 / read_draw_data_color_texture_pixel_size);
#endif

#if !defined(USE_ATTRIBUTES) && !defined(USE_PRIMITIVE)

#ifdef USE_NINEPATCH

	int draw_center = 2;
	uv = vec2(
			map_ninepatch_axis(pixel_size_interp.x, abs(read_draw_data_dst_rect_z), read_draw_data_color_texture_pixel_size.x, read_draw_data_ninepatch_margins.x, read_draw_data_ninepatch_margins.z, int(read_draw_data_flags >> INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT) & 0x3, draw_center),
			map_ninepatch_axis(pixel_size_interp.y, abs(read_draw_data_dst_rect_w), read_draw_data_color_texture_pixel_size.y, read_draw_data_ninepatch_margins.y, read_draw_data_ninepatch_margins.w, int(read_draw_data_flags >> INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT) & 0x3, draw_center));

	if (draw_center == 0) {
		color.a = 0.0;
	}

	uv = uv * read_draw_data_src_rect.zw + read_draw_data_src_rect.xy; //apply region if needed

#endif
	if (bool(read_draw_data_flags & INSTANCE_FLAGS_CLIP_RECT_UV)) {
		vec2 half_texpixel = read_draw_data_color_texture_pixel_size * 0.5;
		uv = clamp(uv, read_draw_data_src_rect.xy + half_texpixel, read_draw_data_src_rect.xy + abs(read_draw_data_src_rect.zw) - half_texpixel);
	}

#endif

#ifndef USE_PRIMITIVE
	if (bool(read_draw_data_flags & INSTANCE_FLAGS_USE_MSDF)) {
		float px_range = read_draw_data_ninepatch_margins.x;
		float outline_thickness = read_draw_data_ninepatch_margins.y;

		vec4 msdf_sample = texture(color_texture, uv);
		vec2 msdf_size = vec2(textureSize(color_texture, 0));
		vec2 dest_size = vec2(1.0) / fwidth(uv);
		float px_size = max(0.5 * dot((vec2(px_range) / msdf_size), dest_size), 1.0);
		float d = msdf_median(msdf_sample.r, msdf_sample.g, msdf_sample.b);

		if (outline_thickness > 0.0) {
			float cr = clamp(outline_thickness, 0.0, (px_range / 2.0) - 1.0) / px_range;
			d = min(d, msdf_sample.a);
			float a = clamp((d - 0.5 + cr) * px_size, 0.0, 1.0);
			color.a = a * color.a;
		} else {
			float a = clamp((d - 0.5) * px_size + 0.5, 0.0, 1.0);
			color.a = a * color.a;
		}
	} else if (bool(read_draw_data_flags & INSTANCE_FLAGS_USE_LCD)) {
		vec4 lcd_sample = source_color_decode(texture(color_texture, uv), COLOR_TEXTURE_IS_SRGB);
		if (lcd_sample.a == 1.0) {
			color.rgb = lcd_sample.rgb * color.a;
		} else {
			color = vec4(0.0, 0.0, 0.0, 0.0);
		}
	} else {
#else
	{
#endif
#ifdef USE_MULTI_TEXTURE
		color *= source_color_decode(sample_batch_texture(uv), COLOR_TEXTURE_IS_SRGB);
#else
		color *= source_color_decode(texture(color_texture, uv), COLOR_TEXTURE_IS_SRGB);
#endif
	}

	uint light_count = read_draw_data_flags & uint(0xF); // Max 16 lights.
#ifdef USE_GI_CAPTURE
	// In the 2D global illumination capture the light count's bits are the item's gi_mode. The one lit item is the one that
	// stands for a light with gi_contribute, lit by that light alone.
#ifdef DISABLE_LIGHTING
	light_count = 0u;
#else
	light_count = 1u;
#endif
#endif
	bool using_light = light_count > 0u || directional_light_count > 0u;
#ifdef USE_TILED_LIGHTS
	// More lights reach this item than it can hold: it takes those of its screen tile, and tests each against itself.
	bool tiled_item = bool(read_draw_data_flags & INSTANCE_FLAGS_TILED);
	using_light = using_light || tiled_item;
#endif

	vec3 normal;

#if defined(NORMAL_USED)
	bool normal_used = true;
#else
	bool normal_used = false;
#endif

	// An item that takes global illumination reads its normal map too (the GI bins are weighed by it), lit or not.
#ifdef GI_LIT
	bool gi_item = bool(read_draw_data_flags & INSTANCE_FLAGS_GI);
#else
	bool gi_item = false;
#endif

	if (normal_used || ((using_light || gi_item) && bool(batch_flags & BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED))) {
#ifdef NO_NORMAL_MAP_UNIT
		normal.xy = vec2(0.0);
#else
		normal.xy = texture(normal_texture, uv).xy * vec2(2.0, -2.0) - vec2(1.0, -1.0);
#endif

#if !defined(USE_ATTRIBUTES) && !defined(USE_PRIMITIVE)
		if (bool(read_draw_data_flags & INSTANCE_FLAGS_TRANSPOSE_RECT)) {
			normal.xy = normal.yx;
		}
		normal.xy *= sign(read_draw_data_src_rect.zw);
#endif

		normal.z = sqrt(max(0.0, 1.0 - dot(normal.xy, normal.xy)));
		normal_used = true;
	} else {
		normal = vec3(0.0, 0.0, 1.0);
	}

	vec4 specular_shininess;

#if defined(SPECULAR_SHININESS_USED)

	bool specular_shininess_used = true;
#else
	bool specular_shininess_used = false;
#endif

	if (specular_shininess_used || (using_light && normal_used && bool(batch_flags & BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED))) {
#ifdef NO_SPECULAR_MAP_UNIT
		specular_shininess = vec4(1.0);
#else
		specular_shininess = texture(specular_texture, uv);
#endif
		specular_shininess *= godot_unpackUnorm4x8(specular_shininess_in);
		specular_shininess_used = true;
	} else {
		specular_shininess = vec4(1.0);
	}

	// Emission (board task 542): see servers/rendering/renderer_rd/shaders/canvas.glsl.
	vec3 emission = vec3(0.0);
#ifndef NO_EMISSION_MAP_UNIT
	if (bool(batch_flags & BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED)) {
		emission = source_color_decode(texture(emission_texture, uv), bool(batch_flags & BATCH_FLAGS_EMISSION_SRGB)).rgb * emission_energy_in;
	}
#endif

#if defined(SCREEN_UV_USED)
	vec2 screen_uv = canvas_frag_coord.xy * screen_pixel_size;
#else
	vec2 screen_uv = vec2(0.0);
#endif

	vec2 color_texture_pixel_size = read_draw_data_color_texture_pixel_size.xy;

	vec3 light_vertex = vec3(vertex, 0.0);
	vec2 shadow_vertex = vertex;

	{
		float normal_map_depth = 1.0;

#if defined(NORMAL_MAP_USED)
		vec3 normal_map = vec3(0.0, 0.0, 1.0);
		normal_used = true;
#endif

#CODE : FRAGMENT

#if defined(NORMAL_MAP_USED)
		normal = mix(vec3(0.0, 0.0, 1.0), normal_map * vec3(2.0, -2.0, 1.0) - vec3(1.0, -1.0, 0.0), normal_map_depth);
#endif
	}

	if (normal_used) {
		//convert by item transform
		normal.xy = mat2(normalize(read_draw_data_world_x), normalize(read_draw_data_world_y)) * normal.xy;
		//convert by canvas transform
		normal = normalize((canvas_normal_transform * vec4(normal, 0.0)).xyz);
	}

	vec4 base_color = color;
#if defined(USE_GI_CAPTURE) && !defined(DISABLE_LIGHTING)
	// What the light adds over black (and over a white surface) is what it sends into the capture.
	color.rgb = vec3(0.0);
#endif

#ifdef MODE_LIGHT_ONLY
	float light_only_alpha = 0.0;
#elif !defined(MODE_UNSHADED)
	color *= canvas_modulation;
#ifdef USE_AMBIENT_OCCLUSION
	color.rgb *= ambient_occlusion_factor(vertex);
#endif
#endif

#if !defined(DISABLE_LIGHTING) && !defined(MODE_UNSHADED)

	vec3 lighten_acc = vec3(-65504.0);
	vec4 mix_acc = vec4(0.0);

	// Directional Lights

	uint directional_exclude = read_draw_data_lights[3] >> INSTANCE_LIGHTS_DIRECTIONAL_EXCLUDE_SHIFT;

	for (uint i = 0u; i < directional_light_count; i++) {
		if ((directional_exclude & (1u << i)) != 0u) {
			continue;
		}
		uint light_base = i;

		vec2 direction = light_array[light_base].position;
		vec4 light_color = light_array[light_base].color;

#ifdef LIGHT_CODE_USED

		vec4 shadow_modulate = vec4(1.0);
		light_color = light_compute(light_vertex, vec3(direction, light_array[light_base].height), normal, light_color, light_color.a, specular_shininess, shadow_modulate, screen_uv, uv, base_color, true);
#else

		if (normal_used) {
			vec3 light_vec = normalize(mix(vec3(direction, 0.0), vec3(0, 0, 1), light_array[light_base].height));
			light_color.rgb = light_normal_compute(light_vec, normal, base_color.rgb, light_color.rgb, specular_shininess, specular_shininess_used);
		} else {
			light_color.rgb *= base_color.rgb;
		}
#endif

		if (bool(light_array[light_base].flags & LIGHT_FLAGS_HAS_SHADOW)) {
			vec2 shadow_pos = (vec4(shadow_vertex, 0.0, 1.0) * mat4(light_array[light_base].shadow_matrix[0], light_array[light_base].shadow_matrix[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0))).xy; //multiply inverse given its transposed. Optimizer removes useless operations.

			vec4 shadow_uv = vec4(shadow_pos.x, light_array[light_base].shadow_y_ofs, shadow_pos.y * light_array[light_base].shadow_zfar_inv, 1.0);

			light_color = light_shadow_compute(light_base, light_color, shadow_uv
#ifdef LIGHT_CODE_USED
					,
					shadow_modulate.rgb
#endif
			);
		}

		light_blend_accumulate(light_base, light_color, color.rgb, lighten_acc, mix_acc);
#ifdef MODE_LIGHT_ONLY
		light_only_alpha += light_color.a;
#endif
	}

	// Positional Lights

	uint loop_count = light_count;
#ifdef USE_TILED_LIGHTS
	uint tile_word = 0u;
	uint tile_texel_index = 0xFFFFFFFFu;
	uvec4 tile_texel = uvec4(0u);
	if (tiled_item) {
		uvec4 header = tiled_texel(0u); // Tiles across and down, and one over their size.
		uvec2 tile = uvec2(clamp(ivec2(vertex * uintBitsToFloat(header.z)), ivec2(0), ivec2(header.xy) - 1));
		tile_word = TILED_TILES_BASE + (tile.y * header.x + tile.x) * TILED_TILE_STRIDE;
		loop_count = min(tiled_texel(tile_word >> 2u)[tile_word & 3u], TILED_MAX_LIGHTS_PER_TILE);
	}
	for (uint i = 0u; i < TILED_MAX_LIGHTS_PER_TILE; i++) {
#else
	for (uint i = 0u; i < MAX_LIGHTS_PER_ITEM; i++) {
#endif
		if (i >= loop_count) {
			break;
		}
		uint light_base;
		bool shadow_masked;
#ifdef USE_TILED_LIGHTS
		if (tiled_item) {
			uint word = tile_word + 1u + (i >> 2u);
			if (word >> 2u != tile_texel_index) {
				tile_texel_index = word >> 2u;
				tile_texel = tiled_texel(tile_texel_index);
			}
			light_base = (tile_texel[word & 3u] >> ((i & 3u) * 8u)) & uint(0xFF);
			// The light's item mask, item shadow mask and z range: words 4 to 7 of the lists for light 0, so one texel each.
			uvec4 info = tiled_texel(1u + light_base);
			uint item_mask = read_draw_data_lights[1];
			int item_z = int(read_draw_data_lights[2]);
			if ((item_mask & info.x) == 0u || item_z < int(info.z) || item_z > int(info.w)) {
				continue;
			}
			shadow_masked = (item_mask & info.y) != 0u;
		} else {
#endif
			shadow_masked = bool(read_draw_data_flags & uint(INSTANCE_FLAGS_SHADOW_MASKED << i));
			if (i < 8u) {
				if (i < 4u) {
					light_base = read_draw_data_lights[0];
				} else {
					light_base = read_draw_data_lights[1];
				}
			} else {
				if (i < 12u) {
					light_base = read_draw_data_lights[2];
				} else {
					light_base = read_draw_data_lights[3];
				}
			}
			light_base >>= (i & 3u) * 8u;
			light_base &= uint(0xFF);
#ifdef USE_TILED_LIGHTS
		}
#endif

		vec2 tex_uv = (vec4(vertex, 0.0, 1.0) * mat4(light_array[light_base].texture_matrix[0], light_array[light_base].texture_matrix[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0))).xy; //multiply inverse given its transposed. Optimizer removes useless operations.
		vec2 tex_uv_atlas = tex_uv * light_array[light_base].atlas_rect.zw + light_array[light_base].atlas_rect.xy;

		if (any(lessThan(tex_uv, vec2(0.0, 0.0))) || any(greaterThanEqual(tex_uv, vec2(1.0, 1.0)))) {
			//if outside the light texture, light color is zero
			continue;
		}

		vec4 light_color = textureLod(atlas_texture, tex_uv_atlas, 0.0);
		vec4 light_base_color = light_array[light_base].color;

#ifdef LIGHT_CODE_USED

		vec4 shadow_modulate = vec4(1.0);
		vec3 light_position = vec3(light_array[light_base].position, light_array[light_base].height);

		light_color.rgb *= light_base_color.rgb;
		light_color = light_compute(light_vertex, light_position, normal, light_color, light_base_color.a, specular_shininess, shadow_modulate, screen_uv, uv, base_color, false);
#else

		light_color.rgb *= light_base_color.rgb * light_base_color.a;

		if (normal_used) {
			vec3 light_pos = vec3(light_array[light_base].position, light_array[light_base].height);
			vec3 pos = light_vertex;
			vec3 light_vec = normalize(light_pos - pos);

			light_color.rgb = light_normal_compute(light_vec, normal, base_color.rgb, light_color.rgb, specular_shininess, specular_shininess_used);
		} else {
			light_color.rgb *= base_color.rgb;
		}
#endif

		if (bool(light_array[light_base].flags & LIGHT_FLAGS_HAS_SHADOW) && shadow_masked) {
			vec2 shadow_pos = (vec4(shadow_vertex, 0.0, 1.0) * mat4(light_array[light_base].shadow_matrix[0], light_array[light_base].shadow_matrix[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0))).xy; //multiply inverse given its transposed. Optimizer removes useless operations.

			vec2 pos_norm = normalize(shadow_pos);
			vec2 pos_abs = abs(pos_norm);
			vec2 pos_box = pos_norm / max(pos_abs.x, pos_abs.y);
			vec2 pos_rot = pos_norm * mat2(vec2(0.7071067811865476, -0.7071067811865476), vec2(0.7071067811865476, 0.7071067811865476)); //is there a faster way to 45 degrees rot?
			float tex_ofs;
			float dist;
			if (pos_rot.y > 0.0) {
				if (pos_rot.x > 0.0) {
					tex_ofs = pos_box.y * 0.125 + 0.125;
					dist = shadow_pos.x;
				} else {
					tex_ofs = pos_box.x * -0.125 + (0.25 + 0.125);
					dist = shadow_pos.y;
				}
			} else {
				if (pos_rot.x < 0.0) {
					tex_ofs = pos_box.y * -0.125 + (0.5 + 0.125);
					dist = -shadow_pos.x;
				} else {
					tex_ofs = pos_box.x * 0.125 + (0.75 + 0.125);
					dist = -shadow_pos.y;
				}
			}

			dist *= light_array[light_base].shadow_zfar_inv;

			//float distance = length(shadow_pos);
			vec4 shadow_uv = vec4(tex_ofs, light_array[light_base].shadow_y_ofs, dist, 1.0);

			light_color = light_shadow_compute(light_base, light_color, shadow_uv
#ifdef LIGHT_CODE_USED
					,
					shadow_modulate.rgb
#endif
			);
		}

		light_blend_accumulate(light_base, light_color, color.rgb, lighten_acc, mix_acc);
#ifdef MODE_LIGHT_ONLY
		light_only_alpha += light_color.a;
#endif
	}

	light_blend_resolve(color.rgb, lighten_acc, mix_acc);
#endif

#if defined(GI_LIT) && !defined(MODE_UNSHADED) && !defined(MODE_LIGHT_ONLY)
	if (gi_item) {
		// Indirect light from the 2D global illumination, added like a light: the item's color times what arrives (gi_params.x
		// is LightingEnvironment2D's gi_bounce_strength).
		color.rgb += base_color.rgb * gi_irradiance(vertex, normal, normal_used) * gi_params.x;
	}
#endif

#ifdef USE_GI_CAPTURE
	// The 2D global illumination capture: rgb is the premultiplied radiance the item sends back, a how much of the light behind
	// it the item blocks. See servers/rendering/renderer_rd/shaders/canvas.glsl, whose formula this is.
	{
		uint gi_mode = read_draw_data_flags & 3u;
		// The capture target blends in linear light (HDR 2D, board task 920), so the colors are linear here already, as in the
		// RenderingDevice renderers.
		vec3 gi_color = max(color.rgb, vec3(0.0));
		vec3 gi_radiance = vec3(0.0);
		float gi_opacity = 0.0;
		if ((gi_mode & 1u) != 0u) {
			// An emitter that does not block is a thin glowing medium, its light per viewport pixel of path (ambient_occlusion.x:
			// viewport pixels per GI pixel). One that blocks too is a surface.
			float gi_medium = (gi_mode & 2u) != 0u ? 1.0 : ambient_occlusion.x;
			vec3 gi_emit = emission;
			if ((read_draw_data_flags & INSTANCE_FLAGS_GI_EMIT_COLOR) != 0u) {
				gi_emit += gi_color;
			}
			gi_radiance += gi_emit * uintBitsToFloat(read_draw_data_lights.y) * (color.a * gi_medium);
		}
		if ((gi_mode & 2u) != 0u) {
			gi_opacity = color.a;
			gi_radiance += gi_color * (color.a * ambient_occlusion.w);
		}
		frag_color = vec4(gi_radiance, gi_opacity);
		return;
	}
#endif

#ifdef MODE_LIGHT_ONLY
	color.a *= light_only_alpha;
#else
	color.rgb += emission;
#endif

	frag_color = color;
}
