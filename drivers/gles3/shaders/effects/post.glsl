/* clang-format off */
#[modes]
mode_default =

#[specializations]

USE_MULTIVIEW = false
USE_GLOW = false
USE_GLOW_ADD = false
USE_GLOW_SOFTLIGHT = false
USE_GLOW_REPLACE = false
USE_GLOW_MIX = false
USE_GLOW_MAP = false
USE_LUMINANCE_MULTIPLIER = false
USE_BCS = false
USE_COLOR_CORRECTION = false
USE_1D_LUT = false
USE_CAMERA_LUT = false
USE_COLOR_GRADING = false
USE_CAMERA_EFFECTS = false
USE_SSAO_ABYSS = false
USE_SSAO_LOW = false
USE_SSAO_MED = false
USE_SSAO_HIGH = false
USE_SSAO_MEGA = false
USE_LIGHT_SHAFTS = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

out vec2 uv_interp;

void main() {
	uv_interp = vertex_attrib * 0.5 + 0.5;
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

// If we reach this code, we always tonemap.
#define APPLY_TONEMAPPING

#include "../tonemap_inc.glsl"
#include "camera_grain_inc.glsl"

#ifdef USE_CAMERA_LUT
uniform sampler3D camera_lut; // texunit:4
#include "camera_lut_inc.glsl"
#endif

#ifdef USE_MULTIVIEW
uniform sampler2DArray source_color; // texunit:0
#else
uniform sampler2D source_color; // texunit:0
#endif // USE_MULTIVIEW

uniform float view;
uniform float luminance_multiplier;

#ifdef USE_CAMERA_EFFECTS
#include "camera_effects_inc.glsl"

// The lens resamples linear light; the pass's source is sRGB-encoded (and scaled by the luminance multiplier).
vec4 camera_lens_fetch_linear(vec2 p_uv) {
#ifdef USE_MULTIVIEW
	vec4 c = textureLod(source_color, vec3(p_uv, view), 0.0);
#else
	vec4 c = textureLod(source_color, p_uv, 0.0);
#endif
#ifdef USE_LUMINANCE_MULTIPLIER
	c = c / luminance_multiplier;
#endif
	return vec4(srgb_to_linear(c.rgb), c.a);
}
#define CAMERA_LENS_FETCH(m_uv) camera_lens_fetch_linear(m_uv)

// The exact inverse of srgb_to_linear() (Newton's method on its cubic, which rises monotonically), so the lens's linear
// result comes back unchanged when the pass decodes it below. linear_to_srgb() is a different approximation: the round
// trip through it is off by up to 7/255 near black.
vec3 camera_lens_encode(vec3 p_linear) {
	vec3 y = linear_to_srgb(max(p_linear, vec3(0.0)));
	for (int i = 0; i < 5; i++) { // From the worst start (near black), 4 steps reach 2e-5, 5 reach 1e-8.
		vec3 f = y * (y * (y * 0.305306011 + 0.682171111) + 0.012522878) - p_linear;
		vec3 df = y * (y * 0.915918033 + 1.364342222) + 0.012522878;
		y -= f / df;
	}
	return y;
}
#include "camera_lens_inc.glsl"
#endif

#ifdef USE_GLOW
uniform sampler2D glow_color; // texunit:1
uniform float glow_scale;
uniform float glow_intensity;
uniform float srgb_white;
#ifdef USE_GLOW_MAP
uniform sampler2D glow_map; // texunit:7
uniform float glow_map_strength;
#endif

// GLES3::Glow leaves the whole weighted chain in one texture, so this is one fetch.
vec3 get_glow_color(vec2 p_uv, vec2 p_screen_uv) {
	vec3 glow = textureLod(glow_color, p_uv, 0.0).rgb * glow_scale;
#ifdef USE_LUMINANCE_MULTIPLIER
	glow = glow / luminance_multiplier;
#endif
	glow *= glow_intensity;
#ifdef USE_GLOW_MAP
	glow = mix(glow, textureLod(glow_map, p_screen_uv, 0.0).rgb * glow, glow_map_strength);
#endif
	// Glow can be negative if negative lights were used in the scene.
	return max(glow, vec3(0.0));
}
#endif // USE_GLOW

#ifdef USE_COLOR_CORRECTION
#ifdef USE_1D_LUT
uniform sampler2D source_color_correction; //texunit:2

vec3 apply_color_correction(vec3 color) {
	color.r = texture(source_color_correction, vec2(color.r, 0.0f)).r;
	color.g = texture(source_color_correction, vec2(color.g, 0.0f)).g;
	color.b = texture(source_color_correction, vec2(color.b, 0.0f)).b;
	return color;
}
#else
uniform sampler3D source_color_correction; //texunit:2

vec3 apply_color_correction(vec3 color) {
	return textureLod(source_color_correction, color, 0.0).rgb;
}
#endif // USE_1D_LUT
#endif // USE_COLOR_CORRECTION

#ifdef USE_COLOR_GRADING
// The Environment's color grading LUT (RendererColorGrading): lattice points, sRGB-encoded in and out.
uniform sampler3D color_grading_lut; // texunit:5

vec3 apply_color_grading(vec3 color) {
	float size = float(textureSize(color_grading_lut, 0).x);
	color = clamp(color, vec3(0.0), vec3(1.0)) * ((size - 1.0) / size) + 0.5 / size;
	return textureLod(color_grading_lut, color, 0.0).rgb;
}
#endif // USE_COLOR_GRADING

#if defined(USE_SSAO_ABYSS) || defined(USE_SSAO_LOW) || defined(USE_SSAO_MED) || defined(USE_SSAO_HIGH) || defined(USE_SSAO_MEGA)
#define USE_SOME_SSAO
uniform float ssao_intensity;
uniform float ssao_radius_frac;
uniform vec2 ssao_prn_UV;
#ifdef USE_MULTIVIEW
// VR will have 2 depth buffers.
uniform sampler2DArray depth_buffer_array; // texunit:3
#else
uniform sampler2D depth_buffer; // texunit:3
#endif
#if defined(USE_SSAO_ABYSS)
// Use the tiny 2-sample version.
#include "../s4ao_micro_inc.glsl"
#elif defined(USE_SSAO_HIGH) || defined(USE_SSAO_MEGA)
// Use the rings version for the higher qualities.
#include "../s4ao_mega_inc.glsl"
#else
// Use the more generic NxN grid version.
#include "../s4ao_inc.glsl"
#endif
#endif

#ifdef USE_LIGHT_SHAFTS
// Screen-space light shafts (GLES3::LightShafts), quarter resolution, in linear light times their buffer's encode scale.
uniform sampler2D light_shafts_color; // texunit:6
// Intensity, tint and the sun's fade, divided by the encode scale.
uniform vec3 light_shafts_scale;
#endif

in vec2 uv_interp;

layout(location = 0) out vec4 frag_color;

void main() {
#ifdef USE_MULTIVIEW
	vec4 color = texture(source_color, vec3(uv_interp, view));
#else
	vec4 color = texture(source_color, uv_interp);
#endif

#ifdef USE_LUMINANCE_MULTIPLIER
	color = color / luminance_multiplier;
#endif

	vec2 lens_uv = uv_interp;
#ifdef USE_CAMERA_EFFECTS
	// CameraAttributes lens optics (camera_lens_inc.glsl): the image as the lens forms it on the sensor. The lens works
	// in linear light; the result goes back to the encoding the rest of this pass expects. Glow reads where the lens
	// takes this pixel from.
	uint lens_bits = camera_effects.header.x;
	if ((lens_bits & CAMERA_LENS_RESAMPLE) != 0u) {
		vec4 lens_color = camera_lens_sample(uv_interp, lens_uv);
		color = vec4(camera_lens_encode(lens_color.rgb), lens_color.a);
	}
#endif

#ifdef USE_GLOW
	// The glow texture was created from the nonlinear sRGB-encoded scene. Screen, the default, blends in that encoding;
	// the other modes blend as the other renderers do, in linear light (soft light after tonemapping).
	vec3 glow = get_glow_color(lens_uv, uv_interp);

#if !defined(USE_GLOW_ADD) && !defined(USE_GLOW_SOFTLIGHT) && !defined(USE_GLOW_REPLACE) && !defined(USE_GLOW_MIX)
	// Screen. We clamp to srgb_white because glow will be normalized to this range.
	// Note: srgb_white cannot be smaller than the maximum output value (1.0).
	glow = min(glow, vec3(srgb_white));

	// The following is a mathematically simplified version of normalizing both to the srgb_white range, screening and
	// expanding back.
	color.rgb = color.rgb + glow - (color.rgb * glow / srgb_white);
#endif
#endif // USE_GLOW

	color.rgb = srgb_to_linear(color.rgb);

#ifdef USE_GLOW_ADD
	color.rgb += srgb_to_linear(glow);
#endif
#ifdef USE_GLOW_REPLACE
	color.rgb = srgb_to_linear(glow);
#endif
#ifdef USE_GLOW_MIX
	color.rgb = color.rgb * (1.0 - glow_intensity) + srgb_to_linear(glow);
#endif

#if defined(USE_SOME_SSAO)
	// Putting SSAO after the conversion to linear color, though it might be better before the glow.
	color.rgb *= s4ao(uv_interp); // The USE_SSAO_X controls the number of samples.
#endif

#ifdef USE_LIGHT_SHAFTS
	// Scattered sunlight, in scene-linear light like the frame here; in the air in front of everything, so after SSAO.
	color.rgb += textureLod(light_shafts_color, lens_uv, 0.0).rgb * light_shafts_scale;
#endif

#ifdef USE_CAMERA_EFFECTS
	// Vignetting: the lens passes less light toward the frame's edges, glow included.
	if ((lens_bits & CAMERA_LENS_VIGNETTING) != 0u) {
		color.rgb *= camera_lens_vignetting(uv_interp);
	}
#endif

	// Grain, in scene-referred light before the tone curve. Compatibility has no auto exposure.
	if (grain != 0u) {
		color.rgb = apply_camera_grain(color.rgb, gl_FragCoord.xy, grain, 1.0, uint(view));
	}

#ifdef USE_CAMERA_LUT
	color.rgb = apply_camera_tonemapping(color.rgb, camera_lut_params);
	// The camera's display LUT: the camera's look, before the Environment's adjustments grade it.
	color.rgb = apply_camera_display_lut(color.rgb, camera_lut_params);
#else
	color.rgb = apply_tonemapping(color.rgb);
#endif

#ifdef USE_GLOW_SOFTLIGHT
	{
#ifdef USE_CAMERA_LUT
		vec3 toned_glow = apply_camera_tonemapping(srgb_to_linear(glow), camera_lut_params);
#else
		vec3 toned_glow = apply_tonemapping(srgb_to_linear(glow));
#endif
		toned_glow = clamp(toned_glow, 0.0, 1.0);
		vec3 lit = mix(sqrt(max(color.rgb, vec3(0.0))), ((16.0 * color.rgb - 12.0) * color.rgb + 4.0) * color.rgb, lessThanEqual(color.rgb, vec3(0.25)));
		color.rgb = mix(color.rgb + toned_glow * (lit - color.rgb), color.rgb, greaterThan(color.rgb, vec3(1.0)));
	}
#endif // USE_GLOW_SOFTLIGHT

#ifdef USE_BCS
	// Apply brightness:
	// Apply to relative luminance. This ensures that the hue and saturation of
	// colors is not affected by the adjustment, but requires the multiplication
	// to be performed on linear-encoded values.
	color.rgb = color.rgb * brightness;

	color.rgb = linear_to_srgb(color.rgb);

	// Apply contrast:
	// By applying contrast to RGB values that are perceptually uniform (nonlinear),
	// the darkest values are not hard-clipped as badly, which produces a
	// higher quality contrast adjustment and maintains compatibility with
	// existing projects.
	color.rgb = mix(vec3(0.5), color.rgb, contrast);

	// Apply saturation:
	// By applying saturation adjustment to nonlinear sRGB-encoded values with
	// even weights the preceived brightness of blues are affected, but this
	// maintains compatibility with existing projects.
	color.rgb = mix(vec3(dot(vec3(1.0), color.rgb) * (1.0 / 3.0)), color.rgb, saturation);
#else
	color.rgb = linear_to_srgb(color.rgb);
#endif // USE_BCS

#ifdef USE_COLOR_GRADING
	// Grading, then the user's color correction LUT, as the other renderers compose them.
	color.rgb = apply_color_grading(color.rgb);
#endif

#ifdef USE_COLOR_CORRECTION
	color.rgb = apply_color_correction(color.rgb);
#endif

	frag_color = color;
}
