/* clang-format off */
#[modes]

mode_background =
mode_cubemap = #define USE_CUBEMAP_PASS

#[specializations]

USE_MULTIVIEW = false
USE_INVERTED_Y = true
APPLY_TONEMAPPING = true
USE_QUARTER_RES_PASS = false
USE_HALF_RES_PASS = false
OUTPUT_LINEAR = false
USE_VOLUMETRIC_FOG = false

#[vertex]

layout(location = 0) in vec2 vertex_attrib;

out vec2 uv_interp;
/* clang-format on */

void main() {
#ifdef USE_INVERTED_Y
	uv_interp = vertex_attrib;
#else
	// We're doing clockwise culling so flip the order
	uv_interp = vec2(vertex_attrib.x, vertex_attrib.y * -1.0);
#endif
	gl_Position = vec4(uv_interp, -1.0, 1.0);
}

/* clang-format off */
#[fragment]

#define M_PI 3.14159265359

#include "tonemap_inc.glsl"
#include "radiance_inc.glsl"

in vec2 uv_interp;

/* clang-format on */

uniform samplerCube radiance; //texunit:-2
#ifdef USE_CUBEMAP_PASS
uniform samplerCube half_res; //texunit:-3
uniform samplerCube quarter_res; //texunit:-5
#elif defined(USE_MULTIVIEW)
uniform sampler2DArray half_res; //texunit:-3
uniform sampler2DArray quarter_res; //texunit:-5
#else
uniform sampler2D half_res; //texunit:-3
uniform sampler2D quarter_res; //texunit:-5
#endif

uniform highp sampler2D global_shader_parameters_texture; //texunit:-4

#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

struct DirectionalLightData {
	vec4 direction_energy;
	vec4 color_size;
	uint enabled_bake_mode;
	float shadow_opacity;
	float specular;
	uint mask;
};

layout(std140) uniform DirectionalLights { //ubo:4
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;

#define DIRECTIONAL_LIGHT_ENABLED uint(1 << 0)

// mat4 is a waste of space, but we don't have an easy way to set a mat3 uniform for now
uniform mat4 orientation;
uniform vec4 projection;
uniform vec3 position;
uniform float time;
uniform float sky_energy_multiplier;
uniform float luminance_multiplier;

uniform float fog_aerial_perspective;
uniform vec4 fog_light_color;
uniform float fog_sun_scatter;
uniform bool fog_enabled;
uniform float fog_density;
uniform float fog_sky_affect;
uniform uint directional_light_count;

#ifdef USE_VOLUMETRIC_FOG
uniform highp sampler2D volumetric_fog_atlas; // texunit:-13
// Half extents at its end, its length, and the sky's share.
uniform highp vec4 volumetric_fog_end;
// Cells: width, height, depth, and tiles to a row of the atlas.
uniform highp vec4 volumetric_fog_grid;
// Where the grid's middle is off the view's axis at its end.
uniform highp vec2 volumetric_fog_end_center;
#endif

// A bit for each texture uniform: set when a source_color one holds sRGB-encoded texels (an HDR one holds linear).
uniform highp uint source_color_mask;

// What a sample of a source_color texture is wrapped in by the shader compiler. The texels are filtered before they are
// decoded, where Forward+'s sRGB formats decode them first.
vec4 source_color_decode(vec4 p_color, bool p_decode) {
	return p_decode ? vec4(srgb_to_linear(p_color.rgb), p_color.a) : p_color;
}

/* clang-format off */

#ifdef MATERIAL_UNIFORMS_USED
layout(std140) uniform MaterialUniforms{ //ubo:3

#MATERIAL_UNIFORMS

};
#endif
/* clang-format on */
#include "matrix_store_inc.glsl"
#GLOBALS

#ifdef USE_CUBEMAP_PASS
#define AT_CUBEMAP_PASS true
#else
#define AT_CUBEMAP_PASS false
#endif

#ifdef USE_HALF_RES_PASS
#define AT_HALF_RES_PASS true
#else
#define AT_HALF_RES_PASS false
#endif

#ifdef USE_QUARTER_RES_PASS
#define AT_QUARTER_RES_PASS true
#else
#define AT_QUARTER_RES_PASS false
#endif

#ifdef USE_MULTIVIEW
layout(std140) uniform MultiviewData { // ubo:12
	highp mat4 projection_matrix_view[MAX_VIEWS];
	highp mat4 inv_projection_matrix_view[MAX_VIEWS];
	highp vec4 eye_offset[MAX_VIEWS];
	highp uint view_index;
	highp uint pad0;
	highp uint pad1;
	highp uint pad2;
}
multiview_data;

#ifdef EMULATE_MULTIVIEW
#define ViewIndex (multiview_data.view_index)
#endif
#endif

layout(location = 0) out vec4 frag_color;

#ifdef USE_DEBANDING
// https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare
vec3 interleaved_gradient_noise(vec2 pos) {
	const vec3 magic = vec3(0.06711056f, 0.00583715f, 52.9829189f);
	float res = fract(magic.z * fract(dot(pos, magic.xy))) * 2.0 - 1.0;
	return vec3(res, -res, res) / 255.0;
}
#endif

#if !defined(DISABLE_FOG)
vec4 fog_process(vec3 view, vec3 sky_color) {
	vec3 fog_color = mix(fog_light_color.rgb, sky_color, fog_aerial_perspective);

	if (fog_sun_scatter > 0.001) {
		vec4 sun_scatter = vec4(0.0);
		float sun_total = 0.0;
		for (uint i = 0u; i < directional_light_count; i++) {
			vec3 light_color = directional_lights.data[i].color_size.xyz * directional_lights.data[i].direction_energy.w;
			float light_amount = pow(max(dot(view, directional_lights.data[i].direction_energy.xyz), 0.0), 8.0) * M_PI;
			fog_color += light_color * light_amount * fog_sun_scatter;
		}
	}

	return vec4(fog_color, 1.0);
}
#endif // !DISABLE_FOG

// Eberly approximations from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
// input [-1, 1] and output [0, PI]
float acos_approx(float p_x) {
	float x = abs(p_x);
	float res = -0.156583f * x + (M_PI / 2.0);
	res *= sqrt(1.0f - x);
	return (p_x >= 0.0) ? res : M_PI - res;
}

// Based on https://math.stackexchange.com/questions/1098487/atan2-faster-approximation
// but using the Eberly coefficients from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
float atan2_approx(float y, float x) {
	float a = min(abs(x), abs(y)) / max(abs(x), abs(y));
	float s = a * a;
	float poly = 0.0872929f;
	poly = -0.301895f + poly * s;
	poly = 1.0f + poly * s;
	poly = poly * a;

	float r = abs(y) > abs(x) ? (M_PI / 2.0) - poly : poly;
	r = x < 0.0 ? M_PI - r : r;
	r = y < 0.0 ? -r : r;

	return r;
}

void main() {
	vec3 cube_normal;
#ifdef USE_MULTIVIEW
	// In multiview our projection matrices will contain positional and rotational offsets that we need to properly unproject.
	vec4 unproject = vec4(uv_interp.xy, -1.0, 1.0); // unproject at the far plane
	vec4 unprojected = multiview_data.inv_projection_matrix_view[ViewIndex] * unproject;
	cube_normal = unprojected.xyz / unprojected.w;

	// Unproject will give us the position between the eyes, need to re-offset.
	cube_normal += multiview_data.eye_offset[ViewIndex].xyz;
#else
	cube_normal.z = -1.0;
	cube_normal.x = (uv_interp.x + projection.x) / projection.y;
	cube_normal.y = (uv_interp.y + projection.z) / projection.w;
#endif
#ifdef USE_VOLUMETRIC_FOG
	vec3 view_ray = cube_normal;
#endif
	cube_normal = mat3(orientation) * cube_normal;
	cube_normal = normalize(cube_normal);

	vec2 uv = uv_interp * 0.5 + 0.5;

	vec2 panorama_coords = vec2(atan2_approx(cube_normal.x, -cube_normal.z), acos_approx(cube_normal.y));

	if (panorama_coords.x < 0.0) {
		panorama_coords.x += M_PI * 2.0;
	}

	panorama_coords /= vec2(M_PI * 2.0, M_PI);

	vec3 color = vec3(0.0, 0.0, 0.0);
	float alpha = 1.0; // Only available to subpasses
	vec4 half_res_color = vec4(1.0);
	vec4 quarter_res_color = vec4(1.0);
	vec4 custom_fog = vec4(0.0);

#ifdef USE_CUBEMAP_PASS
#ifdef USES_HALF_RES_COLOR
	half_res_color = texture(half_res, cube_normal);
#endif
#ifdef USES_QUARTER_RES_COLOR
	quarter_res_color = texture(quarter_res, cube_normal);
#endif
#else
#ifdef USES_HALF_RES_COLOR
#ifdef USE_MULTIVIEW
	half_res_color = textureLod(half_res, vec3(uv, ViewIndex), 0.0);
#else
	half_res_color = textureLod(half_res, uv, 0.0);
#endif
#endif
#ifdef USES_QUARTER_RES_COLOR
#ifdef USE_MULTIVIEW
	quarter_res_color = textureLod(quarter_res, vec3(uv, ViewIndex), 0.0);
#else
	quarter_res_color = textureLod(quarter_res, uv, 0.0);
#endif
#endif
#endif
#ifdef RADIANCE_ENCODED
#ifdef USES_HALF_RES_COLOR
	half_res_color.rgb *= half_res_color.rgb;
#endif
#ifdef USES_QUARTER_RES_COLOR
	quarter_res_color.rgb *= quarter_res_color.rgb;
#endif
#endif

	{
#CODE : SKY
	}

	// COLOR is linear, as in Forward+: the source_color uniforms, textures and lights arrive decoded.

	color *= sky_energy_multiplier;

#if !defined(DISABLE_FOG)

	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.
	if (fog_enabled) {
		vec4 fog = fog_process(cube_normal, color.rgb);
		color.rgb = mix(color.rgb, fog.rgb, fog.a * fog_sky_affect);
	}

#ifdef USE_VOLUMETRIC_FOG
	{
		// The grid's last slice stands for all that is beyond it.
		vec2 cells = volumetric_fog_grid.xy;
		int cols = int(volumetric_fog_grid.w);
		int last = int(volumetric_fog_grid.z) - 1;
		vec2 cell = clamp(((view_ray.xy / -view_ray.z * volumetric_fog_end.z - volumetric_fog_end_center) / volumetric_fog_end.xy * 0.5 + 0.5) * cells, vec2(0.5), cells - 0.5);
		vec4 fog = textureLod(volumetric_fog_atlas, (cell + vec2(last % cols, last / cols) * cells) / vec2(textureSize(volumetric_fog_atlas, 0)), 0.0);
		color.rgb = mix(color.rgb, color.rgb * fog.a + fog.rgb, volumetric_fog_end.w);
	}
#endif

	if (custom_fog.a > 0.0) {
		color.rgb = mix(color.rgb, custom_fog.rgb, custom_fog.a);
	}

#endif // DISABLE_FOG

#if defined(USE_HALF_RES_PASS) || defined(USE_QUARTER_RES_PASS)
	// These passes keep COLOR, linear, for a later one to read as HALF_RES_COLOR or QUARTER_RES_COLOR. The energy and the
	// fog go in here as well as in the pass that reads it, as in the other renderers.
#ifdef RADIANCE_ENCODED
	// No float target: 8 bits a channel, as the square root so that darks do not band.
	frag_color = vec4(sqrt(clamp(color, vec3(0.0), vec3(1.0))), alpha);
#else
	frag_color = vec4(color, alpha);
#endif
#elif defined(USE_CUBEMAP_PASS) || (defined(OUTPUT_LINEAR) && defined(APPLY_TONEMAPPING))
	// A radiance cubemap or a reflection probe: the light as it is.
	frag_color.rgb = radiance_encode(color);
	frag_color.a = alpha;
#else
	color *= exposure;
	color = apply_white_balance(color);
#ifdef OUTPUT_LINEAR
	// The frame stays in linear light (the post pass tonemaps it). The dither is still half a step of 8 bits, encoded.
#ifdef USE_DEBANDING
	color = srgb_to_linear(max(linear_to_srgb(max(color, vec3(0.0))) + interleaved_gradient_noise(gl_FragCoord.xy) * sky_energy_multiplier, vec3(0.0)));
#endif
	frag_color.rgb = color;
	frag_color.a = alpha;
#else
#ifdef APPLY_TONEMAPPING
	color = apply_tonemapping(color);
#endif
	color = linear_to_srgb(color);

	frag_color.rgb = color * luminance_multiplier;
	frag_color.a = alpha;

#ifdef USE_DEBANDING
	frag_color.rgb += interleaved_gradient_noise(gl_FragCoord.xy) * sky_energy_multiplier * luminance_multiplier;
#endif
#endif // OUTPUT_LINEAR
#endif
}
