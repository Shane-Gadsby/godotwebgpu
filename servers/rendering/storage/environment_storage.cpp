/**************************************************************************/
/*  environment_storage.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "environment_storage.h"

#ifdef DEBUG_ENABLED
#include "core/os/os.h"
#endif

// Storage

RendererEnvironmentStorage *RendererEnvironmentStorage::singleton = nullptr;

RendererEnvironmentStorage::RendererEnvironmentStorage() {
	singleton = this;
}

RendererEnvironmentStorage::~RendererEnvironmentStorage() {
	singleton = nullptr;
}

// Environment

RID RendererEnvironmentStorage::environment_allocate() {
	return environment_owner.allocate_rid();
}

void RendererEnvironmentStorage::environment_initialize(RID p_rid) {
	environment_owner.initialize_rid(p_rid, Environment());
}

void RendererEnvironmentStorage::environment_free(RID p_rid) {
	environment_owner.free(p_rid);
}

// Background

void RendererEnvironmentStorage::environment_set_background(RID p_env, RSE::EnvironmentBG p_bg) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->background = p_bg;
}

void RendererEnvironmentStorage::environment_set_sky(RID p_env, RID p_sky) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->sky = p_sky;
}

void RendererEnvironmentStorage::environment_set_sky_custom_fov(RID p_env, float p_scale) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->sky_custom_fov = p_scale;
}

void RendererEnvironmentStorage::environment_set_sky_orientation(RID p_env, const Basis &p_orientation) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->sky_orientation = p_orientation;
}

void RendererEnvironmentStorage::environment_set_bg_color(RID p_env, const Color &p_color) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->bg_color = p_color;
}

void RendererEnvironmentStorage::environment_set_bg_energy(RID p_env, float p_multiplier, float p_intensity) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->bg_energy_multiplier = p_multiplier;
	env->bg_intensity = p_intensity;
}

void RendererEnvironmentStorage::environment_set_canvas_max_layer(RID p_env, int p_max_layer) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->canvas_max_layer = p_max_layer;
}

void RendererEnvironmentStorage::environment_set_ambient_light(RID p_env, const Color &p_color, RSE::EnvironmentAmbientSource p_ambient, float p_energy, float p_sky_contribution, RSE::EnvironmentReflectionSource p_reflection_source) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->ambient_light = p_color;
	env->ambient_source = p_ambient;
	env->ambient_light_energy = p_energy;
	env->ambient_sky_contribution = p_sky_contribution;
	env->reflection_source = p_reflection_source;
}

RSE::EnvironmentBG RendererEnvironmentStorage::environment_get_background(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_BG_CLEAR_COLOR);
	return env->background;
}

RID RendererEnvironmentStorage::environment_get_sky(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RID());
	if (env->sky.is_null() && env->background == RSE::ENV_BG_SKY && env->atmosphere.enabled) {
		// No Sky to draw, but an atmosphere to draw it with: a new scene needs no sky set-up.
		return atmosphere_fallback_sky;
	}
	return env->sky;
}

float RendererEnvironmentStorage::environment_get_sky_custom_fov(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->sky_custom_fov;
}

Basis RendererEnvironmentStorage::environment_get_sky_orientation(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Basis());
	return env->sky_orientation;
}

Color RendererEnvironmentStorage::environment_get_bg_color(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Color());
	return env->bg_color;
}

float RendererEnvironmentStorage::environment_get_bg_energy_multiplier(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->bg_energy_multiplier;
}

float RendererEnvironmentStorage::environment_get_bg_intensity(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->bg_intensity;
}

int RendererEnvironmentStorage::environment_get_canvas_max_layer(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0);
	return env->canvas_max_layer;
}

RSE::EnvironmentAmbientSource RendererEnvironmentStorage::environment_get_ambient_source(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_AMBIENT_SOURCE_BG);
	return env->ambient_source;
}

Color RendererEnvironmentStorage::environment_get_ambient_light(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Color());
	return env->ambient_light;
}

float RendererEnvironmentStorage::environment_get_ambient_light_energy(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->ambient_light_energy;
}

float RendererEnvironmentStorage::environment_get_ambient_sky_contribution(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->ambient_sky_contribution;
}

RSE::EnvironmentReflectionSource RendererEnvironmentStorage::environment_get_reflection_source(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_REFLECTION_SOURCE_BG);
	return env->reflection_source;
}

void RendererEnvironmentStorage::environment_set_camera_feed_id(RID p_env, int p_camera_feed_id) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->camera_feed_id = p_camera_feed_id;
}

int RendererEnvironmentStorage::environment_get_camera_feed_id(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, -1);
	return env->camera_feed_id;
}

// Tonemap

void RendererEnvironmentStorage::environment_set_tonemap(RID p_env, RSE::EnvironmentToneMapper p_tone_mapper, float p_exposure, float p_white) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->exposure = p_exposure;
	env->tone_mapper = p_tone_mapper;
	env->white = p_white;
}

RSE::EnvironmentToneMapper RendererEnvironmentStorage::environment_get_tone_mapper(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_TONE_MAPPER_LINEAR);
	return env->tone_mapper;
}

float RendererEnvironmentStorage::environment_get_exposure(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->exposure;
}

float RendererEnvironmentStorage::environment_get_white(RID p_env, bool p_limit_agx_white, float p_output_max_value) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);

	// Glow with screen blend mode does not work when white < 1.0, so make sure
	// it is at least 1.0 for all tonemappers:
	if (env->tone_mapper == RSE::ENV_TONE_MAPPER_LINEAR) {
		return p_output_max_value;
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_FILMIC || env->tone_mapper == RSE::ENV_TONE_MAPPER_ACES) {
		// Filmic and ACES only support SDR; their white is stable regardless
		// of output_max_value.
		return MAX(1.0, env->white);
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_CUSTOM) {
		// The Custom curve has no white parameter: its white is where the curve itself reaches white.
		return tonemap_custom_compute_curve(env->tonemap_custom_slope, env->tonemap_custom_toe, env->tonemap_custom_shoulder, env->tonemap_custom_black_clip, env->tonemap_custom_white_clip).white;
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_AGX) {
		// AgX works best with a high white. 2.0 is the minimum required for
		// good behavior with Mobile rendering method.
		if (p_limit_agx_white) {
			return 2.0;
		} else {
			float agx_white = MAX(2.0, env->white);
			// Instead of constraining by matching the output_max_value, constrain
			// by multiplying to ensure the desired non-uniform scaling behavior
			// is maintained in the shoulder.
			return agx_white * p_output_max_value;
		}
	} else { // Reinhard
		// The Reinhard tonemapper is not designed to have a white parameter
		// that is less than the output max value. This is especially important
		// in the variable Extended Dynamic Range (EDR) paradigm where the
		// output max value may change to be greater or less than the white
		// parameter, depending on the available dynamic range.
		return MAX(p_output_max_value, env->white);
	}
}

void RendererEnvironmentStorage::environment_set_tonemap_agx_contrast(RID p_env, float p_agx_contrast) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->tonemap_agx_contrast = p_agx_contrast;
}

float RendererEnvironmentStorage::environment_get_tonemap_agx_contrast(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->tonemap_agx_contrast;
}

RendererEnvironmentStorage::TonemapParameters RendererEnvironmentStorage::environment_get_tonemap_parameters(RID p_env, bool p_limit_agx_white, float p_output_max_value) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, TonemapParameters());

	float white = environment_get_white(p_env, p_limit_agx_white, p_output_max_value);
	TonemapParameters tonemap_parameters = TonemapParameters();

	if (env->tone_mapper == RSE::ENV_TONE_MAPPER_LINEAR) {
		// Linear has no tonemapping parameters
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_REINHARD) {
		tonemap_parameters.white_squared = (white * white) / p_output_max_value;
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_FILMIC) {
		// These constants must match those in the shader code.
		// exposure_bias: Input scale (color *= bias, white *= bias) to make the brightness consistent with other tonemappers
		// also useful to scale the input to the range that the tonemapper is designed for (some require very high input values).
		// Has no effect on the curve's general shape or visual properties.
		const float exposure_bias = 2.0f;
		const float A = 0.22f * exposure_bias * exposure_bias; // bias baked into constants for performance
		const float B = 0.30f * exposure_bias;
		const float C = 0.10f;
		const float D = 0.20f;
		const float E = 0.01f;
		const float F = 0.30f;

		tonemap_parameters.white_tonemapped = ((white * (A * white + C * B) + D * E) / (white * (A * white + B) + D * F)) - E / F;
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_ACES) {
		// These constants must match those in the shader code.
		const float exposure_bias = 1.8f;
		const float A = 0.0245786f;
		const float B = 0.000090537f;
		const float C = 0.983729f;
		const float D = 0.432951f;
		const float E = 0.238081f;

		white *= exposure_bias;
		float white_tonemapped = (white * (white + A) - B) / (white * (C * white + D) + E);
		tonemap_parameters.white_tonemapped = white_tonemapped;
	} else if (env->tone_mapper == RSE::ENV_TONE_MAPPER_AGX) {
		// Calculate allenwp tonemapping curve parameters on the CPU to improve shader performance.
		// Source and details: https://allenwp.com/blog/2025/05/29/allenwp-tonemapping-curve/

		// These constants must match the those in the shader code.
		// 18% "middle gray" is perceptually 50% of the brightness of reference white.
		const float awp_crossover_point = 0.18;
		// When output_max_value and/or awp_crossover_point are no longer constant, awp_shoulder_max can
		// be calculated on the CPU and passed in as tonemap_parameters.tonemap_e.
		const float awp_shoulder_max = p_output_max_value - awp_crossover_point;

		float awp_high_clip = white;

		// awp_toe_a is a solution generated by Mathematica that ensures intersection at awp_crossover_point.
		float awp_toe_a = ((1.0 / awp_crossover_point) - 1.0) * pow(awp_crossover_point, env->tonemap_agx_contrast);
		// Slope formula is simply the derivative of the toe function with an input of awp_crossover_point.
		float awp_slope_denom = pow(awp_crossover_point, env->tonemap_agx_contrast) + awp_toe_a;
		float awp_slope = (env->tonemap_agx_contrast * pow(awp_crossover_point, env->tonemap_agx_contrast - 1.0) * awp_toe_a) / (awp_slope_denom * awp_slope_denom);

		float awp_w = awp_high_clip - awp_crossover_point;
		awp_w = awp_w * awp_w;
		awp_w = awp_w / awp_shoulder_max;
		awp_w = awp_w * awp_slope;

		tonemap_parameters.awp_contrast = env->tonemap_agx_contrast;
		tonemap_parameters.awp_toe_a = awp_toe_a;
		tonemap_parameters.awp_slope = awp_slope;
		tonemap_parameters.awp_w = awp_w;
	}

	return tonemap_parameters;
}

/* Custom tonemap */

// The Custom tonemapper's curve, with the parameters of Unreal Engine's Film tonemapper (slope, toe, shoulder, black
// clip, white clip; https://dev.epicgames.com/documentation/en-us/unreal-engine/color-grading-and-the-filmic-tonemapper-in-unreal-engine),
// so values can be carried over from it. In L = log10(x) the curve is a straight line, joined in value and slope to a
// hyperbolic-tangent toe below it and shoulder above it:
//   line(L)     = slope * (L + a)
//   toe(L)      = (1 - toe) + ts * tanh(slope / ts * (L - l_toe)),           ts = 1 + black_clip - toe
//   shoulder(L) = shoulder + ss * tanh(slope / ss * (L - l_shoulder)),      ss = 1 + white_clip - shoulder
// The toe takes over below the output 1 - toe and falls toward -black_clip, the shoulder takes over above the output
// `shoulder` and rises toward 1 + white_clip; a positive black (white) clip makes the curve reach 0 (1) at a finite
// input. Mid gray anchors it: 0.18 maps to 0.18, on the toe when the toe reaches above 0.18 (toe < 0.82), on the line
// otherwise. When the shoulder starts below the toe's end (l_shoulder < l_toe, as with the defaults), there is no line:
// toe and shoulder are blended across the overlap with a smoothstep weight, as Unreal's curve does. The defaults are
// Unreal's (0.88, 0.55, 0.26, 0, 0.04), its match of the ACES film curve. The output is clipped to [0, 1]: like
// Filmic and ACES, this is a curve for SDR output.
//
// The shaders evaluate it in log2(x), so the constants are converted here: params[0] = (l_toe, l_shoulder, a,
// slope) in log2 units, params[1] = (1 - toe, ts, shoulder, ss), params[2] = (blend scale, blend offset,
// slope / ts, slope / ss), the last two in log2 units too. webgpu_notes/work/results/56-pp-custom-tonemap/ has a
// numpy model of the curve written from this description, which the renders are checked against.
RendererEnvironmentStorage::TonemapCustomCurve RendererEnvironmentStorage::tonemap_custom_compute_curve(float p_slope, float p_toe, float p_shoulder, float p_black_clip, float p_white_clip) {
	// Guards for the ends of the ranges, where a segment would become a step: a slope of 0 or a toe (shoulder) that
	// fills the whole range with no clip.
	const double slope = MAX(double(p_slope), 0.01);
	const double toe = CLAMP(double(p_toe), 0.0, 1.0);
	const double shoulder = CLAMP(double(p_shoulder), 0.0, 1.0);
	const double black_clip = MAX(double(p_black_clip), 0.0);
	const double white_clip = MAX(double(p_white_clip), 0.0);
	const double ts = MAX(1.0 + black_clip - toe, 1e-4);
	const double ss = MAX(1.0 + white_clip - shoulder, 1e-4);

	const double mid_gray = 0.18;
	const double l_mid_gray = Math::log(mid_gray) / Math::log(10.0);
	double a;
	double l_toe;
	if (toe < 1.0 - mid_gray) {
		// Mid gray is on the toe: toe(l_mid_gray) = 0.18. The atanh argument is in (-1, 0) here.
		const double b = (mid_gray - (1.0 - toe)) / ts;
		l_toe = l_mid_gray - ts / slope * 0.5 * Math::log((1.0 + b) / (1.0 - b));
		a = (1.0 - toe) / slope - l_toe;
	} else {
		// Mid gray is on the line: line(l_mid_gray) = 0.18.
		a = mid_gray / slope - l_mid_gray;
		l_toe = (1.0 - toe) / slope - a;
	}
	const double l_shoulder = shoulder / slope - a;

	// Everything in log2(x) for the shaders: L10 = L2 * log10(2).
	const double log10_2 = Math::log(2.0) / Math::log(10.0);
	const double slope2 = slope * log10_2;
	const double lo = MIN(l_toe, l_shoulder) / log10_2;
	const double hi = MAX(l_toe, l_shoulder) / log10_2;
	const double blend_scale = 1.0 / MAX(hi - lo, 1e-6);

	TonemapCustomCurve curve;
	curve.params[0][0] = l_toe / log10_2;
	curve.params[0][1] = l_shoulder / log10_2;
	curve.params[0][2] = a / log10_2;
	curve.params[0][3] = slope2;
	curve.params[1][0] = 1.0 - toe;
	curve.params[1][1] = ts;
	curve.params[1][2] = shoulder;
	curve.params[1][3] = ss;
	curve.params[2][0] = blend_scale;
	curve.params[2][1] = -lo * blend_scale;
	curve.params[2][2] = slope2 / ts;
	curve.params[2][3] = slope2 / ss;

	// White: the input shown as white (half an 8-bit step below 1.0), from the shoulder (or the line, if the shoulder
	// starts above it). The blend can move it slightly; it only sets glow's Screen blend range.
	const double white_output = 1.0 - 0.5 / 255.0;
	double l_white;
	if (white_output > shoulder) {
		const double w = (white_output - shoulder) / ss; // In (0, 1): the shoulder rises toward 1 + white_clip.
		l_white = l_shoulder + ss / slope * 0.5 * Math::log((1.0 + w) / (1.0 - w));
	} else {
		l_white = white_output / slope - a;
	}
	curve.white = CLAMP(Math::pow(10.0, l_white), 1.0, 1e6);
	return curve;
}

void RendererEnvironmentStorage::environment_set_tonemap_custom(RID p_env, float p_slope, float p_toe, float p_shoulder, float p_black_clip, float p_white_clip) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->tonemap_custom_slope = p_slope;
	env->tonemap_custom_toe = p_toe;
	env->tonemap_custom_shoulder = p_shoulder;
	env->tonemap_custom_black_clip = p_black_clip;
	env->tonemap_custom_white_clip = p_white_clip;
}

void RendererEnvironmentStorage::environment_set_tonemap_custom_grade(RID p_env, RSE::EnvironmentTonemapWorkingSpace p_working_space, float p_pre_saturation, float p_post_saturation, float p_blue_correction, bool p_reference_glow, bool p_red_modifier) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->tonemap_custom_working_space = p_working_space;
	env->tonemap_custom_pre_saturation = p_pre_saturation;
	env->tonemap_custom_post_saturation = p_post_saturation;
	env->tonemap_custom_blue_correction = p_blue_correction;
	env->tonemap_custom_reference_glow = p_reference_glow;
	env->tonemap_custom_red_modifier = p_red_modifier;
}

RSE::EnvironmentTonemapWorkingSpace RendererEnvironmentStorage::environment_get_tonemap_custom_working_space(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_TONEMAP_WORKING_SPACE_REC709);
	return env->tonemap_custom_working_space;
}

float RendererEnvironmentStorage::environment_get_tonemap_custom_slope(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.88);
	return env->tonemap_custom_slope;
}

float RendererEnvironmentStorage::environment_get_tonemap_custom_toe(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.55);
	return env->tonemap_custom_toe;
}

float RendererEnvironmentStorage::environment_get_tonemap_custom_shoulder(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.26);
	return env->tonemap_custom_shoulder;
}

float RendererEnvironmentStorage::environment_get_tonemap_custom_black_clip(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->tonemap_custom_black_clip;
}

float RendererEnvironmentStorage::environment_get_tonemap_custom_white_clip(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.04);
	return env->tonemap_custom_white_clip;
}

bool RendererEnvironmentStorage::environment_fill_effects_buffer(RID p_env, EnvironmentEffectsUBO &r_ubo) const {
	r_ubo = EnvironmentEffectsUBO();
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env) {
		return false;
	}
	bool used = false;
	if (env->tone_mapper == RSE::ENV_TONE_MAPPER_CUSTOM) {
		const TonemapCustomCurve curve = tonemap_custom_compute_curve(env->tonemap_custom_slope, env->tonemap_custom_toe, env->tonemap_custom_shoulder, env->tonemap_custom_black_clip, env->tonemap_custom_white_clip);
		r_ubo.header[0] |= ENVIRONMENT_EFFECTS_TONEMAP_CUSTOM;
		memcpy(r_ubo.tonemap_custom, curve.params, sizeof(r_ubo.tonemap_custom));
		r_ubo.tonemap_custom_grade[0] = env->tonemap_custom_pre_saturation;
		r_ubo.tonemap_custom_grade[1] = env->tonemap_custom_post_saturation;
		r_ubo.tonemap_custom_grade[2] = env->tonemap_custom_blue_correction;
		r_ubo.tonemap_custom_grade[3] = 0.0f;
		r_ubo.tonemap_custom_sweeteners[0] = env->tonemap_custom_working_space == RSE::ENV_TONEMAP_WORKING_SPACE_ACESCG ? 1.0f : 0.0f;
		r_ubo.tonemap_custom_sweeteners[1] = env->tonemap_custom_reference_glow ? 1.0f : 0.0f;
		r_ubo.tonemap_custom_sweeteners[2] = env->tonemap_custom_red_modifier ? 1.0f : 0.0f;
		used = true;
	}
	if (environment_is_scene_grading_active(p_env)) {
		const Environment::SceneGradingRange &all = env->scene_grading[RSE::ENV_SCENE_GRADING_RANGE_ALL];
		for (int range = 0; range < 3; range++) {
			// A range's settings act on top of the whole image's: the factors multiply, the offsets add.
			const Environment::SceneGradingRange &part = env->scene_grading[RSE::ENV_SCENE_GRADING_RANGE_SHADOWS + range];
			float (*out)[4] = &r_ubo.scene_grading[range * 5];
			for (int i = 0; i < 3; i++) {
				out[0][i] = MAX(all.saturation[i] * part.saturation[i], 0.0f);
				out[1][i] = MAX(all.contrast[i] * part.contrast[i], 0.0f);
				out[2][i] = 1.0f / MAX(all.gamma[i] * part.gamma[i], 0.01f);
				out[3][i] = all.gain[i] * part.gain[i];
				out[4][i] = all.offset[i] + part.offset[i];
			}
		}
		r_ubo.scene_grading[0][3] = env->scene_grading_shadows_max;
		r_ubo.scene_grading[1][3] = env->scene_grading_highlights_min;
		used = true;
	}
	return used;
}

// Scene grading

void RendererEnvironmentStorage::environment_set_scene_grading(RID p_env, bool p_enable, float p_shadows_max, float p_highlights_min) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->scene_grading_enabled = p_enable;
	env->scene_grading_shadows_max = p_shadows_max;
	env->scene_grading_highlights_min = p_highlights_min;
}

void RendererEnvironmentStorage::environment_set_scene_grading_range(RID p_env, RSE::EnvironmentSceneGradingRange p_range, const Color &p_saturation, const Color &p_contrast, const Color &p_gamma, const Color &p_gain, const Vector3 &p_offset) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	ERR_FAIL_INDEX(p_range, RSE::ENV_SCENE_GRADING_RANGE_MAX);
	Environment::SceneGradingRange &range = env->scene_grading[p_range];
	range.saturation = p_saturation;
	range.contrast = p_contrast;
	range.gamma = p_gamma;
	range.gain = p_gain;
	range.offset = p_offset;
}

bool RendererEnvironmentStorage::environment_is_scene_grading_active(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env || !env->scene_grading_enabled) {
		return false;
	}
	const Environment::SceneGradingRange neutral;
	for (const Environment::SceneGradingRange &range : env->scene_grading) {
		for (int i = 0; i < 3; i++) {
			// Alpha is not read.
			if (range.saturation[i] != neutral.saturation[i] || range.contrast[i] != neutral.contrast[i] || range.gamma[i] != neutral.gamma[i] || range.gain[i] != neutral.gain[i] || range.offset[i] != neutral.offset[i]) {
				return true;
			}
		}
	}
	return false;
}

// Fog

void RendererEnvironmentStorage::environment_set_fog(RID p_env, bool p_enable, const Color &p_light_color, float p_light_energy, float p_sun_scatter, float p_density, float p_height, float p_height_density, float p_fog_aerial_perspective, float p_sky_affect, RSE::EnvironmentFogMode p_mode) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->fog_enabled = p_enable;
	env->fog_mode = p_mode;
	env->fog_light_color = p_light_color;
	env->fog_light_energy = p_light_energy;
	env->fog_sun_scatter = p_sun_scatter;
	env->fog_density = p_density;
	env->fog_height = p_height;
	env->fog_height_density = p_height_density;
	env->fog_aerial_perspective = p_fog_aerial_perspective;
	env->fog_sky_affect = p_sky_affect;
}

bool RendererEnvironmentStorage::environment_get_fog_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->fog_enabled;
}

RSE::EnvironmentFogMode RendererEnvironmentStorage::environment_get_fog_mode(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_FOG_MODE_EXPONENTIAL);
	return env->fog_mode;
}

Color RendererEnvironmentStorage::environment_get_fog_light_color(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Color(0.5, 0.6, 0.7));
	return env->fog_light_color;
}

float RendererEnvironmentStorage::environment_get_fog_light_energy(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->fog_light_energy;
}

float RendererEnvironmentStorage::environment_get_fog_sun_scatter(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_sun_scatter;
}

float RendererEnvironmentStorage::environment_get_fog_density(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.001);
	return env->fog_density;
}

float RendererEnvironmentStorage::environment_get_fog_height(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_height;
}

float RendererEnvironmentStorage::environment_get_fog_height_density(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_height_density;
}

float RendererEnvironmentStorage::environment_get_fog_aerial_perspective(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_aerial_perspective;
}

float RendererEnvironmentStorage::environment_get_fog_sky_affect(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_sky_affect;
}

// Depth Fog

void RendererEnvironmentStorage::environment_set_fog_depth(RID p_env, float p_curve, float p_begin, float p_end) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->fog_depth_curve = p_curve;
	env->fog_depth_begin = p_begin;
	env->fog_depth_end = p_end;
}

float RendererEnvironmentStorage::environment_get_fog_depth_curve(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_depth_curve;
}

float RendererEnvironmentStorage::environment_get_fog_depth_begin(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_depth_begin;
}

float RendererEnvironmentStorage::environment_get_fog_depth_end(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->fog_depth_end;
}

// Volumetric Fog

void RendererEnvironmentStorage::environment_set_volumetric_fog(RID p_env, bool p_enable, float p_density, const Color &p_albedo, const Color &p_emission, float p_emission_energy, float p_anisotropy, float p_length, float p_detail_spread, float p_gi_inject, bool p_temporal_reprojection, float p_temporal_reprojection_amount, float p_ambient_inject, float p_sky_affect) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
#ifdef DEBUG_ENABLED
	if (OS::get_singleton()->get_current_rendering_method() == "mobile" && p_enable) {
		WARN_PRINT_ONCE_ED("Volumetric fog is only available when using the Forward+ or Compatibility renderer.");
	}
#endif
	env->volumetric_fog_enabled = p_enable;
	env->volumetric_fog_density = p_density;
	env->volumetric_fog_scattering = p_albedo;
	env->volumetric_fog_emission = p_emission;
	env->volumetric_fog_emission_energy = p_emission_energy;
	env->volumetric_fog_anisotropy = p_anisotropy;
	env->volumetric_fog_length = p_length;
	env->volumetric_fog_detail_spread = p_detail_spread;
	env->volumetric_fog_gi_inject = p_gi_inject;
	env->volumetric_fog_temporal_reprojection = p_temporal_reprojection;
	env->volumetric_fog_temporal_reprojection_amount = p_temporal_reprojection_amount;
	env->volumetric_fog_ambient_inject = p_ambient_inject;
	env->volumetric_fog_sky_affect = p_sky_affect;
}

bool RendererEnvironmentStorage::environment_get_volumetric_fog_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->volumetric_fog_enabled;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_density(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.01);
	return env->volumetric_fog_density;
}

Color RendererEnvironmentStorage::environment_get_volumetric_fog_scattering(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Color(1, 1, 1));
	return env->volumetric_fog_scattering;
}

Color RendererEnvironmentStorage::environment_get_volumetric_fog_emission(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Color(0, 0, 0));
	return env->volumetric_fog_emission;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_emission_energy(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->volumetric_fog_emission_energy;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_anisotropy(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.2);
	return env->volumetric_fog_anisotropy;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_length(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 64.0);
	return env->volumetric_fog_length;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_detail_spread(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 2.0);
	return env->volumetric_fog_detail_spread;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_gi_inject(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->volumetric_fog_gi_inject;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_sky_affect(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->volumetric_fog_sky_affect;
}

bool RendererEnvironmentStorage::environment_get_volumetric_fog_temporal_reprojection(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, true);
	return env->volumetric_fog_temporal_reprojection;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_temporal_reprojection_amount(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.9);
	return env->volumetric_fog_temporal_reprojection_amount;
}

float RendererEnvironmentStorage::environment_get_volumetric_fog_ambient_inject(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->volumetric_fog_ambient_inject;
}

// GLARE

void RendererEnvironmentStorage::environment_set_lens_flare(RID p_env, bool p_enable, float p_intensity, float p_threshold, int p_ghost_count, float p_halo_intensity, float p_chromatic_aberration) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->glare.lens_flare_enabled = p_enable;
	env->glare.lens_flare_intensity = MAX(p_intensity, 0.0f);
	env->glare.lens_flare_threshold = MAX(p_threshold, 0.0f);
	env->glare.lens_flare_ghost_count = CLAMP(p_ghost_count, 0, 8);
	env->glare.lens_flare_halo_intensity = MAX(p_halo_intensity, 0.0f);
	env->glare.lens_flare_chromatic_aberration = MAX(p_chromatic_aberration, 0.0f);
}

void RendererEnvironmentStorage::environment_set_veiling_glare(RID p_env, bool p_enable, float p_strength) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->glare.veiling_glare_enabled = p_enable;
	env->glare.veiling_glare_strength = MAX(p_strength, 0.0f);
}

void RendererEnvironmentStorage::environment_set_diffusion_filter(RID p_env, bool p_enable, float p_strength, bool p_black) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->glare.diffusion_filter_enabled = p_enable;
	env->glare.diffusion_filter_strength = MAX(p_strength, 0.0f);
	env->glare.diffusion_filter_black = p_black;
}

CameraGlareEnvironment RendererEnvironmentStorage::environment_get_camera_glare(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env) {
		return CameraGlareEnvironment(); // No Environment: no glare.
	}
	return env->glare;
}

// LIGHT SHAFTS

void RendererEnvironmentStorage::environment_set_light_shafts(RID p_env, bool p_enable, float p_intensity, float p_threshold, float p_decay, const Color &p_tint) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->light_shafts.enabled = p_enable;
	env->light_shafts.intensity = MAX(p_intensity, 0.0f);
	env->light_shafts.threshold = MAX(p_threshold, 0.0f);
	// Without extinction a shaft would reach across the whole frame; a floor keeps the march finite (see below).
	env->light_shafts.decay = MAX(p_decay, 0.01f);
	env->light_shafts.tint = p_tint;
}

void RendererEnvironmentStorage::environment_set_light_shafts_quality(RSE::EnvironmentLightShaftsQuality p_quality) {
	// Samples along each shaft. GPU Gems 3 ch. 13 (Mitchell) takes 100 at full resolution without jitter; with the
	// per-pixel jitter the blur pass applies, a quarter-resolution buffer needs far fewer (measured in
	// webgpu_notes/work/results/46-pp-light-shafts).
	switch (p_quality) {
		case RSE::ENV_LIGHT_SHAFTS_QUALITY_LOW:
			light_shafts_sample_count = 16;
			break;
		case RSE::ENV_LIGHT_SHAFTS_QUALITY_HIGH:
			light_shafts_sample_count = 64;
			break;
		default:
			light_shafts_sample_count = 32;
			break;
	}
}

/* Light shafts
 *
 * Mitchell's radial blur (GPU Gems 3 ch. 13, 2007) averages N mask samples spaced along the segment to the sun,
 * weighted by decay^i. Its look therefore changes with the sample count and with the sun's distance on screen. Here the
 * same idea is a weighted mean over screen distance t, in frame heights so it is the same at every resolution:
 *
 *   S(p) = integral_0^L exp(-decay t) M(p + t u) dt / integral_0^L exp(-decay t) dt
 *
 * M is the sky above the threshold, u the direction toward the sun and L the distance to it. A uniform sky gives S = M,
 * a pixel on the sun keeps the sun's brightness, and sky that an occluder hides from the ray darkens it in proportion
 * to its weight. decay is an extinction coefficient (Beer-Lambert) on the way from the pixel toward the sun, so 1 / decay
 * is how far, in frame heights, the shafts reach from the bright sky: past a disk of radius r at distance D, S falls as
 * M (exp(-decay (D - r)) - exp(-decay D)) / (1 - exp(-decay D)), i.e. as exp(-decay D) far out. The march stops where
 * the weight falls below 1/1000 of its start (L <= ln(1000) / decay).
 *
 * The shader takes N stratified samples over [0, L] (the quality setting), each of the mask first averaged along the
 * same line over one stride, ln(1000) / decay / N, by 16 samples of its own. A sun disk smaller than a stride is then
 * integrated rather than hit or missed per pixel (which showed as a coarse diagonal pattern of the per-pixel jitter),
 * at the price of smoothing the shafts lengthwise by that stride; nothing is smoothed across them. The result is the
 * same at every sample count but for that stride; the quality setting changes the noise and the stride.
 *
 * (A first version added the sun's own mask past the end of the march, exp(-decay L) M(sun), so the weights summed to
 * 1 over an infinite ray. It treated a small bright sun disk as an infinite one: the disk bloomed over the whole frame,
 * through every occluder.)
 */

// The fade as the sun leaves the frame, in frame heights outside its edge: a look choice. Shafts from an off-screen
// sun come only from the sky in the frame, so without the fade they would end abruptly where that sky does.
static constexpr float LIGHT_SHAFTS_EDGE_FADE = 0.5f;

RendererEnvironmentStorage::LightShaftsSun RendererEnvironmentStorage::light_shafts_compute_sun(const Vector3 &p_sun_direction, const Transform3D &p_camera_transform, const Projection &p_projection, bool p_orthogonal, float p_aspect, bool p_flip_y) {
	LightShaftsSun sun;
	// The sun is a direction, a point at infinity: w = 0, so the camera's position does not matter.
	const Vector3 view_dir = p_camera_transform.basis.xform_inv(p_sun_direction).normalized();
	const Vector4 clip = p_projection.xform(Vector4(view_dir.x, view_dir.y, view_dir.z, 0.0));

	if (p_orthogonal) {
		// Every view ray is parallel, so the sun has no point on screen: the shafts are parallel too, along the sun's
		// direction projected onto the frame (NDC is y up, uv y down; x in frame heights).
		Vector2 dir = Vector2(clip.x * 0.5f * p_aspect, (p_flip_y ? -0.5f : 0.5f) * clip.y);
		if (view_dir.z >= 0.0f || dir.length() < 1e-5f) {
			return sun; // Behind the camera, or straight down the view axis: no direction to blur along.
		}
		dir.normalize();
		sun.position[0] = dir.x;
		sun.position[1] = dir.y;
		sun.position[2] = 0.0f;
		sun.position[3] = p_aspect;
		// Fade in over the first ~15 degrees in front of the camera (a look choice, as the edge fade).
		sun.fade = CLAMP(-view_dir.z * 4.0f, 0.0f, 1.0f);
		return sun;
	}

	if (clip.w <= 1e-6f) {
		return sun; // Behind the camera (or level with it): its projection is meaningless.
	}
	const float ndc_y = clip.y / clip.w;
	const Vector2 uv = Vector2(clip.x / clip.w * 0.5f + 0.5f, p_flip_y ? 0.5f - ndc_y * 0.5f : 0.5f + ndc_y * 0.5f);
	sun.position[0] = uv.x;
	sun.position[1] = uv.y;
	sun.position[2] = 1.0f;
	sun.position[3] = p_aspect;
	const Vector2 outside = Vector2(MAX(MAX(-uv.x, uv.x - 1.0f), 0.0f) * p_aspect, MAX(MAX(-uv.y, uv.y - 1.0f), 0.0f));
	const float t = CLAMP(outside.length() / LIGHT_SHAFTS_EDGE_FADE, 0.0f, 1.0f);
	sun.fade = 1.0f - t * t * (3.0f - 2.0f * t); // 1 - smoothstep.
	return sun;
}

RendererEnvironmentStorage::LightShafts RendererEnvironmentStorage::environment_get_light_shafts(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env) {
		return LightShafts(); // No Environment: no light shafts.
	}
	LightShafts shafts = env->light_shafts;
	shafts.sample_count = light_shafts_sample_count;
	return shafts;
}

// ATMOSPHERE

void RendererEnvironmentStorage::environment_set_atmosphere(RID p_env, bool p_enable, float p_planet_radius, float p_atmosphere_height, float p_ground_altitude, const Color &p_ground_albedo, float p_intensity, float p_sun_disc_intensity) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.enabled = p_enable;
	env->atmosphere.planet_radius = CLAMP(p_planet_radius, 1000.0f, 1.0e8f);
	env->atmosphere.atmosphere_height = CLAMP(p_atmosphere_height, 1000.0f, 1.0e7f);
	env->atmosphere.ground_altitude = MAX(p_ground_altitude, 0.0f);
	env->atmosphere.ground_albedo = p_ground_albedo;
	env->atmosphere.intensity = MAX(p_intensity, 0.0f);
	env->atmosphere.sun_disc_intensity = MAX(p_sun_disc_intensity, 0.0f);
}

void RendererEnvironmentStorage::environment_set_atmosphere_scattering(RID p_env, const Color &p_rayleigh_scattering, float p_rayleigh_density, float p_mie_density, float p_mie_anisotropy, float p_ozone_density, float p_aerial_perspective, float p_aerial_distance_scale) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.rayleigh_scattering = p_rayleigh_scattering;
	env->atmosphere.rayleigh_density = MAX(p_rayleigh_density, 0.0f);
	env->atmosphere.mie_density = MAX(p_mie_density, 0.0f);
	env->atmosphere.mie_anisotropy = CLAMP(p_mie_anisotropy, -0.99f, 0.99f);
	env->atmosphere.ozone_density = MAX(p_ozone_density, 0.0f);
	env->atmosphere.aerial_perspective = CLAMP(p_aerial_perspective, 0.0f, 1.0f);
	env->atmosphere.aerial_distance_scale = MAX(p_aerial_distance_scale, 0.0f);
}

void RendererEnvironmentStorage::environment_set_atmosphere_look(RID p_env, bool p_affects_sky, const Color &p_aerial_color, float p_aerial_color_mix) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.affects_sky = p_affects_sky;
	// Only the hue is used: the inscatter keeps its own brightness.
	Color linear = p_aerial_color.srgb_to_linear();
	float luminance = linear.r * 0.2126f + linear.g * 0.7152f + linear.b * 0.0722f;
	if (luminance > 1e-4f) {
		env->atmosphere.aerial_color = Color(linear.r / luminance, linear.g / luminance, linear.b / luminance);
		env->atmosphere.aerial_color_mix = CLAMP(p_aerial_color_mix, 0.0f, 1.0f);
	} else {
		env->atmosphere.aerial_color = Color(1, 1, 1);
		env->atmosphere.aerial_color_mix = 0.0f; // Black has no hue to mix towards.
	}
}

void RendererEnvironmentStorage::environment_set_atmosphere_sun(RID p_env, float p_angular_size, float p_limb_darkening, float p_corona, float p_corona_size, float p_shafts) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.sun_angular_size = CLAMP(p_angular_size, 0.0f, 90.0f);
	env->atmosphere.sun_limb_darkening = CLAMP(p_limb_darkening, 0.0f, 1.0f);
	env->atmosphere.sun_corona = MAX(p_corona, 0.0f);
	env->atmosphere.sun_corona_size = CLAMP(p_corona_size, 1.0f, 64.0f);
	env->atmosphere.shafts = CLAMP(p_shafts, 0.0f, 4.0f);
}

void RendererEnvironmentStorage::environment_set_atmosphere_night(RID p_env, bool p_moon_enabled, float p_moon_disc_intensity, float p_stars_intensity, float p_milky_way_intensity, const Basis &p_stars_rotation) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.moon_enabled = p_moon_enabled;
	env->atmosphere.moon_disc_intensity = MAX(p_moon_disc_intensity, 0.0f);
	env->atmosphere.stars_intensity = MAX(p_stars_intensity, 0.0f);
	env->atmosphere.milky_way_intensity = MAX(p_milky_way_intensity, 0.0f);
	env->atmosphere.stars_rotation = p_stars_rotation.orthonormalized();
}

void RendererEnvironmentStorage::environment_set_atmosphere_overcast(RID p_env, float p_overcast, float p_brightness) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.overcast = CLAMP(p_overcast, 0.0f, 1.0f);
	env->atmosphere.overcast_brightness = MAX(p_brightness, 0.0f);
}

void RendererEnvironmentStorage::environment_set_atmosphere_medium(RID p_env, const Color &p_mie_color, const Color &p_ozone_absorption, float p_rayleigh_scale_height, float p_mie_scale_height) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->atmosphere.mie_color = Color(MAX(p_mie_color.r, 0.0f), MAX(p_mie_color.g, 0.0f), MAX(p_mie_color.b, 0.0f));
	env->atmosphere.ozone_absorption = Color(MAX(p_ozone_absorption.r, 0.0f), MAX(p_ozone_absorption.g, 0.0f), MAX(p_ozone_absorption.b, 0.0f));
	env->atmosphere.rayleigh_scale_height = CLAMP(p_rayleigh_scale_height, 100.0f, 1.0e6f);
	env->atmosphere.mie_scale_height = CLAMP(p_mie_scale_height, 100.0f, 1.0e6f);
}

void RendererEnvironmentStorage::environment_set_atmosphere_quality(RSE::EnvironmentAtmosphereQuality p_quality) {
	atmosphere_quality = CLAMP(int(p_quality), 0, int(RSE::ENV_ATMOSPHERE_QUALITY_ULTRA));
}

RSE::EnvironmentAtmosphereQuality RendererEnvironmentStorage::environment_get_atmosphere_quality() const {
	return RSE::EnvironmentAtmosphereQuality(atmosphere_quality);
}

RendererEnvironmentStorage::Atmosphere RendererEnvironmentStorage::environment_get_atmosphere(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env) {
		return Atmosphere(); // No Environment: no atmosphere.
	}
	Atmosphere atmosphere = env->atmosphere;
	atmosphere.quality = atmosphere_quality;
	return atmosphere;
}

// VOLUMETRIC CLOUDS

void RendererEnvironmentStorage::environment_set_volumetric_clouds(RID p_env, bool p_enable, float p_coverage, float p_density, float p_altitude, float p_thickness, float p_scale, float p_cloud_type) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->volumetric_clouds.enabled = p_enable;
	env->volumetric_clouds.coverage = CLAMP(p_coverage, 0.0f, 1.0f);
	env->volumetric_clouds.density = MAX(p_density, 0.0f);
	env->volumetric_clouds.altitude = MAX(p_altitude, 0.0f);
	env->volumetric_clouds.thickness = CLAMP(p_thickness, 100.0f, 50000.0f);
	env->volumetric_clouds.scale = CLAMP(p_scale, 0.05f, 100.0f);
	env->volumetric_clouds.cloud_type = CLAMP(p_cloud_type, 0.0f, 1.0f);
}

void RendererEnvironmentStorage::environment_set_volumetric_clouds_look(RID p_env, float p_brightness, float p_wind_direction, float p_wind_speed, float p_shadow_strength, float p_shadow_distance, float p_max_distance) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->volumetric_clouds.brightness = MAX(p_brightness, 0.0f);
	env->volumetric_clouds.wind_direction = p_wind_direction;
	env->volumetric_clouds.wind_speed = p_wind_speed;
	env->volumetric_clouds.shadow_strength = CLAMP(p_shadow_strength, 0.0f, 1.0f);
	env->volumetric_clouds.shadow_distance = CLAMP(p_shadow_distance, 500.0f, 500000.0f);
	env->volumetric_clouds.max_distance = CLAMP(p_max_distance, 2000.0f, 1.0e6f);
}

void RendererEnvironmentStorage::environment_set_volumetric_clouds_light(RID p_env, const Color &p_albedo, RSE::EnvironmentVolumetricCloudsAmbientSource p_ambient_source, const Color &p_ambient_color, float p_ambient_energy, float p_aerial_perspective, float p_sun_energy) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->volumetric_clouds.albedo = Color(MAX(p_albedo.r, 0.0f), MAX(p_albedo.g, 0.0f), MAX(p_albedo.b, 0.0f));
	env->volumetric_clouds.ambient_source = p_ambient_source;
	env->volumetric_clouds.ambient_color = Color(MAX(p_ambient_color.r, 0.0f), MAX(p_ambient_color.g, 0.0f), MAX(p_ambient_color.b, 0.0f));
	env->volumetric_clouds.ambient_energy = MAX(p_ambient_energy, 0.0f);
	env->volumetric_clouds.aerial_perspective = CLAMP(p_aerial_perspective, 0.0f, 1.0f);
	env->volumetric_clouds.sun_energy = MAX(p_sun_energy, 0.0f);
}

void RendererEnvironmentStorage::environment_set_volumetric_clouds_quality(RSE::EnvironmentVolumetricCloudsQuality p_quality) {
	volumetric_clouds_quality = CLAMP(int(p_quality), 0, int(RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_ULTRA));
}

RSE::EnvironmentVolumetricCloudsQuality RendererEnvironmentStorage::environment_get_volumetric_clouds_quality() const {
	return RSE::EnvironmentVolumetricCloudsQuality(volumetric_clouds_quality);
}

RendererEnvironmentStorage::VolumetricClouds RendererEnvironmentStorage::environment_get_volumetric_clouds(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	if (!env) {
		return VolumetricClouds(); // No Environment: no clouds.
	}
	VolumetricClouds clouds = env->volumetric_clouds;
	clouds.quality = volumetric_clouds_quality;
	return clouds;
}

// GLOW

void RendererEnvironmentStorage::environment_set_glow(RID p_env, bool p_enable, Vector<float> p_levels, float p_intensity, float p_strength, float p_mix, float p_bloom_threshold, RSE::EnvironmentGlowBlendMode p_blend_mode, float p_hdr_bleed_threshold, float p_hdr_bleed_scale, float p_hdr_luminance_cap, float p_glow_map_strength, RID p_glow_map) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	ERR_FAIL_COND_MSG(p_levels.size() != 7, "Size of array of glow levels must be 7");
	env->glow_enabled = p_enable;
	env->glow_levels = p_levels;
	env->glow_intensity = p_intensity;
	env->glow_strength = p_strength;
	env->glow_mix = p_mix;
	env->glow_bloom = p_bloom_threshold;
	env->glow_blend_mode = p_blend_mode;
	env->glow_hdr_bleed_threshold = p_hdr_bleed_threshold;
	env->glow_hdr_bleed_scale = p_hdr_bleed_scale;
	env->glow_hdr_luminance_cap = p_hdr_luminance_cap;
	env->glow_map_strength = p_glow_map_strength;
	env->glow_map = p_glow_map;
}

bool RendererEnvironmentStorage::environment_get_glow_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->glow_enabled;
}

Vector<float> RendererEnvironmentStorage::environment_get_glow_levels(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Vector<float>());
	return env->glow_levels;
}

float RendererEnvironmentStorage::environment_get_glow_intensity(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.3);
	return env->glow_intensity;
}

float RendererEnvironmentStorage::environment_get_glow_strength(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->glow_strength;
}

float RendererEnvironmentStorage::environment_get_glow_bloom(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->glow_bloom;
}

float RendererEnvironmentStorage::environment_get_glow_mix(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.01);
	return env->glow_mix;
}

RSE::EnvironmentGlowBlendMode RendererEnvironmentStorage::environment_get_glow_blend_mode(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_GLOW_BLEND_MODE_SCREEN);
	return env->glow_blend_mode;
}

float RendererEnvironmentStorage::environment_get_glow_hdr_bleed_threshold(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->glow_hdr_bleed_threshold;
}

float RendererEnvironmentStorage::environment_get_glow_hdr_luminance_cap(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 12.0);
	return env->glow_hdr_luminance_cap;
}

float RendererEnvironmentStorage::environment_get_glow_hdr_bleed_scale(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 2.0);
	return env->glow_hdr_bleed_scale;
}

float RendererEnvironmentStorage::environment_get_glow_map_strength(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->glow_map_strength;
}

RID RendererEnvironmentStorage::environment_get_glow_map(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RID());
	return env->glow_map;
}

// SSR

void RendererEnvironmentStorage::environment_set_ssr(RID p_env, bool p_enable, int p_max_steps, float p_fade_int, float p_fade_out, float p_depth_tolerance) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
#ifdef DEBUG_ENABLED
	if (OS::get_singleton()->get_current_rendering_method() != "forward_plus" && p_enable) {
		WARN_PRINT_ONCE_ED("Screen-space reflections (SSR) are only available when using the Forward+ renderer.");
	}
#endif
	env->ssr_enabled = p_enable;
	env->ssr_max_steps = p_max_steps;
	env->ssr_fade_in = p_fade_int;
	env->ssr_fade_out = p_fade_out;
	env->ssr_depth_tolerance = p_depth_tolerance;
}

bool RendererEnvironmentStorage::environment_get_ssr_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->ssr_enabled;
}

int RendererEnvironmentStorage::environment_get_ssr_max_steps(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 64);
	return env->ssr_max_steps;
}

float RendererEnvironmentStorage::environment_get_ssr_fade_in(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.15);
	return env->ssr_fade_in;
}

float RendererEnvironmentStorage::environment_get_ssr_fade_out(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 2.0);
	return env->ssr_fade_out;
}

float RendererEnvironmentStorage::environment_get_ssr_depth_tolerance(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.5);
	return env->ssr_depth_tolerance;
}

// SSAO

void RendererEnvironmentStorage::environment_set_ssao(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_power, float p_detail, float p_horizon, float p_sharpness, float p_light_affect, float p_ao_channel_affect) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
#ifdef DEBUG_ENABLED
	if (OS::get_singleton()->get_current_rendering_method() == "mobile" && p_enable) {
		WARN_PRINT_ONCE_ED("Screen-space ambient occlusion (SSAO) is only available when using the Forward+ or Compatibility renderers.");
	}
#endif
	env->ssao_enabled = p_enable;
	env->ssao_radius = p_radius;
	env->ssao_intensity = p_intensity;
	env->ssao_power = p_power;
	env->ssao_detail = p_detail;
	env->ssao_horizon = p_horizon;
	env->ssao_sharpness = p_sharpness;
	env->ssao_direct_light_affect = p_light_affect;
	env->ssao_ao_channel_affect = p_ao_channel_affect;
}

bool RendererEnvironmentStorage::environment_get_ssao_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->ssao_enabled;
}

float RendererEnvironmentStorage::environment_get_ssao_radius(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->ssao_radius;
}

float RendererEnvironmentStorage::environment_get_ssao_intensity(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 2.0);
	return env->ssao_intensity;
}

float RendererEnvironmentStorage::environment_get_ssao_power(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.5);
	return env->ssao_power;
}

float RendererEnvironmentStorage::environment_get_ssao_detail(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.5);
	return env->ssao_detail;
}

float RendererEnvironmentStorage::environment_get_ssao_horizon(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.06);
	return env->ssao_horizon;
}

float RendererEnvironmentStorage::environment_get_ssao_sharpness(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.98);
	return env->ssao_sharpness;
}

float RendererEnvironmentStorage::environment_get_ssao_direct_light_affect(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->ssao_direct_light_affect;
}

float RendererEnvironmentStorage::environment_get_ssao_ao_channel_affect(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.0);
	return env->ssao_ao_channel_affect;
}

// SSIL

void RendererEnvironmentStorage::environment_set_ssil(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_sharpness, float p_normal_rejection) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
#ifdef DEBUG_ENABLED
	if (OS::get_singleton()->get_current_rendering_method() != "forward_plus" && p_enable) {
		WARN_PRINT_ONCE_ED("Screen-space indirect lighting (SSIL) is only available when using the Forward+ renderer.");
	}
#endif
	env->ssil_enabled = p_enable;
	env->ssil_radius = p_radius;
	env->ssil_intensity = p_intensity;
	env->ssil_sharpness = p_sharpness;
	env->ssil_normal_rejection = p_normal_rejection;
}

bool RendererEnvironmentStorage::environment_get_ssil_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->ssil_enabled;
}

float RendererEnvironmentStorage::environment_get_ssil_radius(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 5.0);
	return env->ssil_radius;
}

float RendererEnvironmentStorage::environment_get_ssil_intensity(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->ssil_intensity;
}

float RendererEnvironmentStorage::environment_get_ssil_sharpness(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.98);
	return env->ssil_sharpness;
}

float RendererEnvironmentStorage::environment_get_ssil_normal_rejection(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->ssil_normal_rejection;
}

// Micro shadows

void RendererEnvironmentStorage::environment_set_micro_shadows(RID p_env, bool p_enable, float p_opacity) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->micro_shadows_enabled = p_enable;
	env->micro_shadows_opacity = CLAMP(p_opacity, 0.0f, 1.0f);
}

bool RendererEnvironmentStorage::environment_get_micro_shadows_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->micro_shadows_enabled;
}

float RendererEnvironmentStorage::environment_get_micro_shadows_opacity(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->micro_shadows_opacity;
}

// SDFGI

void RendererEnvironmentStorage::environment_set_sdfgi(RID p_env, bool p_enable, int p_cascades, float p_min_cell_size, RSE::EnvironmentSDFGIYScale p_y_scale, bool p_use_occlusion, float p_bounce_feedback, bool p_read_sky, float p_energy, float p_normal_bias, float p_probe_bias) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
#ifdef DEBUG_ENABLED
	if (OS::get_singleton()->get_current_rendering_method() != "forward_plus" && p_enable) {
		WARN_PRINT_ONCE_ED("SDFGI is only available when using the Forward+ renderer.");
	}
#endif
	env->sdfgi_enabled = p_enable;
	env->sdfgi_cascades = p_cascades;
	env->sdfgi_min_cell_size = p_min_cell_size;
	env->sdfgi_use_occlusion = p_use_occlusion;
	env->sdfgi_bounce_feedback = p_bounce_feedback;
	env->sdfgi_read_sky_light = p_read_sky;
	env->sdfgi_energy = p_energy;
	env->sdfgi_normal_bias = p_normal_bias;
	env->sdfgi_probe_bias = p_probe_bias;
	env->sdfgi_y_scale = p_y_scale;
}

bool RendererEnvironmentStorage::environment_get_sdfgi_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->sdfgi_enabled;
}

int RendererEnvironmentStorage::environment_get_sdfgi_cascades(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 4);
	return env->sdfgi_cascades;
}

float RendererEnvironmentStorage::environment_get_sdfgi_min_cell_size(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.2);
	return env->sdfgi_min_cell_size;
}

bool RendererEnvironmentStorage::environment_get_sdfgi_use_occlusion(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->sdfgi_use_occlusion;
}

float RendererEnvironmentStorage::environment_get_sdfgi_bounce_feedback(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0.5);
	return env->sdfgi_bounce_feedback;
}

bool RendererEnvironmentStorage::environment_get_sdfgi_read_sky_light(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, true);
	return env->sdfgi_read_sky_light;
}

float RendererEnvironmentStorage::environment_get_sdfgi_energy(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->sdfgi_energy;
}

float RendererEnvironmentStorage::environment_get_sdfgi_normal_bias(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.1);
	return env->sdfgi_normal_bias;
}

float RendererEnvironmentStorage::environment_get_sdfgi_probe_bias(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.1);
	return env->sdfgi_probe_bias;
}

RSE::EnvironmentSDFGIYScale RendererEnvironmentStorage::environment_get_sdfgi_y_scale(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RSE::ENV_SDFGI_Y_SCALE_75_PERCENT);
	return env->sdfgi_y_scale;
}

// Adjustments

void RendererEnvironmentStorage::environment_set_adjustment(RID p_env, bool p_enable, float p_brightness, float p_contrast, float p_saturation, bool p_use_1d_color_correction, RID p_color_correction) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);

	env->adjustments_enabled = p_enable;
	// Scale brightness via the nonlinear sRGB transfer function to provide a
	// somewhat perceptually uniform brightness adjustment.
	env->adjustments_brightness = p_brightness < 0.04045f ? p_brightness * (1.0f / 12.92f) : Math::pow(float((p_brightness + 0.055f) * (1.0f / (1.055f))), 2.4f);
	env->adjustments_contrast = p_contrast;
	env->adjustments_saturation = p_saturation;
	env->use_1d_color_correction = p_use_1d_color_correction;
	env->color_correction = p_color_correction;
}

bool RendererEnvironmentStorage::environment_get_adjustments_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->adjustments_enabled;
}

float RendererEnvironmentStorage::environment_get_adjustments_brightness(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->adjustments_brightness;
}

float RendererEnvironmentStorage::environment_get_adjustments_contrast(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->adjustments_contrast;
}

float RendererEnvironmentStorage::environment_get_adjustments_saturation(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 1.0);
	return env->adjustments_saturation;
}

bool RendererEnvironmentStorage::environment_get_use_1d_color_correction(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->use_1d_color_correction;
}

RID RendererEnvironmentStorage::environment_get_color_correction(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, RID());
	return env->color_correction;
}

/* Color grading */

void RendererEnvironmentStorage::environment_set_color_grading(RID p_env, bool p_enable, const Color &p_color_filter, float p_hue_shift, float p_vibrance, const Color &p_lift, const Color &p_gamma, const Color &p_gain) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	RendererColorGrading::Params &grading = env->color_grading;
	grading.enabled = p_enable;
	grading.color_filter = p_color_filter;
	grading.hue_shift = p_hue_shift;
	grading.vibrance = p_vibrance;
	grading.lift = p_lift;
	grading.gamma = p_gamma;
	grading.gain = p_gain;
	env->color_grading_version++;
}

void RendererEnvironmentStorage::environment_set_color_grading_shadows_midtones_highlights(RID p_env, const Color &p_shadows, const Color &p_midtones, const Color &p_highlights, float p_shadows_start, float p_shadows_end, float p_highlights_start, float p_highlights_end) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	RendererColorGrading::Params &grading = env->color_grading;
	grading.shadows = p_shadows;
	grading.midtones = p_midtones;
	grading.highlights = p_highlights;
	grading.shadows_start = p_shadows_start;
	grading.shadows_end = p_shadows_end;
	grading.highlights_start = p_highlights_start;
	grading.highlights_end = p_highlights_end;
	env->color_grading_version++;
}

void RendererEnvironmentStorage::environment_set_color_grading_channel_mixer(RID p_env, const Vector3 &p_red, const Vector3 &p_green, const Vector3 &p_blue) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->color_grading.mixer_red = p_red;
	env->color_grading.mixer_green = p_green;
	env->color_grading.mixer_blue = p_blue;
	env->color_grading_version++;
}

void RendererEnvironmentStorage::environment_set_color_grading_split_toning(RID p_env, const Color &p_shadows, const Color &p_highlights, float p_balance) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	env->color_grading.split_shadows = p_shadows;
	env->color_grading.split_highlights = p_highlights;
	env->color_grading.split_balance = p_balance;
	env->color_grading_version++;
}

void RendererEnvironmentStorage::environment_set_color_grading_curves(RID p_env, const Vector<float> &p_master, const Vector<float> &p_red, const Vector<float> &p_green, const Vector<float> &p_blue, const Vector<float> &p_hue_vs_hue, const Vector<float> &p_hue_vs_sat, const Vector<float> &p_sat_vs_sat, const Vector<float> &p_lum_vs_sat) {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL(env);
	const Vector<float> *curves[RendererColorGrading::CURVE_MAX] = { &p_master, &p_red, &p_green, &p_blue, &p_hue_vs_hue, &p_hue_vs_sat, &p_sat_vs_sat, &p_lum_vs_sat };
	for (int i = 0; i < RendererColorGrading::CURVE_MAX; i++) {
		env->color_grading.curves[i] = *curves[i];
	}
	env->color_grading_version++;
}

bool RendererEnvironmentStorage::environment_get_color_grading_enabled(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, false);
	return env->color_grading.enabled;
}

uint64_t RendererEnvironmentStorage::environment_get_color_grading_version(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, 0);
	return env->color_grading_version;
}

Vector<uint8_t> RendererEnvironmentStorage::environment_bake_color_grading(RID p_env) const {
	Environment *env = environment_owner.get_or_null(p_env);
	ERR_FAIL_NULL_V(env, Vector<uint8_t>());
	return RendererColorGrading::bake(env->color_grading);
}
