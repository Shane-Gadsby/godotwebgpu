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
USE_ENCODED_GLOW = false
USE_LUMINANCE_MULTIPLIER = false
USE_BCS = false
USE_COLOR_CORRECTION = false
USE_1D_LUT = false
USE_CAMERA_LUT = false
USE_COLOR_GRADING = false
USE_SCENE_GRADING = false
USE_CAMERA_EFFECTS = false
USE_LIGHT_SHAFTS = false
USE_AUTO_EXPOSURE = false
USE_FXAA = false
USE_DEBANDING = false
SOURCE_FINISHED = false
SOURCE_LINEAR = false
USE_UPSCALE_SHARPEN = false
FLIP_Y = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

out vec2 uv_interp;

void main() {
	uv_interp = vertex_attrib * 0.5 + 0.5;
#ifdef FLIP_Y
	// Into the window for a direct-to-screen viewport: everything sampled with uv_interp comes out the right way up.
	uv_interp.y = 1.0 - uv_interp.y;
#endif
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

// If we reach this code, we always tonemap.
#define APPLY_TONEMAPPING

#include "../tonemap_inc.glsl"

// SOURCE_LINEAR: the source holds linear light. FXAA and the sharpening work on encoded color, so what they read is
// encoded for them; without either, the pixel stays linear all the way to the tone curve.
#ifdef SOURCE_LINEAR
#if defined(USE_FXAA) || defined(USE_UPSCALE_SHARPEN)
#define ENCODE_SOURCE(m_color) linear_to_srgb(max(m_color, vec3(0.0)))
#else
#define KEEP_LINEAR
#endif
#endif // SOURCE_LINEAR
#ifndef ENCODE_SOURCE
#define ENCODE_SOURCE(m_color) (m_color)
#endif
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
#ifdef SOURCE_LINEAR
	return c;
#else
	return vec4(srgb_to_linear(c.rgb), c.a);
#endif
}
#define CAMERA_LENS_FETCH(m_uv) camera_lens_fetch_linear(m_uv)

// The exact inverse of srgb_to_linear(), so the lens's linear result comes back unchanged when the pass decodes it below.
// That is the largest of three functions which all rise, so its inverse is the smallest of their inverses; the cubic's is
// found by Newton's method, from linear_to_srgb().
vec3 camera_lens_encode(vec3 p_linear) {
	vec3 target = max(p_linear, vec3(0.0));
	vec3 y = linear_to_srgb(target);
	for (int i = 0; i < 5; i++) { // From the worst start (near black), 4 steps reach 2e-5, 5 reach 1e-8.
		vec3 f = y * (y * (y * 0.305306011 + 0.682171111) + 0.012522878) - target;
		vec3 df = y * (y * 0.915918033 + 1.364342222) + 0.012522878;
		y -= f / df;
	}
	vec3 quadratic = (sqrt(target * (4.0 * 0.63) + 0.039 * 0.039) - 0.039) / (2.0 * 0.63);
	return min(y, min(quadratic, target / 0.081));
}
#include "camera_lens_inc.glsl"
#endif

#ifdef USE_UPSCALE_SHARPEN
#include "upscale_sharpen_inc.glsl"
#endif

#ifdef USE_AUTO_EXPOSURE
uniform highp sampler2D source_luminance; // texunit:3
uniform float auto_exposure_scale;
#endif

#ifdef USE_GLOW
uniform sampler2D glow_color; // texunit:1
uniform float glow_scale;
uniform float glow_intensity;
uniform float glow_white;
#ifdef USE_GLOW_MAP
uniform sampler2D glow_map; // texunit:7
uniform float glow_map_strength;
#endif

// GLES3::Glow leaves the whole weighted chain in one texture, so this is one fetch. It is linear light.
vec3 get_glow_color(vec2 p_uv, vec2 p_screen_uv) {
	vec3 glow = textureLod(glow_color, p_uv, 0.0).rgb;
#ifdef USE_ENCODED_GLOW
	glow = glow * glow * 32.0;
#endif
	glow *= glow_scale * glow_intensity;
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

#ifdef USE_LIGHT_SHAFTS
// Screen-space light shafts (GLES3::LightShafts), quarter resolution, in linear light times their buffer's encode scale.
uniform sampler2D light_shafts_color; // texunit:6
// Intensity, tint and the sun's fade, divided by the encode scale.
uniform vec3 light_shafts_scale;
#endif

in vec2 uv_interp;

layout(location = 0) out vec4 frag_color;

#ifdef USE_FXAA
vec3 fxaa_fetch(vec2 p_uv) {
#ifdef USE_MULTIVIEW
	vec3 c = textureLod(source_color, vec3(p_uv, view), 0.0).rgb;
#else
	vec3 c = textureLod(source_color, p_uv, 0.0).rgb;
#endif
#ifdef USE_LUMINANCE_MULTIPLIER
	c = c / luminance_multiplier;
#endif
	return ENCODE_SOURCE(c);
}
#define FXAA_FETCH(m_uv) fxaa_fetch(m_uv)
#include "fxaa_inc.glsl"
#endif // USE_FXAA

#ifdef USE_DEBANDING
// The other renderers' dither (tonemap.glsl's screen_space_dither()), the pass's last step: half an 8-bit step of noise,
// which the rounding to 8 bits after this pass turns into an average of the value it would have cut off.
// From https://alex.vlachos.com/graphics/Alex_Vlachos_Advanced_VR_Rendering_GDC2015.pdf
vec3 screen_space_dither(vec2 p_frag_coord) {
	vec3 dither = vec3(dot(vec2(171.0, 231.0), p_frag_coord));
	dither = fract(dither / vec3(103.0, 71.0, 97.0));
	return (dither - 0.5) / 255.0;
}
#endif // USE_DEBANDING

void main() {
#ifdef USE_MULTIVIEW
	vec4 color = texture(source_color, vec3(uv_interp, view));
#else
	vec4 color = texture(source_color, uv_interp);
#endif

#ifdef USE_LUMINANCE_MULTIPLIER
	color = color / luminance_multiplier;
#endif
	color.rgb = ENCODE_SOURCE(color.rgb);

	vec2 lens_uv = uv_interp;
#ifdef USE_CAMERA_EFFECTS
	// CameraAttributes lens optics (camera_lens_inc.glsl): the image as the lens forms it on the sensor. The lens works
	// in linear light; the result goes back to the encoding the rest of this pass expects. Glow reads where the lens
	// takes this pixel from.
	uint lens_bits = camera_effects.header.x;
	if ((lens_bits & CAMERA_LENS_RESAMPLE) != 0u) {
		vec4 lens_color = camera_lens_sample(uv_interp, lens_uv);
#ifdef KEEP_LINEAR
		color = lens_color;
#else
		color = vec4(camera_lens_encode(lens_color.rgb), lens_color.a);
#endif
	}
#endif

#ifdef USE_UPSCALE_SHARPEN
	// The source at this pixel, before anything changes it: what was read above, unless the lens read somewhere else.
	vec3 sharpen_center = color.rgb;
#ifdef USE_CAMERA_EFFECTS
	if ((lens_bits & CAMERA_LENS_RESAMPLE) != 0u) {
		sharpen_center = upscale_sharpen_fetch(lens_uv);
	}
#endif // USE_CAMERA_EFFECTS
#endif // USE_UPSCALE_SHARPEN

#ifdef USE_FXAA
	// Before the glow is added, so that its soft edges stay (as in the other renderers).
	vec2 fxaa_uv;
	color.rgb = do_fxaa(color.rgb, lens_uv, fxaa_uv);
#ifdef USE_CAMERA_EFFECTS
	if ((lens_bits & (CAMERA_LENS_CHROMATIC_ABERRATION | CAMERA_LENS_DIFFRACTION)) != 0u && fxaa_uv != lens_uv) {
		// FXAA blends across an edge by moving its read; move the lens's read the same way, so the edge keeps its color
		// fringes and diffraction blur.
		vec2 unused_uv;
		color.rgb = camera_lens_encode(camera_lens_sample(uv_interp + (fxaa_uv - lens_uv), unused_uv).rgb);
	}
#endif // USE_CAMERA_EFFECTS
#endif // USE_FXAA

#ifdef USE_UPSCALE_SHARPEN
	// Before the glow, as FXAA. With FXAA the change is still worked out from the source and added to its result: skipping
	// the pixels FXAA blended would leave next to nothing sharpened, as an upscaled picture's detail is mostly "edges" to it.
	color.rgb = max(color.rgb + upscale_sharpen_delta(lens_uv, sharpen_center), vec3(0.0));
#endif // USE_UPSCALE_SHARPEN

// SOURCE_FINISHED: the scene tonemapped itself, and this pass is only here for FXAA, debanding or the copy.
#ifndef SOURCE_FINISHED
#if !defined(SOURCE_LINEAR)
	color.rgb = srgb_to_linear(color.rgb);
#elif !defined(KEEP_LINEAR)
	// The exact curve: the source is brighter than 1.0 in places, where srgb_to_linear() is far out.
	color.rgb = mix(pow((color.rgb + 0.055) / 1.055, vec3(2.4)), color.rgb / 12.92, lessThan(color.rgb, vec3(0.04045)));
#endif

	// Auto exposure (GLES3::AutoExposure), before the glow, which was made from the frame exposed the same way.
	float auto_exposure_gain = 1.0;
#ifdef USE_AUTO_EXPOSURE
	auto_exposure_gain = auto_exposure_scale / max(texelFetch(source_luminance, ivec2(0), 0).r, 0.000001);
	color.rgb *= auto_exposure_gain;
#endif

#ifdef USE_GLOW
	// Glow blends as in the other renderers, in linear light (soft light after tonemapping).
	vec3 glow = get_glow_color(lens_uv, uv_interp);
#if defined(USE_GLOW_ADD)
	color.rgb += glow;
#elif defined(USE_GLOW_REPLACE)
	color.rgb = glow;
#elif defined(USE_GLOW_MIX)
	color.rgb = color.rgb * (1.0 - glow_intensity) + glow;
#elif !defined(USE_GLOW_SOFTLIGHT)
	// Screen, the default. Glow is normalized to the white point, which is never below the largest output value.
	glow = min(glow, vec3(glow_white));
	color.rgb = color.rgb + glow - (color.rgb * glow / glow_white);
#endif
#endif // USE_GLOW

#ifdef USE_LIGHT_SHAFTS
	// Scattered sunlight, in scene-linear light like the frame here; in the air in front of everything.
	color.rgb += textureLod(light_shafts_color, lens_uv, 0.0).rgb * light_shafts_scale * auto_exposure_gain;
#endif

#ifdef USE_CAMERA_EFFECTS
	// Vignetting: the lens passes less light toward the frame's edges, glow included.
	if ((lens_bits & CAMERA_LENS_VIGNETTING) != 0u) {
		color.rgb *= camera_lens_vignetting(uv_interp);
	}
#endif

	// Grain, in scene-referred light before the tone curve.
	if (grain != 0u) {
		color.rgb = apply_camera_grain(color.rgb, gl_FragCoord.xy, grain, auto_exposure_gain, uint(view));
	}

#ifdef USE_SCENE_GRADING
	// The Environment's scene grade, on the finished scene-linear picture.
	color.rgb = scene_grading_apply(color.rgb, tonemapper == TONEMAPPER_CUSTOM && tonemap_custom_sweeteners.x > 0.5, scene_grading);
#endif

#ifdef USE_CAMERA_LUT
	color.rgb = apply_camera_tonemapping(color.rgb, camera_lut_params);
	// The camera's display LUT: the camera's look, before the Environment's adjustments grade it.
	color.rgb = apply_camera_display_lut(color.rgb, camera_lut_params);
#else
	color.rgb = apply_tonemapping(color.rgb);
#endif

#ifdef USE_GLOW_SOFTLIGHT
	{
#ifdef USE_SCENE_GRADING
		glow = scene_grading_apply(glow, tonemapper == TONEMAPPER_CUSTOM && tonemap_custom_sweeteners.x > 0.5, scene_grading);
#endif
#ifdef USE_CAMERA_LUT
		vec3 toned_glow = apply_camera_tonemapping(glow, camera_lut_params);
#else
		vec3 toned_glow = apply_tonemapping(glow);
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
#endif // !SOURCE_FINISHED

#ifdef USE_DEBANDING
	color.rgb += screen_space_dither(gl_FragCoord.xy);
#endif

	frag_color = color;
}
