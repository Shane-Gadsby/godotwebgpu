// A shader stage is given at most MAX_TEXTURE_UNITS textures (see material_units_inc.glsl). A material with many textures
// (MATERIAL_TEXTURE_UNITS: its own, and the screen, SDF and global uniform textures its code reads) leaves out what does
// not fit beside them and the canvas item's own texture: the light and shadow atlases, then the normal, specular and
// emission maps of the canvas item.
#ifdef MATERIAL_TEXTURE_UNITS
#ifndef DISABLE_LIGHTING
#if MATERIAL_TEXTURE_UNITS + 3 > MAX_TEXTURE_UNITS
#define DISABLE_LIGHTING
#endif
#endif
#ifdef DISABLE_LIGHTING
#define UNITS_0 (MATERIAL_TEXTURE_UNITS + 1)
#else
#define UNITS_0 (MATERIAL_TEXTURE_UNITS + 3)
#endif
#if UNITS_0 >= MAX_TEXTURE_UNITS
#define NO_NORMAL_MAP_UNIT
#endif
#if UNITS_0 + 1 >= MAX_TEXTURE_UNITS
#define NO_SPECULAR_MAP_UNIT
#endif
#if UNITS_0 + 2 >= MAX_TEXTURE_UNITS
#define NO_EMISSION_MAP_UNIT
#endif
#if UNITS_0 + 3 >= MAX_TEXTURE_UNITS
#define NO_GI_UNIT
#endif
#endif // MATERIAL_TEXTURE_UNITS

#define MAX_LIGHTS_PER_ITEM uint(16)

#define M_PI 3.14159265359

#define SDF_MAX_LENGTH 16384.0

#define INSTANCE_FLAGS_LIGHT_COUNT_SHIFT 0 // 4 bits.

#define INSTANCE_FLAGS_CLIP_RECT_UV uint(1 << 4)
#define INSTANCE_FLAGS_TRANSPOSE_RECT uint(1 << 5)
#define INSTANCE_FLAGS_USE_MSDF uint(1 << 6)
#define INSTANCE_FLAGS_USE_LCD uint(1 << 7)
#define INSTANCE_FLAGS_TILED uint(1 << 29) // See USE_TILED_LIGHTS.
// 2D global illumination (board task 919), as in the RenderingDevice renderers' canvas_uniforms_inc.glsl.
#define INSTANCE_FLAGS_GI uint(1 << 30)
#define INSTANCE_FLAGS_GI_EMIT_COLOR uint(1 << 2)

#define INSTANCE_FLAGS_NINEPATCH_DRAW_CENTER uint(1 << 8)
#define INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT 9
#define INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT 11

#define INSTANCE_FLAGS_SHADOW_MASKED_SHIFT 13u // 16 bits.
#define INSTANCE_FLAGS_SHADOW_MASKED uint(1 << INSTANCE_FLAGS_SHADOW_MASKED_SHIFT)

// 1 means enabled, 2+ means trails in use
#define BATCH_FLAGS_INSTANCING_MASK uint(0x7F)
#define BATCH_FLAGS_INSTANCING_HAS_COLORS_SHIFT 7
#define BATCH_FLAGS_INSTANCING_HAS_COLORS uint(1 << BATCH_FLAGS_INSTANCING_HAS_COLORS_SHIFT)
#define BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA_SHIFT 8
#define BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA uint(1 << BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA_SHIFT)

#define BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED uint(1 << 9)
#define BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED uint(1 << 10)
#define BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED uint(1 << 11)
#define BATCH_FLAGS_TEXTURE_SRGB uint(1 << 12)
#define BATCH_FLAGS_EMISSION_SRGB uint(1 << 13)

// HDR 2D blends in linear light, as in the other renderers. source_color_decode() is what the shader compiler puts around
// a read of a source_color texture or TEXTURE: the flag says whether its texels are sRGB encoded.
uniform highp uint source_color_mask;
#ifdef USE_LINEAR_COLORS
#include "srgb_inc.glsl"
vec4 source_color_decode(vec4 p_color, bool p_decode) {
	return p_decode ? vec4(srgb_to_linear(p_color.rgb), p_color.a) : p_color;
}
#else
#define source_color_decode(m_color, m_decode) (m_color)
#endif
#define COLOR_TEXTURE_IS_SRGB (bool(batch_flags & BATCH_FLAGS_TEXTURE_SRGB) && !bool(read_draw_data_flags & INSTANCE_FLAGS_USE_MSDF))

uniform highp sampler2D global_shader_parameters_texture; //texunit:-8

#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

layout(std140) uniform CanvasData { //ubo:0
	mat4 canvas_transform;
	mat4 screen_transform;
	mat4 canvas_normal_transform;
	vec4 canvas_modulation;
	vec2 screen_pixel_size;
	float time;
	bool use_pixel_snap;

	vec4 sdf_to_tex;
	vec2 screen_to_sdf;
	vec2 sdf_to_screen;

	uint directional_light_count;
	float tex_to_sdf;
	uint canvas_flags;
	uint pad2;

	vec4 ambient_occlusion; // radius (canvas units), intensity, power. Read only with USE_AMBIENT_OCCLUSION (board task 543).

	vec4 frag_coord_transform; // xy: offset, z: Y sign. A direct-to-screen viewport is not drawn upside down.
	highp vec4 gi_params; // x: gi_bounce_strength, y: GI pixels per viewport pixel. Read only with USE_GI.
};

#ifndef DISABLE_LIGHTING
#define LIGHT_FLAGS_BLEND_MASK uint(3 << 16)
#define LIGHT_FLAGS_BLEND_MODE_ADD uint(0 << 16)
#define LIGHT_FLAGS_BLEND_MODE_SUB uint(1 << 16)
#define LIGHT_FLAGS_BLEND_MODE_MIX uint(2 << 16)
#define LIGHT_FLAGS_BLEND_MODE_LIGHTEN uint(3 << 16)
#define CANVAS_FLAGS_LIGHT_BLEND_ORDER_INDEPENDENT uint(1 << 1)
// The top 8 bits of lights[3] (the 15th light never uses its 4th byte): directional lights this item does not answer to.
#define INSTANCE_LIGHTS_DIRECTIONAL_EXCLUDE_SHIFT 24u
#define LIGHT_FLAGS_BLEND_MODE_MASK uint(3 << 16)
#define LIGHT_FLAGS_HAS_SHADOW uint(1 << 20)
#define LIGHT_FLAGS_FILTER_SHIFT 22
#define LIGHT_FLAGS_FILTER_MASK uint(3 << 22)
#define LIGHT_FLAGS_SHADOW_NEAREST uint(0 << 22)
#define LIGHT_FLAGS_SHADOW_PCF5 uint(1 << 22)
#define LIGHT_FLAGS_SHADOW_PCF13 uint(2 << 22)
#define LIGHT_FLAGS_SHADOW_CONTACT uint(3 << 22)

struct Light {
	mat2x4 texture_matrix; //light to texture coordinate matrix (transposed)
	mat2x4 shadow_matrix; //light to shadow coordinate matrix (transposed)
	vec4 color;

	uint shadow_color; // packed
	uint flags; //index to light texture
	float shadow_pixel_size;
	float height;

	vec2 position;
	float shadow_zfar_inv;
	float shadow_y_ofs;

	vec4 atlas_rect;
};

layout(std140) uniform LightData { //ubo:1
	Light light_array[MAX_LIGHTS];
};
#endif // DISABLE_LIGHTING
