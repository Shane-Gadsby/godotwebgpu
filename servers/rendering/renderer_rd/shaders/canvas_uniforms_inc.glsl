#define MAX_LIGHTS_PER_ITEM 16

#define M_PI 3.14159265359

#define SDF_MAX_LENGTH 16384.0

#define INSTANCE_FLAGS_LIGHT_COUNT_SHIFT 0 // 4 bits.

#define INSTANCE_FLAGS_CLIP_RECT_UV (1 << 4)
#define INSTANCE_FLAGS_TRANSPOSE_RECT (1 << 5)

#define INSTANCE_FLAGS_NINEPATCH_DRAW_CENTER_SHIFT 8
#define INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT 9
#define INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT 11

#define INSTANCE_FLAGS_SHADOW_MASKED_SHIFT 13 // 16 bits.
#define INSTANCE_FLAGS_SHADOW_MASKED (1 << INSTANCE_FLAGS_SHADOW_MASKED_SHIFT)

// Tiled lights (rendering/2d/lighting/tiled_lights, board task 546): the item takes its lights from the screen tile list
// (tiled_lights below) instead of its own list. lights.y is its light mask and lights.z its z, since the per-item checks move to the shader.
#define INSTANCE_FLAGS_TILED (1 << 29)

// 2D global illumination (board task 545): the item receives it (its light mask meets the environment's gi_item_mask).
#define INSTANCE_FLAGS_GI (1 << 30)
// In the GI capture, the low bits of the flags are the item's gi_mode (bits 0 and 1), whether an emitter also sends out its own
// color (bit 2), and lights.y holds its emission energy as a float.
#define INSTANCE_FLAGS_GI_EMIT_COLOR (1 << 2)

// The top 8 bits of lights.w (the 15th light never uses its 4th byte): directional lights this item does not answer to.
#define INSTANCE_LIGHTS_DIRECTIONAL_EXCLUDE_SHIFT 24

struct InstanceData {
	vec2 world_x;
	vec2 world_y;
	vec2 world_ofs;
	vec2 ninepatch_pixel_size;
#ifdef USE_PRIMITIVE
	vec2 points[3];
	vec2 uvs[3];
	uint colors[6];
#else
	vec4 modulation;
	vec4 ninepatch_margins;
	vec4 dst_rect; //for built-in rect and UV
	vec4 src_rect;
	vec2 pad;

#endif
	uint flags;
	uint instance_uniforms_ofs;
	uvec4 lights;
};

//1 means enabled, 2+ means trails in use
#define BATCH_FLAGS_INSTANCING_MASK 0x7F
#define BATCH_FLAGS_INSTANCING_HAS_COLORS_SHIFT 7
#define BATCH_FLAGS_INSTANCING_HAS_COLORS (1 << BATCH_FLAGS_INSTANCING_HAS_COLORS_SHIFT)
#define BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA_SHIFT 8
#define BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA (1 << BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA_SHIFT)

#define BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED (1 << 9)
#define BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED (1 << 10)
#define BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED (1 << 11)

layout(push_constant, std430) uniform Params {
	uint sc_packed_0;
	uint specular_shininess;
	uint batch_flags;
	float emission_energy;

	vec2 msdf;
	vec2 color_texture_pixel_size;
#ifdef USE_ATTRIBUTES
	// Particles and meshes
	vec2 world_x;
	vec2 world_y;

	vec2 world_ofs;
	uint flags;
	uint instance_uniforms_ofs;

	vec4 modulation;
	uvec4 lights;
#endif
}
params;

// Specialization constants.

#ifdef UBERSHADER

// Pull the constants from the draw call's push constants.
uint sc_packed_0() {
	return params.sc_packed_0;
}

#else

// Pull the constants from the pipeline's specialization constants.
layout(constant_id = 0) const uint pso_sc_packed_0 = 0;

uint sc_packed_0() {
	return pso_sc_packed_0;
}

#endif

bool sc_use_lighting() {
	return ((sc_packed_0() >> 0) & 1U) != 0;
}

bool sc_use_msdf() {
	return ((sc_packed_0() >> 1) & 1U) != 0;
}

bool sc_use_lcd() {
	return ((sc_packed_0() >> 2) & 1U) != 0;
}

// Ambient occlusion from the canvas SDF (LightingEnvironment2D, board task 543): a specialization, so a canvas without one
// compiles none of it.
bool sc_use_ambient_occlusion() {
	return ((sc_packed_0() >> 3) & 1U) != 0;
}

// Lights read from a screen tile list (board task 546, rendering/2d/lighting/tiled_lights): a specialization, so a canvas
// without it compiles none of it.
bool sc_use_tiled_lights() {
	return ((sc_packed_0() >> 4) & 1U) != 0;
}

// The GI capture variant (2D global illumination, board task 545): the pass that draws the items marked for GI into the GI target
// writes the premultiplied radiance an item sends back and its opacity, not its lit color. A specialization, so no other pipeline
// compiles it.
bool sc_use_gi_capture() {
	return ((sc_packed_0() >> 5) & 1U) != 0;
}

// 2D global illumination consumed by the items (board task 545, phase 9): an item with INSTANCE_FLAGS_GI adds the indirect light of
// cascade 0 (gi_texture) times its color, after the direct lights. A specialization, so a canvas with GI off compiles none of it.
bool sc_use_gi() {
	return ((sc_packed_0() >> 6) & 1U) != 0;
}

// Tiled lights (board task 588): some light of the render can refuse some item (its item mask or shadow mask has no bit in common
// with the AND of the items' light masks, or its z range does not hold every item's z), so the shader checks each light against its
// item. Off, every light takes every item and the checks (and the loads behind them) are not compiled: a specialization, so the
// common scene runs a shorter loop.
bool sc_use_tiled_item_checks() {
	return ((sc_packed_0() >> 7) & 1U) != 0;
}

// In vulkan, sets should always be ordered using the following logic:
// Lower Sets: Sets that change format and layout less often
// Higher sets: Sets that change format and layout very often
// This is because changing a set for another with a different layout or format,
// invalidates all the upper ones (as likely internal base offset changes)

/* SET0: Globals */

#define CANVAS_FLAGS_CONVERT_ATTRIBUTES_TO_LINEAR (1 << 0)
#define CANVAS_FLAGS_LIGHT_BLEND_ORDER_INDEPENDENT (1 << 1)

// The values passed per draw primitives are cached within it

layout(set = 0, binding = 1, std140) uniform CanvasData {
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
	float shadow_pixel_size;
	uint flags;

	vec4 ambient_occlusion; // radius (canvas units), intensity, power. Read only with sc_use_ambient_occlusion(). In the GI capture (sc_use_gi_capture()): x is the viewport pixels per GI pixel and w the occluder bounce.
	vec4 gi_params; // x: gi_bounce_strength, y: GI pixels per viewport pixel. Read only with sc_use_gi().
}
canvas_data;

#define LIGHT_FLAGS_BLEND_MASK (3 << 16)
#define LIGHT_FLAGS_BLEND_MODE_ADD (0 << 16)
#define LIGHT_FLAGS_BLEND_MODE_SUB (1 << 16)
#define LIGHT_FLAGS_BLEND_MODE_MIX (2 << 16)
#define LIGHT_FLAGS_BLEND_MODE_LIGHTEN (3 << 16)
#define LIGHT_FLAGS_BLEND_MODE_MASK (3 << 16)
#define LIGHT_FLAGS_HAS_SHADOW (1 << 20)
#define LIGHT_FLAGS_FILTER_SHIFT 22
#define LIGHT_FLAGS_FILTER_MASK (3 << 22)
#define LIGHT_FLAGS_SHADOW_NEAREST (0 << 22)
#define LIGHT_FLAGS_SHADOW_PCF5 (1 << 22)
#define LIGHT_FLAGS_SHADOW_PCF13 (2 << 22)
#define LIGHT_FLAGS_SHADOW_CONTACT (3 << 22)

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

layout(set = 0, binding = 2, std430) restrict readonly buffer LightData {
	Light data[];
}
light_array;

layout(set = 0, binding = 3) uniform texture2D atlas_texture;
layout(set = 0, binding = 4) uniform texture2D shadow_atlas_texture;

layout(set = 0, binding = 5) uniform sampler shadow_sampler;

layout(set = 0, binding = 6) uniform texture2D color_buffer;
layout(set = 0, binding = 7) uniform texture2D sdf_texture;

#include "samplers_inc.glsl"

// The screen tile light lists, written by the engine each canvas render when tiled lights are on (read only through
// sc_use_tiled_lights() and INSTANCE_FLAGS_TILED). Words:
//   0 tiles across, 1 tiles down, 2 one over the tile size (float bits), 3 unused;
//   TILED_LIGHT_INFO_BASE + 4 * light index: the light's item mask, item shadow mask, z min and z max (ints);
//   TILED_TILES_BASE + TILED_TILE_STRIDE * tile: the count, then the render indices of the tile's lights, 4 to a word.
// The tile grid is in the same pixel space as the fragment's `vertex`.
#define TILED_LIGHT_INFO_BASE 4
#define TILED_TILES_BASE (TILED_LIGHT_INFO_BASE + 4 * MAX_LIGHTS)
#define TILED_MAX_LIGHTS_PER_TILE 64
#define TILED_TILE_STRIDE (1 + TILED_MAX_LIGHTS_PER_TILE / 4)

layout(set = 0, binding = 8, std430) restrict readonly buffer TiledLightData {
	uint data[];
}
tiled_lights;

layout(set = 0, binding = 9, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

// Cascade 0 of the 2D global illumination (board task 545), direction-first: 2 x 2 tiles of probes, one per quarter turn of
// directions (RenderingServer.viewport_get_canvas_gi_info()). A black texture when GI is off (the specialization is off then).
layout(set = 0, binding = 10) uniform texture2D gi_texture;

/* SET1: Is reserved for the material */

//

/* SET2: Instancing and Skeleton */

layout(set = 2, binding = 0, std430) restrict readonly buffer Transforms {
	vec4 data[];
}
transforms;

/* SET3: Texture. Binding 0 is reserved for the WebGPU push-constant ring buffer.
   Textures start at binding 1 so that binding 0 is free for the PC emulation UBO. */

layout(set = 3, binding = 1) uniform texture2D color_texture;
layout(set = 3, binding = 2) uniform texture2D normal_texture;
layout(set = 3, binding = 3) uniform texture2D specular_texture;
layout(set = 3, binding = 4) uniform sampler texture_sampler;
layout(set = 3, binding = 5) uniform texture2D emission_texture;
