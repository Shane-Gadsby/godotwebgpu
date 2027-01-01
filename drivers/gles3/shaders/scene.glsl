/* clang-format off */
#[modes]

mode_color =
mode_color_instancing = \n#define USE_INSTANCING
mode_depth = #define MODE_RENDER_DEPTH
mode_depth_instancing = #define MODE_RENDER_DEPTH \n#define USE_INSTANCING

#[specializations]

DISABLE_LIGHTMAP = false
DISABLE_LIGHT_DIRECTIONAL = false
DISABLE_LIGHT_OMNI = false
DISABLE_LIGHT_SPOT = false
DISABLE_LIGHT_AREA = false
DISABLE_REFLECTION_PROBE = true
DISABLE_FOG = false
USE_DEPTH_FOG = false
USE_SUN_SCATTER = false
USE_FOG_AERIAL_PERSPECTIVE = false
USE_RADIANCE_MAP = true
USE_LIGHTMAP = false
USE_SH_LIGHTMAP = false
USE_LIGHTMAP_CAPTURE = false
USE_MULTIVIEW = false
USE_DECALS = false
USE_DECAL_MIPMAPS = false
RENDER_SHADOWS = false
RENDER_SHADOWS_LINEAR = false
SHADOW_MODE_PCF_4 = false
SHADOW_MODE_PCF_9 = false
SUN_SHADOW_PCF_4 = false
SUN_SHADOW_PCF_9 = false
// Shadowed lights lit in the base pass (task 845): the sun, and how many omni and spot lights, one bit of each count apiece.
BASE_SHADOW_SUN = false
BASE_OMNI_SHADOWS_1 = false
BASE_OMNI_SHADOWS_2 = false
BASE_OMNI_SHADOWS_4 = false
BASE_OMNI_SHADOWS_8 = false
BASE_SPOT_SHADOWS_1 = false
BASE_SPOT_SHADOWS_2 = false
BASE_SPOT_SHADOWS_4 = false
BASE_SPOT_SHADOWS_8 = false
LIGHT_USE_PSSM2 = false
LIGHT_USE_PSSM4 = false
LIGHT_USE_PSSM_BLEND = false
BASE_PASS = true
USE_ADDITIVE_LIGHTING = false
APPLY_TONEMAPPING = true
OUTPUT_LINEAR = false
// We can only use one type of light per additive pass. This means that if USE_ADDITIVE_LIGHTING is defined, and
// these are false, we are doing a directional light pass.
ADDITIVE_OMNI = false
ADDITIVE_SPOT = false
RENDER_MATERIAL = false
SECOND_REFLECTION_PROBE = false
LIGHTMAP_BICUBIC_FILTER = false
RENDER_MOTION_VECTORS = false
USE_LIGHTMAP_SPECULAR = false
USE_MULTI_DRAW = false
USE_SSAO = false
// Set for a view with a projector texture on an omni or spot light, and one with a specular size or a flicker seen by a
// rolling shutter.
USE_LIGHT_PROJECTOR = false
USE_LIGHT_EXTRAS = false
// Environment volumetric fog, from GLES3::VolumetricFog's atlas.
USE_VOLUMETRIC_FOG = false
// A source_color texture bound is an HDR 2D viewport, which holds linear light.
USE_LINEAR_TEXTURES = false


#[vertex]

#include "material_units_inc.glsl"

#define M_PI 3.14159265359

#define SHADER_IS_SRGB true
#define SHADER_SPACE_FAR -1.0

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

#if defined(RENDER_SHADOWS) || defined(RENDER_SHADOWS_LINEAR)
#define IN_SHADOW_PASS true
#else
#define IN_SHADOW_PASS false
#endif

#include "stdlib_inc.glsl"
#include "matrix_store_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED) || defined(LIGHT_CLEARCOAT_USED)
#ifndef NORMAL_USED
#define NORMAL_USED
#endif
#endif

#ifdef MODE_UNSHADED
#ifdef USE_ADDITIVE_LIGHTING
#undef USE_ADDITIVE_LIGHTING
#endif
#endif // MODE_UNSHADED

#ifdef BASE_OMNI_SHADOWS_1
#define BASE_OMNI_1 1
#else
#define BASE_OMNI_1 0
#endif
#ifdef BASE_OMNI_SHADOWS_2
#define BASE_OMNI_2 2
#else
#define BASE_OMNI_2 0
#endif
#ifdef BASE_OMNI_SHADOWS_4
#define BASE_OMNI_4 4
#else
#define BASE_OMNI_4 0
#endif
#ifdef BASE_OMNI_SHADOWS_8
#define BASE_OMNI_8 8
#else
#define BASE_OMNI_8 0
#endif
#ifdef BASE_SPOT_SHADOWS_1
#define BASE_SPOT_1 1
#else
#define BASE_SPOT_1 0
#endif
#ifdef BASE_SPOT_SHADOWS_2
#define BASE_SPOT_2 2
#else
#define BASE_SPOT_2 0
#endif
#ifdef BASE_SPOT_SHADOWS_4
#define BASE_SPOT_4 4
#else
#define BASE_SPOT_4 0
#endif
#ifdef BASE_SPOT_SHADOWS_8
#define BASE_SPOT_8 8
#else
#define BASE_SPOT_8 0
#endif
#define BASE_OMNI_SHADOW_COUNT (BASE_OMNI_1 + BASE_OMNI_2 + BASE_OMNI_4 + BASE_OMNI_8)
#define BASE_SPOT_SHADOW_COUNT (BASE_SPOT_1 + BASE_SPOT_2 + BASE_SPOT_4 + BASE_SPOT_8)
#define BASE_SHADOW_COUNT (BASE_OMNI_SHADOW_COUNT + BASE_SPOT_SHADOW_COUNT)

// The shaders that sample a sun's shadow: its own additive pass, or the base pass.
#if defined(BASE_SHADOW_SUN) || (defined(USE_ADDITIVE_LIGHTING) && !defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT))
#define SUN_SHADOW_USED
#endif

/*
from RenderingServer:
ARRAY_VERTEX = 0, // RGB32F or RGBA16
ARRAY_NORMAL = 1, // RG16 octahedral compression or RGBA16 normal + angle
ARRAY_TANGENT = 2, // RG16 octahedral compression, sign stored in sign of G
ARRAY_COLOR = 3, // RGBA8
ARRAY_TEX_UV = 4, // RG32F
ARRAY_TEX_UV2 = 5, // RG32F
ARRAY_CUSTOM0 = 6, // Depends on ArrayCustomFormat.
ARRAY_CUSTOM1 = 7,
ARRAY_CUSTOM2 = 8,
ARRAY_CUSTOM3 = 9,
ARRAY_BONES = 10, // RGBA16UI (x2 if 8 weights)
ARRAY_WEIGHTS = 11, // RGBA16UNORM (x2 if 8 weights)
*/

/* INPUT ATTRIBS */

// Always contains vertex position in XYZ, can contain tangent angle in W.
layout(location = 0) in highp vec4 vertex_angle_attrib;
/* clang-format on */

#ifdef NORMAL_USED
// Contains Normal/Axis in RG, can contain tangent in BA.
layout(location = 1) in vec4 axis_tangent_attrib;
#endif

// location 2 is unused.

#if defined(COLOR_USED)
layout(location = 3) in vec4 color_attrib;
#endif

#ifdef UV_USED
layout(location = 4) in vec2 uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(RENDER_MATERIAL)
layout(location = 5) in vec2 uv2_attrib;
#endif

#if defined(CUSTOM0_USED)
layout(location = 6) in vec4 custom0_attrib;
#endif

#if defined(CUSTOM1_USED)
layout(location = 7) in vec4 custom1_attrib;
#endif

#if defined(CUSTOM2_USED)
layout(location = 8) in vec4 custom2_attrib;
#endif

#if defined(CUSTOM3_USED)
layout(location = 9) in vec4 custom3_attrib;
#endif

#if defined(BONES_USED) || (defined(USE_INSTANCING) && defined(USE_PARTICLE_TRAILS))
layout(location = 10) in uvec4 bone_attrib;
#endif

#if defined(WEIGHTS_USED) || (defined(USE_INSTANCING) && defined(USE_PARTICLE_TRAILS))
layout(location = 11) in vec4 weight_attrib;
#endif

vec3 oct_to_vec3(vec2 e) {
	vec3 v = vec3(e.xy, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-v.z, 0.0);
	v.xy += t * -sign(v.xy);
	return normalize(v);
}

void axis_angle_to_tbn(vec3 axis, float angle, out vec3 tangent, out vec3 binormal, out vec3 normal) {
	float c = cos(angle);
	float s = sin(angle);
	vec3 omc_axis = (1.0 - c) * axis;
	vec3 s_axis = s * axis;
	tangent = omc_axis.xxx * axis + vec3(c, -s_axis.z, s_axis.y);
	binormal = omc_axis.yyy * axis + vec3(s_axis.z, c, -s_axis.x);
	normal = omc_axis.zzz * axis + vec3(-s_axis.y, s_axis.x, c);
}

#ifdef USE_INSTANCING
layout(location = 12) in highp vec4 instance_xform0;
layout(location = 13) in highp vec4 instance_xform1;
layout(location = 14) in highp vec4 instance_xform2;
layout(location = 15) in highp uvec4 instance_color_custom_data; // Color packed into xy, Custom data into zw.
#endif

#if defined(RENDER_MOTION_VECTORS)
layout(location = 16) in highp vec4 prev_vertex_attrib;
layout(location = 17) in highp vec4 prev_normal_attrib;
#ifdef USE_INSTANCING
layout(location = 18) in highp vec4 prev_instance_xform0;
layout(location = 19) in highp vec4 prev_instance_xform1;
layout(location = 20) in highp vec4 prev_instance_xform2;
layout(location = 21) in highp uvec4 prev_instance_color_custom_data;
#endif // USE_INSTANCING
#endif // RENDER_MOTION_VECTORS

#define FLAGS_NON_UNIFORM_SCALE (1 << 4)

uniform highp sampler2D global_shader_parameters_texture; //texunit:-1

#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

struct SceneData {
	highp mat4 projection_matrix;
	highp mat4 inv_projection_matrix;
	highp mat4 inv_view_matrix;
	highp mat4 view_matrix;

	// Used for billboards to cast correct shadows.
	highp mat4 main_cam_inv_view_matrix;

	vec2 viewport_size;
	vec2 screen_pixel_size;

	mediump vec4 ambient_light_color_energy;

	mediump vec3 reflection_color;
	bool use_reflection_color;

	mediump float ambient_color_sky_mix;
	uint directional_shadow_count;
	float emissive_exposure_normalization;
	bool use_ambient_light;

	bool use_ambient_cubemap;
	bool use_reflection_cubemap;
	float fog_aerial_perspective;
	float time;

	mat3x4 radiance_inverse_xform;

	uint directional_light_count;
	float z_far;
	float z_near;
	float IBL_exposure_normalization;

	bool fog_enabled;
	uint fog_mode;
	float fog_density;
	float fog_height;

	float fog_height_density;
	float fog_depth_curve;
	float fog_sun_scatter;
	float fog_depth_begin;

	vec3 fog_light_color;
	float fog_depth_end;

	float shadow_bias;
	float luminance_multiplier;
	uint camera_visible_layers;
	bool pancake_shadows;

	// Micro shadows (Environment.micro_shadows_*): opacity, 0 when off.
	float micro_shadow_opacity;
	// Screen-space roughness limiter; the amount is 0 when it is off.
	float roughness_limiter_amount;
	float roughness_limiter_limit;
	// The mipmap holding the roughest reflections: of the sky's radiance in the low 16 bits, of the reflection probes'
	// in the high 16 bits.
	highp uint roughness_max_lods;

	// The sky's ambient light as spherical harmonics (effects/sky_irradiance.glsl), in the sky's space.
	vec4 sky_ambient_sh[9];

	// Volumetric fog: the froxel grid's half extents at the camera (xy) and at its end (zw), its cells (width, height,
	// depth, tiles to a row of the atlas), and one over its length and over its detail spread.
	vec4 volumetric_fog_frustum;
	vec4 volumetric_fog_grid;
	vec4 volumetric_fog_z;
	vec4 volumetric_fog_center;
};

// The containing data block is for historic reasons.
layout(std140) uniform SceneDataBlock { // ubo:2
	SceneData data;
}
scene_data_block;

#ifdef USE_MULTI_DRAW
// Per draw data of a WEBGL_multi_draw call, in place of the uniforms of the same names.
// Keep the array size in step with MULTI_DRAW_MAX_DRAWS.
struct DrawData {
	highp vec4 world_row0;
	highp vec4 world_row1;
	highp vec4 world_row2;
	highp vec4 aabb_position;
	highp vec4 aabb_size;
};

layout(std140) uniform DrawDataBlock { // ubo:17
	DrawData draws[200];
};
#endif // USE_MULTI_DRAW

#ifdef RENDER_MOTION_VECTORS
layout(std140) uniform PrevSceneDataBlock { // ubo:13
	SceneData data;
}
prev_scene_data_block;
#endif

#ifndef RENDER_MOTION_VECTORS
#ifdef SUN_SHADOW_USED

struct DirectionalShadowData {
	highp vec3 direction;
	highp float shadow_filter_step;
	highp vec4 shadow_normal_bias;
	highp vec4 shadow_split_offsets;
	highp mat4 shadow_matrix1;
	highp mat4 shadow_matrix2;
	highp mat4 shadow_matrix3;
	highp mat4 shadow_matrix4;
	mediump float fade_from;
	mediump float fade_to;
	mediump vec2 pad;
};

layout(std140) uniform DirectionalShadows { // ubo:11
	DirectionalShadowData directional_shadows[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
};

uniform lowp uint directional_shadow_index;

#endif // SUN_SHADOW_USED

#ifdef USE_VERTEX_LIGHTING

out vec3 diffuse_light_interp;
out vec3 specular_light_interp;

#ifdef USE_ADDITIVE_LIGHTING
out vec3 additive_diffuse_light_interp;
out vec3 additive_specular_light_interp;
#endif // USE_ADDITIVE_LIGHTING

// Directional light data.
#if !defined(DISABLE_LIGHT_DIRECTIONAL) || (!defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT) && defined(USE_ADDITIVE_LIGHTING))

struct DirectionalLightData {
	mediump vec3 direction;
	mediump float energy;
	mediump vec3 color;
	mediump float size;
	lowp uint enabled_bake_mode;
	mediump float shadow_opacity;
	mediump float specular;
	highp uint mask;
};

layout(std140) uniform DirectionalLights { // ubo:8
	DirectionalLightData directional_lights[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
};

#define DIRECTIONAL_LIGHT_ENABLED uint(1 << 0)
#define DIRECTIONAL_LIGHT_BAKE_STATIC uint(1 << 1)
#define DIRECTIONAL_LIGHT_BAKE_DYNAMIC uint(1 << 2)
#endif // !DISABLE_LIGHT_DIRECTIONAL

// Omni, spot, and area light data.
#if !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT) || !defined(DISABLE_LIGHT_AREA) || (defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT) && defined(USE_ADDITIVE_LIGHTING))

struct LightData { // This structure needs to be as packed as possible.
	highp vec3 position;
	highp float inv_radius;

	mediump vec3 direction;
	highp float size;

	mediump vec3 color;
	mediump float attenuation;

	mediump float cone_attenuation;
	mediump float cone_angle;
	mediump float specular_amount;
	mediump float shadow_opacity;

	// Omni and spot lights: brightness swing, phase and change over the frame's height of a flicker seen by a rolling shutter.
	highp vec3 flicker;
	lowp uint bake_mode;

	// Area lights: the sides. Omni and spot lights: the projector's atlas rect (zero size: none), and then the light's
	// right axis in view space with its specular size in w.
	highp vec4 area_width;
	highp vec4 area_height;
};

#if !defined(DISABLE_LIGHT_OMNI) || defined(ADDITIVE_OMNI)
layout(std140) uniform OmniLightData { // ubo:5
	LightData omni_lights[MAX_LIGHT_DATA_STRUCTS];
};
#endif // DISABLE_LIGHT_OMNI

#if !defined(DISABLE_LIGHT_SPOT) || defined(ADDITIVE_SPOT)
layout(std140) uniform SpotLightData { // ubo:6
	LightData spot_lights[MAX_LIGHT_DATA_STRUCTS];
};
#endif // DISABLE_LIGHT_SPOT

#if !defined(DISABLE_LIGHT_AREA)
layout(std140) uniform AreaLightData { // ubo:7
	LightData area_lights[MAX_LIGHT_DATA_STRUCTS];
};
#endif // !defined(DISABLE_LIGHT_AREA)

#endif // !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT) || (!defined(DISABLE_LIGHT_AREA) || defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT) && defined(USE_ADDITIVE_LIGHTING))

#ifdef USE_ADDITIVE_LIGHTING
#ifdef ADDITIVE_OMNI
uniform lowp uint omni_light_index;
#endif
#ifdef ADDITIVE_SPOT
uniform lowp uint spot_light_index;
#endif
#endif // USE_ADDITIVE_LIGHTING

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

// Eyeballed approximation of `exp2(15.0 * (1.0 - roughness) + 1.0) * 0.25`.
// Uses slightly more FMA instructions (2x rate) to avoid special instructions (0.25x rate).
// Range is reduced to [0.64,4977] from [068,2,221,528] which makes mediump feasible for the rest of the shader.
mediump float roughness_to_shininess(mediump float roughness) {
	mediump float r = 1.2 - roughness;
	mediump float r2 = r * r;
	return r * r2 * r2 * 2000.0;
}

void light_compute(vec3 N, vec3 L, vec3 V, vec3 light_color, bool is_directional, float roughness,
		inout vec3 diffuse_light, inout vec3 specular_light) {
	float NdotL = min(dot(N, L), 1.0);
	float cNdotL = max(NdotL, 0.0); // clamped NdotL

#if defined(DIFFUSE_LAMBERT_WRAP)
	// Energy conserving lambert wrap shader.
	// https://web.archive.org/web/20210228210901/http://blog.stevemcauley.com/2011/12/03/energy-conserving-wrapped-diffuse/
	float diffuse_brdf_NL = max(0.0, (cNdotL + roughness) / ((1.0 + roughness) * (1.0 + roughness))) * (1.0 / M_PI);
#else
	// lambert
	float diffuse_brdf_NL = cNdotL * (1.0 / M_PI);
#endif

	diffuse_light += light_color * diffuse_brdf_NL;

#if !defined(SPECULAR_DISABLED)
	float specular_brdf_NL = 0.0;
	// Normalized blinn always unless disabled.
	vec3 H = normalize(V + L);
	float cNdotH = clamp(dot(N, H), 0.0, 1.0);
	float shininess = roughness_to_shininess(roughness);
	float blinn = pow(cNdotH, shininess);
	blinn *= (shininess + 2.0) * (1.0 / (8.0 * M_PI)) * cNdotL;
	specular_brdf_NL = blinn;
	specular_light += specular_brdf_NL * light_color;
#endif
}

float get_omni_spot_attenuation(float distance, float inv_range, float decay) {
	float nd = distance * inv_range;
	nd *= nd;
	nd *= nd; // nd^4
	nd = max(1.0 - nd, 0.0);
	nd *= nd; // nd^2
	return nd * pow(max(distance, 0.0001), -decay);
}

#if !defined(DISABLE_LIGHT_OMNI) || (defined(ADDITIVE_OMNI) && defined(USE_ADDITIVE_LIGHTING))
void light_process_omni(uint idx, vec3 vertex, vec3 eye_vec, vec3 normal, float roughness,
		inout vec3 diffuse_light, inout vec3 specular_light) {
	vec3 light_rel_vec = omni_lights[idx].position - vertex;
	float light_length = length(light_rel_vec);
	float omni_attenuation = get_omni_spot_attenuation(light_length, omni_lights[idx].inv_radius, omni_lights[idx].attenuation);
	vec3 color = omni_lights[idx].color * omni_attenuation; // No light shaders here, so combine.

	light_compute(normal, normalize(light_rel_vec), eye_vec, color, false, roughness,
			diffuse_light,
			specular_light);
}
#endif // !defined(DISABLE_LIGHT_OMNI) || (defined(ADDITIVE_OMNI) && defined(USE_ADDITIVE_LIGHTING))

#if !defined(DISABLE_LIGHT_SPOT) || (defined(ADDITIVE_SPOT) && defined(USE_ADDITIVE_LIGHTING))
void light_process_spot(uint idx, vec3 vertex, vec3 eye_vec, vec3 normal, float roughness,
		inout vec3 diffuse_light,
		inout vec3 specular_light) {
	vec3 light_rel_vec = spot_lights[idx].position - vertex;
	float light_length = length(light_rel_vec);
	float spot_attenuation = get_omni_spot_attenuation(light_length, spot_lights[idx].inv_radius, spot_lights[idx].attenuation);
	vec3 spot_dir = spot_lights[idx].direction;
	float scos = max(dot(-normalize(light_rel_vec), spot_dir), spot_lights[idx].cone_angle);
	float spot_rim = max(0.0001, (1.0 - scos) / (1.0 - spot_lights[idx].cone_angle));

	mediump float cone_attenuation = spot_lights[idx].cone_attenuation;
	spot_attenuation *= 1.0 - pow(spot_rim, cone_attenuation);

	vec3 color = spot_lights[idx].color * spot_attenuation;

	light_compute(normal, normalize(light_rel_vec), eye_vec, color, false, roughness,
			diffuse_light, specular_light);
}
#endif // !defined(DISABLE_LIGHT_SPOT) || (defined(ADDITIVE_SPOT) && defined(USE_ADDITIVE_LIGHTING))

#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#endif // USE_VERTEX_LIGHTING
#endif // RENDER_MOTION_VECTORS

#ifdef USE_MULTIVIEW
struct MultiviewData {
	highp mat4 projection_matrix_view[MAX_VIEWS];
	highp mat4 inv_projection_matrix_view[MAX_VIEWS];
	highp vec4 eye_offset[MAX_VIEWS];
	highp uint view_index;
	highp uint pad0;
	highp uint pad1;
	highp uint pad2;
};

layout(std140) uniform MultiviewDataBlock { // ubo:9
	MultiviewData data;
}
multiview_data_block;

#ifdef EMULATE_MULTIVIEW
#define ViewIndex (multiview_data_block.data.view_index)
#endif

#ifdef RENDER_MOTION_VECTORS
layout(std140) uniform PrevMultiviewDataBlock { // ubo:14
	MultiviewData data;
}
prev_multiview_data_block;
#endif // RENDER_MOTION_VECTORS

#endif // USE_MULTIVIEW

#include "object_data_inc.glsl"

#if defined(RENDER_MOTION_VECTORS)
uniform highp mat4 prev_world_transform;
#endif

#ifdef RENDER_MATERIAL
uniform mediump vec2 uv_offset;
#endif

/* Varyings */

out highp vec3 vertex_interp;
#ifdef NORMAL_USED
out vec3 normal_interp;
#endif

#if defined(COLOR_USED)
out vec4 color_interp;
#endif

#if defined(UV_USED)
out vec2 uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
out vec2 uv2_interp;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
out vec3 tangent_interp;
out vec3 binormal_interp;
#endif

#ifndef RENDER_MOTION_VECTORS
#if defined(USE_ADDITIVE_LIGHTING) || defined(BASE_SHADOW_SUN)
out highp vec4 shadow_coord;

#if defined(LIGHT_USE_PSSM2) || defined(LIGHT_USE_PSSM4)
out highp vec4 shadow_coord2;
#endif

#ifdef LIGHT_USE_PSSM4
out highp vec4 shadow_coord3;
out highp vec4 shadow_coord4;
#endif // LIGHT_USE_PSSM4
#endif // USE_ADDITIVE_LIGHTING || BASE_SHADOW_SUN
#endif // RENDER_MOTION_VECTORS

#ifdef MATERIAL_UNIFORMS_USED

/* clang-format off */
layout(std140) uniform MaterialUniforms { // ubo:3

#MATERIAL_UNIFORMS

};
/* clang-format on */

#endif

/* clang-format off */

#if defined(RENDER_MOTION_VECTORS)
out highp vec4 clip_position;
out highp vec4 prev_clip_position;
#endif

#if defined(OUTPUT_LINEAR) && !defined(APPLY_TONEMAPPING)
#include "srgb_inc.glsl"
#endif
#include "screen_texture_inc.glsl"
#include "linear_texture_inc.glsl"

#GLOBALS

/* clang-format on */
invariant gl_Position;

void vertex_shader(vec4 vertex_angle_attrib_input,
		vec3 compressed_aabb_size_input,
		vec3 compressed_aabb_position_input,
		mat4 world_transform_input,
		uint model_flags_input,
		SceneData scene_data_input,
#ifdef USE_INSTANCING
		vec4 instance_xform0_input, vec4 instance_xform1_input, vec4 instance_xform2_input,
		uvec4 instance_color_custom_data_input,
#endif
#ifdef NORMAL_USED
		vec4 axis_tangent_attrib_input,
#endif
#if defined(COLOR_USED)
		vec4 color_attrib_input,
#endif
#if defined(UV_USED)
		vec2 uv_attrib_input,
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(RENDER_MATERIAL)
		vec2 uv2_attrib_input,
#endif
#ifdef USE_MULTIVIEW
		mat4 projection_matrix,
		mat4 inv_projection_matrix,
		vec3 eye_offset,
#endif
		vec4 uv_scale_input,
		out vec4 clip_position_output) {
	highp vec3 vertex = vertex_angle_attrib_input.xyz * compressed_aabb_size_input + compressed_aabb_position_input;

	highp mat4 model_matrix = world_transform_input;
#ifdef USE_INSTANCING
	highp mat4 m = mat4(instance_xform0_input, instance_xform1_input, instance_xform2_input, vec4(0.0, 0.0, 0.0, 1.0));
	model_matrix = model_matrix * transpose(m);
#endif

#ifdef NORMAL_USED
	vec3 normal = oct_to_vec3(axis_tangent_attrib_input.xy * 2.0 - 1.0);
#endif

	highp mat3 model_normal_matrix;

	if (bool(model_flags_input & uint(FLAGS_NON_UNIFORM_SCALE))) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

#if defined(NORMAL_USED) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)

	vec3 binormal;
	float binormal_sign;
	vec3 tangent;
	if (axis_tangent_attrib.z > 0.0 || axis_tangent_attrib.w < 1.0) {
		// Uncompressed format.
		vec2 signed_tangent_attrib = axis_tangent_attrib.zw * 2.0 - 1.0;
		tangent = oct_to_vec3(vec2(signed_tangent_attrib.x, abs(signed_tangent_attrib.y) * 2.0 - 1.0));
		binormal_sign = sign(signed_tangent_attrib.y);
		binormal = normalize(cross(normal, tangent) * binormal_sign);
	} else {
		// Compressed format.
		float angle = vertex_angle_attrib_input.w;
		binormal_sign = angle > 0.5 ? 1.0 : -1.0; // 0.5 does not exist in UNORM16, so values are either greater or smaller.
		angle = abs(angle * 2.0 - 1.0) * M_PI; // 0.5 is basically zero, allowing to encode both signs reliably.
		vec3 axis = normal;
		axis_angle_to_tbn(axis, angle, tangent, binormal, normal);
		binormal *= binormal_sign;
	}
#endif

#if defined(COLOR_USED)
	color_interp = color_attrib_input;
#ifdef USE_INSTANCING
	vec4 instance_color;
	instance_color.xy = unpackHalf2x16(instance_color_custom_data_input.x);
	instance_color.zw = unpackHalf2x16(instance_color_custom_data_input.y);
	color_interp *= instance_color;
#endif
#endif

#if defined(UV_USED)
	uv_interp = uv_attrib_input;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	uv2_interp = uv2_attrib_input;
#endif

	if (uv_scale_input != vec4(0.0)) { // Compression enabled
#ifdef UV_USED
		uv_interp = (uv_interp - 0.5) * uv_scale_input.xy;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
		uv2_interp = (uv2_interp - 0.5) * uv_scale_input.zw;
#endif
	}

#if defined(OVERRIDE_POSITION)
	highp vec4 position;
#endif

#ifndef USE_MULTIVIEW
	mat4 projection_matrix = scene_data_input.projection_matrix;
	mat4 inv_projection_matrix = scene_data_input.inv_projection_matrix;
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
#endif //!USE_MULTIVIEW

#ifdef USE_INSTANCING
	vec4 instance_custom;
	instance_custom.xy = unpackHalf2x16(instance_color_custom_data_input.z);
	instance_custom.zw = unpackHalf2x16(instance_color_custom_data_input.w);
#else
	vec4 instance_custom = vec4(0.0);
#endif

	// Using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (model_matrix * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	// For correct non-uniform scale handling, normal has to be transformed by normal matrix, but tangent vectors need to use model matrix as is
	normal = model_normal_matrix * normal;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	// For non-uniform scale, this produces non-orthogonal TBNs; ideally binormal should be reconstructed in fragment shader with cross
	tangent = mat3(model_matrix) * tangent;
	binormal = mat3(model_matrix) * binormal;
#endif
#endif

#ifdef Z_CLIP_SCALE_USED
	float z_clip_scale = 1.0;
#endif

	float roughness = 1.0;

	highp mat4 modelview = scene_data_input.view_matrix * model_matrix;
	highp mat3 modelview_normal = mat3(scene_data_input.view_matrix) * model_normal_matrix;

	float point_size = 1.0;

	{
#CODE : VERTEX
	}

	gl_PointSize = point_size;

	// Using local coordinates (default)
#if !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	vertex = (modelview * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	// For correct non-uniform scale handling, normal has to be transformed by normal matrix, but tangent vectors need to use model matrix as is
	normal = modelview_normal * normal;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	// For non-uniform scale, this produces non-orthogonal TBNs; ideally binormal should be reconstructed in fragment shader with cross
	tangent = mat3(modelview) * tangent;
	binormal = mat3(modelview) * binormal;
#endif
#endif // !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	// Using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (scene_data_input.view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef NORMAL_USED
	normal = (scene_data_input.view_matrix * vec4(normal, 0.0)).xyz;
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	binormal = (scene_data_input.view_matrix * vec4(binormal, 0.0)).xyz;
	tangent = (scene_data_input.view_matrix * vec4(tangent, 0.0)).xyz;
#endif
#endif

	vertex_interp = vertex;

	// Normalize TBN vectors to account for model/normal transforms that may have scale
#ifdef NORMAL_USED
	normal_interp = normalize(normal);
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	tangent_interp = normalize(tangent);
	binormal_interp = normalize(binormal);
#endif

#ifndef RENDER_MOTION_VECTORS
	// Calculate shadows.
#ifdef SUN_SHADOW_USED
	vec3 shadow_normal = normalize(normal_interp);
#ifdef DO_SIDE_CHECK
	// A back face is lit as its front would be, so the normal bias goes to the side that is seen, as in Forward+. There is
	// no gl_FrontFacing here: a normal that points away from the camera tells the same. (Omni and spot lights take their
	// offset per pixel: positional_shadow_position().)
	bool orthogonal = projection_matrix[3][3] == 1.0;
	if ((orthogonal ? -shadow_normal.z : dot(shadow_normal, vertex_interp)) > 0.0) {
		shadow_normal = -shadow_normal;
	}
#endif // DO_SIDE_CHECK
	vec3 base_normal_bias = shadow_normal * (1.0 - max(0.0, dot(directional_shadows[directional_shadow_index].direction, -shadow_normal)));
	vec3 normal_offset = base_normal_bias * directional_shadows[directional_shadow_index].shadow_normal_bias.x;
	shadow_coord = directional_shadows[directional_shadow_index].shadow_matrix1 * vec4(vertex_interp + normal_offset, 1.0);

#if defined(LIGHT_USE_PSSM2) || defined(LIGHT_USE_PSSM4)
	normal_offset = base_normal_bias * directional_shadows[directional_shadow_index].shadow_normal_bias.y;
	shadow_coord2 = directional_shadows[directional_shadow_index].shadow_matrix2 * vec4(vertex_interp + normal_offset, 1.0);
#endif

#ifdef LIGHT_USE_PSSM4
	normal_offset = base_normal_bias * directional_shadows[directional_shadow_index].shadow_normal_bias.z;
	shadow_coord3 = directional_shadows[directional_shadow_index].shadow_matrix3 * vec4(vertex_interp + normal_offset, 1.0);
	normal_offset = base_normal_bias * directional_shadows[directional_shadow_index].shadow_normal_bias.w;
	shadow_coord4 = directional_shadows[directional_shadow_index].shadow_matrix4 * vec4(vertex_interp + normal_offset, 1.0);
#endif //LIGHT_USE_PSSM4

#endif // SUN_SHADOW_USED

#if defined(RENDER_SHADOWS) && !defined(RENDER_SHADOWS_LINEAR)
	// This is an optimized version of normalize(vertex_interp) * scene_data_input.shadow_bias / length(vertex_interp).
	float light_length_sq = dot(vertex_interp, vertex_interp);
	vertex_interp += vertex_interp * scene_data_input.shadow_bias / light_length_sq;
#endif
#endif // RENDER_MOTION_VECTORS

#if defined(OVERRIDE_POSITION)
	clip_position_output = position;
#else
	clip_position_output = projection_matrix * vec4(vertex_interp, 1.0);
#endif

#if !defined(RENDER_SHADOWS) && !defined(RENDER_SHADOWS_LINEAR)
#ifdef Z_CLIP_SCALE_USED
	clip_position_output.z = mix(clip_position_output.w, clip_position_output.z, z_clip_scale);
#endif
#endif

#ifdef RENDER_MATERIAL
	vec2 uv_dest_attrib;
	if (uv_scale_input != vec4(0.0)) {
		uv_dest_attrib = (uv2_attrib_input.xy - 0.5) * uv_scale_input.zw;
	} else {
		uv_dest_attrib = uv2_attrib_input.xy;
	}

	clip_position_output.xy = (uv_dest_attrib + uv_offset) * 2.0 - 1.0;
	clip_position_output.z = 0.00001;
	clip_position_output.w = 1.0;
#endif

#ifndef RENDER_MOTION_VECTORS
#ifdef USE_VERTEX_LIGHTING
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
	// An orthographic camera sees every point along its own axis, not from its position.
#ifdef USE_MULTIVIEW
	vec3 view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex_interp - eye_offset);
#else
	vec3 view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex_interp);
#endif
	diffuse_light_interp = vec3(0.0);
	specular_light_interp = vec3(0.0);
#ifdef BASE_PASS
#ifndef DISABLE_LIGHT_DIRECTIONAL
	for (uint i = uint(0); i < scene_data_input.directional_light_count; i++) {
		if (!bool(directional_lights[i].mask & layer_mask)) {
			continue;
		}
#if defined(USE_LIGHTMAP) && !defined(DISABLE_LIGHTMAP)
		if (bool(directional_lights[i].enabled_bake_mode & DIRECTIONAL_LIGHT_BAKE_STATIC)) {
			continue;
		}
#endif
		light_compute(normal_interp, normalize(directional_lights[i].direction), normalize(view), directional_lights[i].color * directional_lights[i].energy, true, roughness,
				diffuse_light_interp.rgb,
				specular_light_interp.rgb);
	}
#endif // !DISABLE_LIGHT_DIRECTIONAL

#ifndef DISABLE_LIGHT_OMNI
	for (uint i = 0u; i < omni_light_count; i++) {
		light_process_omni(object_light_index(i), vertex_interp, view, normal_interp, roughness,
				diffuse_light_interp.rgb, specular_light_interp.rgb);
	}
#endif // !DISABLE_LIGHT_OMNI

#ifndef DISABLE_LIGHT_SPOT
	for (uint i = 0u; i < spot_light_count; i++) {
		light_process_spot(object_light_index(object_data[6].y + i), vertex_interp, view, normal_interp, roughness,
				diffuse_light_interp.rgb, specular_light_interp.rgb);
	}
#endif // !DISABLE_LIGHT_SPOT
#endif // BASE_PASS

/* ADDITIVE LIGHTING PASS */
#ifdef USE_ADDITIVE_LIGHTING
	additive_diffuse_light_interp = vec3(0.0);
	additive_specular_light_interp = vec3(0.0);
#if !defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT)

	if (bool(directional_lights[directional_shadow_index].mask & layer_mask)) {
		light_compute(normal_interp, normalize(directional_lights[directional_shadow_index].direction), normalize(view), directional_lights[directional_shadow_index].color * directional_lights[directional_shadow_index].energy, true, roughness,
				additive_diffuse_light_interp.rgb,
				additive_specular_light_interp.rgb);
	}
#endif // !defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT)

#ifdef ADDITIVE_OMNI
	light_process_omni(omni_light_index, vertex_interp, view, normal_interp, roughness,
			additive_diffuse_light_interp.rgb, additive_specular_light_interp.rgb);
#endif // ADDITIVE_OMNI

#ifdef ADDITIVE_SPOT
	light_process_spot(spot_light_index, vertex_interp, view, normal_interp, roughness,
			additive_diffuse_light_interp.rgb, additive_specular_light_interp.rgb);
#endif // ADDITIVE_SPOT

#endif // USE_ADDITIVE_LIGHTING
#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
#endif // USE_VERTEX_LIGHTING
#endif // RENDER_MOTION_VECTORS
}

#if defined(USE_INSTANCING) && defined(USE_PARTICLE_TRAILS)
// GPU particle trails: the mesh's vertices are blended between the particle's segments, which its bone weights name. The
// instances of all the particles are in this texture, every head first, then each further segment's. The amount is of
// particles, 0 when what is drawn has no trails.
uniform highp usampler2D particle_trail_data; // texunit:-14
uniform highp uint particle_trail_amount;
uniform highp uint particle_trail_per_row;

uvec4 particle_trail_texel(uint p_segment, int p_column) {
	uint record = p_segment * particle_trail_amount + uint(gl_InstanceID);
	ivec2 at = ivec2(int(record % particle_trail_per_row) * 4 + p_column, int(record / particle_trail_per_row));
	return texelFetch(particle_trail_data, at, 0);
}

// Replaces the instance's own transform and color with the blend of its segments', as Forward+.
void particle_trail_instance(inout highp vec4 r_xform0, inout highp vec4 r_xform1, inout highp vec4 r_xform2, inout highp uvec4 r_color_custom) {
	if (particle_trail_amount == 0u) {
		return;
	}
	highp vec4 xform0 = vec4(0.0);
	highp vec4 xform1 = vec4(0.0);
	highp vec4 xform2 = vec4(0.0);
	vec4 color = vec4(0.0);
	for (int i = 0; i < 4; i++) {
		float weight = weight_attrib[i];
		if (i > 0 && weight <= 0.001) {
			continue;
		}
		uint segment = bone_attrib[i];
		xform0 += uintBitsToFloat(particle_trail_texel(segment, 0)) * weight;
		xform1 += uintBitsToFloat(particle_trail_texel(segment, 1)) * weight;
		xform2 += uintBitsToFloat(particle_trail_texel(segment, 2)) * weight;
		uvec4 color_texel = particle_trail_texel(segment, 3);
		color += vec4(unpackHalf2x16(color_texel.x), unpackHalf2x16(color_texel.y)) * weight;
	}
	r_xform0 = xform0;
	r_xform1 = xform1;
	r_xform2 = xform2;
	// The custom data is the head's.
	uvec4 head = particle_trail_texel(0u, 3);
	r_color_custom = uvec4(packHalf2x16(color.rg), packHalf2x16(color.ba), head.z, head.w);
}
#endif // USE_INSTANCING && USE_PARTICLE_TRAILS

void main() {
#if defined(USE_INSTANCING) && defined(USE_PARTICLE_TRAILS)
	highp vec4 drawn_xform0 = instance_xform0;
	highp vec4 drawn_xform1 = instance_xform1;
	highp vec4 drawn_xform2 = instance_xform2;
	highp uvec4 drawn_color_custom_data = instance_color_custom_data;
	particle_trail_instance(drawn_xform0, drawn_xform1, drawn_xform2, drawn_color_custom_data);
#endif
#if defined(RENDER_MOTION_VECTORS)

#ifdef USE_INSTANCING
	// Check for inactive particle instances.
	highp vec4 input_instance_xform0;
	highp vec4 input_instance_xform1;
	highp vec4 input_instance_xform2;
	highp uvec4 input_instance_color_custom_data;
	if (prev_instance_xform0.xyz == vec3(0.0, 0.0, 0.0)) {
		input_instance_xform0 = instance_xform0;
		input_instance_xform1 = instance_xform1;
		input_instance_xform2 = instance_xform2;
		input_instance_color_custom_data = instance_color_custom_data;
	} else {
		input_instance_xform0 = prev_instance_xform0;
		input_instance_xform1 = prev_instance_xform1;
		input_instance_xform2 = prev_instance_xform2;
		input_instance_color_custom_data = prev_instance_color_custom_data;
	}
#ifdef USE_PARTICLE_TRAILS
	// No history of the segments is kept: a trail has no motion of its own.
	particle_trail_instance(input_instance_xform0, input_instance_xform1, input_instance_xform2, input_instance_color_custom_data);
#endif
#endif

	vertex_shader(prev_vertex_attrib,
			compressed_aabb_size,
			compressed_aabb_position,
			prev_world_transform,
			model_flags,
			prev_scene_data_block.data,
#ifdef USE_INSTANCING
			input_instance_xform0, input_instance_xform1, input_instance_xform2,
			input_instance_color_custom_data,
#endif
#ifdef NORMAL_USED
			prev_normal_attrib,
#endif
#if defined(COLOR_USED)
			color_attrib,
#endif
#if defined(UV_USED)
			uv_attrib,
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(RENDER_MATERIAL)
			uv2_attrib,
#endif
#ifdef USE_MULTIVIEW
			prev_multiview_data_block.data.projection_matrix_view[ViewIndex],
			prev_multiview_data_block.data.inv_projection_matrix_view[ViewIndex],
			prev_multiview_data_block.data.eye_offset[ViewIndex].xyz,
#endif
			uv_scale,
			prev_clip_position);
#else
	vec4 clip_position;
#endif // defined(RENDER_MOTION_VECTORS)

#ifdef USE_MULTI_DRAW
	DrawData draw = draws[gl_DrawID];
	highp mat4 draw_transform = transpose(mat4(draw.world_row0, draw.world_row1, draw.world_row2, vec4(0.0, 0.0, 0.0, 1.0)));
#endif

	vertex_shader(vertex_angle_attrib,
#ifdef USE_MULTI_DRAW
			draw.aabb_size.xyz,
			draw.aabb_position.xyz,
			draw_transform,
#else
			compressed_aabb_size,
			compressed_aabb_position,
			world_transform,
#endif
			model_flags,
			scene_data_block.data,
#if defined(USE_INSTANCING) && defined(USE_PARTICLE_TRAILS)
			drawn_xform0, drawn_xform1, drawn_xform2,
			drawn_color_custom_data,
#elif defined(USE_INSTANCING)
			instance_xform0, instance_xform1, instance_xform2,
			instance_color_custom_data,
#endif
#ifdef NORMAL_USED
			axis_tangent_attrib,
#endif
#if defined(COLOR_USED)
			color_attrib,
#endif
#if defined(UV_USED)
			uv_attrib,
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(RENDER_MATERIAL)
			uv2_attrib,
#endif
#ifdef USE_MULTIVIEW
			multiview_data_block.data.projection_matrix_view[ViewIndex],
			multiview_data_block.data.inv_projection_matrix_view[ViewIndex],
			multiview_data_block.data.eye_offset[ViewIndex].xyz,
#endif
			uv_scale,
			clip_position);

	gl_Position = clip_position;
}

/* clang-format off */
#[fragment]

#include "material_units_inc.glsl"

// Default to SPECULAR_SCHLICK_GGX.
#if !defined(SPECULAR_DISABLED) && !defined(SPECULAR_SCHLICK_GGX) && !defined(SPECULAR_TOON)
#define SPECULAR_SCHLICK_GGX
#endif

#if !defined(MODE_RENDER_DEPTH) || defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED) ||defined(LIGHT_CLEARCOAT_USED)
#ifndef NORMAL_USED
#define NORMAL_USED
#endif
#endif

#ifdef MODE_UNSHADED
#ifdef USE_ADDITIVE_LIGHTING
#undef USE_ADDITIVE_LIGHTING
#endif
#endif // MODE_UNSHADED

#ifndef MODE_RENDER_DEPTH
#include "tonemap_inc.glsl"
#include "radiance_inc.glsl"
#endif
#include "stdlib_inc.glsl"
#include "matrix_store_inc.glsl"

#ifdef BASE_OMNI_SHADOWS_1
#define BASE_OMNI_1 1
#else
#define BASE_OMNI_1 0
#endif
#ifdef BASE_OMNI_SHADOWS_2
#define BASE_OMNI_2 2
#else
#define BASE_OMNI_2 0
#endif
#ifdef BASE_OMNI_SHADOWS_4
#define BASE_OMNI_4 4
#else
#define BASE_OMNI_4 0
#endif
#ifdef BASE_OMNI_SHADOWS_8
#define BASE_OMNI_8 8
#else
#define BASE_OMNI_8 0
#endif
#ifdef BASE_SPOT_SHADOWS_1
#define BASE_SPOT_1 1
#else
#define BASE_SPOT_1 0
#endif
#ifdef BASE_SPOT_SHADOWS_2
#define BASE_SPOT_2 2
#else
#define BASE_SPOT_2 0
#endif
#ifdef BASE_SPOT_SHADOWS_4
#define BASE_SPOT_4 4
#else
#define BASE_SPOT_4 0
#endif
#ifdef BASE_SPOT_SHADOWS_8
#define BASE_SPOT_8 8
#else
#define BASE_SPOT_8 0
#endif
#define BASE_OMNI_SHADOW_COUNT (BASE_OMNI_1 + BASE_OMNI_2 + BASE_OMNI_4 + BASE_OMNI_8)
#define BASE_SPOT_SHADOW_COUNT (BASE_SPOT_1 + BASE_SPOT_2 + BASE_SPOT_4 + BASE_SPOT_8)
#define BASE_SHADOW_COUNT (BASE_OMNI_SHADOW_COUNT + BASE_SPOT_SHADOW_COUNT)

// The shaders that sample a sun's shadow: its own additive pass, or the base pass.
#if defined(BASE_SHADOW_SUN) || (defined(USE_ADDITIVE_LIGHTING) && !defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT))
#define SUN_SHADOW_USED
#endif

/* texture unit usage, N is Config::renderer_texture_unit_end-N

1-color correction // In tonemap_inc.glsl
2-radiance
3-shadow
4-lightmap textures
5-shadowmask textures
6-screen
7-depth
8-reflection probe 1
9-reflection probe 2
10-area light LUT 1
11-area light LUT 2
12-decal texture atlas

*/

#define M_PI 3.14159265359
/* clang-format on */

#define SHADER_IS_SRGB true
#define SHADER_SPACE_FAR -1.0

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

#if defined(RENDER_SHADOWS) || defined(RENDER_SHADOWS_LINEAR)
#define IN_SHADOW_PASS true
#else
#define IN_SHADOW_PASS false
#endif

#define FLAGS_NON_UNIFORM_SCALE (1 << 4)
#define FLAGS_FADE_SHIFT 24

/* Varyings */

#if defined(RENDER_MOTION_VECTORS)
in highp vec4 clip_position;
in highp vec4 prev_clip_position;
#endif

#ifndef RENDER_MOTION_VECTORS
#if defined(COLOR_USED)
in vec4 color_interp;
#endif

#if defined(UV_USED)
in vec2 uv_interp;
#endif

#if defined(UV2_USED)
in vec2 uv2_interp;
#else
#ifdef USE_LIGHTMAP
in vec2 uv2_interp;
#endif
#endif

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
in vec3 tangent_interp;
in vec3 binormal_interp;
#endif

#ifdef NORMAL_USED
in vec3 normal_interp;
#endif

in highp vec3 vertex_interp;

#if defined(USE_ADDITIVE_LIGHTING) || defined(BASE_SHADOW_SUN)
in highp vec4 shadow_coord;

#if defined(LIGHT_USE_PSSM2) || defined(LIGHT_USE_PSSM4)
in highp vec4 shadow_coord2;
#endif

#ifdef LIGHT_USE_PSSM4
in highp vec4 shadow_coord3;
in highp vec4 shadow_coord4;
#endif //LIGHT_USE_PSSM4
#endif

#ifdef USE_RADIANCE_MAP

uniform samplerCube radiance_map; // texunit:-2

#endif // USE_RADIANCE_MAP

#ifndef DISABLE_REFLECTION_PROBE

#ifdef REFLECTION_PROBE_ARRAY

struct ReflectionProbeData {
	highp mat4 local_matrix;
	highp vec4 box_extents_intensity;
	highp vec4 box_offset_blend_distance;
	mediump vec4 ambient_color_mode;
	mediump vec4 box_project_pad;
};

layout(std140) uniform ReflectionProbeDataBlock { // ubo:18
	ReflectionProbeData reflection_probes[MAX_REFLECTION_ARRAY_PROBES];
};

// Packed a byte each, smallest first, then their number.
uniform highp uvec3 refprobe_slots;
uniform mediump sampler2DArray refprobe_atlas; // texunit:-8

#else
#ifdef VARIANTS_PER_VIEW
// How many of the two probes this object is in: the program holds the probe code for an object that is in none.
uniform uint refprobe_count;
#endif

uniform bool refprobe1_use_box_project;
uniform highp vec3 refprobe1_box_extents;
uniform vec3 refprobe1_box_offset;
uniform highp mat4 refprobe1_local_matrix;
uniform float refprobe1_intensity;
uniform float refprobe1_blend_distance;
uniform int refprobe1_ambient_mode;
uniform vec4 refprobe1_ambient_color;

uniform samplerCube refprobe1_texture; // texunit:-8

#ifdef SECOND_REFLECTION_PROBE

uniform bool refprobe2_use_box_project;
uniform highp vec3 refprobe2_box_extents;
uniform vec3 refprobe2_box_offset;
uniform highp mat4 refprobe2_local_matrix;
uniform float refprobe2_intensity;
uniform float refprobe2_blend_distance;
uniform int refprobe2_ambient_mode;
uniform vec4 refprobe2_ambient_color;

uniform samplerCube refprobe2_texture; // texunit:-9

#endif // SECOND_REFLECTION_PROBE

#endif // REFLECTION_PROBE_ARRAY

#endif // DISABLE_REFLECTION_PROBE

#if defined(USE_DECALS) || defined(USE_LIGHT_PROJECTOR)
// Also holds the light projector textures.
uniform sampler2D decal_atlas; // texunit:-12
#endif

#ifdef USE_DECALS
uniform uint decal_count;
uniform uint decals0;
uniform uint decals1;

struct DecalData {
	mat4 xform; //to decal transform
	vec3 inv_extents;
	float albedo_mix;
	vec4 albedo_rect;
	vec4 normal_rect;
	vec4 orm_rect;
	vec4 emission_rect;
	vec4 modulate;
	float emission_energy;
	uint mask;
	float upper_fade;
	float lower_fade;
	mat3x4 normal_xform;
	vec3 normal;
	float normal_fade;
};

layout(std140) uniform DecalDataBlock { // ubo:15
	DecalData data[MAX_DECALS];
}
decal_data_block;

#endif // USE_DECALS

uniform highp sampler2D global_shader_parameters_texture; //texunit:-1

#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

/* Material Uniforms */
#ifdef MATERIAL_UNIFORMS_USED

/* clang-format off */
layout(std140) uniform MaterialUniforms { // ubo:3

#MATERIAL_UNIFORMS

};
/* clang-format on */

#endif

struct SceneData {
	highp mat4 projection_matrix;
	highp mat4 inv_projection_matrix;
	highp mat4 inv_view_matrix;
	highp mat4 view_matrix;

	// Used for billboards to cast correct shadows.
	highp mat4 main_cam_inv_view_matrix;

	vec2 viewport_size;
	vec2 screen_pixel_size;

	mediump vec4 ambient_light_color_energy;

	mediump vec3 reflection_color;
	bool use_reflection_color;

	mediump float ambient_color_sky_mix;
	uint directional_shadow_count;
	float emissive_exposure_normalization;
	bool use_ambient_light;

	bool use_ambient_cubemap;
	bool use_reflection_cubemap;
	float fog_aerial_perspective;
	float time;

	mat3x4 radiance_inverse_xform;

	uint directional_light_count;
	float z_far;
	float z_near;
	float IBL_exposure_normalization;

	bool fog_enabled;
	uint fog_mode;
	float fog_density;
	float fog_height;

	float fog_height_density;
	float fog_depth_curve;
	float fog_sun_scatter;
	float fog_depth_begin;

	vec3 fog_light_color;
	float fog_depth_end;

	float shadow_bias;
	float luminance_multiplier;
	uint camera_visible_layers;
	bool pancake_shadows;

	// Micro shadows (Environment.micro_shadows_*): opacity, 0 when off.
	float micro_shadow_opacity;
	// Screen-space roughness limiter; the amount is 0 when it is off.
	float roughness_limiter_amount;
	float roughness_limiter_limit;
	// The mipmap holding the roughest reflections: of the sky's radiance in the low 16 bits, of the reflection probes'
	// in the high 16 bits.
	highp uint roughness_max_lods;

	// The sky's ambient light as spherical harmonics (effects/sky_irradiance.glsl), in the sky's space.
	vec4 sky_ambient_sh[9];

	// As in the vertex stage.
	vec4 volumetric_fog_frustum;
	vec4 volumetric_fog_grid;
	vec4 volumetric_fog_z;
	vec4 volumetric_fog_center;
};

layout(std140) uniform SceneDataBlock { // ubo:2
	SceneData data;
}
scene_data_block;

#define SKY_ROUGHNESS_MAX_LOD float(scene_data_block.data.roughness_max_lods & 0xFFFFu)
#define PROBE_ROUGHNESS_MAX_LOD float(scene_data_block.data.roughness_max_lods >> 16u)

#ifdef USE_MULTIVIEW
struct MultiviewData {
	highp mat4 projection_matrix_view[MAX_VIEWS];
	highp mat4 inv_projection_matrix_view[MAX_VIEWS];
	highp vec4 eye_offset[MAX_VIEWS];
	highp uint view_index;
	highp uint pad0;
	highp uint pad1;
	highp uint pad2;
};

layout(std140) uniform MultiviewDataBlock { // ubo:9
	MultiviewData data;
}
multiview_data_block;

#ifdef EMULATE_MULTIVIEW
#define ViewIndex (multiview_data_block.data.view_index)
#endif
#endif

#include "object_data_inc.glsl"

#define DIRECTIONAL_LIGHT_ENABLED uint(1 << 0)
#define DIRECTIONAL_LIGHT_BAKE_STATIC uint(1 << 1)
#define DIRECTIONAL_LIGHT_BAKE_DYNAMIC uint(1 << 2)

#ifndef MODE_RENDER_DEPTH
#ifdef USE_VERTEX_LIGHTING
in vec3 diffuse_light_interp;
in vec3 specular_light_interp;

#ifdef USE_ADDITIVE_LIGHTING
in vec3 additive_diffuse_light_interp;
in vec3 additive_specular_light_interp;
#endif // USE_ADDITIVE_LIGHTING
#endif // USE_VERTEX_LIGHTING

// Directional light data.
#if !defined(DISABLE_LIGHT_DIRECTIONAL) || (!defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT)) || defined(USE_SUN_SCATTER)

struct DirectionalLightData {
	mediump vec3 direction;
	mediump float energy;
	mediump vec3 color;
	mediump float size;
	lowp uint enabled_bake_mode;
	mediump float shadow_opacity;
	mediump float specular;
	highp uint mask;
};

layout(std140) uniform DirectionalLights { // ubo:8
	DirectionalLightData directional_lights[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
};

#ifdef SUN_SHADOW_USED
// Directional shadows can be in the base pass or in the additive passes
uniform highp sampler2DShadow directional_shadow_atlas; // texunit:-3
#endif // SUN_SHADOW_USED

#endif // !DISABLE_LIGHT_DIRECTIONAL || USE_SUN_SCATTER

// Omni, spot, and area light data.
#if !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT) || !defined(DISABLE_LIGHT_AREA) || defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT) || BASE_OMNI_SHADOW_COUNT > 0 || BASE_SPOT_SHADOW_COUNT > 0

struct LightData { // This structure needs to be as packed as possible.
	highp vec3 position;
	highp float inv_radius;

	mediump vec3 direction;
	highp float size;

	mediump vec3 color;
	mediump float attenuation;

	mediump float cone_attenuation;
	mediump float cone_angle;
	mediump float specular_amount;
	mediump float shadow_opacity;

	// Omni and spot lights: brightness swing, phase and change over the frame's height of a flicker seen by a rolling shutter.
	highp vec3 flicker;
	lowp uint bake_mode;

	// Area lights: the sides. Omni and spot lights: the projector's atlas rect (zero size: none), and then the light's
	// right axis in view space with its specular size in w.
	highp vec4 area_width;
	highp vec4 area_height;
};

#if !defined(DISABLE_LIGHT_OMNI) || defined(ADDITIVE_OMNI) || BASE_OMNI_SHADOW_COUNT > 0
layout(std140) uniform OmniLightData { // ubo:5
	LightData omni_lights[MAX_LIGHT_DATA_STRUCTS];
};
#endif // !defined(DISABLE_LIGHT_OMNI) || defined(ADDITIVE_OMNI)

#if !defined(DISABLE_LIGHT_SPOT) || defined(ADDITIVE_SPOT) || BASE_SPOT_SHADOW_COUNT > 0
layout(std140) uniform SpotLightData { // ubo:6
	LightData spot_lights[MAX_LIGHT_DATA_STRUCTS];
};
#endif // !defined(DISABLE_LIGHT_SPOT) || defined(ADDITIVE_SPOT)

#if !defined(DISABLE_LIGHT_AREA)
layout(std140) uniform AreaLightData { // ubo:7
	LightData area_lights[MAX_LIGHT_DATA_STRUCTS];
};
uniform highp sampler2D ltc_lut1; // texunit:-10
uniform highp sampler2D ltc_lut2; // texunit:-11

#endif // !defined(DISABLE_LIGHT_AREA)

#endif // !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT) || !defined(DISABLE_LIGHT_AREA) || defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT)

#ifdef USE_ADDITIVE_LIGHTING
#ifdef ADDITIVE_OMNI
uniform highp samplerCubeShadow omni_shadow_texture; // texunit:-3
uniform lowp uint omni_light_index;
#endif
#ifdef ADDITIVE_SPOT
uniform highp sampler2DShadow spot_shadow_texture; // texunit:-3
uniform lowp uint spot_light_index;
#endif
#endif // USE_ADDITIVE_LIGHTING

// Their units are set at draw time: the ones the material and the rest of the program leave free.
#if BASE_OMNI_SHADOW_COUNT > 0
// Which light and which shadow each of them is: (light index, shadow index).
uniform highp uvec2 base_omni_shadow_lights[BASE_OMNI_SHADOW_COUNT];
uniform highp samplerCubeShadow base_omni_shadow_0;
#if BASE_OMNI_SHADOW_COUNT > 1
uniform highp samplerCubeShadow base_omni_shadow_1;
#endif
#if BASE_OMNI_SHADOW_COUNT > 2
uniform highp samplerCubeShadow base_omni_shadow_2;
#endif
#if BASE_OMNI_SHADOW_COUNT > 3
uniform highp samplerCubeShadow base_omni_shadow_3;
#endif
#if BASE_OMNI_SHADOW_COUNT > 4
uniform highp samplerCubeShadow base_omni_shadow_4;
#endif
#if BASE_OMNI_SHADOW_COUNT > 5
uniform highp samplerCubeShadow base_omni_shadow_5;
#endif
#if BASE_OMNI_SHADOW_COUNT > 6
uniform highp samplerCubeShadow base_omni_shadow_6;
#endif
#if BASE_OMNI_SHADOW_COUNT > 7
uniform highp samplerCubeShadow base_omni_shadow_7;
#endif
#endif // BASE_OMNI_SHADOW_COUNT > 0
#if BASE_SPOT_SHADOW_COUNT > 0
// Which light and which shadow each of them is: (light index, shadow index).
uniform highp uvec2 base_spot_shadow_lights[BASE_SPOT_SHADOW_COUNT];
uniform highp sampler2DShadow base_spot_shadow_0;
#if BASE_SPOT_SHADOW_COUNT > 1
uniform highp sampler2DShadow base_spot_shadow_1;
#endif
#if BASE_SPOT_SHADOW_COUNT > 2
uniform highp sampler2DShadow base_spot_shadow_2;
#endif
#if BASE_SPOT_SHADOW_COUNT > 3
uniform highp sampler2DShadow base_spot_shadow_3;
#endif
#if BASE_SPOT_SHADOW_COUNT > 4
uniform highp sampler2DShadow base_spot_shadow_4;
#endif
#if BASE_SPOT_SHADOW_COUNT > 5
uniform highp sampler2DShadow base_spot_shadow_5;
#endif
#if BASE_SPOT_SHADOW_COUNT > 6
uniform highp sampler2DShadow base_spot_shadow_6;
#endif
#if BASE_SPOT_SHADOW_COUNT > 7
uniform highp sampler2DShadow base_spot_shadow_7;
#endif
#endif // BASE_SPOT_SHADOW_COUNT > 0

#if defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT) || BASE_OMNI_SHADOW_COUNT > 0 || BASE_SPOT_SHADOW_COUNT > 0
#define POSITIONAL_SHADOW_USED
#endif

#ifdef POSITIONAL_SHADOW_USED
struct PositionalShadowData {
	highp mat4 shadow_matrix;
	highp vec3 light_position;
	highp float shadow_normal_bias;
	vec3 pad;
	highp float shadow_filter_step;
};

layout(std140) uniform PositionalShadows { // ubo:10
	PositionalShadowData positional_shadows[MAX_LIGHT_DATA_STRUCTS];
};

#if defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT)
uniform lowp uint positional_shadow_index;
#endif
#endif // POSITIONAL_SHADOW_USED

#ifdef SUN_SHADOW_USED
struct DirectionalShadowData {
	highp vec3 direction;
	highp float shadow_filter_step;
	highp vec4 shadow_normal_bias;
	highp vec4 shadow_split_offsets;
	highp mat4 shadow_matrix1;
	highp mat4 shadow_matrix2;
	highp mat4 shadow_matrix3;
	highp mat4 shadow_matrix4;
	mediump float fade_from;
	mediump float fade_to;
	mediump vec2 pad;
};

layout(std140) uniform DirectionalShadows { // ubo:11
	DirectionalShadowData directional_shadows[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
};

uniform lowp uint directional_shadow_index;
#endif // SUN_SHADOW_USED

#if defined(SUN_SHADOW_USED) || defined(POSITIONAL_SHADOW_USED)
// The soft filters are hardware 2 x 2 comparisons on a regular grid turned by atan(1 / 3), so that across a straight shadow edge
// no two lookups fall on the same place: PCF_9 is the grid of 3 x 3, PCF_4 the four points of it beside the middle. The grid's
// spacing comes from the quality setting and the light's shadow_blur, and gives the same variance as the disk Forward+ samples.
// PCF_9 looks at the middle and the four corners first, and stops where they all agree.
#define SHADOW_AGREES(avg) ((avg) <= 0.000001 || (avg) >= 4.999999)

float shadow_pcf_1(highp sampler2DShadow shadow, float shadow_step, vec4 pos) {
	// Use textureProjLod with LOD set to 0.0 over textureProj, as textureProj not working correctly on ANGLE with Metal backend.
	// https://github.com/godotengine/godot/issues/93537
	return textureProjLod(shadow, pos, 0.0);
}

#define SHADOW_TAP(x, y) textureProjLod(shadow, vec4(pos.xy + vec2(x, y) * shadow_step, pos.zw), 0.0)
float shadow_pcf_4(highp sampler2DShadow shadow, float shadow_step, vec4 pos) {
	pos /= pos.w;
	float avg = SHADOW_TAP(3.0, 1.0);
	avg += SHADOW_TAP(-1.0, 3.0);
	avg += SHADOW_TAP(-3.0, -1.0);
	avg += SHADOW_TAP(1.0, -3.0);
	return avg * (1.0 / 4.0);
}

float shadow_pcf_9(highp sampler2DShadow shadow, float shadow_step, vec4 pos) {
	pos /= pos.w;
	float avg = SHADOW_TAP(0.0, 0.0);
	avg += SHADOW_TAP(-2.0, -4.0);
	avg += SHADOW_TAP(-4.0, 2.0);
	avg += SHADOW_TAP(4.0, -2.0);
	avg += SHADOW_TAP(2.0, 4.0);
	if (SHADOW_AGREES(avg)) {
		return avg * (1.0 / 5.0);
	}
	avg += SHADOW_TAP(3.0, 1.0);
	avg += SHADOW_TAP(-1.0, 3.0);
	avg += SHADOW_TAP(-3.0, -1.0);
	avg += SHADOW_TAP(1.0, -3.0);
	return avg * (1.0 / 9.0);
}
#undef SHADOW_TAP

// The sun and the positional lights have their own quality settings, and may be in one program.
#if defined(SHADOW_MODE_PCF_9)
#define sample_shadow shadow_pcf_9
#elif defined(SHADOW_MODE_PCF_4)
#define sample_shadow shadow_pcf_4
#else
#define sample_shadow shadow_pcf_1
#endif
#if defined(SUN_SHADOW_PCF_9)
#define sample_sun_shadow shadow_pcf_9
#elif defined(SUN_SHADOW_PCF_4)
#define sample_sun_shadow shadow_pcf_4
#else
#define sample_sun_shadow shadow_pcf_1
#endif

// The same filters on a cube map: the grid lies on the face the ray goes through, where one texel is shadow_step's unit.
float sample_omni_shadow(highp samplerCubeShadow shadow_map, highp vec3 ray, highp float depth, float shadow_step) {
#if !defined(SHADOW_MODE_PCF_4) && !defined(SHADOW_MODE_PCF_9)
	return texture(shadow_map, vec4(ray, depth));
#else
	highp vec3 size = abs(ray);
	highp float major = max(size.x, max(size.y, size.z));
	highp vec3 u = (size.x >= major ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)) * (shadow_step * major);
	highp vec3 v = (size.z >= major ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0)) * (shadow_step * major);
#define SHADOW_TAP(x, y) texture(shadow_map, vec4(ray + u * (x) + v * (y), depth))
#ifdef SHADOW_MODE_PCF_9
	float avg = SHADOW_TAP(0.0, 0.0);
	avg += SHADOW_TAP(-2.0, -4.0);
	avg += SHADOW_TAP(-4.0, 2.0);
	avg += SHADOW_TAP(4.0, -2.0);
	avg += SHADOW_TAP(2.0, 4.0);
	if (SHADOW_AGREES(avg)) {
		return avg * (1.0 / 5.0);
	}
	avg += SHADOW_TAP(3.0, 1.0);
	avg += SHADOW_TAP(-1.0, 3.0);
	avg += SHADOW_TAP(-3.0, -1.0);
	avg += SHADOW_TAP(1.0, -3.0);
	return avg * (1.0 / 9.0);
#else
	float avg = SHADOW_TAP(3.0, 1.0);
	avg += SHADOW_TAP(-1.0, 3.0);
	avg += SHADOW_TAP(-3.0, -1.0);
	avg += SHADOW_TAP(1.0, -3.0);
	return avg * (1.0 / 4.0);
#endif
#undef SHADOW_TAP
#endif
}

#if BASE_OMNI_SHADOW_COUNT > 0
float sample_base_omni_shadow(uint slot, highp vec3 ray, highp float depth, float shadow_step) {
#if BASE_OMNI_SHADOW_COUNT > 1
	if (slot == 1u) {
		return sample_omni_shadow(base_omni_shadow_1, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 2
	if (slot == 2u) {
		return sample_omni_shadow(base_omni_shadow_2, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 3
	if (slot == 3u) {
		return sample_omni_shadow(base_omni_shadow_3, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 4
	if (slot == 4u) {
		return sample_omni_shadow(base_omni_shadow_4, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 5
	if (slot == 5u) {
		return sample_omni_shadow(base_omni_shadow_5, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 6
	if (slot == 6u) {
		return sample_omni_shadow(base_omni_shadow_6, ray, depth, shadow_step);
	}
#endif
#if BASE_OMNI_SHADOW_COUNT > 7
	if (slot == 7u) {
		return sample_omni_shadow(base_omni_shadow_7, ray, depth, shadow_step);
	}
#endif
	return sample_omni_shadow(base_omni_shadow_0, ray, depth, shadow_step);
}
#endif // BASE_OMNI_SHADOW_COUNT > 0

#if BASE_SPOT_SHADOW_COUNT > 0
float sample_base_spot_shadow(uint slot, float shadow_step, vec4 pos) {
#if BASE_SPOT_SHADOW_COUNT > 1
	if (slot == 1u) {
		return sample_shadow(base_spot_shadow_1, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 2
	if (slot == 2u) {
		return sample_shadow(base_spot_shadow_2, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 3
	if (slot == 3u) {
		return sample_shadow(base_spot_shadow_3, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 4
	if (slot == 4u) {
		return sample_shadow(base_spot_shadow_4, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 5
	if (slot == 5u) {
		return sample_shadow(base_spot_shadow_5, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 6
	if (slot == 6u) {
		return sample_shadow(base_spot_shadow_6, shadow_step, pos);
	}
#endif
#if BASE_SPOT_SHADOW_COUNT > 7
	if (slot == 7u) {
		return sample_shadow(base_spot_shadow_7, shadow_step, pos);
	}
#endif
	return sample_shadow(base_spot_shadow_0, shadow_step, pos);
}
#endif // BASE_SPOT_SHADOW_COUNT > 0

#if (defined(USE_ADDITIVE_LIGHTING) && (defined(ADDITIVE_OMNI) || defined(ADDITIVE_SPOT))) || BASE_SHADOW_COUNT > 0
// The point a positional light's shadow map is looked up at: moved along the surface's normal, further the more the light
// grazes it. Per pixel, as Forward+ does it: interpolated from the vertices, a large face takes the offset of its far corners.
highp vec3 positional_shadow_position(uint shadow_index) {
	highp vec3 n = normalize(normal_interp);
#if defined(DO_SIDE_CHECK)
	if (!gl_FrontFacing) {
		n = -n;
	}
#endif // DO_SIDE_CHECK
	highp vec3 to_light = positional_shadows[shadow_index].light_position - vertex_interp;
	highp float light_length = length(to_light);
	float n_dot_l = abs(dot(n, to_light / light_length));
	return vertex_interp + n * ((1.0 - n_dot_l) * positional_shadows[shadow_index].shadow_normal_bias * light_length);
}
#endif // Positional shadows.
#endif // SUN_SHADOW_USED || POSITIONAL_SHADOW_USED

#endif // !MODE_RENDER_DEPTH

#ifndef DISABLE_LIGHTMAP
#ifdef USE_LIGHTMAP
uniform mediump sampler2DArray lightmap_textures; //texunit:-4
uniform lowp sampler2DArray shadowmask_textures; //texunit:-5
uniform lowp uint lightmap_slice;
uniform highp vec4 lightmap_uv_scale;
uniform float lightmap_exposure_normalization;
uniform uint lightmap_shadowmask_mode;

#ifdef USE_LIGHTMAP_SPECULAR
uniform float lightmap_specular_intensity;
#endif

#define SHADOWMASK_MODE_NONE uint(0)
#define SHADOWMASK_MODE_REPLACE uint(1)
#define SHADOWMASK_MODE_OVERLAY uint(2)
#define SHADOWMASK_MODE_ONLY uint(3)

#ifdef LIGHTMAP_BICUBIC_FILTER
uniform highp vec2 lightmap_texture_size;
#endif

#ifdef USE_SH_LIGHTMAP
uniform mediump mat3 lightmap_normal_xform;
#endif // USE_SH_LIGHTMAP
#endif // USE_LIGHTMAP

#ifdef USE_LIGHTMAP_CAPTURE
uniform mediump vec4[9] lightmap_captures;
#endif // USE_LIGHTMAP_CAPTURE
#endif // !DISABLE_LIGHTMAP

#ifdef USE_MULTIVIEW
uniform highp sampler2DArray depth_buffer; // texunit:-7
uniform highp sampler2DArray color_buffer; // texunit:-6
vec3 multiview_uv(vec2 uv) {
	return vec3(uv, ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
#else
uniform highp sampler2D depth_buffer; // texunit:-7
uniform highp sampler2D color_buffer; // texunit:-6
vec2 multiview_uv(vec2 uv) {
	return uv;
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif

#ifdef USE_SSAO
// Only set in the opaque pass, which reads no screen or depth texture, so it shares the depth texture's unit.
uniform mediump sampler2D ssao_buffer; // texunit:-7
// Environment.ssao_light_affect and ssao_ao_channel_affect.
uniform mediump float ssao_light_affect;
uniform mediump float ssao_ao_channel_affect;
#endif

uniform mediump float opaque_prepass_threshold;
#endif // !RENDER_MOTION_VECTORS

#if defined(RENDER_MATERIAL)
layout(location = 0) out vec4 albedo_output_buffer;
layout(location = 1) out vec4 normal_output_buffer;
layout(location = 2) out vec4 orm_output_buffer;
layout(location = 3) out vec4 emission_output_buffer;

#else // !RENDER_MATERIAL

#ifndef RENDER_MOTION_VECTORS
// Normal color rendering.
#ifdef USE_VOLUMETRIC_FOG
uniform highp sampler2D volumetric_fog_atlas; // texunit:-13

// The volumetric fog between the camera and a point in view space: its light (rgb), and the share of the light from
// behind that still arrives (a). Two filtered reads of the atlas, one for each of the nearest depth slices.
vec4 volumetric_fog_process(vec3 p_vertex) {
	float depth = -p_vertex.z * scene_data_block.data.volumetric_fog_z.x;
	if (depth < 0.0) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	}
	vec3 grid = scene_data_block.data.volumetric_fog_grid.xyz;
	int cols = int(scene_data_block.data.volumetric_fog_grid.w);
	vec2 extent = mix(scene_data_block.data.volumetric_fog_frustum.xy, scene_data_block.data.volumetric_fog_frustum.zw, vec2(depth));
	vec2 center = mix(scene_data_block.data.volumetric_fog_center.xy, scene_data_block.data.volumetric_fog_center.zw, vec2(depth));
	vec2 cell = clamp(((p_vertex.xy - center) / extent * 0.5 + 0.5) * grid.xy, vec2(0.5), grid.xy - 0.5);
	float z = clamp(pow(depth, scene_data_block.data.volumetric_fog_z.y) * grid.z - 0.5, 0.0, grid.z - 1.0);
	int z0 = int(z);
	int z1 = min(z0 + 1, int(grid.z) - 1);
	vec2 texel_size = 1.0 / vec2(textureSize(volumetric_fog_atlas, 0));
	vec4 near_slice = textureLod(volumetric_fog_atlas, (cell + vec2(z0 % cols, z0 / cols) * grid.xy) * texel_size, 0.0);
	vec4 far_slice = textureLod(volumetric_fog_atlas, (cell + vec2(z1 % cols, z1 / cols) * grid.xy) * texel_size, 0.0);
	return mix(near_slice, far_slice, z - float(z0));
}
#endif // USE_VOLUMETRIC_FOG

layout(location = 0) out vec4 frag_color;
#else
layout(location = 0) out vec4 motion_vectors;
#endif // !RENDER_MOTION_VECTORS

#endif // !RENDER_MATERIAL

/* clang-format off */

// The fragment stage has TonemapData.
#define SCREEN_TEXTURE_UNEXPOSE
#include "screen_texture_inc.glsl"
#include "linear_texture_inc.glsl"

#GLOBALS

/* clang-format on */

#ifndef RENDER_MOTION_VECTORS
vec3 F0(float metallic, float specular, vec3 albedo) {
	float dielectric = 0.16 * specular * specular;
	// use albedo * metallic as colored specular reflectance at 0 angle for metallic materials;
	// see https://google.github.io/filament/Filament.md.html
	return mix(vec3(dielectric), albedo, vec3(metallic));
}
#ifndef MODE_RENDER_DEPTH

// Environment BRDF approximation (Lazarov 2013), as Forward Mobile: what f0 (x) and f90 (y) are reflected by. An
// analytic fit of the DFG table Forward+ reads, which needs no texture unit and no read.
// see https://www.unrealengine.com/en-US/blog/physically-based-shading-on-mobile
vec2 env_brdf_approx(float roughness, float ndotv) {
	const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
	const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
	vec4 r = clamp(roughness, 0.0, 1.0) * c0 + c1;
	float a004 = min(r.x * r.x, exp2(-9.28 * ndotv)) * r.x + r.y;
	return vec2(-1.04, 1.04) * a004 + r.zw;
}

// Multiple scattering compensation, as Forward+. p_ess is what a white surface reflects with one bounce alone.
// https://google.github.io/filament/Filament.html#listing_energycompensationimpl
vec3 get_energy_compensation(vec3 f0, float p_ess) {
	return 1.0 + f0 * (1.0 / p_ess - 1.0);
}

// p_ess of a light's GGX highlight. The sum of env_brdf_approx() does for reflections, whose own brightness it cancels,
// but is up to 0.14 from the integral, so this is a closer fit of Forward+'s table (within 9% for N.V of 0.3 and more).
float env_brdf_white(float roughness, float ndotv) {
	float r = clamp(roughness, 0.0, 1.0);
	return 1.0 + r * (-1.1454 + ndotv * (1.718 - 0.4043 * ndotv)) + r * r * (0.8478 + ndotv * (-2.5133 + 0.7876 * ndotv));
}

#ifdef DIFFUSE_OREN_NAYAR
// EON, the energy preserving Oren-Nayar model: J. Portsmouth, P. Kutz and S. Hill, "EON: A Practical Energy-Preserving
// Rough Diffuse BRDF", Journal of Computer Graphics Techniques 14(1), 2025 (http://jcgt.org/published/0014/01/06/).
// Written from the paper's equations; r is the material's roughness.

// Directional albedo of the single scattering lobe at albedo 1 (equation 12), with G_F from the fit of equation 14.
// 0.2877934 is 1/2 - 2/(3 pi) of A_F = 1 / (1 + (1/2 - 2/(3 pi)) r) (equation 11).
float eon_single_albedo(float mu, float r) {
	float m = float(1.0) - mu;
	float g_over_pi = m * (float(0.0571085289) + m * (float(0.491881867) + m * (float(-0.332181442) + m * float(0.0714429953))));
	return (float(1.0) + r * g_over_pi) / (float(1.0) + float(0.2877934) * r);
}

// Its average over the view angle (equation 15): 0.0724882 is 2/3 - 28/(15 pi).
float eon_average_albedo(float r) {
	return (float(1.0) + float(0.0724882) * r) / (float(1.0) + float(0.2877934) * r);
}

// Albedo of the multiple scattering lobe (equations 18 and 19), divided by the surface's albedo, which the shader
// multiplies the diffuse light by at the end.
vec3 eon_multiple_albedo(vec3 albedo, float average) {
	vec3 rho = clamp(albedo, vec3(0.0), vec3(1.0));
	return rho * average / (vec3(1.0) - rho * (float(1.0) - average));
}

// What a uniform sky is reflected by, divided by the albedo: the two lobes' directional albedos (equations 12 and 20).
// For a white surface it is 1 at every angle.
vec3 eon_ambient_albedo(vec3 albedo, float ndotv, float r) {
	float single_albedo = eon_single_albedo(ndotv, r);
	return vec3(single_albedo) + eon_multiple_albedo(albedo, eon_average_albedo(r)) * (float(1.0) - single_albedo);
}

// BRDF (equations 10, 11 and 19) times N.L, divided by the albedo.
vec3 eon_brdf_NL(vec3 albedo, float r, float ndotl, float ndotv, float ldotv) {
	float s = ldotv - ndotl * ndotv;
	float s_over_t = s > float(0.0) ? s / max(ndotl, ndotv) : s;
	float single_lobe = (float(1.0) + r * s_over_t) / (float(1.0) + float(0.2877934) * r);
	float average = eon_average_albedo(r);
	float missed = max(float(0.0), float(1.0) - eon_single_albedo(ndotl, r)) * max(float(0.0), float(1.0) - eon_single_albedo(ndotv, r));
	vec3 multiple_lobe = eon_multiple_albedo(albedo, average) * (missed / max(float(1.0) - average, float(1e-4)));
	return (vec3(single_lobe) + multiple_lobe) * (ndotl * float(1.0 / M_PI));
}
#endif // DIFFUSE_OREN_NAYAR

#ifdef LIGHT_CLEARCOAT_LAYER_USED
// Clear coat as a layer over the base (task 1104): tint, thickness, and Fresnel on the way in and on the way out. After
// the coat of OpenPBR (Academy Software Foundation, "OpenPBR Surface" specification 1.1) and of Autodesk Standard
// Surface: Beer-Lambert along both refracted paths, the tint being what a round trip at normal incidence keeps at a
// thickness of 1. Total internal reflection under the coat is left out.
vec3 cc_layer_absorption = vec3(1.0); // tint ^ thickness.

// One over the cosine of the ray inside the coat (Snell's law, IOR 1.5).
float cc_layer_path(float mu) {
	return inversesqrt(float(1.0) - (float(1.0) - mu * mu) / float(2.25));
}

// What passes the coat's surface once (Schlick's Fresnel, F0 0.04).
float cc_layer_entry(float mu, float amount) {
	return float(1.0) - (0.04 + 0.96 * pow(clamp(1.0 - mu, 0.0, 1.0), 5.0)) * amount;
}

// What the coat's colour leaves of light that crossed it along paths of this total length, in coat thicknesses times 2.
vec3 cc_layer_tint(float paths, float amount) {
	return mix(vec3(1.0), pow(cc_layer_absorption, vec3(float(0.5) * paths)), amount);
}

// The mean of cc_layer_path() and of cc_layer_entry() for light from all around: 1.146, and 1 - 0.086 * amount (the
// hemisphere's cosine weighted averages).
#define CC_LAYER_DIFFUSE_PATH float(1.146)
#define CC_LAYER_DIFFUSE_ENTRY(m_amount) (float(1.0) - float(0.086) * (m_amount))
#endif // LIGHT_CLEARCOAT_LAYER_USED

#ifdef LIGHT_IRIDESCENCE_USED
// Thin film iridescence: the Fresnel term of glTF's KHR_materials_iridescence specification, which approximates L. Belcour and
// P. Barla, "A Practical Extension to Microfacet Theory for the Modeling of Varying Iridescence", 2017. The interference is
// integrated over the spectrum analytically and the result is in linear Rec. 709. Thickness is in nanometres.
vec3 iridescence_sensitivity(float opd, vec3 shift) {
	float phase = 2.0 * M_PI * opd * 1.0e-9;
	const vec3 val = vec3(5.4856e-13, 4.4201e-13, 5.2481e-13);
	const vec3 pos = vec3(1.6810e+06, 1.7953e+06, 2.2084e+06);
	const vec3 var = vec3(4.3278e+09, 9.3046e+09, 6.6121e+09);
	vec3 xyz = val * sqrt(2.0 * M_PI * var) * cos(pos * phase + shift) * exp(-phase * phase * var);
	xyz.x += 9.7470e-14 * sqrt(2.0 * M_PI * 4.5282e+09) * cos(2.2399e+06 * phase + shift.x) * exp(-4.5282e+09 * phase * phase);
	xyz /= 1.0685e-7;
	const mat3 xyz_to_rec709 = mat3(
			3.2404542, -0.9692660, 0.0556434,
			-1.5371385, 1.8760108, -0.2040259,
			-0.4985314, 0.0415560, 1.0572252);
	return xyz_to_rec709 * xyz;
}

// A film of the given index in air over a base that reflects base_f0 head on, seen at cos_theta.
vec3 iridescence_thin_film(float film_ior, float thickness, vec3 base_f0, float cos_theta) {
	float cos2_sq = 1.0 - (1.0 - cos_theta * cos_theta) / (film_ior * film_ior);
	if (cos2_sq < 0.0) {
		return vec3(1.0); // Total internal reflection.
	}
	float cos2 = sqrt(cos2_sq);

	float r0 = (film_ior - 1.0) / (film_ior + 1.0);
	float r12 = mix(r0 * r0, 1.0, pow(1.0 - cos_theta, 5.0));
	float t121 = 1.0 - r12;

	vec3 sqrt_f0 = sqrt(clamp(base_f0, vec3(0.0), vec3(0.999)) + 0.0001);
	vec3 base_ior = (1.0 + sqrt_f0) / (1.0 - sqrt_f0);
	vec3 r1 = (base_ior - film_ior) / (base_ior + film_ior);
	vec3 r23 = mix(r1 * r1, vec3(1.0), pow(1.0 - cos2, 5.0));

	// Base phases: pi where the ray meets a lower index, 0 elsewhere. Air is never denser than the film.
	vec3 phi = vec3(M_PI) + mix(vec3(0.0), vec3(M_PI), lessThan(base_ior, vec3(film_ior)));
	float opd = 2.0 * film_ior * thickness * cos2;

	vec3 r123_sq = clamp(r12 * r23, 1e-5, 0.9999);
	vec3 r123 = sqrt(r123_sq);
	vec3 rs = t121 * t121 * r23 / (1.0 - r123_sq);

	vec3 result = r12 + rs; // The term without interference.
	vec3 cm = rs - t121;
	for (int m = 1; m <= 2; m++) {
		cm *= r123;
		result += cm * 2.0 * iridescence_sensitivity(float(m) * opd, float(m) * phi);
	}
	return clamp(result, vec3(0.0), vec3(1.0));
}

// Set by iridescence_setup() before any light is computed; see scene_forward_lights_inc.glsl.
vec3 iridescence_fresnel = vec3(0.0);
float iridescence_amount = 0.0;

void iridescence_setup(float amount, float film_ior, float thickness, vec3 f0, float NdotV) {
	iridescence_amount = thickness > 0.0 ? clamp(amount, 0.0, 1.0) : 0.0;
	iridescence_fresnel = iridescence_thin_film(max(film_ior, 1.0), thickness, f0, clamp(NdotV, 1e-4, 1.0));
}

float iridescence_base_scale() {
	return 1.0 - iridescence_amount * max(iridescence_fresnel.r, max(iridescence_fresnel.g, iridescence_fresnel.b));
}
#endif // LIGHT_IRIDESCENCE_USED

#ifdef LIGHT_SHEEN_USED
// The sheen lobe of glTF's KHR_materials_sheen specification: the "Charlie" distribution of A. Conty Estevez and C. Kulla,
// "Production Friendly Microfacet Sheen BRDF", 2017, with the visibility term of D. Neubelt and M. Pettineo, "Crafting a
// Next-Gen Material Pipeline for The Order: 1886", 2013 (the specification's cheaper option). Already multiplied by N.L.
float sheen_brdf_NL(float alpha, float NdotH, float NdotL, float NdotV) {
	float inv_alpha = 1.0 / alpha;
	float sin2h = max(1.0 - NdotH * NdotH, 1e-6);
	float D = (2.0 + inv_alpha) * pow(sin2h, 0.5 * inv_alpha) / (2.0 * M_PI);
	return D * NdotL / (4.0 * max(NdotL + NdotV - NdotL * NdotV, 1e-4));
}

// Directional albedo of that lobe at colour 1 (what it reflects of light from all around towards a view at cosine mu),
// r being SHEEN_ROUGHNESS. A fit to the numerical integral; webgpu_tests/furnace/sheen_albedo_fit.py checks it.
float sheen_directional_albedo(float mu, float r) {
	float x = 1.0 / r;
	float a = -1.78380783 + r * (-1.09741658 + r * (1.38023980 + r * -0.68191584)) + x * 0.04463719;
	float b = 3.77433203 + r * (-2.79205384 + r * 1.54103569) + x * (-0.46531075 + x * -0.02144501);
	float c = -0.86357606 + r * (0.80775946 + r * -0.67934890) + x * (-1.42364231 + x * -0.02311779);
	float d = -0.01040746 + r * (-0.31207890 + r * 0.15664922);
	float e = 0.16450760 + x * 0.33878529;
	// The last term is the margin that keeps the fit from reading below the integral.
	return exp(a + mu * (b + mu * (c + mu * e))) / (mu + abs(d) + 0.02) + 0.01;
}

// Set by main() before any light is computed; see scene_forward_lights_inc.glsl.
vec3 sheen_reflectance = vec3(0.0); // SHEEN * SHEEN_COLOR.
float sheen_alpha = 0.25;
float sheen_view_albedo = 0.0; // The lobe's directional albedo for this view, at most 1.
float sheen_norm = 1.0; // Brings the lobe back to 1 where it would reflect more than it receives.
vec3 sheen_light = vec3(0.0);
vec3 sheen_irradiance = vec3(0.0);
// The clear coat's own highlights, which lie over the sheen and so are not dimmed by it.
vec3 sheen_coat_light = vec3(0.0);
#ifdef LIGHT_CLEARCOAT_LAYER_USED
float sheen_coat_attenuation = 1.0;
vec3 sheen_coat_ambient = vec3(0.0);
#endif

// Layers the sheen over the finished base: the base keeps what the sheen does not reflect.
void sheen_layer(float ao, inout vec3 diffuse_light, inout vec3 ambient_light, inout vec3 specular_light) {
	float base = 1.0 - max(sheen_reflectance.r, max(sheen_reflectance.g, sheen_reflectance.b)) * sheen_view_albedo;
	diffuse_light *= base;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	// The coat lies over the sheen too, and its own reflection is not dimmed by it.
	ambient_light = ambient_light * base + sheen_irradiance * sheen_reflectance * sheen_view_albedo * sheen_coat_attenuation;
	specular_light = (specular_light - sheen_coat_light * ao - sheen_coat_ambient) * base + (sheen_light + sheen_coat_light) * ao + sheen_coat_ambient;
#else
	ambient_light = ambient_light * base + sheen_irradiance * sheen_reflectance * sheen_view_albedo;
	specular_light = (specular_light - sheen_coat_light * ao) * base + (sheen_light + sheen_coat_light) * ao;
#endif
}
#endif // LIGHT_SHEEN_USED

// The compensation of the lights' highlights, set by main(): 1 where Forward+ has none (toon diffuse, ambient light
// disabled, a lightmap's specular).
vec3 energy_compensation = vec3(1.0);

#if !defined(USE_VERTEX_LIGHTING) || defined(USE_SH_LIGHTMAP)
#if !defined(DISABLE_LIGHT_DIRECTIONAL) || !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT) || !defined(DISABLE_LIGHT_AREA) || defined(USE_ADDITIVE_LIGHTING) || defined(USE_SH_LIGHTMAP) || defined(BASE_SHADOW_SUN) || BASE_OMNI_SHADOW_COUNT > 0 || BASE_SPOT_SHADOW_COUNT > 0

#ifdef USE_LIGHT_EXTRAS
// Added to the GGX alpha by light_compute(): an omni or spot light with a specular size (meters) widens its highlight to
// about that angular size (alpha + size / 2d, as Forward+). Zero between lights.
float light_specular_alpha_widen = 0.0;

// The brightness of a light flickering on AC mains in the row of a rolling shutter at p_screen_uv: p_flicker holds the
// swing averaged over the exposure, the phase of the middle row and the change of phase over the frame's height.
float light_flicker_row(highp vec3 p_flicker, highp vec2 p_screen_uv) {
	return max(0.0, 1.0 + p_flicker.x * cos(p_flicker.y + p_flicker.z * (p_screen_uv.y - 0.5)));
}
#endif // USE_LIGHT_EXTRAS

#ifdef USE_LIGHT_PROJECTOR
// The view space position's screen derivatives, taken outside the light loops, where derivatives are defined.
highp vec3 light_projector_ddx;
highp vec3 light_projector_ddy;

// Where a direction from the light (in its own axes, -Z ahead as p_axes.z) lands in a spot light's projector.
highp vec2 light_projector_spot_uv(highp vec3 p_axes, float p_cone_cos) {
	float tan_angle = sqrt(max(1.0 - p_cone_cos * p_cone_cos, 0.0)) / max(p_cone_cos, 1e-4);
	return p_axes.xy / (max(p_axes.z, 1e-4) * tan_angle) * 0.5 + 0.5;
}

// The same for an omni light's dual paraboloid, without the offset between its halves.
highp vec2 light_projector_omni_uv(highp vec3 p_axes) {
	highp vec3 local = normalize(p_axes);
	return local.xy / (1.0 + abs(local.z)) * 0.5 + 0.5;
}
#endif // USE_LIGHT_PROJECTOR

float D_GGX(float cos_theta_m, float alpha) {
	float a = cos_theta_m * alpha;
	float k = alpha / (1.0 - cos_theta_m * cos_theta_m + a * a);
	return k * k * (1.0 / M_PI);
}

// From Earl Hammon, Jr. "PBR Diffuse Lighting for GGX+Smith Microsurfaces" https://www.gdcvault.com/play/1024478/PBR-Diffuse-Lighting-for-GGX
float V_GGX(float NdotL, float NdotV, float alpha) {
	return 0.5 / mix(2.0 * NdotL * NdotV, NdotL + NdotV, alpha);
}

float D_GGX_anisotropic(float cos_theta_m, float alpha_x, float alpha_y, float cos_phi, float sin_phi) {
	float alpha2 = alpha_x * alpha_y;
	highp vec3 v = vec3(alpha_y * cos_phi, alpha_x * sin_phi, alpha2 * cos_theta_m);
	highp float v2 = dot(v, v);
	float w2 = alpha2 / v2;
	float D = alpha2 * w2 * w2 * (1.0 / M_PI);
	return D;
}

float V_GGX_anisotropic(float alpha_x, float alpha_y, float TdotV, float TdotL, float BdotV, float BdotL, float NdotV, float NdotL) {
	float Lambda_V = NdotL * length(vec3(alpha_x * TdotV, alpha_y * BdotV, NdotV));
	float Lambda_L = NdotV * length(vec3(alpha_x * TdotL, alpha_y * BdotL, NdotL));
	return 0.5 / (Lambda_V + Lambda_L);
}

float SchlickFresnel(float u) {
	float m = 1.0 - u;
	float m2 = m * m;
	return m2 * m2 * m; // pow(m,5)
}

float V_Kelemen(float LdotH) {
	// Kelemen 2001, "A Microfacet Based Coupled Specular-Matte BRDF Model with Importance Sampling"
	return 0.25 / (LdotH * LdotH + 1e-4);
}

void light_compute(vec3 N, vec3 L, vec3 V, float A, vec3 light_color, bool is_directional, float attenuation, vec3 f0, float roughness, float metallic, float specular_amount, vec3 albedo, inout float alpha, vec2 screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
		vec3 backlight,
#endif
#ifdef LIGHT_RIM_USED
		float rim, float rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		float clearcoat, float clearcoat_roughness, vec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		vec3 B, vec3 T, float anisotropy,
#endif
		inout vec3 diffuse_light, inout vec3 specular_light) {

#if defined(LIGHT_CODE_USED)
	// light is written by the light shader

	highp mat4 model_matrix = world_transform;
	mat4 projection_matrix = scene_data_block.data.projection_matrix;
	mat4 inv_projection_matrix = scene_data_block.data.inv_projection_matrix;

	vec3 normal = N;
	vec3 light = L;
	vec3 view = V;
	float specular_alpha_widening = 0.0;
#ifdef USE_LIGHT_EXTRAS
	specular_alpha_widening = is_directional ? 0.0 : light_specular_alpha_widen;
#endif
	bool is_area = false;
	vec3 area_diffuse = vec3(1.0);
	vec3 area_specular = vec3(1.0);
	vec3 area_diffuse_tex_color = vec3(1.0);
	vec3 area_specular_tex_color = vec3(1.0);
	vec3 area_vector = vec3(0.0);
	vec3 area_color = vec3(1.0);

	/* clang-format off */

#CODE : LIGHT

	/* clang-format on */

#else
	float NdotL = min(A + dot(N, L), 1.0);
	float cNdotL = max(NdotL, 0.0); // clamped NdotL
	float NdotV = dot(N, V);
	float cNdotV = max(NdotV, 1e-4);

#ifdef LIGHT_CLEARCOAT_LAYER_USED
	vec3 cc_attenuation = vec3(1.0); // What the base gets and gives through the coat.
#else
	float cc_attenuation = 1.0;
#endif

#if defined(DIFFUSE_BURLEY) || defined(SPECULAR_SCHLICK_GGX) || defined(LIGHT_CLEARCOAT_USED) || defined(LIGHT_SHEEN_USED)
	vec3 H = normalize(V + L);
#endif

#if defined(SPECULAR_SCHLICK_GGX)
	float cNdotH = clamp(A + dot(N, H), 0.0, 1.0);
#endif

#if defined(DIFFUSE_BURLEY) || defined(SPECULAR_SCHLICK_GGX) || defined(LIGHT_CLEARCOAT_USED)
	float cLdotH = clamp(A + dot(L, H), 0.0, 1.0);
#endif

#if defined(LIGHT_CLEARCOAT_USED)
	// Clearcoat ignores normal_map, use vertex normal instead
	float ccNdotL = clamp(A + dot(vertex_normal, L), 0.0, 1.0);
	float ccNdotH = clamp(A + dot(vertex_normal, H), 0.0, 1.0);
	float cLdotH5 = SchlickFresnel(cLdotH);

	float Dr = D_GGX(ccNdotH, mix(0.001, 0.1, clearcoat_roughness));
	float Gr = V_Kelemen(cLdotH);
	float Fr = mix(0.04, 1.0, cLdotH5) * clearcoat;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	{
		// The base's light goes in through the coat and comes out again. abs(): a backlight comes in from behind.
		float cc_in = clamp(abs(dot(vertex_normal, L)), 1e-4, 1.0);
		float cc_out = clamp(dot(vertex_normal, V), 1e-4, 1.0);
		cc_attenuation = cc_layer_entry(cc_in, clearcoat) * cc_layer_entry(cc_out, clearcoat) *
				cc_layer_tint(cc_layer_path(cc_in) + cc_layer_path(cc_out), clearcoat);
	}
#else
	cc_attenuation = 1.0 - Fr;
#endif
	float clearcoat_specular_brdf_NL = Dr * Gr * Fr * ccNdotL;

	specular_light += clearcoat_specular_brdf_NL * light_color * attenuation * specular_amount;
#ifdef LIGHT_SHEEN_USED
	sheen_coat_light += clearcoat_specular_brdf_NL * light_color * attenuation * specular_amount;
#endif
#endif // LIGHT_CLEARCOAT_USED

#ifdef LIGHT_SHEEN_USED
	{
		float sheen_NdotH = clamp(A + dot(N, H), 0.0, 1.0);
		float sheen_brdf = sheen_brdf_NL(sheen_alpha, sheen_NdotH, cNdotL, cNdotV) * sheen_norm;
		sheen_light += sheen_reflectance * sheen_brdf * light_color * attenuation * cc_attenuation * specular_amount;
	}
#endif // LIGHT_SHEEN_USED

	if (metallic < 1.0) {
#if defined(DIFFUSE_OREN_NAYAR)
		vec3 diffuse_brdf_NL; // BRDF times N.L for calculating diffuse radiance, per channel
#else
		float diffuse_brdf_NL; // BRDF times N.L for calculating diffuse radiance
#endif

#if defined(DIFFUSE_LAMBERT_WRAP)
		// Energy conserving lambert wrap shader.
		// https://web.archive.org/web/20210228210901/http://blog.stevemcauley.com/2011/12/03/energy-conserving-wrapped-diffuse/
		diffuse_brdf_NL = max(0.0, (NdotL + roughness) / ((1.0 + roughness) * (1.0 + roughness))) * (1.0 / M_PI);
#elif defined(DIFFUSE_OREN_NAYAR)
		diffuse_brdf_NL = eon_brdf_NL(albedo, roughness, cNdotL, cNdotV, dot(L, V));
#elif defined(DIFFUSE_TOON)
		diffuse_brdf_NL = smoothstep(-roughness, max(roughness, 0.01), NdotL) * (1.0 / M_PI);
#elif defined(DIFFUSE_BURLEY)
		{
			float FD90_minus_1 = 2.0 * cLdotH * cLdotH * roughness - 0.5;
			float FdV = 1.0 + FD90_minus_1 * SchlickFresnel(cNdotV);
			float FdL = 1.0 + FD90_minus_1 * SchlickFresnel(cNdotL);
			diffuse_brdf_NL = (1.0 / M_PI) * FdV * FdL * cNdotL;
		}
#else
		// Lambert
		diffuse_brdf_NL = cNdotL * (1.0 / M_PI);
#endif

		diffuse_light += light_color * diffuse_brdf_NL * attenuation * cc_attenuation;

#if defined(LIGHT_BACKLIGHT_USED)
		diffuse_light += light_color * (vec3(1.0 / M_PI) - diffuse_brdf_NL) * backlight * attenuation * cc_attenuation;
#endif

#if defined(LIGHT_RIM_USED)
		// Epsilon min to prevent pow(0, 0) singularity which results in undefined behavior.
		float rim_light = pow(max(1e-4, 1.0 - cNdotV), max(0.0, (1.0 - roughness) * 16.0));
		diffuse_light += rim_light * rim * mix(vec3(1.0), albedo, rim_tint) * light_color;
#endif
	}

	// Clamp roughness to avoid NaNs.
	// Note: will need to be increased to 0.089 if we move to mediump
	roughness = clamp(roughness, 0.045, 1.0);

#if defined(SPECULAR_TOON)

	vec3 R = normalize(-reflect(L, N));
	float RdotV = dot(R, V);
	float mid = 1.0 - roughness;
	mid *= mid;
	float intensity = smoothstep(mid - roughness * 0.5, mid + roughness * 0.5, RdotV) * mid;
	diffuse_light += light_color * intensity * attenuation * specular_amount; // write to diffuse_light, as in toon shading you generally want no reflection

#elif defined(SPECULAR_DISABLED)
	// none..

#elif defined(SPECULAR_SCHLICK_GGX)
	// shlick+ggx as default
	float alpha_ggx = roughness * roughness;
#ifdef USE_LIGHT_EXTRAS
	alpha_ggx = min(alpha_ggx + light_specular_alpha_widen, 1.0);
#endif
#if defined(LIGHT_ANISOTROPY_USED)
	float aspect = sqrt(1.0 - anisotropy * 0.9);
	float ax = alpha_ggx / aspect;
	float ay = alpha_ggx * aspect;
	float XdotH = dot(T, H);
	float YdotH = dot(B, H);
	float D = D_GGX_anisotropic(cNdotH, ax, ay, XdotH, YdotH);
	float G = V_GGX_anisotropic(ax, ay, dot(T, V), dot(T, L), dot(B, V), dot(B, L), cNdotV, cNdotL);
#else
	float D = D_GGX(cNdotH, alpha_ggx);
	float G = V_GGX(cNdotL, cNdotV, alpha_ggx);
#endif // LIGHT_ANISOTROPY_USED
	// F
#if !defined(LIGHT_CLEARCOAT_USED)
	float cLdotH5 = SchlickFresnel(cLdotH);
#endif
	// Calculate Fresnel using cheap approximate specular occlusion term from Filament:
	// https://google.github.io/filament/Filament.html#lighting/occlusion/specularocclusion
	float f90 = clamp(50.0 * f0.g, 0.0, 1.0);
	vec3 F = f0 + (f90 - f0) * cLdotH5;
#ifdef LIGHT_IRIDESCENCE_USED
	F = mix(F, iridescence_fresnel, iridescence_amount);
#endif

	vec3 specular_brdf_NL = energy_compensation * cNdotL * D * F * G;

	specular_light += specular_brdf_NL * light_color * attenuation * cc_attenuation * specular_amount;
#endif

#ifdef USE_SHADOW_TO_OPACITY
	alpha = min(alpha, clamp(1.0 - attenuation, 0.0, 1.0));
#endif

#endif // LIGHT_CODE_USED
}

float get_omni_spot_attenuation(float distance, float inv_range, float decay) {
	float nd = distance * inv_range;
	nd *= nd;
	nd *= nd; // nd^4
	nd = max(1.0 - nd, 0.0);
	nd *= nd; // nd^2
	return nd * pow(max(distance, 0.0001), -decay);
}

#if !defined(DISABLE_LIGHT_OMNI) || defined(ADDITIVE_OMNI) || BASE_OMNI_SHADOW_COUNT > 0
void light_process_omni(uint idx, vec3 vertex, vec3 eye_vec, vec3 normal, vec3 f0, float roughness, float metallic, float shadow, vec3 albedo, inout float alpha, vec2 screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
		vec3 backlight,
#endif
#ifdef LIGHT_RIM_USED
		float rim, float rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		float clearcoat, float clearcoat_roughness, vec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		vec3 binormal, vec3 tangent, float anisotropy,
#endif
		inout vec3 diffuse_light, inout vec3 specular_light) {
	vec3 light_rel_vec = omni_lights[idx].position - vertex;
	float light_length = length(light_rel_vec);
	float omni_attenuation = get_omni_spot_attenuation(light_length, omni_lights[idx].inv_radius, omni_lights[idx].attenuation);
	vec3 color = omni_lights[idx].color;
	float size_A = 0.0;

	if (omni_lights[idx].size > 0.0) {
		float t = omni_lights[idx].size / max(0.001, light_length);
		size_A = max(0.0, 1.0 - 1.0 / sqrt(1.0 + t * t));
	}

	omni_attenuation *= shadow;

#ifdef USE_LIGHT_PROJECTOR
	highp vec4 rect = omni_lights[idx].area_width;
	if (rect.z != 0.0) {
		highp vec3 right = omni_lights[idx].area_height.xyz;
		highp vec3 ahead = omni_lights[idx].direction;
		highp mat3 to_light = transpose(mat3(right, cross(right, ahead), -ahead));
		highp vec3 local = to_light * -light_rel_vec;
		if (local.z >= 0.0) {
			rect.y += rect.w;
		}
		highp vec2 uv = light_projector_omni_uv(local) * rect.zw;
		highp vec2 uv_ddx = light_projector_omni_uv(local + to_light * light_projector_ddx) * rect.zw - uv;
		highp vec2 uv_ddy = light_projector_omni_uv(local + to_light * light_projector_ddy) * rect.zw - uv;
		// Half a texel in, so that nothing bleeds in from the neighbouring textures.
		highp vec2 half_texel = 0.5 / vec2(textureSize(decal_atlas, 0));
		uv = clamp(uv, half_texel, rect.zw - half_texel);
		vec4 projected = textureGrad(decal_atlas, uv + rect.xy, uv_ddx, uv_ddy);
		color *= srgb_to_linear(projected.rgb) * projected.a;
	}
#endif // USE_LIGHT_PROJECTOR
#ifdef USE_LIGHT_EXTRAS
	light_specular_alpha_widen = omni_lights[idx].area_height.w / (2.0 * max(light_length, 0.001));
	color *= light_flicker_row(omni_lights[idx].flicker, screen_uv);
#endif // USE_LIGHT_EXTRAS

	light_compute(normal, normalize(light_rel_vec), eye_vec, size_A, color, false, omni_attenuation, f0, roughness, metallic, omni_lights[idx].specular_amount, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_RIM_USED
			rim * omni_attenuation, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif
			diffuse_light,
			specular_light);
#ifdef USE_LIGHT_EXTRAS
	light_specular_alpha_widen = 0.0;
#endif
}
#endif // !DISABLE_LIGHT_OMNI

#if !defined(DISABLE_LIGHT_AREA)

#include "area_lights_inc.glsl"

// implementation of area lights with Linearly Transformed Cosines (LTC): https://eheitzresearch.wordpress.com/415-2/
void light_process_area(uint idx, vec3 vertex, vec3 eye_vec, vec3 normal, vec3 f0, float roughness, float metallic, float shadow, vec3 albedo, inout float alpha, vec2 screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
		vec3 backlight,
#endif
#ifdef LIGHT_RIM_USED
		float rim, float rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		float clearcoat, float clearcoat_roughness, vec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		vec3 binormal, vec3 tangent, float anisotropy,
#endif
		inout vec3 diffuse_light, inout vec3 specular_light) {
	float EPSILON = 1e-7f;
	vec3 area_width = area_lights[idx].area_width.xyz;
	vec3 area_height = area_lights[idx].area_height.xyz;
	vec3 area_direction = area_lights[idx].direction;

	if (dot(area_width, area_width) < EPSILON || dot(area_height, area_height) < EPSILON) { // area is 0
		return;
	}
	if (dot(area_direction, vertex - area_lights[idx].position) <= 0.0) {
		return; // vertex is behind light
	}

	float a_len = length(area_width);
	float b_len = length(area_height);
	float a_half_len = a_len / 2.0;
	float b_half_len = b_len / 2.0;
	vec3 light_center = area_lights[idx].position;
	vec3 light_to_vert = vertex - light_center;
	vec3 pos_local_to_light = vec3(dot(light_to_vert, normalize(area_width)), dot(light_to_vert, normalize(area_height)), dot(light_to_vert, -area_direction));

	vec3 closest_point_local_to_light = vec3(clamp(pos_local_to_light.x, -a_half_len, a_half_len), clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0);
	float dist = length(closest_point_local_to_light - pos_local_to_light);

	vec3 points[4];
	vec3 h_area_width = area_width / 2.0;
	vec3 h_area_height = area_height / 2.0;
	points[0] = area_lights[idx].position - h_area_width - h_area_height - vertex;
	points[1] = area_lights[idx].position + h_area_width - h_area_height - vertex;
	points[2] = area_lights[idx].position + h_area_width + h_area_height - vertex;
	points[3] = area_lights[idx].position - h_area_width + h_area_height - vertex;

	float ltc_diffuse = 0.0;
	float ltc_specular = 0.0;
	vec2 ltc_fresnel = vec2(0.0);
	ltc_evaluate(normal, eye_vec, mat3(1), points, ltc_diffuse);
	ltc_evaluate_specular(normal, eye_vec, roughness, points, ltc_lut1, ltc_lut2, ltc_specular, ltc_fresnel);

	float f90 = clamp(dot(f0, vec3(50.0 * 0.33)), metallic, 1.0);
	vec3 fresnel_color = f0 * max(ltc_fresnel.x, 0.0) + (f90 - f0) * max(ltc_fresnel.y, 0.0);
#ifdef LIGHT_IRIDESCENCE_USED
	fresnel_color = mix(fresnel_color, iridescence_fresnel * max(ltc_fresnel.x, 0.0), iridescence_amount);
#endif

	float light_length = max(0.0, dist);
	float light_attenuation_raw = get_omni_spot_attenuation(light_length, area_lights[idx].inv_radius, area_lights[idx].attenuation);
	float light_attenuation_ltc = light_attenuation_raw * light_length * light_length; // solid angle already decreases by inverse square, so attenuation power is 2.0 by default -> subtract 2.0

	vec3 light_color = area_lights[idx].color;
	light_attenuation_ltc = light_attenuation_ltc * shadow;
	float light_attenuation = light_attenuation_raw * shadow;
	float specular_amount = area_lights[idx].specular_amount;

#if defined(LIGHT_CODE_USED) && defined(AREA_LIGHT_CODE_USED)
	// light is written by the light shader

	highp mat4 model_matrix = world_transform;
	mat4 projection_matrix = scene_data_block.data.projection_matrix;
	mat4 inv_projection_matrix = scene_data_block.data.inv_projection_matrix;

	vec3 light = (light_center - vertex) / light_length;
	vec3 view = eye_vec;

	float specular_alpha_widening = 0.0;
	bool is_area = true;
	vec3 area_diffuse = vec3(ltc_diffuse);
	vec3 area_specular = ltc_specular * fresnel_color;
	float attenuation = light_attenuation_ltc;
	// The rectangle's vector irradiance over the whole sphere, not clipped by the normal (as the RD renderers).
	vec3 area_n0 = normalize(points[0]);
	vec3 area_n1 = normalize(points[1]);
	vec3 area_n2 = normalize(points[2]);
	vec3 area_n3 = normalize(points[3]);
	vec3 area_vector = (integrate_edge_hill(area_n0, area_n1) + integrate_edge_hill(area_n1, area_n2) + integrate_edge_hill(area_n2, area_n3) + integrate_edge_hill(area_n3, area_n0)) / (2.0 * M_PI);
	area_vector *= dot(area_vector, light) < 0.0 ? -1.0 : 1.0;
	area_vector *= min(1.0, 1.0 / max(length(area_vector), 1e-6));
	vec3 area_color = vec3(1.0);

	/* clang-format off */

#CODE : LIGHT

	/* clang-format on */

#else
	float area = a_len * b_len;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	vec3 cc_attenuation = vec3(1.0); // What the base gets and gives through the coat.
#else
	float cc_attenuation = 1.0;
#endif

#if defined(LIGHT_BACKLIGHT_USED) || defined(LIGHT_RIM_USED) || defined(DIFFUSE_TOON) || defined(SPECULAR_TOON)
	float solid_angle = quad_solid_angle(points);
#endif

#if defined(LIGHT_CLEARCOAT_USED)
	float cc_specular_ltc = 0.0;
	vec2 cc_fresnel = vec2(0.0);
	ltc_evaluate_specular(vertex_normal, eye_vec, sqrt(mix(0.001, 0.1, float(clearcoat_roughness))), points, ltc_lut1, ltc_lut2, cc_specular_ltc, cc_fresnel);
	float Fr = (0.04 * max(cc_fresnel.x, 0.0) + (1.0 - 0.04) * max(cc_fresnel.y, 0.0)) * clearcoat;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	{
		// No path per direction for an area: the way out is the view's, the way in that of light from all around.
		float cc_out = clamp(dot(vertex_normal, eye_vec), 1e-4, 1.0);
		cc_attenuation = cc_layer_entry(cc_out, clearcoat) * CC_LAYER_DIFFUSE_ENTRY(clearcoat) *
				cc_layer_tint(cc_layer_path(cc_out) + CC_LAYER_DIFFUSE_PATH, clearcoat);
	}
#else
	cc_attenuation = 1.0 - Fr;
#endif
	specular_light += cc_specular_ltc * Fr * light_color * light_attenuation_ltc * specular_amount;
#ifdef LIGHT_SHEEN_USED
	sheen_coat_light += cc_specular_ltc * Fr * light_color * light_attenuation_ltc * specular_amount;
#endif
#endif // LIGHT_CLEARCOAT_USED

#ifdef LIGHT_SHEEN_USED
	// No transformed cosine table for this lobe: the area's irradiance, as for ambient light.
	sheen_light += sheen_reflectance * sheen_view_albedo * ltc_diffuse * light_color * light_attenuation_ltc * cc_attenuation * specular_amount;
#endif // LIGHT_SHEEN_USED

	if (metallic < 1.0) {
#if defined(DIFFUSE_TOON)
		float backface_ltc_diffuse = 0.0;
		ltc_evaluate(vec3(-normal), vec3(eye_vec), mat3(1), points, backface_ltc_diffuse);
		float NdotL = (ltc_diffuse - backface_ltc_diffuse) / (max(solid_angle, 0.001) / M_PI);
		float diffuse_brdf_NL = smoothstep(-roughness, max(roughness, 0.01), NdotL) * (1.0 / M_PI);
		diffuse_light += diffuse_brdf_NL * light_color * area * light_attenuation * cc_attenuation;
#else
#ifdef DIFFUSE_OREN_NAYAR
		// An area light's integral is Lambert's: scaled by what the model reflects of light from all around.
		diffuse_light += ltc_diffuse * light_color * light_attenuation_ltc * cc_attenuation * eon_ambient_albedo(albedo, max(dot(normal, eye_vec), 1e-4), roughness);
#else
		diffuse_light += ltc_diffuse * light_color * light_attenuation_ltc * cc_attenuation;
#endif // DIFFUSE_OREN_NAYAR
#endif // DIFFUSE_TOON

#if defined(LIGHT_BACKLIGHT_USED)
		diffuse_light += light_color * max((solid_angle / M_PI) - ltc_diffuse, 0.0) * backlight * light_attenuation_ltc;
#endif
	}

#if defined(LIGHT_RIM_USED) // same as for point lights
	float cNdotV = max(dot(normal, eye_vec), 1e-4);
	float rim_light = pow(max(1e-4, 1.0 - cNdotV), max(0.0, (1.0 - roughness) * 16.0));
	diffuse_light += rim_light * rim * mix(vec3(1.0), albedo, rim_tint) * light_color * solid_angle * light_attenuation_ltc;
#endif

#if defined(SPECULAR_TOON)
	// If ltc_specular turns out to be not similar enough to RdotV, since its based on GGX, toon shading would need its own lookup-table.
	float mid = 1.0 - roughness;
	mid *= mid;

	float RdotV = ltc_specular / (max(solid_angle, 0.001) / (M_PI));
	float intensity = smoothstep(mid - roughness * 0.5, mid + roughness * 0.5, RdotV) * mid; // should we use specular tex color here?? or diffuse? or white?
	diffuse_light += intensity * light_color * area * light_attenuation * specular_amount; // write to diffuse_light, as in toon shading you generally want no reflection
#elif defined(SPECULAR_DISABLED)
	// do nothing
#else
	vec3 spec = ltc_specular * light_color * fresnel_color;
	specular_light += spec * specular_amount * light_attenuation_ltc * cc_attenuation;
#endif // SPECULAR_TOON
#endif // LIGHT_CODE_USED
}
#endif // !DISABLE_LIGHT_AREA

#if !defined(DISABLE_LIGHT_SPOT) || defined(ADDITIVE_SPOT) || BASE_SPOT_SHADOW_COUNT > 0
void light_process_spot(uint idx, vec3 vertex, vec3 eye_vec, vec3 normal, vec3 f0, float roughness, float metallic, float shadow, vec3 albedo, inout float alpha, vec2 screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
		vec3 backlight,
#endif
#ifdef LIGHT_RIM_USED
		float rim, float rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		float clearcoat, float clearcoat_roughness, vec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		vec3 binormal, vec3 tangent, float anisotropy,
#endif
		inout vec3 diffuse_light,
		inout vec3 specular_light) {

	vec3 light_rel_vec = spot_lights[idx].position - vertex;
	float light_length = length(light_rel_vec);
	float spot_attenuation = get_omni_spot_attenuation(light_length, spot_lights[idx].inv_radius, spot_lights[idx].attenuation);
	vec3 spot_dir = spot_lights[idx].direction;
	float scos = max(dot(-normalize(light_rel_vec), spot_dir), spot_lights[idx].cone_angle);
	float spot_rim = max(0.0001, (1.0 - scos) / (1.0 - spot_lights[idx].cone_angle));

	mediump float cone_attenuation = spot_lights[idx].cone_attenuation;
	spot_attenuation *= 1.0 - pow(spot_rim, cone_attenuation);

	vec3 color = spot_lights[idx].color;

	float size_A = 0.0;

	if (spot_lights[idx].size > 0.0) {
		float t = spot_lights[idx].size / max(0.001, light_length);
		size_A = max(0.0, 1.0 - 1.0 / sqrt(1.0 + t * t));
	}

	spot_attenuation *= shadow;

#ifdef USE_LIGHT_PROJECTOR
	highp vec4 rect = spot_lights[idx].area_width;
	if (rect.z != 0.0) {
		highp vec3 right = spot_lights[idx].area_height.xyz;
		highp mat3 to_light = transpose(mat3(right, cross(right, spot_dir), spot_dir));
		highp vec3 local = to_light * -light_rel_vec;
		float cone_cos = spot_lights[idx].cone_angle;
		highp vec2 uv = light_projector_spot_uv(local, cone_cos) * rect.zw;
		highp vec2 uv_ddx = light_projector_spot_uv(local + to_light * light_projector_ddx, cone_cos) * rect.zw - uv;
		highp vec2 uv_ddy = light_projector_spot_uv(local + to_light * light_projector_ddy, cone_cos) * rect.zw - uv;
		vec4 projected = textureGrad(decal_atlas, uv + rect.xy, uv_ddx, uv_ddy);
		color *= srgb_to_linear(projected.rgb) * projected.a;
	}
#endif // USE_LIGHT_PROJECTOR
#ifdef USE_LIGHT_EXTRAS
	light_specular_alpha_widen = spot_lights[idx].area_height.w / (2.0 * max(light_length, 0.001));
	color *= light_flicker_row(spot_lights[idx].flicker, screen_uv);
#endif // USE_LIGHT_EXTRAS

	light_compute(normal, normalize(light_rel_vec), eye_vec, size_A, color, false, spot_attenuation, f0, roughness, metallic, spot_lights[idx].specular_amount, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_RIM_USED
			rim * spot_attenuation, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif
			diffuse_light, specular_light);
#ifdef USE_LIGHT_EXTRAS
	light_specular_alpha_widen = 0.0;
#endif
}
#endif // !defined(DISABLE_LIGHT_SPOT) || defined(ADDITIVE_SPOT)

#endif // !defined(DISABLE_LIGHT_DIRECTIONAL) || !defined(DISABLE_LIGHT_OMNI) || !defined(DISABLE_LIGHT_SPOT)
#endif // !USE_VERTEX_LIGHTING || USE_SH_LIGHTMAP

// How much of the pixel the fog hides. p_distance is length(vertex).
float fog_amount_process(vec3 vertex, float p_distance) {
	float fog_amount = 0.0;

#ifdef USE_DEPTH_FOG
	float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, p_distance);
	fog_amount = pow(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
#else
	fog_amount = 1.0 - exp(min(0.0, -p_distance * scene_data_block.data.fog_density));
#endif // USE_DEPTH_FOG

	if (abs(scene_data_block.data.fog_height_density) >= 0.0001) {
		// Only the world Y of the pixel is needed: one row of the inverse view matrix.
		float y = dot(vec3(scene_data_block.data.inv_view_matrix[0][1], scene_data_block.data.inv_view_matrix[1][1], scene_data_block.data.inv_view_matrix[2][1]), vertex) + scene_data_block.data.inv_view_matrix[3][1];

		float y_dist = y - scene_data_block.data.fog_height;

		float vfog_amount = 1.0 - exp(min(0.0, y_dist * scene_data_block.data.fog_height_density));

		fog_amount = max(vfog_amount, fog_amount);
	}

	return fog_amount;
}

#ifdef USE_SUN_SCATTER
vec3 fog_sun_scatter_process(vec3 p_view, uint p_light) {
	vec3 light_color = directional_lights[p_light].color * directional_lights[p_light].energy;
	float light_amount = max(dot(p_view, directional_lights[p_light].direction), 0.0);
	light_amount *= light_amount; // ^2
	light_amount *= light_amount; // ^4
	light_amount *= light_amount; // ^8
	return light_color * light_amount * scene_data_block.data.fog_sun_scatter;
}
#endif // USE_SUN_SCATTER

// The fog's color (rgb) and amount (a).
vec4 fog_process(vec3 vertex) {
	vec3 fog_color = scene_data_block.data.fog_light_color;
	float fog_distance = length(vertex);

#if defined(USE_RADIANCE_MAP) && defined(USE_FOG_AERIAL_PERSPECTIVE)
	{
		vec3 cube_view = mat3(scene_data_block.data.radiance_inverse_xform) * vertex;
		// mip_level always reads from the second mipmap and higher so the fog is always slightly blurred
		// The other renderers' blur: from 1/7 of their 8 roughness levels up to all of them.
		float mip_level = mix(1.0 / 7.0, 1.0, 1.0 - (abs(vertex.z) - scene_data_block.data.z_near) / (scene_data_block.data.z_far - scene_data_block.data.z_near));
		vec3 sky_fog_color = radiance_decode(textureLod(radiance_map, cube_view, mip_level * SKY_ROUGHNESS_MAX_LOD).rgb);
		fog_color = mix(fog_color, sky_fog_color, scene_data_block.data.fog_aerial_perspective);
	}
#endif // USE_RADIANCE_MAP && USE_FOG_AERIAL_PERSPECTIVE

#ifdef USE_SUN_SCATTER
	vec3 view = scene_data_block.data.projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, -1.0) : vertex / fog_distance;
	for (uint i = uint(0); i < scene_data_block.data.directional_light_count; i++) {
		fog_color += fog_sun_scatter_process(view, i);
	}
	for (uint i = uint(MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS) - uint(scene_data_block.data.directional_shadow_count); i < uint(MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS); i++) {
		fog_color += fog_sun_scatter_process(view, i);
	}
#endif // USE_SUN_SCATTER

	return vec4(fog_color, fog_amount_process(vertex, fog_distance));
}

#ifndef DISABLE_REFLECTION_PROBE

#define REFLECTION_AMBIENT_DISABLED 0
#define REFLECTION_AMBIENT_ENVIRONMENT 1
#define REFLECTION_AMBIENT_COLOR 2

// Accumulates one probe front to back, as Forward+ and Mobile do: what the probes before it left uncovered is
// all it may fill, and a covered pixel reads nothing more.
#ifdef REFLECTION_PROBE_ARRAY
// The layer of the atlas array a probe is in, with the border of its octahedral maps (vec3_to_oct_with_border()).
vec3 probe_array_coord(vec3 n, float layer) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 uv = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	float border = float(1u << uint(PROBE_ROUGHNESS_MAX_LOD)) / float(textureSize(refprobe_atlas, 0).x);
	return vec3(uv * (0.5 - border) + 0.5, layer);
}
#define PROBE_MAP_PARAM float probe_layer
#define PROBE_SAMPLE(m_direction, m_lod) textureLod(refprobe_atlas, probe_array_coord(m_direction, probe_layer), m_lod)
#else
#define PROBE_MAP_PARAM samplerCube reflection_map
#define PROBE_SAMPLE(m_direction, m_lod) textureLod(reflection_map, m_direction, m_lod)
#endif // REFLECTION_PROBE_ARRAY

void reflection_process(PROBE_MAP_PARAM,
		vec3 ref_vec, vec3 normal, vec3 vertex,
		mat4 local_matrix,
		bool use_box_project, vec3 box_extents, vec3 box_offset,
		float intensity, float blend_distance, int ref_ambient_mode, vec4 ref_ambient_color,
		float roughness,
		inout highp vec4 reflection_accum, inout highp vec4 ambient_accum) {
	vec3 local_pos = (local_matrix * vec4(vertex, 1.0)).xyz;

	if (any(greaterThan(abs(local_pos), box_extents))) { //out of the reflection box
		return;
	}

	float blend = 1.0;
	if (blend_distance != 0.0) {
		vec3 axis_blend_distance = min(vec3(blend_distance), box_extents);
		vec3 blend_axes = abs(local_pos) - box_extents + axis_blend_distance;
		blend_axes /= axis_blend_distance;
		blend_axes = clamp(1.0 - blend_axes, vec3(0.0), vec3(1.0));

		blend = pow(blend_axes.x * blend_axes.y * blend_axes.z, 2.0);
	}

	if (intensity > 0.0 && reflection_accum.a < 1.0) {
		//make local
		vec3 ref_normal = (local_matrix * vec4(ref_vec, 0.0)).xyz;

		if (use_box_project) { //box project

			vec3 nrdir = normalize(ref_normal);
			vec3 rbmax = (box_extents - local_pos) / nrdir;
			vec3 rbmin = (-box_extents - local_pos) / nrdir;

			vec3 rbminmax = mix(rbmin, rbmax, vec3(greaterThan(nrdir, vec3(0.0, 0.0, 0.0))));

			float fa = min(min(rbminmax.x, rbminmax.y), rbminmax.z);
			vec3 posonbox = local_pos + nrdir * fa;
			ref_normal = posonbox - box_offset.xyz;
		}

		vec4 reflection;
		reflection.rgb = radiance_decode(PROBE_SAMPLE(ref_normal, sqrt(roughness) * PROBE_ROUGHNESS_MAX_LOD).rgb);
		reflection.a = max(0.0, blend - reflection_accum.a) * intensity;
		reflection.rgb *= reflection.a;
		reflection_accum += reflection;
	}

#ifndef USE_LIGHTMAP
	if (ambient_accum.a >= 1.0 || ref_ambient_mode == REFLECTION_AMBIENT_DISABLED) {
		return;
	}
	vec4 ambient_out;
	if (ref_ambient_mode == REFLECTION_AMBIENT_ENVIRONMENT) {
		vec3 amb_normal = (local_matrix * vec4(normal, 0.0)).xyz;
		ambient_out.rgb = radiance_decode(PROBE_SAMPLE(amb_normal, PROBE_ROUGHNESS_MAX_LOD).rgb);
	} else {
		ambient_out.rgb = ref_ambient_color.rgb;
	}
	ambient_out.a = max(0.0, blend - ambient_accum.a) * intensity;
	ambient_out.rgb *= ambient_out.a;
	ambient_accum += ambient_out;
#endif // USE_LIGHTMAP
}

#endif // DISABLE_REFLECTION_PROBE

#endif // !MODE_RENDER_DEPTH

#ifdef LIGHTMAP_BICUBIC_FILTER
// w0, w1, w2, and w3 are the four cubic B-spline basis functions
float w0(float a) {
	return (1.0 / 6.0) * (a * (a * (-a + 3.0) - 3.0) + 1.0);
}

float w1(float a) {
	return (1.0 / 6.0) * (a * a * (3.0 * a - 6.0) + 4.0);
}

float w2(float a) {
	return (1.0 / 6.0) * (a * (a * (-3.0 * a + 3.0) + 3.0) + 1.0);
}

float w3(float a) {
	return (1.0 / 6.0) * (a * a * a);
}

// g0 and g1 are the two amplitude functions
float g0(float a) {
	return w0(a) + w1(a);
}

float g1(float a) {
	return w2(a) + w3(a);
}

// h0 and h1 are the two offset functions
float h0(float a) {
	return -1.0 + w1(a) / (w0(a) + w1(a));
}

float h1(float a) {
	return 1.0 + w3(a) / (w2(a) + w3(a));
}

vec4 textureArray_bicubic(sampler2DArray tex, vec3 uv, vec2 texture_size) {
	vec2 texel_size = vec2(1.0) / texture_size;

	uv.xy = uv.xy * texture_size + vec2(0.5);

	vec2 iuv = floor(uv.xy);
	vec2 fuv = fract(uv.xy);

	float g0x = g0(fuv.x);
	float g1x = g1(fuv.x);
	float h0x = h0(fuv.x);
	float h1x = h1(fuv.x);
	float h0y = h0(fuv.y);
	float h1y = h1(fuv.y);

	vec2 p0 = (vec2(iuv.x + h0x, iuv.y + h0y) - vec2(0.5)) * texel_size;
	vec2 p1 = (vec2(iuv.x + h1x, iuv.y + h0y) - vec2(0.5)) * texel_size;
	vec2 p2 = (vec2(iuv.x + h0x, iuv.y + h1y) - vec2(0.5)) * texel_size;
	vec2 p3 = (vec2(iuv.x + h1x, iuv.y + h1y) - vec2(0.5)) * texel_size;

	return (g0(fuv.y) * (g0x * texture(tex, vec3(p0, uv.z)) + g1x * texture(tex, vec3(p1, uv.z)))) +
			(g1(fuv.y) * (g0x * texture(tex, vec3(p2, uv.z)) + g1x * texture(tex, vec3(p3, uv.z))));
}
#endif //LIGHTMAP_BICUBIC_FILTER
#endif // RENDER_MOTION_VECTORS

/* Micro shadows */

// Directional-light self-shadowing implied by a material's baked detail (Environment.micro_shadows_*), as HDRP's Micro
// Shadows; the same function as the RD renderers' scene_forward_lights_inc.glsl. The AO texel is read as the opening of
// a visibility cone around the (normal-mapped) normal. Formula from "The Technical Art of Uncharted 4" (Brinck and
// Maximov, SIGGRAPH 2016), as HDRP's ComputeMicroShadowing(): aperture = 2 * AO^2, shadow = saturate(N.L + aperture - 1).
float micro_shadow(float ao, float NdotL, float opacity) {
	if (NdotL < 0.0) {
		return 1.0;
	}
	float aperture = 2.0 * ao * ao;
	return mix(1.0, clamp(NdotL + aperture - 1.0, 0.0, 1.0), opacity);
}

#ifdef ALPHA_HASH_USED
// The same hash as servers/rendering/renderer_rd/shaders/scene_forward_aa_inc.glsl, so the stipple matches.
float hash_2d(vec2 p) {
	return fract(1.0e4 * sin(17.0 * p.x + 0.1 * p.y) *
			(0.1 + abs(sin(13.0 * p.y + p.x))));
}

float hash_3d(vec3 p) {
	return hash_2d(vec2(hash_2d(p.xy), p.z));
}

float compute_alpha_hash_threshold(vec3 pos, float hash_scale) {
	vec3 dx = dFdx(pos);
	vec3 dy = dFdy(pos);

	float delta_max_sqr = max(length(dx), length(dy));
	float pix_scale = 1.0 / (hash_scale * delta_max_sqr);

	vec2 pix_scales = vec2(exp2(floor(log2(pix_scale))), exp2(ceil(log2(pix_scale))));
	vec2 a_thresh = vec2(hash_3d(floor(pix_scales.x * pos.xyz)), hash_3d(floor(pix_scales.y * pos.xyz)));

	float lerp_factor = fract(log2(pix_scale));
	float a_interp = (1.0 - lerp_factor) * a_thresh.x + lerp_factor * a_thresh.y;
	float min_lerp = min(lerp_factor, 1.0 - lerp_factor);

	vec3 cases = vec3(a_interp * a_interp / (2.0 * min_lerp * (1.0 - min_lerp)),
			(a_interp - 0.5 * min_lerp) / (1.0 - min_lerp),
			1.0 - ((1.0 - a_interp) * (1.0 - a_interp) / (2.0 * min_lerp * (1.0 - min_lerp))));

	float threshold = (a_interp < (1.0 - min_lerp)) ? ((a_interp < min_lerp) ? cases.x : cases.y) : cases.z;
	return clamp(threshold, 0.00001, 1.0);
}
#endif // ALPHA_HASH_USED

#ifdef ALPHA_ANTIALIASING_EDGE_USED
float compute_alpha_antialiasing_edge(float input_alpha, vec2 texture_coord, float alpha_edge) {
	vec2 dx = dFdx(texture_coord);
	vec2 dy = dFdy(texture_coord);
	float mip_level = max(0.0, 0.5 * log2(max(dot(dx, dx), dot(dy, dy))));
	input_alpha *= 1.0 + mip_level * 0.25;
	input_alpha = (input_alpha - alpha_edge) / max(fwidth(input_alpha), 0.0001) + 0.5;
	return clamp(input_alpha, 0.0, 1.0);
}
#endif // ALPHA_ANTIALIASING_EDGE_USED

void main() {
#ifndef RENDER_MOTION_VECTORS
	//lay out everything, whatever is unused is optimized away anyway
	vec3 vertex = vertex_interp;
#ifdef USE_MULTIVIEW
	vec3 eye_offset = multiview_data_block.data.eye_offset[ViewIndex].xyz;
	mat4 projection_matrix = multiview_data_block.data.projection_matrix_view[ViewIndex];
	mat4 inv_projection_matrix = multiview_data_block.data.inv_projection_matrix_view[ViewIndex];
	// An orthographic camera sees every point along its own axis, not from its position.
	vec3 view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex_interp - eye_offset);
#else
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
	mat4 projection_matrix = scene_data_block.data.projection_matrix;
	mat4 inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
	vec3 view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex_interp);
#endif
	highp mat4 model_matrix = world_transform;
	vec3 albedo = vec3(1.0);
	vec3 backlight = vec3(0.0);
	vec4 transmittance_color = vec4(0.0, 0.0, 0.0, 1.0);
	float transmittance_depth = 0.0;
	float transmittance_boost = 0.0;
	float metallic = 0.0;
	float specular = 0.5;
	vec3 emission = vec3(0.0);
	float roughness = 1.0;
	float rim = 0.0;
	float rim_tint = 0.0;
	float clearcoat = 0.0;
	float clearcoat_roughness = 0.0;
#ifdef CLEARCOAT_NORMAL_MAP_USED
	vec3 clearcoat_normal_map = vec3(0.5, 0.5, 1.0);
	float clearcoat_normal_map_depth = 1.0;
#endif
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	vec3 clearcoat_tint = vec3(1.0);
	float clearcoat_thickness = 1.0;
#endif
#ifdef LIGHT_SHEEN_USED
	float sheen = 0.0;
	vec3 sheen_color = vec3(1.0);
	float sheen_roughness = 0.5;
#endif
#ifdef LIGHT_IRIDESCENCE_USED
	float iridescence = 0.0;
	float iridescence_ior = 1.3;
	float iridescence_thickness = 400.0;
#endif
	float anisotropy = 0.0;
	vec2 anisotropy_flow = vec2(1.0, 0.0);
#ifdef PREMUL_ALPHA_USED
	float premul_alpha = 1.0;
#endif // PREMUL_ALPHA_USED
	vec4 fog = vec4(0.0);
#if defined(CUSTOM_RADIANCE_USED)
	vec4 custom_radiance = vec4(0.0);
#endif
#if defined(CUSTOM_IRRADIANCE_USED)
	vec4 custom_irradiance = vec4(0.0);
#endif

	float ao = 1.0;
	float ao_light_affect = 0.0;

	// What transparency and the visibility range fade leave of the object: 1.0 unless it is fading.
	float alpha = float(255u - (model_flags >> uint(FLAGS_FADE_SHIFT))) / 255.0;

#if defined(TANGENT_USED) || defined(NORMAL_MAP_USED) || defined(BENT_NORMAL_MAP_USED) || defined(LIGHT_ANISOTROPY_USED)
	vec3 binormal = binormal_interp;
	vec3 tangent = tangent_interp;
#else
	vec3 binormal = vec3(0.0);
	vec3 tangent = vec3(0.0);
#endif

#ifdef NORMAL_USED
	vec3 normal = normal_interp;
#if defined(DO_SIDE_CHECK)
	if (!gl_FrontFacing) {
		normal = -normal;
	}
#endif // DO_SIDE_CHECK
#endif // NORMAL_USED

#ifdef UV_USED
	vec2 uv = uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	vec2 uv2 = uv2_interp;
#endif

#if defined(COLOR_USED)
	vec4 color = color_interp;
#endif

#if defined(NORMAL_MAP_USED)

	vec3 normal_map = vec3(0.5);
#endif

#if defined(BENT_NORMAL_MAP_USED)
	vec3 bent_normal_vector;
	vec3 bent_normal_map = vec3(0.5);
#endif

	float normal_map_depth = 1.0;

	vec2 screen_uv = gl_FragCoord.xy * scene_data_block.data.screen_pixel_size;

	float sss_strength = 0.0;

#ifdef SPECULAR_LOBES_USED
	// Forward+ and Mobile draw two specular lobes from this; here there is one, at ROUGHNESS.
	vec3 specular_lobes = vec3(1.0, 1.0, 0.0);
#endif

#ifdef STREAMING_LOD_USED
	// Not used, but needed so shaders that write STREAMING_LOD still compile.
	float streaming_lod = 0.0;
#endif

#ifdef ALPHA_SCISSOR_USED
	float alpha_scissor_threshold = 1.0;
#endif // ALPHA_SCISSOR_USED

#ifdef ALPHA_HASH_USED
	float alpha_hash_scale = 1.0;
#endif // ALPHA_HASH_USED

#ifdef ALPHA_ANTIALIASING_EDGE_USED
	float alpha_antialiasing_edge = 0.0;
	vec2 alpha_texture_coordinate = vec2(0.0, 0.0);
#endif // ALPHA_ANTIALIASING_EDGE_USED

#ifdef LIGHT_VERTEX_USED
	vec3 light_vertex = vertex;
#endif //LIGHT_VERTEX_USED

#ifdef DECAL_VERTEX_USED
	vec3 decal_vertex = vertex;
#endif // DECAL_VERTEX_USED
#ifdef MAIN_LIGHT_VISIBILITY_USED
	float main_light_visibility = 1.0;
#endif // MAIN_LIGHT_VISIBILITY_USED
#ifdef MAIN_LIGHT_DIRECTION_USED
	vec3 main_light_direction = vec3(0.0);
#if !defined(MODE_RENDER_DEPTH) && (!defined(DISABLE_LIGHT_DIRECTIONAL) || (!defined(ADDITIVE_OMNI) && !defined(ADDITIVE_SPOT)) || defined(USE_SUN_SCATTER))
	// Shadowed lights are stored from the end of the array.
	if (scene_data_block.data.directional_shadow_count > uint(0)) {
		main_light_direction = directional_lights[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS - 1].direction;
	} else if (scene_data_block.data.directional_light_count > uint(0)) {
		main_light_direction = directional_lights[0].direction;
	}
#endif
#endif // MAIN_LIGHT_DIRECTION_USED

	highp mat3 model_normal_matrix;
	if (bool(model_flags & uint(FLAGS_NON_UNIFORM_SCALE))) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

#ifdef LIGHT_CLEARCOAT_NORMAL_USED
	vec3 clearcoat_normal = normalize(normal);
#endif
	{
#CODE : FRAGMENT
	}

	// Keep albedo values in positive number range as negative values "wraparound" into positive numbers resulting in wrong colors
	albedo = max(albedo, vec3(0.0));

#ifdef LIGHT_VERTEX_USED
	vertex = light_vertex;
#ifdef USE_MULTIVIEW
	view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex - eye_offset);
#else
	view = projection_matrix[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : -normalize(vertex);
#endif //USE_MULTIVIEW
#endif //LIGHT_VERTEX_USED

#ifdef NORMAL_USED
	vec3 geo_normal = normalize(normal);
#endif // NORMAL_USED

#ifdef LIGHT_CLEARCOAT_NORMAL_USED
	clearcoat_normal = normalize(clearcoat_normal);
#elif defined(LIGHT_CLEARCOAT_USED) && defined(NORMAL_USED)
	vec3 clearcoat_normal = geo_normal;
#endif

#ifndef USE_SHADOW_TO_OPACITY

#if defined(ALPHA_SCISSOR_USED)
#ifdef RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#ifndef ALPHA_ANTIALIASING_EDGE_USED
	alpha = 1.0;
#endif // ALPHA_ANTIALIASING_EDGE_USED
#endif // RENDER_MATERIAL
#else
#ifdef MODE_RENDER_DEPTH
#if defined(USE_OPAQUE_PREPASS) && !defined(ALPHA_ANTIALIASING_EDGE_USED)

	if (alpha < opaque_prepass_threshold) {
		discard;
	}
#endif // USE_OPAQUE_PREPASS
#endif // MODE_RENDER_DEPTH
#endif // !ALPHA_SCISSOR_USED

// Alpha hash can be used together with alpha antialiasing.
#ifdef ALPHA_HASH_USED
	vec3 object_pos = (inverse(model_matrix) * scene_data_block.data.inv_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef RENDER_MATERIAL
	alpha = alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale) ? 0.0 : 1.0;
#else
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale)) {
		discard;
	}
#ifndef ALPHA_ANTIALIASING_EDGE_USED
	alpha = 1.0;
#endif // ALPHA_ANTIALIASING_EDGE_USED
#endif // RENDER_MATERIAL
#endif // ALPHA_HASH_USED

#ifdef ALPHA_ANTIALIASING_EDGE_USED
// With alpha scissor the edge must move past the threshold, or there is no feathering.
#ifdef ALPHA_SCISSOR_USED
	alpha_antialiasing_edge = clamp(alpha_scissor_threshold + alpha_antialiasing_edge, 0.0, 1.0);
#endif // ALPHA_SCISSOR_USED
	alpha = compute_alpha_antialiasing_edge(alpha, alpha_texture_coordinate, alpha_antialiasing_edge);
#ifdef MODE_RENDER_DEPTH
	if (alpha < opaque_prepass_threshold) {
		discard;
	}
#endif // MODE_RENDER_DEPTH
#endif // ALPHA_ANTIALIASING_EDGE_USED

#endif // !USE_SHADOW_TO_OPACITY

#ifdef BENT_NORMAL_MAP_USED
	bent_normal_map.xy = bent_normal_map.xy * 2.0 - 1.0;
	bent_normal_map.z = sqrt(max(0.0, 1.0 - dot(bent_normal_map.xy, bent_normal_map.xy)));

	bent_normal_vector = normalize(tangent * bent_normal_map.x + binormal * bent_normal_map.y + normal * bent_normal_map.z);
#endif

#if defined(NORMAL_MAP_USED)
	normal_map.xy = normal_map.xy * 2.0 - 1.0;
	normal_map.z = sqrt(max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy))); //always ignore Z, as it can be RG packed, Z may be pos/neg, etc.

	// Tangent-space transformation is performed using unnormalized TBN vectors, per MikkTSpace.
	// See: http://www.mikktspace.com/
	normal = normalize(mix(normal, tangent * normal_map.x + binormal * normal_map.y + normal * normal_map.z, normal_map_depth));
#elif defined(NORMAL_USED)
	normal = geo_normal;
#endif // NORMAL_MAP_USED

#ifdef CLEARCOAT_NORMAL_MAP_USED
	{
		vec3 cc_map = vec3(clearcoat_normal_map.xy * 2.0 - 1.0, 0.0);
		cc_map.z = sqrt(max(0.0, 1.0 - dot(cc_map.xy, cc_map.xy)));
		clearcoat_normal = normalize(mix(clearcoat_normal, tangent * cc_map.x + binormal * cc_map.y + clearcoat_normal * cc_map.z, clearcoat_normal_map_depth));
	}
#endif // CLEARCOAT_NORMAL_MAP_USED

#ifdef LIGHT_ANISOTROPY_USED

	if (anisotropy > 0.01) {
		mat3 rot = mat3(normalize(tangent), normalize(binormal), normal);
		// Make local to space.
		tangent = normalize(rot * vec3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
		binormal = normalize(rot * vec3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
	}

#endif

#ifndef MODE_RENDER_DEPTH

	// Convert colors to linear
	albedo = srgb_to_linear(albedo);
#ifndef EMISSION_LINEAR
	emission = srgb_to_linear(emission);
#endif // EMISSION_LINEAR

#ifdef USE_DECALS

	vec3 vertex_ddx = dFdx(vertex);
	vec3 vertex_ddy = dFdy(vertex);

	for (uint i = 0u; i < decal_count; i++) {
		uint decal_index = (i > 3u) ? ((decals1 >> ((i - 4u) * 8u)) & uint(0xFF)) : ((decals0 >> (i * 8u)) & uint(0xFF));
		if (decal_index == uint(0xFF)) {
			break;
		}

#ifdef DECAL_VERTEX_USED
		vec3 uv_local = (decal_data_block.data[decal_index].xform * vec4(decal_vertex, 1.0)).xyz;
#else
		vec3 uv_local = (decal_data_block.data[decal_index].xform * vec4(vertex, 1.0)).xyz;
#endif // DECAL_VERTEX_USED
		if (any(lessThan(uv_local, vec3(0.0, -1.0, 0.0))) || any(greaterThan(uv_local, vec3(1.0)))) {
			continue; //out of decal
		}

		float fade = pow(1.0 - (uv_local.y > 0.0 ? uv_local.y : -uv_local.y), uv_local.y > 0.0 ? decal_data_block.data[decal_index].upper_fade : decal_data_block.data[decal_index].lower_fade);

		if (decal_data_block.data[decal_index].normal_fade > 0.0) {
			fade *= smoothstep(decal_data_block.data[decal_index].normal_fade, 1.0, dot(vec3(geo_normal), decal_data_block.data[decal_index].normal) * 0.5 + 0.5);
		}

		//we need ddx/ddy for mipmaps, so simulate them
		vec2 ddx = (decal_data_block.data[decal_index].xform * vec4(vertex_ddx, 0.0)).xz;
		vec2 ddy = (decal_data_block.data[decal_index].xform * vec4(vertex_ddy, 0.0)).xz;

		if (decal_data_block.data[decal_index].albedo_rect != vec4(0.0)) {
			//has albedo
			vec4 decal_albedo;
#ifdef USE_DECAL_MIPMAPS
			decal_albedo = textureGrad(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].albedo_rect.zw + decal_data_block.data[decal_index].albedo_rect.xy, ddx * decal_data_block.data[decal_index].albedo_rect.zw, ddy * decal_data_block.data[decal_index].albedo_rect.zw);
#else
			decal_albedo = textureLod(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].albedo_rect.zw + decal_data_block.data[decal_index].albedo_rect.xy, 0.0);
#endif // USE_DECAL_MIPMAPS
			decal_albedo.rgb = srgb_to_linear(decal_albedo.rgb) * decal_data_block.data[decal_index].modulate.rgb;
			decal_albedo.a *= fade * decal_data_block.data[decal_index].modulate.a;
			albedo = vec3(mix(vec3(albedo), decal_albedo.rgb, decal_albedo.a * decal_data_block.data[decal_index].albedo_mix));

			if (decal_data_block.data[decal_index].normal_rect != vec4(0.0)) {
				vec3 decal_normal;
#ifdef USE_DECAL_MIPMAPS
				decal_normal = textureGrad(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].normal_rect.zw + decal_data_block.data[decal_index].normal_rect.xy, ddx * decal_data_block.data[decal_index].normal_rect.zw, ddy * decal_data_block.data[decal_index].normal_rect.zw).xyz;
#else
				decal_normal = textureLod(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].normal_rect.zw + decal_data_block.data[decal_index].normal_rect.xy, 0.0).xyz;
#endif // USE_DECAL_MIPMAPS
				decal_normal.xy = decal_normal.xy * vec2(2.0, -2.0) - vec2(1.0, -1.0); //users prefer flipped y normal maps in most authoring software
				decal_normal.z = sqrt(max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
				//convert to view space, use xzy because y is up
				decal_normal = (mat3(decal_data_block.data[decal_index].normal_xform) * decal_normal.xzy).xyz;

				normal = vec3(normalize(mix(vec3(normal), decal_normal, decal_albedo.a)));
			}

			if (decal_data_block.data[decal_index].orm_rect != vec4(0.0)) {
				vec3 decal_orm;
#ifdef USE_DECAL_MIPMAPS
				decal_orm = textureGrad(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].orm_rect.zw + decal_data_block.data[decal_index].orm_rect.xy, ddx * decal_data_block.data[decal_index].orm_rect.zw, ddy * decal_data_block.data[decal_index].orm_rect.zw).xyz;
#else
				decal_orm = textureLod(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].orm_rect.zw + decal_data_block.data[decal_index].orm_rect.xy, 0.0).xyz;
#endif // USE_DECAL_MIPMAPS
				ao = mix(float(ao), decal_orm.r, decal_albedo.a);
				roughness = mix(float(roughness), decal_orm.g, decal_albedo.a);
				metallic = mix(float(metallic), decal_orm.b, decal_albedo.a);
			}
		}

		if (decal_data_block.data[decal_index].emission_rect != vec4(0.0)) {
			//emission is additive, so its independent from albedo
#ifdef USE_DECAL_MIPMAPS
			emission += srgb_to_linear(textureGrad(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].emission_rect.zw + decal_data_block.data[decal_index].emission_rect.xy, ddx * decal_data_block.data[decal_index].emission_rect.zw, ddy * decal_data_block.data[decal_index].emission_rect.zw).xyz) * decal_data_block.data[decal_index].modulate.rgb * decal_data_block.data[decal_index].emission_energy * fade;
#else
			emission += srgb_to_linear(textureLod(decal_atlas, uv_local.xz * decal_data_block.data[decal_index].emission_rect.zw + decal_data_block.data[decal_index].emission_rect.xy, 0.0).xyz) * decal_data_block.data[decal_index].modulate.rgb * decal_data_block.data[decal_index].emission_energy * fade;
#endif // USE_DECAL_MIPMAPS
		}
	}
#endif //!USE_DECALS

#if defined(NORMAL_USED) && !defined(MODE_UNSHADED) && !defined(RENDER_MATERIAL)
	if (scene_data_block.data.roughness_limiter_amount > 0.0) {
		// Specular anti-aliasing, as in Forward+ and Mobile.
		// https://www.jp.square-enix.com/tech/library/pdf/ImprovedGeometricSpecularAA.pdf
		vec3 dndu = dFdx(normal), dndv = dFdy(normal);
		float variance = scene_data_block.data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
		float kernel_roughness2 = min(2.0 * variance, scene_data_block.data.roughness_limiter_limit);
		roughness = sqrt(min(1.0, roughness * roughness + kernel_roughness2));
	}
#endif

	// TODO Backlight and transmittance when used
#ifndef MODE_UNSHADED
	// Micro shadows read the material's own AO, before AO_LIGHT_AFFECT, as HDRP does.
	float micro_shadow_ao = ao;

#ifdef USE_SSAO
	vec2 ssao_uv = gl_FragCoord.xy * scene_data_block.data.screen_pixel_size;
#ifdef USE_MULTIVIEW
	// The views are side by side in the SSAO texture, MAX_VIEWS (2) of them: the only view count above 1 there is.
	ssao_uv.x = (ssao_uv.x + float(ViewIndex)) / float(MAX_VIEWS);
#endif
	float ssao = textureLod(ssao_buffer, ssao_uv, 0.0).r;
	// As Forward+: the ambient light takes the darker of the two occlusions; direct light only as far as the affects say.
	float ssao_direct_affect = mix(ao_light_affect, max(ao_light_affect, ssao_light_affect), ssao_ao_channel_affect);
#ifdef BASE_PASS
	ao = min(ao, ssao);
	ao_light_affect = ssao_direct_affect;
#else
	// An additive pass is all direct light.
	ao = min(ao, mix(1.0, ssao, ssao_direct_affect));
#endif // BASE_PASS
#endif // USE_SSAO

#ifdef USE_LIGHT_PROJECTOR
	light_projector_ddx = dFdx(vertex);
	light_projector_ddy = dFdy(vertex);
#endif

	vec3 f0 = F0(metallic, specular, albedo);
	vec3 specular_light = vec3(0.0, 0.0, 0.0);
	vec3 lightmap_specular_light = vec3(0.0);
	vec3 diffuse_light = vec3(0.0, 0.0, 0.0);
	vec3 ambient_light = vec3(0.0, 0.0, 0.0);

#if defined(LIGHT_IRIDESCENCE_USED) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_DEPTH)
	iridescence_setup(iridescence, iridescence_ior, iridescence_thickness, f0, dot(normal, view));
#endif

#if !defined(BASE_PASS) && !defined(USE_VERTEX_LIGHTING) && defined(SPECULAR_SCHLICK_GGX) && !defined(DIFFUSE_TOON) && !defined(AMBIENT_LIGHT_DISABLED)
	// An additive pass has no reflections, but its light's highlight is scaled as the base pass's are.
#ifdef LIGHT_IRIDESCENCE_USED
	energy_compensation = get_energy_compensation(mix(f0, iridescence_fresnel, iridescence_amount), env_brdf_white(roughness, clamp(dot(normal, view), 0.0, 1.0)));
#else
	energy_compensation = get_energy_compensation(f0, env_brdf_white(roughness, clamp(dot(normal, view), 0.0, 1.0)));
#endif
#endif

#if defined(LIGHT_CLEARCOAT_LAYER_USED) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_DEPTH)
	cc_layer_absorption = pow(max(srgb_to_linear(clearcoat_tint), vec3(1e-4)), vec3(max(clearcoat_thickness, 0.0)));
	{
		// A rough coat blurs what is under it: OpenPBR's roughening, r' = (r^4 + 2 r_coat^4)^(1/4), as Forward+.
		float coat_alpha = mix(0.001, 0.1, clearcoat_roughness);
		float r2 = roughness * roughness;
		float widened = sqrt(sqrt(min(1.0, r2 * r2 + 2.0 * coat_alpha * coat_alpha)));
		roughness = mix(roughness, widened, clearcoat);
	}
#endif // LIGHT_CLEARCOAT_LAYER_USED

#if defined(LIGHT_SHEEN_USED) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_DEPTH)
	{
		sheen_reflectance = clamp(srgb_to_linear(sheen_color) * sheen, vec3(0.0), vec3(1.0));
		float r = clamp(sheen_roughness, 0.07, 1.0);
		sheen_alpha = r * r;
		float sheen_e = sheen_directional_albedo(clamp(dot(normal, view), 1e-4, 1.0), r);
		sheen_norm = min(1.0, 1.0 / sheen_e);
		sheen_view_albedo = min(sheen_e, 1.0);
	}
#endif

#if defined(DIFFUSE_ENERGY_PRESERVATION) && !defined(DIFFUSE_TOON) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_DEPTH)
	// Diffuse energy preservation: what the specular lobe reflects is not there for the diffuse one, so both diffuse parts
	// are scaled by 1 - E_spec. E_spec is the directional albedo of the dielectric's specular lobe for this view, computed as
	// the reflections are: the split sum's two terms (Karis, "Real Shading in Unreal Engine 4", SIGGRAPH 2013 course), times
	// the multiple scattering compensation (Filament documentation, "Energy loss in specular reflectance"). Metals have no
	// diffuse part, so the dielectric's F0 alone is what counts.
	float diffuse_energy;
	{
		float dielectric_f0 = 0.16 * specular * specular;
		vec2 split_sum = env_brdf_approx(roughness, clamp(dot(normal, view), 0.0, 1.0));
		float f90 = clamp(50.0 * dielectric_f0, 0.0, 1.0);
		float e_spec = get_energy_compensation(vec3(dielectric_f0), split_sum.x + split_sum.y).x * (split_sum.x * dielectric_f0 + split_sum.y * f90);
		diffuse_energy = 1.0 - clamp(e_spec, 0.0, 1.0);
#ifdef LIGHT_IRIDESCENCE_USED
		diffuse_energy = mix(diffuse_energy, 1.0, iridescence_amount); // iridescence_base_scale() takes its place.
#endif
	}
#endif

#ifdef BASE_PASS
	/////////////////////// LIGHTING //////////////////////////////

#ifndef AMBIENT_LIGHT_DISABLED
#ifdef BENT_NORMAL_MAP_USED
	vec3 indirect_normal = bent_normal_vector;
#else
	vec3 indirect_normal = normal;
#endif // BENT_NORMAL_MAP_USED
	// IBL precalculations
	float ndotv = clamp(dot(indirect_normal, view), 0.0, 1.0);
	vec3 F = f0 + (max(vec3(1.0 - roughness), f0) - f0) * pow(1.0 - ndotv, 5.0);

#ifdef USE_RADIANCE_MAP
	if (scene_data_block.data.use_reflection_cubemap) {
#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		vec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		vec3 anisotropic_tangent = cross(anisotropic_direction, view);
		vec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		vec3 bent_normal = normalize(mix(indirect_normal, anisotropic_normal, abs(anisotropy) * clamp(5.0 * roughness, 0.0, 1.0)));
		vec3 ref_vec = reflect(-view, bent_normal);
#else
		vec3 ref_vec = reflect(-view, indirect_normal);
#endif
		ref_vec = mix(ref_vec, indirect_normal, roughness * roughness);
		float horizon = min(1.0 + dot(ref_vec, indirect_normal), 1.0);
		ref_vec = mat3(scene_data_block.data.radiance_inverse_xform) * ref_vec;
		specular_light = radiance_decode(textureLod(radiance_map, ref_vec, sqrt(roughness) * SKY_ROUGHNESS_MAX_LOD).rgb);
		specular_light *= scene_data_block.data.IBL_exposure_normalization;
		specular_light *= horizon * horizon;
		specular_light *= scene_data_block.data.ambient_light_color_energy.a;
	}
#endif // USE_RADIANCE_MAP
	// A plain background color is reflected with no sky, so with no radiance map either. Never set with the cubemap.
	if (scene_data_block.data.use_reflection_color) {
		specular_light = scene_data_block.data.reflection_color.rgb;
		specular_light *= scene_data_block.data.ambient_light_color_energy.a;
	}

	// Calculate Reflection probes
#ifndef DISABLE_REFLECTION_PROBE
	vec4 ambient_accum = vec4(0.0);
	{
		vec4 reflection_accum = vec4(0.0);

		vec3 probe_ref_vec = reflect(-view, indirect_normal);
		probe_ref_vec = normalize(mix(probe_ref_vec, indirect_normal, roughness * roughness * roughness * roughness));

#ifdef REFLECTION_PROBE_ARRAY
		for (uint i = 0u; i < refprobe_slots.z; i++) {
			if (reflection_accum.a >= 1.0 && ambient_accum.a >= 1.0) {
				break;
			}
			uint slot = (refprobe_slots[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu;
			reflection_process(float(slot), probe_ref_vec, indirect_normal, vertex_interp, reflection_probes[slot].local_matrix,
					reflection_probes[slot].box_project_pad.x > 0.5, reflection_probes[slot].box_extents_intensity.xyz, reflection_probes[slot].box_offset_blend_distance.xyz,
					reflection_probes[slot].box_extents_intensity.w, reflection_probes[slot].box_offset_blend_distance.w, int(reflection_probes[slot].ambient_color_mode.w), vec4(reflection_probes[slot].ambient_color_mode.rgb, 1.0),
					roughness, reflection_accum, ambient_accum);
		}
#else
#ifdef VARIANTS_PER_VIEW
		if (refprobe_count > 0u) {
#endif
			reflection_process(refprobe1_texture, probe_ref_vec, indirect_normal, vertex_interp, refprobe1_local_matrix,
					refprobe1_use_box_project, refprobe1_box_extents, refprobe1_box_offset,
					refprobe1_intensity, refprobe1_blend_distance, refprobe1_ambient_mode, refprobe1_ambient_color,
					roughness, reflection_accum, ambient_accum);
#ifdef VARIANTS_PER_VIEW
		}
#endif

#ifdef SECOND_REFLECTION_PROBE

#ifdef VARIANTS_PER_VIEW
		if (refprobe_count > 1u) {
#endif
			reflection_process(refprobe2_texture, probe_ref_vec, indirect_normal, vertex_interp, refprobe2_local_matrix,
					refprobe2_use_box_project, refprobe2_box_extents, refprobe2_box_offset,
					refprobe2_intensity, refprobe2_blend_distance, refprobe2_ambient_mode, refprobe2_ambient_color,
					roughness, reflection_accum, ambient_accum);
#ifdef VARIANTS_PER_VIEW
		}
#endif

#endif // SECOND_REFLECTION_PROBE
#endif // REFLECTION_PROBE_ARRAY

		if (reflection_accum.a > 0.0) {
			// What the probes leave uncovered is the sky's.
			specular_light = reflection_accum.rgb + specular_light * max(0.0, 1.0 - reflection_accum.a);
		}
	}
#endif // DISABLE_REFLECTION_PROBE

#ifdef LIGHT_CLEARCOAT_LAYER_USED
	// The coat's own reflection, sky and probes. A coat without the layer properties has none in this renderer.
	vec3 cc_specular_light = vec3(0.0);
	{
		float coat_alpha = mix(0.001, 0.1, clearcoat_roughness);
		vec3 cc_ref_vec = normalize(mix(reflect(-view, clearcoat_normal), clearcoat_normal, coat_alpha));
#ifdef USE_RADIANCE_MAP
		if (scene_data_block.data.use_reflection_cubemap) {
			cc_specular_light = radiance_decode(textureLod(radiance_map, mat3(scene_data_block.data.radiance_inverse_xform) * cc_ref_vec, sqrt(coat_alpha) * SKY_ROUGHNESS_MAX_LOD).rgb);
			cc_specular_light *= scene_data_block.data.IBL_exposure_normalization * scene_data_block.data.ambient_light_color_energy.a;
		}
#endif // USE_RADIANCE_MAP
		if (scene_data_block.data.use_reflection_color) {
			cc_specular_light = scene_data_block.data.reflection_color.rgb * scene_data_block.data.ambient_light_color_energy.a;
		}
#ifndef DISABLE_REFLECTION_PROBE
		vec4 cc_reflection_accum = vec4(0.0);
		vec4 cc_unused_ambient = vec4(0.0, 0.0, 0.0, 1.0);
#ifdef REFLECTION_PROBE_ARRAY
		for (uint i = 0u; i < refprobe_slots.z && cc_reflection_accum.a < 1.0; i++) {
			uint slot = (refprobe_slots[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu;
			reflection_process(float(slot), cc_ref_vec, clearcoat_normal, vertex_interp, reflection_probes[slot].local_matrix,
					reflection_probes[slot].box_project_pad.x > 0.5, reflection_probes[slot].box_extents_intensity.xyz, reflection_probes[slot].box_offset_blend_distance.xyz,
					reflection_probes[slot].box_extents_intensity.w, reflection_probes[slot].box_offset_blend_distance.w, int(reflection_probes[slot].ambient_color_mode.w), vec4(reflection_probes[slot].ambient_color_mode.rgb, 1.0),
					coat_alpha, cc_reflection_accum, cc_unused_ambient);
		}
#else
#ifdef VARIANTS_PER_VIEW
		if (refprobe_count > 0u) {
#endif
			reflection_process(refprobe1_texture, cc_ref_vec, clearcoat_normal, vertex_interp, refprobe1_local_matrix,
					refprobe1_use_box_project, refprobe1_box_extents, refprobe1_box_offset,
					refprobe1_intensity, refprobe1_blend_distance, refprobe1_ambient_mode, refprobe1_ambient_color,
					coat_alpha, cc_reflection_accum, cc_unused_ambient);
#ifdef VARIANTS_PER_VIEW
		}
#endif
#ifdef SECOND_REFLECTION_PROBE
#ifdef VARIANTS_PER_VIEW
		if (refprobe_count > 1u) {
#endif
			reflection_process(refprobe2_texture, cc_ref_vec, clearcoat_normal, vertex_interp, refprobe2_local_matrix,
					refprobe2_use_box_project, refprobe2_box_extents, refprobe2_box_offset,
					refprobe2_intensity, refprobe2_blend_distance, refprobe2_ambient_mode, refprobe2_ambient_color,
					coat_alpha, cc_reflection_accum, cc_unused_ambient);
#ifdef VARIANTS_PER_VIEW
		}
#endif
#endif // SECOND_REFLECTION_PROBE
#endif // REFLECTION_PROBE_ARRAY
		if (cc_reflection_accum.a > 0.0) {
			cc_specular_light = cc_reflection_accum.rgb + cc_specular_light * max(0.0, 1.0 - cc_reflection_accum.a);
		}
#endif // DISABLE_REFLECTION_PROBE
	}
#endif // LIGHT_CLEARCOAT_LAYER_USED

#if defined(CUSTOM_RADIANCE_USED)
	specular_light = mix(specular_light, custom_radiance.rgb, custom_radiance.a);
#endif // CUSTOM_RADIANCE_USED

#if !defined(USE_LIGHTMAP) && !defined(USE_LIGHTMAP_CAPTURE)
	//lightmap overrides everything
	if (scene_data_block.data.use_ambient_light) {
		ambient_light = scene_data_block.data.ambient_light_color_energy.rgb;

#ifdef USE_RADIANCE_MAP
		if (scene_data_block.data.use_ambient_cubemap) {
			vec3 n = mat3(scene_data_block.data.radiance_inverse_xform) * indirect_normal;
			// Evaluated from the nine coefficients rather than read from the roughest mipmap: no cube map read.
			vec3 cubemap_ambient = scene_data_block.data.sky_ambient_sh[0].rgb +
					scene_data_block.data.sky_ambient_sh[1].rgb * n.y +
					scene_data_block.data.sky_ambient_sh[2].rgb * n.z +
					scene_data_block.data.sky_ambient_sh[3].rgb * n.x +
					scene_data_block.data.sky_ambient_sh[4].rgb * (n.x * n.y) +
					scene_data_block.data.sky_ambient_sh[5].rgb * (n.y * n.z) +
					scene_data_block.data.sky_ambient_sh[6].rgb * (3.0 * n.z * n.z - 1.0) +
					scene_data_block.data.sky_ambient_sh[7].rgb * (n.x * n.z) +
					scene_data_block.data.sky_ambient_sh[8].rgb * (n.x * n.x - n.y * n.y);
			// A small, very bright sun can make the far side ring below zero.
			cubemap_ambient = max(cubemap_ambient, vec3(0.0));
			cubemap_ambient *= scene_data_block.data.IBL_exposure_normalization;
			ambient_light = mix(ambient_light, cubemap_ambient * scene_data_block.data.ambient_light_color_energy.a, scene_data_block.data.ambient_color_sky_mix);
		}
#endif // USE_RADIANCE_MAP
	}

#ifndef DISABLE_REFLECTION_PROBE
	// As Forward+, a probe's ambient light applies even where the environment's is disabled. It also keeps the specular
	// occlusion below, which goes by the ambient light, from hiding the probe's reflections.
	if (ambient_accum.a > 0.0) {
		ambient_light = ambient_accum.rgb + ambient_light * max(0.0, 1.0 - ambient_accum.a);
	}
#endif // DISABLE_REFLECTION_PROBE
#endif // !USE_LIGHTMAP && !USE_LIGHTMAP_CAPTURE

#if defined(CUSTOM_IRRADIANCE_USED)
	ambient_light = mix(ambient_light, custom_irradiance.rgb, custom_irradiance.a);
#endif // CUSTOM_IRRADIANCE_USED

#ifndef DISABLE_LIGHTMAP
#ifdef USE_LIGHTMAP_CAPTURE
	{
		// The world normal.
		vec3 wnormal = mat3(scene_data_block.data.inv_view_matrix) * indirect_normal;

		// The SH coefficients used for evaluating diffuse data from SH probes.
		const float c0 = 0.886227; // l0				sqrt(1.0/(4.0*PI)) 	* PI
		const float c1 = 1.023327; // l1				sqrt(3.0/(4.0*PI)) 	* PI*2.0/3.0
		const float c2 = 0.858086; // l2n2, l2n1, l2p1	sqrt(15.0/(4.0*PI)) * PI*1.0/4.0
		const float c3 = 0.247708; // l20				sqrt(5.0/(16.0*PI)) * PI*1.0/4.0
		const float c4 = 0.429043; // l2p2				sqrt(15.0/(16.0*PI))* PI*1.0/4.0

		ambient_light += (c0 * lightmap_captures[0].rgb +
				c1 * lightmap_captures[1].rgb * wnormal.y +
				c1 * lightmap_captures[2].rgb * wnormal.z +
				c1 * lightmap_captures[3].rgb * wnormal.x +
				c2 * lightmap_captures[4].rgb * wnormal.x * wnormal.y +
				c2 * lightmap_captures[5].rgb * wnormal.y * wnormal.z +
				c3 * lightmap_captures[6].rgb * (3.0 * wnormal.z * wnormal.z - 1.0) +
				c2 * lightmap_captures[7].rgb * wnormal.x * wnormal.z +
				c4 * lightmap_captures[8].rgb * (wnormal.x * wnormal.x - wnormal.y * wnormal.y));
	}
#else
#ifdef USE_LIGHTMAP
	{
		vec3 uvw;
		uvw.xy = uv2 * lightmap_uv_scale.zw + lightmap_uv_scale.xy;
		uvw.z = float(lightmap_slice);

#ifdef USE_SH_LIGHTMAP
		uvw.z *= 4.0; // SH textures use 4 times more data.

#ifdef LIGHTMAP_BICUBIC_FILTER
		vec3 lm_light_l0 = textureArray_bicubic(lightmap_textures, uvw + vec3(0.0, 0.0, 0.0), lightmap_texture_size).rgb;
		vec3 lm_light_l1n1 = (textureArray_bicubic(lightmap_textures, uvw + vec3(0.0, 0.0, 1.0), lightmap_texture_size).rgb - vec3(0.5)) * 2.0;
		vec3 lm_light_l1_0 = (textureArray_bicubic(lightmap_textures, uvw + vec3(0.0, 0.0, 2.0), lightmap_texture_size).rgb - vec3(0.5)) * 2.0;
		vec3 lm_light_l1p1 = (textureArray_bicubic(lightmap_textures, uvw + vec3(0.0, 0.0, 3.0), lightmap_texture_size).rgb - vec3(0.5)) * 2.0;
#else
		vec3 lm_light_l0 = textureLod(lightmap_textures, uvw + vec3(0.0, 0.0, 0.0), 0.0).rgb;
		vec3 lm_light_l1n1 = (textureLod(lightmap_textures, uvw + vec3(0.0, 0.0, 1.0), 0.0).rgb - vec3(0.5)) * 2.0;
		vec3 lm_light_l1_0 = (textureLod(lightmap_textures, uvw + vec3(0.0, 0.0, 2.0), 0.0).rgb - vec3(0.5)) * 2.0;
		vec3 lm_light_l1p1 = (textureLod(lightmap_textures, uvw + vec3(0.0, 0.0, 3.0), 0.0).rgb - vec3(0.5)) * 2.0;
#endif

		vec3 n = normalize(lightmap_normal_xform * indirect_normal);

		vec3 sh_light = lm_light_l0;
		sh_light += lm_light_l0 * lm_light_l1n1 * n.y * 4.0;
		sh_light += lm_light_l0 * lm_light_l1_0 * n.z * 4.0;
		sh_light += lm_light_l0 * lm_light_l1p1 * n.x * 4.0;
		sh_light *= lightmap_exposure_normalization;

		ambient_light += sh_light;

#ifdef USE_LIGHTMAP_SPECULAR
		// Fake specular light to create some direct light specular lobes for directional lightmaps.
		// https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc2018-precomputedgiobalilluminationinfrostbite.pdf (slides 66-71)
		const vec3 luminance_weights = vec3(0.2126, 0.7152, 0.0722);
		vec3 l1 = vec3(
				dot(lm_light_l0 * lm_light_l1p1, luminance_weights),
				dot(lm_light_l0 * lm_light_l1n1, luminance_weights),
				dot(lm_light_l0 * lm_light_l1_0, luminance_weights));
		float l1_len = length(l1);
		float l0_luminance = dot(lm_light_l0, luminance_weights);

		if (l1_len > 1e-5 && l0_luminance > 1e-5) {
			vec3 lightmap_direction = l1 / l1_len;
			vec3 L_view = normalize(lightmap_direction * lightmap_normal_xform);
			float NdotL = max(dot(normal, L_view), 0.0);

			if (NdotL > 1e-4) {
				vec3 specular_lightmap_normal = normalize(lightmap_normal_xform * normal);
				vec3 specular_irradiance = lm_light_l0;
				specular_irradiance += lm_light_l0 * lm_light_l1n1 * specular_lightmap_normal.y * 4.0;
				specular_irradiance += lm_light_l0 * lm_light_l1_0 * specular_lightmap_normal.z * 4.0;
				specular_irradiance += lm_light_l0 * lm_light_l1p1 * specular_lightmap_normal.x * 4.0;
				specular_irradiance *= lightmap_exposure_normalization;
				vec3 specular_light_color = max(specular_irradiance, vec3(0.0)) / max(NdotL, 0.1);

				vec3 f0 = F0(metallic, specular, albedo);

				vec3 diffuse_light_discarded = diffuse_light;
				float directionality = clamp(l1_len / l0_luminance, 0.0, 1.0);
				float specular_intensity = directionality * lightmap_specular_intensity * 2.0;

				light_compute(normal, L_view, view, 0.0, specular_light_color, true, 1.0, f0, roughness, metallic, specular_intensity, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
						backlight,
#endif
#ifdef LIGHT_RIM_USED
						rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
						clearcoat, clearcoat_roughness, normalize(normal_interp),
#endif
#ifdef LIGHT_ANISOTROPY_USED
						binormal, tangent, anisotropy,
#endif
						diffuse_light_discarded,
						lightmap_specular_light);
			}
		}
#endif // USE_LIGHTMAP_SPECULAR

#else
#ifdef LIGHTMAP_BICUBIC_FILTER
		ambient_light += textureArray_bicubic(lightmap_textures, uvw, lightmap_texture_size).rgb * lightmap_exposure_normalization;
#else
		ambient_light += textureLod(lightmap_textures, uvw, 0.0).rgb * lightmap_exposure_normalization;
#endif
#endif
	}
#endif // USE_LIGHTMAP
#endif // USE_LIGHTMAP_CAPTURE
#endif // !DISABLE_LIGHTMAP

	ambient_light *= ao;
#ifndef SPECULAR_OCCLUSION_DISABLED
#ifdef BENT_NORMAL_MAP_USED
	float cos_b = max(dot(reflect(-view, normal), bent_normal_vector), 0.0);
	float specular_occlusion = clamp((ao - (1.0 - cos_b)) / roughness, 0.0, 1.0);
	specular_occlusion = mix(specular_occlusion, cos_b * (1.0 - ao), roughness);
	specular_light *= specular_occlusion;
#else // BENT_NORMAL_MAP_USED
	float specular_occlusion = (ambient_light.r * 0.3 + ambient_light.g * 0.59 + ambient_light.b * 0.11) * 2.0; // Luminance of ambient light.
	specular_occlusion = min(specular_occlusion * 4.0, 1.0); // This multiplication preserves speculars on bright areas.

	float reflective_f = (1.0 - roughness) * metallic;
	// 10.0 is a magic number, it gives the intended effect in most scenarios.
	// Low enough for occlusion, high enough for reaction to lights and shadows.
	specular_occlusion = max(min(reflective_f * specular_occlusion * 10.0, 1.0), specular_occlusion);
	specular_light *= specular_occlusion;
#endif // BENT_NORMAL_MAP_USED
#endif // !SPECULAR_OCCLUSION_DISABLED
#ifdef LIGHT_SHEEN_USED
	sheen_irradiance = ambient_light;
#endif
	ambient_light *= albedo.rgb;

#endif // !AMBIENT_LIGHT_DISABLED

	// convert ao to direct light ao
	ao = mix(1.0, ao, ao_light_affect);
#ifndef AMBIENT_LIGHT_DISABLED
	{
#if defined(DIFFUSE_TOON)
		//simplify for toon, as
		specular_light *= specular * metallic * albedo * 2.0;
#else

		// scales the specular reflections, needs to be be computed before lighting happens,
		// but after environment, GI, and reflection probes are added
		float ndotv = clamp(dot(normal, view), 0.0, 1.0);
		vec2 env = env_brdf_approx(roughness, ndotv);
#ifdef LIGHT_IRIDESCENCE_USED
		// The film's term stands for both F0 and F90, so the split sum's total is what reflects it.
		vec3 irid_ms_f0 = mix(f0, iridescence_fresnel, iridescence_amount);
		specular_light *= get_energy_compensation(irid_ms_f0, env.x + env.y) * mix(env.x * f0 + env.y * clamp(50.0 * f0.g, metallic, 1.0), iridescence_fresnel * (env.x + env.y), iridescence_amount);
		energy_compensation = get_energy_compensation(irid_ms_f0, env_brdf_white(roughness, ndotv));
#else
		specular_light *= get_energy_compensation(f0, env.x + env.y) * (env.x * f0 + env.y * clamp(50.0 * f0.g, metallic, 1.0));
		energy_compensation = get_energy_compensation(f0, env_brdf_white(roughness, ndotv));
#endif
#ifdef LIGHT_CLEARCOAT_LAYER_USED
		{
			// What is under the coat is seen in and out through it, and the coat's reflection lies over it.
			float cc_ndotv = clamp(dot(clearcoat_normal, view), 1e-4, 1.0);
			float cc_entry = cc_layer_entry(cc_ndotv, clearcoat);
			float cc_path = cc_layer_path(cc_ndotv);
			ambient_light *= cc_entry * CC_LAYER_DIFFUSE_ENTRY(clearcoat) * cc_layer_tint(cc_path + CC_LAYER_DIFFUSE_PATH, clearcoat);
			specular_light *= cc_entry * cc_entry * cc_layer_tint(2.0 * cc_path, clearcoat);
			specular_light += cc_specular_light * (1.0 - cc_entry);
#ifdef LIGHT_SHEEN_USED
			sheen_coat_attenuation = cc_entry;
			sheen_coat_ambient = cc_specular_light * (1.0 - cc_entry);
#endif
		}
#endif // LIGHT_CLEARCOAT_LAYER_USED
#endif
	}
#endif // !AMBIENT_LIGHT_DISABLED
	specular_light += lightmap_specular_light;
#ifdef USE_VERTEX_LIGHTING
#ifdef LIGHT_IRIDESCENCE_USED
	specular_light += specular_light_interp * mix(f0, iridescence_fresnel, iridescence_amount);
#else
	specular_light += specular_light_interp * f0;
#endif
	diffuse_light += diffuse_light_interp;
#else

#ifndef DISABLE_LIGHT_DIRECTIONAL
	for (uint i = uint(0); i < scene_data_block.data.directional_light_count; i++) {
		if (!bool(directional_lights[i].mask & layer_mask)) {
			continue;
		}
#if defined(USE_LIGHTMAP) && !defined(DISABLE_LIGHTMAP)
		if (bool(directional_lights[i].enabled_bake_mode & DIRECTIONAL_LIGHT_BAKE_STATIC)) {
			continue;
		}
#endif
		float micro_shadow_attenuation = 1.0;
		if (scene_data_block.data.micro_shadow_opacity > 0.0) {
			micro_shadow_attenuation = micro_shadow(micro_shadow_ao, dot(normal, normalize(directional_lights[i].direction)), scene_data_block.data.micro_shadow_opacity);
		}
#ifdef MAIN_LIGHT_VISIBILITY_USED
		if (i == uint(0) && scene_data_block.data.directional_shadow_count == uint(0)) {
			micro_shadow_attenuation *= main_light_visibility;
		}
#endif // MAIN_LIGHT_VISIBILITY_USED
		light_compute(normal, normalize(directional_lights[i].direction), normalize(view), directional_lights[i].size, directional_lights[i].color * directional_lights[i].energy, true, micro_shadow_attenuation, f0, roughness, metallic, directional_lights[i].specular, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal,
				tangent, anisotropy,
#endif
				diffuse_light,
				specular_light);
	}
#endif // !DISABLE_LIGHT_DIRECTIONAL

#ifndef DISABLE_LIGHT_OMNI
	for (uint i = 0u; i < MAX_FORWARD_LIGHTS; i++) {
		if (i >= omni_light_count) {
			break;
		}

		light_process_omni(object_light_index(i), vertex, view, normal, f0, roughness, metallic, 1.0, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, specular_light);
	}
#endif // !DISABLE_LIGHT_OMNI

#ifndef DISABLE_LIGHT_SPOT
	for (uint i = 0u; i < MAX_FORWARD_LIGHTS; i++) {
		if (i >= spot_light_count) {
			break;
		}

		light_process_spot(object_light_index(object_data[6].y + i), vertex, view, normal, f0, roughness, metallic, 1.0, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, specular_light);
	}
#endif // !DISABLE_LIGHT_SPOT

#ifndef DISABLE_LIGHT_AREA
	for (uint i = 0u; i < MAX_FORWARD_LIGHTS; i++) {
		if (i >= area_light_count) {
			break;
		}

		light_process_area(object_light_index(object_data[6].y + object_data[6].z + i), vertex, view, normal, f0, roughness, metallic, 1.0, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, specular_light);
	}
#endif // !DISABLE_LIGHT_AREA

#endif // !USE_VERTEX_LIGHTING
#endif // BASE_PASS
#endif // !MODE_UNSHADED

#endif // !MODE_RENDER_DEPTH

#if defined(USE_SHADOW_TO_OPACITY)
#ifndef MODE_RENDER_DEPTH
#ifndef MODE_UNSHADED
	alpha = min(alpha, clamp(length(ambient_light), 0.0, 1.0));
#else
	alpha = 0.0;
#endif

#if defined(ALPHA_SCISSOR_USED)
#ifdef RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // RENDER_MATERIAL
#endif // !ALPHA_SCISSOR_USED

#endif // !MODE_RENDER_DEPTH
#endif // USE_SHADOW_TO_OPACITY

#ifdef MODE_RENDER_DEPTH
#ifdef RENDER_SHADOWS_LINEAR
	// Linearize the depth buffer if rendering cubemap shadows.
	gl_FragDepth = (scene_data_block.data.z_far - (length(vertex) + scene_data_block.data.shadow_bias)) / scene_data_block.data.z_far;
#endif

// Nothing happens, so a tree-ssa optimizer will result in no fragment shader :)
#else // !MODE_RENDER_DEPTH

#ifdef DEPTH_USED
	// The depth pre-pass wrote this with another program, whose compiler may round the value differently (ANGLE does:
	// scattered holes). Two steps of the 24 bit buffer towards the camera, so the colour pass still passes its own test.
	gl_FragDepth += 1.2e-7;
#endif // DEPTH_USED

#ifdef RENDER_MATERIAL

	albedo_output_buffer.rgb = albedo;
	albedo_output_buffer.a = alpha;

	normal_output_buffer.rgb = normal * 0.5 + 0.5;
	normal_output_buffer.a = 0.0;

	orm_output_buffer.r = ao;
	orm_output_buffer.g = roughness;
	orm_output_buffer.b = metallic;
	// RenderingServer.BAKE_CHANNEL_ORM: what Forward+ and Mobile put here.
	orm_output_buffer.a = sss_strength;

	emission_output_buffer.rgb = emission;
	emission_output_buffer.a = 0.0;
#else // !RENDER_MATERIAL
/* SHADOWED LIGHTS */
// Every light of a pass is summed in linear light, before its one tone map and encode. With one light to a pass (vertex lit
// materials, and lights past the base pass's texture units) it is computed aside, as its shadow
// scales a vertex lit sum: the first pass adds it back below, a later one outputs it alone, without its alpha.
#ifdef USE_ADDITIVE_LIGHTING
	vec3 unshadowed_diffuse = diffuse_light;
	vec3 unshadowed_specular = specular_light;
	float unshadowed_alpha = alpha;
	diffuse_light = vec3(0.0);
	specular_light = vec3(0.0);

#ifdef USE_VERTEX_LIGHTING
	diffuse_light = additive_diffuse_light_interp;
#ifdef LIGHT_IRIDESCENCE_USED
	specular_light = additive_specular_light_interp * mix(f0, iridescence_fresnel, iridescence_amount);
#else
	specular_light = additive_specular_light_interp * f0;
#endif
#endif // USE_VERTEX_LIGHTING
#endif // USE_ADDITIVE_LIGHTING

#ifdef SUN_SHADOW_USED

#ifndef SHADOWS_DISABLED
// Baked shadowmasks
#ifdef USE_LIGHTMAP
	float shadowmask = 1.0f;

	if (lightmap_shadowmask_mode != SHADOWMASK_MODE_NONE) {
		vec3 uvw;
		uvw.xy = uv2 * lightmap_uv_scale.zw + lightmap_uv_scale.xy;
		uvw.z = float(lightmap_slice);

#ifdef LIGHTMAP_BICUBIC_FILTER
		shadowmask = textureArray_bicubic(shadowmask_textures, uvw, lightmap_texture_size).x;
#else
		shadowmask = textureLod(shadowmask_textures, uvw, 0.0).x;
#endif
	}
#endif //USE_LIGHTMAP

	float directional_shadow = 1.0;

#ifdef USE_LIGHTMAP
	if (lightmap_shadowmask_mode != SHADOWMASK_MODE_ONLY) {
#endif

// Orthogonal shadows
#if !defined(LIGHT_USE_PSSM2) && !defined(LIGHT_USE_PSSM4)
		directional_shadow = sample_sun_shadow(directional_shadow_atlas, directional_shadows[directional_shadow_index].shadow_filter_step, shadow_coord);
#endif // !defined(LIGHT_USE_PSSM2) && !defined(LIGHT_USE_PSSM4)

// PSSM shadows: pick the split from the depth first and filter only that one, plus the next one inside the blend band.
#if defined(LIGHT_USE_PSSM2) || defined(LIGHT_USE_PSSM4)
		float depth_z = -vertex.z;
		vec4 light_split_offsets = directional_shadows[directional_shadow_index].shadow_split_offsets;

#ifdef LIGHT_USE_PSSM4
		if (depth_z < light_split_offsets.w) {
#else
		if (depth_z < light_split_offsets.y) {
#endif // LIGHT_USE_PSSM4
			highp vec4 split_coord;
			float split_step = directional_shadows[directional_shadow_index].shadow_filter_step;
#ifdef LIGHT_USE_PSSM_BLEND
			highp vec4 next_coord = vec4(0.0);
			float pssm_blend = 0.0;
#endif // LIGHT_USE_PSSM_BLEND

#ifdef LIGHT_USE_PSSM4
			if (depth_z < light_split_offsets.y) {
#endif // LIGHT_USE_PSSM4
				if (depth_z < light_split_offsets.x) {
					split_coord = shadow_coord;
#ifdef LIGHT_USE_PSSM_BLEND
					next_coord = shadow_coord2;
					pssm_blend = smoothstep(light_split_offsets.x * 0.9, light_split_offsets.x, depth_z);
#endif // LIGHT_USE_PSSM_BLEND
				} else {
					split_coord = shadow_coord2;
#ifndef LIGHT_USE_PSSM_BLEND
					split_step *= light_split_offsets.x / light_split_offsets.y;
#endif // LIGHT_USE_PSSM_BLEND
#if defined(LIGHT_USE_PSSM4) && defined(LIGHT_USE_PSSM_BLEND)
					next_coord = shadow_coord3;
					pssm_blend = smoothstep(light_split_offsets.y * 0.9, light_split_offsets.y, depth_z);
#endif // defined(LIGHT_USE_PSSM4) && defined(LIGHT_USE_PSSM_BLEND)
				}
#ifdef LIGHT_USE_PSSM4
			} else {
				if (depth_z < light_split_offsets.z) {
					split_coord = shadow_coord3;
#ifndef LIGHT_USE_PSSM_BLEND
					split_step *= light_split_offsets.x / light_split_offsets.z;
#endif // LIGHT_USE_PSSM_BLEND
#ifdef LIGHT_USE_PSSM_BLEND
					next_coord = shadow_coord4;
					pssm_blend = smoothstep(light_split_offsets.z * 0.9, light_split_offsets.z, depth_z);
#endif // LIGHT_USE_PSSM_BLEND
				} else {
					split_coord = shadow_coord4;
#ifndef LIGHT_USE_PSSM_BLEND
					split_step *= light_split_offsets.x / light_split_offsets.w;
#endif // LIGHT_USE_PSSM_BLEND
				}
			}
#endif // LIGHT_USE_PSSM4

			directional_shadow = sample_sun_shadow(directional_shadow_atlas, split_step, split_coord);
#ifdef LIGHT_USE_PSSM_BLEND
			if (pssm_blend > 0.0) {
				directional_shadow = mix(directional_shadow, sample_sun_shadow(directional_shadow_atlas, split_step, next_coord), pssm_blend);
			}
#endif // LIGHT_USE_PSSM_BLEND
		}
#endif // defined(LIGHT_USE_PSSM2) || defined(LIGHT_USE_PSSM4)

#ifdef USE_LIGHTMAP
		if (lightmap_shadowmask_mode == SHADOWMASK_MODE_REPLACE) {
			directional_shadow = mix(directional_shadow, shadowmask, smoothstep(directional_shadows[directional_shadow_index].fade_from, directional_shadows[directional_shadow_index].fade_to, vertex.z));
		} else if (lightmap_shadowmask_mode == SHADOWMASK_MODE_OVERLAY) {
			directional_shadow = shadowmask * mix(directional_shadow, 1.0, smoothstep(directional_shadows[directional_shadow_index].fade_from, directional_shadows[directional_shadow_index].fade_to, vertex.z));
		} else {
#endif
			directional_shadow = mix(directional_shadow, 1.0, smoothstep(directional_shadows[directional_shadow_index].fade_from, directional_shadows[directional_shadow_index].fade_to, vertex.z));
#ifdef USE_LIGHTMAP
		}

	} else { // lightmap_shadowmask_mode == SHADOWMASK_MODE_ONLY
		directional_shadow = shadowmask;
	}
#endif

	directional_shadow = mix(1.0, directional_shadow, directional_lights[directional_shadow_index].shadow_opacity);

#else
	float directional_shadow = 1.0f;
#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING
	if (scene_data_block.data.micro_shadow_opacity > 0.0) {
		directional_shadow *= micro_shadow(micro_shadow_ao, dot(normal, normalize(directional_lights[directional_shadow_index].direction)), scene_data_block.data.micro_shadow_opacity);
	}
#endif

#if defined(DEBUG_DRAW_PSSM_SPLITS) && !defined(SHADOWS_DISABLED)
	// The "PSSM splits" debug view, as the RenderingDevice renderers draw it: where this light is shadowed, the colour of
	// the split which shadows it.
	vec3 split_tint = vec3(1.0, 1.0, 0.0);
	if (-vertex.z < directional_shadows[directional_shadow_index].shadow_split_offsets.x) {
		split_tint = vec3(1.0, 0.0, 0.0);
	} else if (-vertex.z < directional_shadows[directional_shadow_index].shadow_split_offsets.y) {
		split_tint = vec3(0.0, 1.0, 0.0);
	} else if (-vertex.z < directional_shadows[directional_shadow_index].shadow_split_offsets.z) {
		split_tint = vec3(0.0, 0.0, 1.0);
	}
	split_tint = mix(split_tint, vec3(1.0), directional_shadow);
	directional_shadow = 1.0;
#endif

#ifndef USE_VERTEX_LIGHTING
#if defined(DEBUG_DRAW_PSSM_SPLITS) && !defined(SHADOWS_DISABLED)
	vec3 diffuse_before_sun = diffuse_light;
	vec3 specular_before_sun = specular_light;
#endif
#ifdef MAIN_LIGHT_VISIBILITY_USED
	if (directional_shadow_index == uint(MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS - 1)) {
		directional_shadow *= main_light_visibility;
	}
#endif // MAIN_LIGHT_VISIBILITY_USED
	if (bool(directional_lights[directional_shadow_index].mask & layer_mask)) {
		light_compute(normal, normalize(directional_lights[directional_shadow_index].direction), normalize(view), directional_lights[directional_shadow_index].size, directional_lights[directional_shadow_index].color * directional_lights[directional_shadow_index].energy, true, directional_shadow, f0, roughness, metallic, directional_lights[directional_shadow_index].specular, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal,
				tangent, anisotropy,
#endif
				diffuse_light,
				specular_light);
	}
#if defined(DEBUG_DRAW_PSSM_SPLITS) && !defined(SHADOWS_DISABLED)
	diffuse_light = diffuse_before_sun + (diffuse_light - diffuse_before_sun) * split_tint;
	specular_light = specular_before_sun + (specular_light - specular_before_sun) * split_tint;
#endif
#else // USE_VERTEX_LIGHTING
	// Just apply shadows to vertex lighting.
	diffuse_light *= directional_shadow;
	specular_light *= directional_shadow;
#if defined(DEBUG_DRAW_PSSM_SPLITS) && !defined(SHADOWS_DISABLED)
	diffuse_light *= split_tint;
	specular_light *= split_tint;
#endif
#endif // !USE_VERTEX_LIGHTING
#endif // SUN_SHADOW_USED

#ifdef ADDITIVE_OMNI
	float omni_shadow = 1.0f;
#ifndef SHADOWS_DISABLED
	highp vec3 light_ray = (positional_shadows[positional_shadow_index].shadow_matrix * vec4(positional_shadow_position(positional_shadow_index), 1.0)).xyz;
	// The depth compared is the offset point's, unlike Forward+'s: the cube filter needs that much to keep off the floor.
	omni_shadow = sample_omni_shadow(omni_shadow_texture, light_ray, 1.0 - length(light_ray) * omni_lights[omni_light_index].inv_radius, positional_shadows[positional_shadow_index].shadow_filter_step);
	omni_shadow = mix(1.0, omni_shadow, omni_lights[omni_light_index].shadow_opacity);
#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING
	light_process_omni(omni_light_index, vertex, view, normal, f0, roughness, metallic, omni_shadow, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_RIM_USED
			rim,
			rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif
			diffuse_light, specular_light);
#else
	// Just apply shadows to vertex lighting.
	diffuse_light *= omni_shadow;
	specular_light *= omni_shadow;
#endif // !USE_VERTEX_LIGHTING
#endif // ADDITIVE_OMNI

#ifdef ADDITIVE_SPOT
	float spot_shadow = 1.0f;
#ifndef SHADOWS_DISABLED
	spot_shadow = sample_shadow(spot_shadow_texture, positional_shadows[positional_shadow_index].shadow_filter_step,
			positional_shadows[positional_shadow_index].shadow_matrix * vec4(positional_shadow_position(positional_shadow_index), 1.0));
	spot_shadow = mix(1.0, spot_shadow, spot_lights[spot_light_index].shadow_opacity);
#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING
	light_process_spot(spot_light_index, vertex, view, normal, f0, roughness, metallic, spot_shadow, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_RIM_USED
			rim,
			rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_RIM_USED
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif
			diffuse_light, specular_light);
#else
	// Just apply shadows to vertex lighting.
	diffuse_light *= spot_shadow;
	specular_light *= spot_shadow;
#endif // !USE_VERTEX_LIGHTING

#endif // ADDITIVE_SPOT

// The base pass's shadowed omni and spot lights (task 845). Vertex lit materials keep a pass for each.
#if BASE_OMNI_SHADOW_COUNT > 0
	for (uint i = 0u; i < uint(BASE_OMNI_SHADOW_COUNT); i++) {
		uint light_index = base_omni_shadow_lights[i].x;
		float shadow = 1.0;
#ifndef SHADOWS_DISABLED
		uint shadow_index = base_omni_shadow_lights[i].y;
		highp vec3 ray = (positional_shadows[shadow_index].shadow_matrix * vec4(positional_shadow_position(shadow_index), 1.0)).xyz;
		shadow = sample_base_omni_shadow(i, ray, 1.0 - length(ray) * omni_lights[light_index].inv_radius, positional_shadows[shadow_index].shadow_filter_step);
		shadow = mix(1.0, shadow, omni_lights[light_index].shadow_opacity);
#endif // SHADOWS_DISABLED
		light_process_omni(light_index, vertex, view, normal, f0, roughness, metallic, shadow, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, specular_light);
	}
#endif // BASE_OMNI_SHADOW_COUNT > 0
#if BASE_SPOT_SHADOW_COUNT > 0
	for (uint i = 0u; i < uint(BASE_SPOT_SHADOW_COUNT); i++) {
		uint light_index = base_spot_shadow_lights[i].x;
		float shadow = 1.0;
#ifndef SHADOWS_DISABLED
		uint shadow_index = base_spot_shadow_lights[i].y;
		shadow = sample_base_spot_shadow(i, positional_shadows[shadow_index].shadow_filter_step, positional_shadows[shadow_index].shadow_matrix * vec4(positional_shadow_position(shadow_index), 1.0));
		shadow = mix(1.0, shadow, spot_lights[light_index].shadow_opacity);
#endif // SHADOWS_DISABLED
		light_process_spot(light_index, vertex, view, normal, f0, roughness, metallic, shadow, albedo, alpha, screen_uv,
#ifdef LIGHT_BACKLIGHT_USED
				backlight,
#endif
#ifdef LIGHT_RIM_USED
				rim,
				rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
				clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
				binormal, tangent, anisotropy,
#endif
				diffuse_light, specular_light);
	}
#endif // BASE_SPOT_SHADOW_COUNT > 0

#ifdef USE_ADDITIVE_LIGHTING
	vec3 additive_diffuse = diffuse_light;
	vec3 additive_specular = specular_light;
	diffuse_light = unshadowed_diffuse;
	specular_light = unshadowed_specular;
#ifdef BASE_PASS
	// Added after the tone map and encode, a shadowed light came out brighter than it is. Its shadow to opacity alpha
	// stays too, as this pass writes the surface's.
	diffuse_light += additive_diffuse;
	specular_light += additive_specular;
#else
	alpha = unshadowed_alpha;
#endif // BASE_PASS
#endif // USE_ADDITIVE_LIGHTING

#ifdef BASE_PASS
#ifdef MODE_UNSHADED
	frag_color = vec4(albedo, alpha);
#else

	diffuse_light *= albedo;

	diffuse_light *= ao;
	specular_light *= ao;

	diffuse_light *= 1.0 - metallic;
	ambient_light *= 1.0 - metallic;

#if defined(DIFFUSE_OREN_NAYAR) && !defined(MODE_UNSHADED)
	// Sky and indirect light by the model's directional albedo rather than Lambert's (the albedo is in it already).
	ambient_light *= eon_ambient_albedo(albedo.rgb, clamp(dot(normal, view), float(0.0), float(1.0)), roughness);
#endif

#if defined(DIFFUSE_ENERGY_PRESERVATION) && !defined(DIFFUSE_TOON) && !defined(MODE_UNSHADED)
	ambient_light *= diffuse_energy;
// A light() function writes what it wants; without a specular highlight there is nothing to take from.
#if !defined(LIGHT_CODE_USED) && !defined(SPECULAR_DISABLED) && !defined(SPECULAR_TOON)
	diffuse_light *= diffuse_energy;
#endif
#endif
#ifdef LIGHT_IRIDESCENCE_USED
	diffuse_light *= iridescence_base_scale();
	ambient_light *= iridescence_base_scale();
#endif
#ifdef LIGHT_SHEEN_USED
	sheen_layer(ao, diffuse_light, ambient_light, specular_light);
#endif

	frag_color = vec4(diffuse_light + specular_light, alpha);
	frag_color.rgb += emission * scene_data_block.data.emissive_exposure_normalization + ambient_light;
#endif //!MODE_UNSHADED

#ifndef FOG_DISABLED
#if !defined(CUSTOM_FOG_USED) && !defined(DISABLE_FOG)
	if (scene_data_block.data.fog_enabled) {
		fog = fog_process(vertex);
	}
#endif // !CUSTOM_FOG_USED && !DISABLE_FOG

	frag_color.rgb = mix(frag_color.rgb, fog.rgb, fog.a);
#if defined(USE_VOLUMETRIC_FOG) && !defined(CUSTOM_FOG_USED)
	{
		vec4 volumetric = volumetric_fog_process(vertex);
		frag_color.rgb = frag_color.rgb * volumetric.a + volumetric.rgb;
	}
#endif
#endif // !FOG_DISABLED

#if defined(OUTPUT_LINEAR) && defined(APPLY_TONEMAPPING)
	// A reflection probe: the light as it is.
	frag_color.rgb = radiance_encode(frag_color.rgb);
#else
	frag_color.rgb *= exposure;
	frag_color.rgb = apply_white_balance(frag_color.rgb);
	// OUTPUT_LINEAR alone: the frame stays in linear light, and the post pass tonemaps and encodes it.
#ifndef OUTPUT_LINEAR
	// Tonemap before writing as we are writing to an sRGB framebuffer
#ifdef APPLY_TONEMAPPING
	frag_color.rgb = apply_tonemapping(frag_color.rgb);
#endif
	frag_color.rgb = linear_to_srgb(frag_color.rgb);
#endif // !OUTPUT_LINEAR
#endif // OUTPUT_LINEAR && APPLY_TONEMAPPING

#else // !BASE_PASS
	frag_color = vec4(0.0, 0.0, 0.0, alpha);
#endif // !BASE_PASS

/* ADDITIVE LIGHTING PASS */
#if defined(USE_ADDITIVE_LIGHTING) && !defined(BASE_PASS)
	diffuse_light = additive_diffuse;
	specular_light = additive_specular;

	diffuse_light *= albedo;
	diffuse_light *= ao;
	specular_light *= ao;
	diffuse_light *= 1.0 - metallic;
#if defined(DIFFUSE_ENERGY_PRESERVATION) && !defined(DIFFUSE_TOON) && !defined(LIGHT_CODE_USED) && !defined(SPECULAR_DISABLED) && !defined(SPECULAR_TOON)
	diffuse_light *= diffuse_energy;
#endif
#ifdef LIGHT_IRIDESCENCE_USED
	diffuse_light *= iridescence_base_scale();
#endif
#ifdef LIGHT_SHEEN_USED
	{
		vec3 no_ambient = vec3(0.0); // The base pass has the ambient light.
		sheen_irradiance = vec3(0.0);
		sheen_layer(ao, diffuse_light, no_ambient, specular_light);
	}
#endif
	vec3 additive_light_color = diffuse_light + specular_light;

#ifndef FOG_DISABLED
	// An added light only fades with the fog: the fog's color is already in the base pass.
#if !defined(CUSTOM_FOG_USED) && !defined(DISABLE_FOG)
	if (scene_data_block.data.fog_enabled) {
		fog.a = fog_amount_process(vertex, length(vertex));
	}
#endif // !CUSTOM_FOG_USED && !DISABLE_FOG

	additive_light_color *= (1.0 - fog.a);
#if defined(USE_VOLUMETRIC_FOG) && !defined(CUSTOM_FOG_USED)
	additive_light_color *= volumetric_fog_process(vertex).a;
#endif
#endif // !FOG_DISABLED

#if defined(OUTPUT_LINEAR) && defined(APPLY_TONEMAPPING)
	additive_light_color = radiance_encode(additive_light_color);
#else
	additive_light_color *= exposure;
	additive_light_color = apply_white_balance(additive_light_color);
#ifndef OUTPUT_LINEAR
	// Tonemap before writing as we are writing to an sRGB framebuffer
#ifdef APPLY_TONEMAPPING
	additive_light_color = apply_tonemapping(additive_light_color);
#endif
	additive_light_color = linear_to_srgb(additive_light_color);
#endif // !OUTPUT_LINEAR
#endif // OUTPUT_LINEAR && APPLY_TONEMAPPING

	frag_color.rgb += additive_light_color;
#endif // USE_ADDITIVE_LIGHTING && !BASE_PASS

#ifndef BLEND_MUL
	// Multiply blending reads a destination that is already scaled by luminance_multiplier
	frag_color.rgb *= scene_data_block.data.luminance_multiplier;
#endif // !BLEND_MUL
#endif // !RENDER_MATERIAL
#endif // !MODE_RENDER_DEPTH

#ifdef PREMUL_ALPHA_USED
	frag_color.rgb *= premul_alpha;
#endif // PREMUL_ALPHA_USED
#endif // !RENDER_MOTION_VECTORS

#if defined(RENDER_MOTION_VECTORS)
	// These motion vectors are in NDC space (as opposed to screen space) to fit the OpenXR XR_FB_space_warp specification.
	// https://registry.khronos.org/OpenXR/specs/1.0/html/xrspec.html#XR_FB_space_warp

	vec3 ndc = clip_position.xyz / clip_position.w;
	vec3 prev_ndc = prev_clip_position.xyz / prev_clip_position.w;
	motion_vectors = vec4(ndc - prev_ndc, 0.0);
#endif // RENDER_MOTION_VECTORS
}
