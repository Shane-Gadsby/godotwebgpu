/**************************************************************************/
/*  environment.cpp                                                       */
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

#include "environment.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/resources/atmosphere_preset.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/sky.h"
#include "servers/rendering/rendering_server.h"

RID Environment::get_rid() const {
	return environment;
}

// Background

void Environment::set_background(BGMode p_bg) {
	bg_mode = p_bg;
	RS::get_singleton()->environment_set_background(environment, RSE::EnvironmentBG(p_bg));
	notify_property_list_changed();
	if (bg_mode != BG_SKY) {
		set_fog_aerial_perspective(0.0);
	}
}

Environment::BGMode Environment::get_background() const {
	return bg_mode;
}

void Environment::set_sky(const Ref<Sky> &p_sky) {
	bg_sky = p_sky;
	RID sb_rid;
	if (bg_sky.is_valid()) {
		sb_rid = bg_sky->get_rid();
	}
	RS::get_singleton()->environment_set_sky(environment, sb_rid);
}

Ref<Sky> Environment::get_sky() const {
	return bg_sky;
}

void Environment::set_sky_custom_fov(float p_scale) {
	bg_sky_custom_fov = p_scale;
	RS::get_singleton()->environment_set_sky_custom_fov(environment, p_scale);
}

float Environment::get_sky_custom_fov() const {
	return bg_sky_custom_fov;
}

void Environment::set_sky_rotation(const Vector3 &p_rotation) {
	bg_sky_rotation = p_rotation;
	RS::get_singleton()->environment_set_sky_orientation(environment, Basis::from_euler(p_rotation));
}

Vector3 Environment::get_sky_rotation() const {
	return bg_sky_rotation;
}

void Environment::set_bg_color(const Color &p_color) {
	bg_color = p_color;
	RS::get_singleton()->environment_set_bg_color(environment, p_color);
}

Color Environment::get_bg_color() const {
	return bg_color;
}

void Environment::set_bg_energy_multiplier(float p_multiplier) {
	bg_energy_multiplier = p_multiplier;
	_update_bg_energy();
}

float Environment::get_bg_energy_multiplier() const {
	return bg_energy_multiplier;
}

void Environment::set_bg_intensity(float p_exposure_value) {
	bg_intensity = p_exposure_value;
	_update_bg_energy();
}

float Environment::get_bg_intensity() const {
	return bg_intensity;
}

void Environment::_update_bg_energy() {
	if (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
		RS::get_singleton()->environment_set_bg_energy(environment, bg_energy_multiplier, bg_intensity);
	} else {
		RS::get_singleton()->environment_set_bg_energy(environment, bg_energy_multiplier, 1.0);
	}
}

void Environment::set_canvas_max_layer(int p_max_layer) {
	bg_canvas_max_layer = p_max_layer;
	RS::get_singleton()->environment_set_canvas_max_layer(environment, p_max_layer);
}

int Environment::get_canvas_max_layer() const {
	return bg_canvas_max_layer;
}

void Environment::set_camera_feed_id(int p_id) {
	bg_camera_feed_id = p_id;
	RS::get_singleton()->environment_set_camera_feed_id(environment, bg_camera_feed_id);
}

int Environment::get_camera_feed_id() const {
	return bg_camera_feed_id;
}

// Ambient light

void Environment::set_ambient_light_color(const Color &p_color) {
	ambient_color = p_color;
	_update_ambient_light();
}

Color Environment::get_ambient_light_color() const {
	return ambient_color;
}

void Environment::set_ambient_source(AmbientSource p_source) {
	ambient_source = p_source;
	_update_ambient_light();
	notify_property_list_changed();
}

Environment::AmbientSource Environment::get_ambient_source() const {
	return ambient_source;
}

void Environment::set_ambient_light_energy(float p_energy) {
	ambient_energy = p_energy;
	_update_ambient_light();
}

float Environment::get_ambient_light_energy() const {
	return ambient_energy;
}

void Environment::set_ambient_light_sky_contribution(float p_ratio) {
	// Sky contribution values outside the [0.0; 1.0] range don't make sense and
	// can result in negative colors.
	ambient_sky_contribution = CLAMP(p_ratio, 0.0, 1.0);
	_update_ambient_light();
}

float Environment::get_ambient_light_sky_contribution() const {
	return ambient_sky_contribution;
}

void Environment::set_reflection_source(ReflectionSource p_source) {
	reflection_source = p_source;
	_update_ambient_light();
	notify_property_list_changed();
}

Environment::ReflectionSource Environment::get_reflection_source() const {
	return reflection_source;
}

void Environment::_update_ambient_light() {
	RS::get_singleton()->environment_set_ambient_light(
			environment,
			ambient_color,
			RSE::EnvironmentAmbientSource(ambient_source),
			ambient_energy,
			ambient_sky_contribution, RSE::EnvironmentReflectionSource(reflection_source));
}

// Tonemap

void Environment::set_tonemapper(ToneMapper p_tone_mapper) {
	tone_mapper = p_tone_mapper;
	_update_tonemap();
	notify_property_list_changed();
}

Environment::ToneMapper Environment::get_tonemapper() const {
	return tone_mapper;
}

void Environment::set_tonemap_exposure(float p_exposure) {
	tonemap_exposure = p_exposure;
	_update_tonemap();
}

float Environment::get_tonemap_exposure() const {
	return tonemap_exposure;
}

void Environment::set_tonemap_white(float p_white) {
	tonemap_white = p_white;
	_update_tonemap();
}

float Environment::get_tonemap_white() const {
	return tonemap_white;
}

void Environment::set_tonemap_agx_white(float p_white) {
	tonemap_agx_white = p_white;
	_update_tonemap();
}

float Environment::get_tonemap_agx_white() const {
	return tonemap_agx_white;
}

void Environment::set_tonemap_agx_contrast(float p_agx_contrast) {
	tonemap_agx_contrast = p_agx_contrast;
	RS::get_singleton()->environment_set_tonemap_agx_contrast(environment, p_agx_contrast);
}

float Environment::get_tonemap_agx_contrast() const {
	return tonemap_agx_contrast;
}

void Environment::_update_tonemap() {
	RS::get_singleton()->environment_set_tonemap(
			environment,
			RSE::EnvironmentToneMapper(tone_mapper),
			tonemap_exposure,
			tone_mapper == TONE_MAPPER_AGX ? tonemap_agx_white : tonemap_white);
}

// Custom tonemap

void Environment::set_tonemap_custom_slope(float p_slope) {
	tonemap_custom_slope = p_slope;
	_update_tonemap_custom();
}

float Environment::get_tonemap_custom_slope() const {
	return tonemap_custom_slope;
}

void Environment::set_tonemap_custom_toe(float p_toe) {
	tonemap_custom_toe = p_toe;
	_update_tonemap_custom();
}

float Environment::get_tonemap_custom_toe() const {
	return tonemap_custom_toe;
}

void Environment::set_tonemap_custom_shoulder(float p_shoulder) {
	tonemap_custom_shoulder = p_shoulder;
	_update_tonemap_custom();
}

float Environment::get_tonemap_custom_shoulder() const {
	return tonemap_custom_shoulder;
}

void Environment::set_tonemap_custom_black_clip(float p_black_clip) {
	tonemap_custom_black_clip = p_black_clip;
	_update_tonemap_custom();
}

float Environment::get_tonemap_custom_black_clip() const {
	return tonemap_custom_black_clip;
}

void Environment::set_tonemap_custom_white_clip(float p_white_clip) {
	tonemap_custom_white_clip = p_white_clip;
	_update_tonemap_custom();
}

float Environment::get_tonemap_custom_white_clip() const {
	return tonemap_custom_white_clip;
}

void Environment::set_tonemap_custom_working_space(TonemapWorkingSpace p_working_space) {
	tonemap_custom_working_space = p_working_space;
	_update_tonemap_custom_grade();
	notify_property_list_changed();
}

Environment::TonemapWorkingSpace Environment::get_tonemap_custom_working_space() const {
	return tonemap_custom_working_space;
}

void Environment::set_tonemap_custom_pre_saturation(float p_pre_saturation) {
	tonemap_custom_pre_saturation = p_pre_saturation;
	_update_tonemap_custom_grade();
}

float Environment::get_tonemap_custom_pre_saturation() const {
	return tonemap_custom_pre_saturation;
}

void Environment::set_tonemap_custom_post_saturation(float p_post_saturation) {
	tonemap_custom_post_saturation = p_post_saturation;
	_update_tonemap_custom_grade();
}

float Environment::get_tonemap_custom_post_saturation() const {
	return tonemap_custom_post_saturation;
}

void Environment::set_tonemap_custom_blue_correction(float p_blue_correction) {
	tonemap_custom_blue_correction = p_blue_correction;
	_update_tonemap_custom_grade();
}

float Environment::get_tonemap_custom_blue_correction() const {
	return tonemap_custom_blue_correction;
}

void Environment::set_tonemap_custom_reference_glow(bool p_enabled) {
	tonemap_custom_reference_glow = p_enabled;
	_update_tonemap_custom_grade();
}

bool Environment::is_tonemap_custom_reference_glow_enabled() const {
	return tonemap_custom_reference_glow;
}

void Environment::set_tonemap_custom_red_modifier(bool p_enabled) {
	tonemap_custom_red_modifier = p_enabled;
	_update_tonemap_custom_grade();
}

bool Environment::is_tonemap_custom_red_modifier_enabled() const {
	return tonemap_custom_red_modifier;
}

void Environment::_update_tonemap_custom_grade() {
	RS::get_singleton()->environment_set_tonemap_custom_grade(environment, RSE::EnvironmentTonemapWorkingSpace(tonemap_custom_working_space), tonemap_custom_pre_saturation, tonemap_custom_post_saturation, tonemap_custom_blue_correction, tonemap_custom_reference_glow, tonemap_custom_red_modifier);
}

void Environment::_update_tonemap_custom() {
	RS::get_singleton()->environment_set_tonemap_custom(environment, tonemap_custom_slope, tonemap_custom_toe, tonemap_custom_shoulder, tonemap_custom_black_clip, tonemap_custom_white_clip);
}

// Scene grading

void Environment::set_scene_grading_enabled(bool p_enabled) {
	scene_grading_enabled = p_enabled;
	_update_scene_grading();
}

bool Environment::is_scene_grading_enabled() const {
	return scene_grading_enabled;
}

void Environment::set_scene_grading_shadows_max(float p_shadows_max) {
	scene_grading_shadows_max = p_shadows_max;
	_update_scene_grading();
}

float Environment::get_scene_grading_shadows_max() const {
	return scene_grading_shadows_max;
}

void Environment::set_scene_grading_highlights_min(float p_highlights_min) {
	scene_grading_highlights_min = p_highlights_min;
	_update_scene_grading();
}

float Environment::get_scene_grading_highlights_min() const {
	return scene_grading_highlights_min;
}

void Environment::set_scene_grading_saturation(SceneGradingRange p_range, const Color &p_saturation) {
	ERR_FAIL_INDEX(p_range, SCENE_GRADING_RANGE_MAX);
	scene_grading[p_range].saturation = p_saturation;
	_update_scene_grading();
}

Color Environment::get_scene_grading_saturation(SceneGradingRange p_range) const {
	ERR_FAIL_INDEX_V(p_range, SCENE_GRADING_RANGE_MAX, Color());
	return scene_grading[p_range].saturation;
}

void Environment::set_scene_grading_contrast(SceneGradingRange p_range, const Color &p_contrast) {
	ERR_FAIL_INDEX(p_range, SCENE_GRADING_RANGE_MAX);
	scene_grading[p_range].contrast = p_contrast;
	_update_scene_grading();
}

Color Environment::get_scene_grading_contrast(SceneGradingRange p_range) const {
	ERR_FAIL_INDEX_V(p_range, SCENE_GRADING_RANGE_MAX, Color());
	return scene_grading[p_range].contrast;
}

void Environment::set_scene_grading_gamma(SceneGradingRange p_range, const Color &p_gamma) {
	ERR_FAIL_INDEX(p_range, SCENE_GRADING_RANGE_MAX);
	scene_grading[p_range].gamma = p_gamma;
	_update_scene_grading();
}

Color Environment::get_scene_grading_gamma(SceneGradingRange p_range) const {
	ERR_FAIL_INDEX_V(p_range, SCENE_GRADING_RANGE_MAX, Color());
	return scene_grading[p_range].gamma;
}

void Environment::set_scene_grading_gain(SceneGradingRange p_range, const Color &p_gain) {
	ERR_FAIL_INDEX(p_range, SCENE_GRADING_RANGE_MAX);
	scene_grading[p_range].gain = p_gain;
	_update_scene_grading();
}

Color Environment::get_scene_grading_gain(SceneGradingRange p_range) const {
	ERR_FAIL_INDEX_V(p_range, SCENE_GRADING_RANGE_MAX, Color());
	return scene_grading[p_range].gain;
}

void Environment::set_scene_grading_offset(SceneGradingRange p_range, const Vector3 &p_offset) {
	ERR_FAIL_INDEX(p_range, SCENE_GRADING_RANGE_MAX);
	scene_grading[p_range].offset = p_offset;
	_update_scene_grading();
}

Vector3 Environment::get_scene_grading_offset(SceneGradingRange p_range) const {
	ERR_FAIL_INDEX_V(p_range, SCENE_GRADING_RANGE_MAX, Vector3());
	return scene_grading[p_range].offset;
}

void Environment::_update_scene_grading() {
	RS::get_singleton()->environment_set_scene_grading(environment, scene_grading_enabled, scene_grading_shadows_max, scene_grading_highlights_min);
	for (int i = 0; i < SCENE_GRADING_RANGE_MAX; i++) {
		const SceneGrade &grade = scene_grading[i];
		RS::get_singleton()->environment_set_scene_grading_range(environment, RSE::EnvironmentSceneGradingRange(i), grade.saturation, grade.contrast, grade.gamma, grade.gain, grade.offset);
	}
}

// SSR

void Environment::set_ssr_enabled(bool p_enabled) {
	ssr_enabled = p_enabled;
	_update_ssr();
}

bool Environment::is_ssr_enabled() const {
	return ssr_enabled;
}

void Environment::set_ssr_max_steps(int p_steps) {
	ssr_max_steps = p_steps;
	_update_ssr();
}

int Environment::get_ssr_max_steps() const {
	return ssr_max_steps;
}

void Environment::set_ssr_fade_in(float p_fade_in) {
	ssr_fade_in = MAX(p_fade_in, 0.0f);
	_update_ssr();
}

float Environment::get_ssr_fade_in() const {
	return ssr_fade_in;
}

void Environment::set_ssr_fade_out(float p_fade_out) {
	ssr_fade_out = MAX(p_fade_out, 0.0f);
	_update_ssr();
}

float Environment::get_ssr_fade_out() const {
	return ssr_fade_out;
}

void Environment::set_ssr_depth_tolerance(float p_depth_tolerance) {
	ssr_depth_tolerance = p_depth_tolerance;
	_update_ssr();
}

float Environment::get_ssr_depth_tolerance() const {
	return ssr_depth_tolerance;
}

void Environment::_update_ssr() {
	RS::get_singleton()->environment_set_ssr(
			environment,
			ssr_enabled,
			ssr_max_steps,
			ssr_fade_in,
			ssr_fade_out,
			ssr_depth_tolerance);
}

// SSAO

void Environment::set_ssao_enabled(bool p_enabled) {
	ssao_enabled = p_enabled;
	_update_ssao();
}

bool Environment::is_ssao_enabled() const {
	return ssao_enabled;
}

void Environment::set_ssao_radius(float p_radius) {
	ssao_radius = p_radius;
	_update_ssao();
}

float Environment::get_ssao_radius() const {
	return ssao_radius;
}

void Environment::set_ssao_intensity(float p_intensity) {
	ssao_intensity = p_intensity;
	_update_ssao();
}

float Environment::get_ssao_intensity() const {
	return ssao_intensity;
}

void Environment::set_ssao_power(float p_power) {
	ssao_power = p_power;
	_update_ssao();
}

float Environment::get_ssao_power() const {
	return ssao_power;
}

void Environment::set_ssao_detail(float p_detail) {
	ssao_detail = p_detail;
	_update_ssao();
}

float Environment::get_ssao_detail() const {
	return ssao_detail;
}

void Environment::set_ssao_horizon(float p_horizon) {
	ssao_horizon = p_horizon;
	_update_ssao();
}

float Environment::get_ssao_horizon() const {
	return ssao_horizon;
}

void Environment::set_ssao_sharpness(float p_sharpness) {
	ssao_sharpness = p_sharpness;
	_update_ssao();
}

float Environment::get_ssao_sharpness() const {
	return ssao_sharpness;
}

void Environment::set_ssao_direct_light_affect(float p_direct_light_affect) {
	ssao_direct_light_affect = p_direct_light_affect;
	_update_ssao();
}

float Environment::get_ssao_direct_light_affect() const {
	return ssao_direct_light_affect;
}

void Environment::set_ssao_ao_channel_affect(float p_ao_channel_affect) {
	ssao_ao_channel_affect = p_ao_channel_affect;
	_update_ssao();
}

float Environment::get_ssao_ao_channel_affect() const {
	return ssao_ao_channel_affect;
}

void Environment::_update_ssao() {
	RS::get_singleton()->environment_set_ssao(
			environment,
			ssao_enabled,
			ssao_radius,
			ssao_intensity,
			ssao_power,
			ssao_detail,
			ssao_horizon,
			ssao_sharpness,
			ssao_direct_light_affect,
			ssao_ao_channel_affect);
}

// SSIL

void Environment::set_ssil_enabled(bool p_enabled) {
	ssil_enabled = p_enabled;
	_update_ssil();
}

bool Environment::is_ssil_enabled() const {
	return ssil_enabled;
}

void Environment::set_ssil_radius(float p_radius) {
	ssil_radius = p_radius;
	_update_ssil();
}

float Environment::get_ssil_radius() const {
	return ssil_radius;
}

void Environment::set_ssil_intensity(float p_intensity) {
	ssil_intensity = p_intensity;
	_update_ssil();
}

float Environment::get_ssil_intensity() const {
	return ssil_intensity;
}

void Environment::set_ssil_sharpness(float p_sharpness) {
	ssil_sharpness = p_sharpness;
	_update_ssil();
}

float Environment::get_ssil_sharpness() const {
	return ssil_sharpness;
}

void Environment::set_ssil_normal_rejection(float p_normal_rejection) {
	ssil_normal_rejection = p_normal_rejection;
	_update_ssil();
}

float Environment::get_ssil_normal_rejection() const {
	return ssil_normal_rejection;
}

void Environment::_update_ssil() {
	RS::get_singleton()->environment_set_ssil(
			environment,
			ssil_enabled,
			ssil_radius,
			ssil_intensity,
			ssil_sharpness,
			ssil_normal_rejection);
}

// Micro shadows

void Environment::set_micro_shadows_enabled(bool p_enabled) {
	micro_shadows_enabled = p_enabled;
	_update_micro_shadows();
}

bool Environment::is_micro_shadows_enabled() const {
	return micro_shadows_enabled;
}

void Environment::set_micro_shadows_opacity(float p_opacity) {
	micro_shadows_opacity = CLAMP(p_opacity, 0.0f, 1.0f);
	_update_micro_shadows();
}

float Environment::get_micro_shadows_opacity() const {
	return micro_shadows_opacity;
}

void Environment::_update_micro_shadows() {
	RS::get_singleton()->environment_set_micro_shadows(environment, micro_shadows_enabled, micro_shadows_opacity);
}

// SDFGI

void Environment::set_sdfgi_enabled(bool p_enabled) {
	sdfgi_enabled = p_enabled;
	_update_sdfgi();
}

bool Environment::is_sdfgi_enabled() const {
	return sdfgi_enabled;
}

void Environment::set_sdfgi_cascades(int p_cascades) {
	ERR_FAIL_COND_MSG(p_cascades < 1 || p_cascades > 8, "Invalid number of SDFGI cascades (must be between 1 and 8).");
	sdfgi_cascades = p_cascades;
	_update_sdfgi();
}

int Environment::get_sdfgi_cascades() const {
	return sdfgi_cascades;
}

void Environment::set_sdfgi_min_cell_size(float p_size) {
	sdfgi_min_cell_size = p_size;
	_update_sdfgi();
}

float Environment::get_sdfgi_min_cell_size() const {
	return sdfgi_min_cell_size;
}

void Environment::set_sdfgi_max_distance(float p_distance) {
	p_distance /= 64.0;
	for (int i = 0; i < sdfgi_cascades; i++) {
		p_distance *= 0.5; //halve for each cascade
	}
	sdfgi_min_cell_size = p_distance;
	_update_sdfgi();
}

float Environment::get_sdfgi_max_distance() const {
	float md = sdfgi_min_cell_size;
	md *= 64.0;
	for (int i = 0; i < sdfgi_cascades; i++) {
		md *= 2.0;
	}
	return md;
}

void Environment::set_sdfgi_cascade0_distance(float p_distance) {
	sdfgi_min_cell_size = p_distance / 64.0;
	_update_sdfgi();
}

float Environment::get_sdfgi_cascade0_distance() const {
	return sdfgi_min_cell_size * 64.0;
}

void Environment::set_sdfgi_y_scale(SDFGIYScale p_y_scale) {
	sdfgi_y_scale = p_y_scale;
	_update_sdfgi();
}

Environment::SDFGIYScale Environment::get_sdfgi_y_scale() const {
	return sdfgi_y_scale;
}

void Environment::set_sdfgi_use_occlusion(bool p_enabled) {
	sdfgi_use_occlusion = p_enabled;
	_update_sdfgi();
}

bool Environment::is_sdfgi_using_occlusion() const {
	return sdfgi_use_occlusion;
}

void Environment::set_sdfgi_bounce_feedback(float p_amount) {
	sdfgi_bounce_feedback = p_amount;
	_update_sdfgi();
}
float Environment::get_sdfgi_bounce_feedback() const {
	return sdfgi_bounce_feedback;
}

void Environment::set_sdfgi_read_sky_light(bool p_enabled) {
	sdfgi_read_sky_light = p_enabled;
	_update_sdfgi();
}

bool Environment::is_sdfgi_reading_sky_light() const {
	return sdfgi_read_sky_light;
}

void Environment::set_sdfgi_energy(float p_energy) {
	sdfgi_energy = p_energy;
	_update_sdfgi();
}

float Environment::get_sdfgi_energy() const {
	return sdfgi_energy;
}

void Environment::set_sdfgi_normal_bias(float p_bias) {
	sdfgi_normal_bias = p_bias;
	_update_sdfgi();
}

float Environment::get_sdfgi_normal_bias() const {
	return sdfgi_normal_bias;
}

void Environment::set_sdfgi_probe_bias(float p_bias) {
	sdfgi_probe_bias = p_bias;
	_update_sdfgi();
}

float Environment::get_sdfgi_probe_bias() const {
	return sdfgi_probe_bias;
}

void Environment::_update_sdfgi() {
	RS::get_singleton()->environment_set_sdfgi(
			environment,
			sdfgi_enabled,
			sdfgi_cascades,
			sdfgi_min_cell_size,
			RSE::EnvironmentSDFGIYScale(sdfgi_y_scale),
			sdfgi_use_occlusion,
			sdfgi_bounce_feedback,
			sdfgi_read_sky_light,
			sdfgi_energy,
			sdfgi_normal_bias,
			sdfgi_probe_bias);
}

// Glow

void Environment::set_glow_enabled(bool p_enabled) {
	glow_enabled = p_enabled;
	_update_glow();
}

bool Environment::is_glow_enabled() const {
	return glow_enabled;
}

void Environment::set_glow_level(int p_level, float p_intensity) {
	ERR_FAIL_INDEX(p_level, RSE::MAX_GLOW_LEVELS);

	glow_levels.write[p_level] = p_intensity;

	_update_glow();
}

float Environment::get_glow_level(int p_level) const {
	ERR_FAIL_INDEX_V(p_level, RSE::MAX_GLOW_LEVELS, 0.0);

	return glow_levels[p_level];
}

void Environment::set_glow_normalized(bool p_normalized) {
	glow_normalize_levels = p_normalized;

	_update_glow();
}

bool Environment::is_glow_normalized() const {
	return glow_normalize_levels;
}

void Environment::set_glow_intensity(float p_intensity) {
	glow_intensity = p_intensity;
	_update_glow();
}

float Environment::get_glow_intensity() const {
	return glow_intensity;
}

void Environment::set_glow_strength(float p_strength) {
	glow_strength = p_strength;
	_update_glow();
}

float Environment::get_glow_strength() const {
	return glow_strength;
}

void Environment::set_glow_mix(float p_mix) {
	glow_mix = p_mix;
	_update_glow();
}

float Environment::get_glow_mix() const {
	return glow_mix;
}

void Environment::set_glow_bloom(float p_threshold) {
	glow_bloom = p_threshold;
	_update_glow();
}

float Environment::get_glow_bloom() const {
	return glow_bloom;
}

void Environment::set_glow_blend_mode(GlowBlendMode p_mode) {
	glow_blend_mode = p_mode;
	_update_glow();
	notify_property_list_changed();
}

Environment::GlowBlendMode Environment::get_glow_blend_mode() const {
	return glow_blend_mode;
}

void Environment::set_glow_hdr_bleed_threshold(float p_threshold) {
	glow_hdr_bleed_threshold = p_threshold;
	_update_glow();
}

float Environment::get_glow_hdr_bleed_threshold() const {
	return glow_hdr_bleed_threshold;
}

void Environment::set_glow_hdr_bleed_scale(float p_scale) {
	glow_hdr_bleed_scale = p_scale;
	_update_glow();
}

float Environment::get_glow_hdr_bleed_scale() const {
	return glow_hdr_bleed_scale;
}

void Environment::set_glow_hdr_luminance_cap(float p_amount) {
	glow_hdr_luminance_cap = p_amount;
	_update_glow();
}

float Environment::get_glow_hdr_luminance_cap() const {
	return glow_hdr_luminance_cap;
}

void Environment::set_glow_map_strength(float p_strength) {
	glow_map_strength = p_strength;
	_update_glow();
}

float Environment::get_glow_map_strength() const {
	return glow_map_strength;
}

void Environment::set_glow_map(Ref<Texture> p_glow_map) {
	glow_map = p_glow_map;
	_update_glow();
}

Ref<Texture> Environment::get_glow_map() const {
	return glow_map;
}

void Environment::set_lens_flare_enabled(bool p_value) {
	lens_flare_enabled = p_value;
	_update_lens_flare();
}

bool Environment::is_lens_flare_enabled() const {
	return lens_flare_enabled;
}

void Environment::set_lens_flare_intensity(float p_value) {
	lens_flare_intensity = MAX(p_value, 0.0f);
	_update_lens_flare();
}

float Environment::get_lens_flare_intensity() const {
	return lens_flare_intensity;
}

void Environment::set_lens_flare_threshold(float p_value) {
	lens_flare_threshold = MAX(p_value, 0.0f);
	_update_lens_flare();
}

float Environment::get_lens_flare_threshold() const {
	return lens_flare_threshold;
}

void Environment::set_lens_flare_ghost_count(int p_value) {
	lens_flare_ghost_count = CLAMP(p_value, 0, 8);
	_update_lens_flare();
}

int Environment::get_lens_flare_ghost_count() const {
	return lens_flare_ghost_count;
}

void Environment::set_lens_flare_halo_intensity(float p_value) {
	lens_flare_halo_intensity = MAX(p_value, 0.0f);
	_update_lens_flare();
}

float Environment::get_lens_flare_halo_intensity() const {
	return lens_flare_halo_intensity;
}

void Environment::set_lens_flare_chromatic_aberration(float p_value) {
	lens_flare_chromatic_aberration = MAX(p_value, 0.0f);
	_update_lens_flare();
}

float Environment::get_lens_flare_chromatic_aberration() const {
	return lens_flare_chromatic_aberration;
}

void Environment::set_veiling_glare_enabled(bool p_value) {
	veiling_glare_enabled = p_value;
	_update_veiling_glare();
}

bool Environment::is_veiling_glare_enabled() const {
	return veiling_glare_enabled;
}

void Environment::set_veiling_glare_strength(float p_value) {
	veiling_glare_strength = MAX(p_value, 0.0f);
	_update_veiling_glare();
}

float Environment::get_veiling_glare_strength() const {
	return veiling_glare_strength;
}

void Environment::set_diffusion_filter_enabled(bool p_value) {
	diffusion_filter_enabled = p_value;
	_update_diffusion_filter();
}

bool Environment::is_diffusion_filter_enabled() const {
	return diffusion_filter_enabled;
}

void Environment::set_diffusion_filter_strength(float p_value) {
	diffusion_filter_strength = MAX(p_value, 0.0f);
	_update_diffusion_filter();
}

float Environment::get_diffusion_filter_strength() const {
	return diffusion_filter_strength;
}

void Environment::set_diffusion_filter_black(bool p_value) {
	diffusion_filter_black = p_value;
	_update_diffusion_filter();
}

bool Environment::is_diffusion_filter_black() const {
	return diffusion_filter_black;
}

void Environment::_update_lens_flare() {
	RS::get_singleton()->environment_set_lens_flare(environment, lens_flare_enabled, lens_flare_intensity, lens_flare_threshold, lens_flare_ghost_count, lens_flare_halo_intensity, lens_flare_chromatic_aberration);
}

void Environment::_update_veiling_glare() {
	RS::get_singleton()->environment_set_veiling_glare(environment, veiling_glare_enabled, veiling_glare_strength);
}

void Environment::_update_diffusion_filter() {
	RS::get_singleton()->environment_set_diffusion_filter(environment, diffusion_filter_enabled, diffusion_filter_strength, diffusion_filter_black);
}

// Light shafts

void Environment::set_light_shafts_enabled(bool p_enabled) {
	light_shafts_enabled = p_enabled;
	_update_light_shafts();
}

bool Environment::is_light_shafts_enabled() const {
	return light_shafts_enabled;
}

void Environment::set_light_shafts_intensity(float p_intensity) {
	light_shafts_intensity = MAX(p_intensity, 0.0f);
	_update_light_shafts();
}

float Environment::get_light_shafts_intensity() const {
	return light_shafts_intensity;
}

void Environment::set_light_shafts_threshold(float p_threshold) {
	light_shafts_threshold = MAX(p_threshold, 0.0f);
	_update_light_shafts();
}

float Environment::get_light_shafts_threshold() const {
	return light_shafts_threshold;
}

void Environment::set_light_shafts_decay(float p_decay) {
	light_shafts_decay = MAX(p_decay, 0.01f);
	_update_light_shafts();
}

float Environment::get_light_shafts_decay() const {
	return light_shafts_decay;
}

void Environment::set_light_shafts_tint(const Color &p_tint) {
	light_shafts_tint = p_tint;
	_update_light_shafts();
}

Color Environment::get_light_shafts_tint() const {
	return light_shafts_tint;
}

void Environment::_update_light_shafts() {
	RS::get_singleton()->environment_set_light_shafts(environment, light_shafts_enabled, light_shafts_intensity, light_shafts_threshold, light_shafts_decay, light_shafts_tint);
}

void Environment::set_atmosphere_enabled(bool p_enabled) {
	atmosphere_enabled = p_enabled;
	_update_atmosphere();
}

bool Environment::is_atmosphere_enabled() const {
	return atmosphere_enabled;
}

void Environment::set_atmosphere_intensity(float p_intensity) {
	atmosphere_intensity = p_intensity;
	_update_atmosphere();
}

float Environment::get_atmosphere_intensity() const {
	return atmosphere_intensity;
}

void Environment::set_atmosphere_sun_disc_intensity(float p_sun_disc_intensity) {
	atmosphere_sun_disc_intensity = p_sun_disc_intensity;
	_update_atmosphere();
}

float Environment::get_atmosphere_sun_disc_intensity() const {
	return atmosphere_sun_disc_intensity;
}

void Environment::set_atmosphere_planet_radius(float p_planet_radius) {
	atmosphere_planet_radius = p_planet_radius;
	_update_atmosphere();
}

float Environment::get_atmosphere_planet_radius() const {
	return atmosphere_planet_radius;
}

void Environment::set_atmosphere_height(float p_height) {
	atmosphere_height = p_height;
	_update_atmosphere();
}

float Environment::get_atmosphere_height() const {
	return atmosphere_height;
}

void Environment::set_atmosphere_ground_altitude(float p_ground_altitude) {
	atmosphere_ground_altitude = p_ground_altitude;
	_update_atmosphere();
}

float Environment::get_atmosphere_ground_altitude() const {
	return atmosphere_ground_altitude;
}

void Environment::set_atmosphere_ground_albedo(const Color &p_ground_albedo) {
	atmosphere_ground_albedo = p_ground_albedo;
	_update_atmosphere();
}

Color Environment::get_atmosphere_ground_albedo() const {
	return atmosphere_ground_albedo;
}

void Environment::set_atmosphere_rayleigh_scattering(const Color &p_rayleigh_scattering) {
	atmosphere_rayleigh_scattering = p_rayleigh_scattering;
	_update_atmosphere();
}

Color Environment::get_atmosphere_rayleigh_scattering() const {
	return atmosphere_rayleigh_scattering;
}

void Environment::set_atmosphere_rayleigh_density(float p_rayleigh_density) {
	atmosphere_rayleigh_density = p_rayleigh_density;
	_update_atmosphere();
}

float Environment::get_atmosphere_rayleigh_density() const {
	return atmosphere_rayleigh_density;
}

void Environment::set_atmosphere_mie_density(float p_mie_density) {
	atmosphere_mie_density = p_mie_density;
	_update_atmosphere();
}

float Environment::get_atmosphere_mie_density() const {
	return atmosphere_mie_density;
}

void Environment::set_atmosphere_mie_anisotropy(float p_mie_anisotropy) {
	atmosphere_mie_anisotropy = p_mie_anisotropy;
	_update_atmosphere();
}

float Environment::get_atmosphere_mie_anisotropy() const {
	return atmosphere_mie_anisotropy;
}

void Environment::set_atmosphere_ozone_density(float p_ozone_density) {
	atmosphere_ozone_density = p_ozone_density;
	_update_atmosphere();
}

float Environment::get_atmosphere_ozone_density() const {
	return atmosphere_ozone_density;
}

void Environment::set_atmosphere_aerial_perspective(float p_aerial_perspective) {
	atmosphere_aerial_perspective = p_aerial_perspective;
	_update_atmosphere();
}

float Environment::get_atmosphere_aerial_perspective() const {
	return atmosphere_aerial_perspective;
}

void Environment::set_atmosphere_aerial_distance_scale(float p_aerial_distance_scale) {
	atmosphere_aerial_distance_scale = p_aerial_distance_scale;
	_update_atmosphere();
}

float Environment::get_atmosphere_aerial_distance_scale() const {
	return atmosphere_aerial_distance_scale;
}

void Environment::set_atmosphere_affects_sky(bool p_affects_sky) {
	atmosphere_affects_sky = p_affects_sky;
	_update_atmosphere();
}

bool Environment::is_atmosphere_affecting_sky() const {
	return atmosphere_affects_sky;
}

void Environment::set_atmosphere_aerial_color(const Color &p_aerial_color) {
	atmosphere_aerial_color = p_aerial_color;
	_update_atmosphere();
}

Color Environment::get_atmosphere_aerial_color() const {
	return atmosphere_aerial_color;
}

void Environment::set_atmosphere_aerial_color_mix(float p_aerial_color_mix) {
	atmosphere_aerial_color_mix = p_aerial_color_mix;
	_update_atmosphere();
}

float Environment::get_atmosphere_aerial_color_mix() const {
	return atmosphere_aerial_color_mix;
}

void Environment::set_atmosphere_sun_angular_size(float p_value) {
	atmosphere_sun_angular_size = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_sun_angular_size() const {
	return atmosphere_sun_angular_size;
}

void Environment::set_atmosphere_sun_limb_darkening(float p_value) {
	atmosphere_sun_limb_darkening = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_sun_limb_darkening() const {
	return atmosphere_sun_limb_darkening;
}

void Environment::set_atmosphere_sun_corona(float p_value) {
	atmosphere_sun_corona = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_sun_corona() const {
	return atmosphere_sun_corona;
}

void Environment::set_atmosphere_sun_corona_size(float p_value) {
	atmosphere_sun_corona_size = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_sun_corona_size() const {
	return atmosphere_sun_corona_size;
}

void Environment::set_atmosphere_overcast(float p_value) {
	atmosphere_overcast = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_overcast() const {
	return atmosphere_overcast;
}

void Environment::set_atmosphere_overcast_brightness(float p_value) {
	atmosphere_overcast_brightness = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_overcast_brightness() const {
	return atmosphere_overcast_brightness;
}

void Environment::set_atmosphere_shafts(float p_value) {
	atmosphere_shafts = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_shafts() const {
	return atmosphere_shafts;
}

void Environment::set_atmosphere_moon_enabled(bool p_value) {
	atmosphere_moon_enabled = p_value;
	_update_atmosphere();
}

bool Environment::is_atmosphere_moon_enabled() const {
	return atmosphere_moon_enabled;
}

void Environment::set_atmosphere_moon_disc_intensity(float p_value) {
	atmosphere_moon_disc_intensity = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_moon_disc_intensity() const {
	return atmosphere_moon_disc_intensity;
}

void Environment::set_atmosphere_stars_intensity(float p_value) {
	atmosphere_stars_intensity = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_stars_intensity() const {
	return atmosphere_stars_intensity;
}

void Environment::set_atmosphere_milky_way_intensity(float p_value) {
	atmosphere_milky_way_intensity = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_milky_way_intensity() const {
	return atmosphere_milky_way_intensity;
}

void Environment::set_atmosphere_stars_rotation(const Vector3 &p_value) {
	atmosphere_stars_rotation = p_value;
	_update_atmosphere();
}

Vector3 Environment::get_atmosphere_stars_rotation() const {
	return atmosphere_stars_rotation;
}

void Environment::set_atmosphere_mie_color(const Color &p_value) {
	atmosphere_mie_color = p_value;
	_update_atmosphere();
}

Color Environment::get_atmosphere_mie_color() const {
	return atmosphere_mie_color;
}

void Environment::set_atmosphere_ozone_absorption(const Color &p_value) {
	atmosphere_ozone_absorption = p_value;
	_update_atmosphere();
}

Color Environment::get_atmosphere_ozone_absorption() const {
	return atmosphere_ozone_absorption;
}

void Environment::set_atmosphere_rayleigh_scale_height(float p_value) {
	atmosphere_rayleigh_scale_height = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_rayleigh_scale_height() const {
	return atmosphere_rayleigh_scale_height;
}

void Environment::set_atmosphere_mie_scale_height(float p_value) {
	atmosphere_mie_scale_height = p_value;
	_update_atmosphere();
}

float Environment::get_atmosphere_mie_scale_height() const {
	return atmosphere_mie_scale_height;
}

void Environment::set_atmosphere_preset(const Ref<AtmospherePreset> &p_preset) {
	if (atmosphere_preset == p_preset) {
		return;
	}
	if (atmosphere_preset.is_valid()) {
		atmosphere_preset->disconnect_changed(callable_mp(this, &Environment::_update_atmosphere));
	}
	atmosphere_preset = p_preset;
	if (atmosphere_preset.is_valid()) {
		atmosphere_preset->connect_changed(callable_mp(this, &Environment::_update_atmosphere));
	}
	_update_atmosphere();
}

Ref<AtmospherePreset> Environment::get_atmosphere_preset() const {
	return atmosphere_preset;
}

void Environment::_update_atmosphere() {
	// The medium: the preset resource's when there is one, the Environment's own properties otherwise.
	float planet_radius = atmosphere_planet_radius;
	float height = atmosphere_height;
	Color ground_albedo = atmosphere_ground_albedo;
	Color rayleigh_scattering = atmosphere_rayleigh_scattering;
	float rayleigh_density = atmosphere_rayleigh_density;
	float rayleigh_scale_height = atmosphere_rayleigh_scale_height;
	Color mie_color = atmosphere_mie_color;
	float mie_density = atmosphere_mie_density;
	float mie_anisotropy = atmosphere_mie_anisotropy;
	float mie_scale_height = atmosphere_mie_scale_height;
	float ozone_density = atmosphere_ozone_density;
	Color ozone_absorption = atmosphere_ozone_absorption;
	if (atmosphere_preset.is_valid()) {
		planet_radius = atmosphere_preset->get_planet_radius();
		height = atmosphere_preset->get_atmosphere_height();
		ground_albedo = atmosphere_preset->get_ground_albedo();
		rayleigh_scattering = atmosphere_preset->get_rayleigh_scattering();
		rayleigh_density = atmosphere_preset->get_rayleigh_density();
		rayleigh_scale_height = atmosphere_preset->get_rayleigh_scale_height();
		mie_color = atmosphere_preset->get_mie_color();
		mie_density = atmosphere_preset->get_mie_density();
		mie_anisotropy = atmosphere_preset->get_mie_anisotropy();
		mie_scale_height = atmosphere_preset->get_mie_scale_height();
		ozone_density = atmosphere_preset->get_ozone_density();
		ozone_absorption = atmosphere_preset->get_ozone_absorption();
	}
	RS::get_singleton()->environment_set_atmosphere(environment, atmosphere_enabled, planet_radius, height, atmosphere_ground_altitude, ground_albedo, atmosphere_intensity, atmosphere_sun_disc_intensity);
	RS::get_singleton()->environment_set_atmosphere_scattering(environment, rayleigh_scattering, rayleigh_density, mie_density, mie_anisotropy, ozone_density, atmosphere_aerial_perspective, atmosphere_aerial_distance_scale);
	RS::get_singleton()->environment_set_atmosphere_look(environment, atmosphere_affects_sky, atmosphere_aerial_color, atmosphere_aerial_color_mix);
	RS::get_singleton()->environment_set_atmosphere_sun(environment, atmosphere_sun_angular_size, atmosphere_sun_limb_darkening, atmosphere_sun_corona, atmosphere_sun_corona_size, atmosphere_shafts);
	RS::get_singleton()->environment_set_atmosphere_overcast(environment, atmosphere_overcast, atmosphere_overcast_brightness);
	RS::get_singleton()->environment_set_atmosphere_night(environment, atmosphere_moon_enabled, atmosphere_moon_disc_intensity, atmosphere_stars_intensity, atmosphere_milky_way_intensity, Basis::from_euler(atmosphere_stars_rotation));
	RS::get_singleton()->environment_set_atmosphere_medium(environment, mie_color, ozone_absorption, rayleigh_scale_height, mie_scale_height);
}

void Environment::set_volumetric_clouds_enabled(bool p_enabled) {
	volumetric_clouds_enabled = p_enabled;
	_update_volumetric_clouds();
}

bool Environment::is_volumetric_clouds_enabled() const {
	return volumetric_clouds_enabled;
}

void Environment::set_volumetric_clouds_coverage(float p_coverage) {
	volumetric_clouds_coverage = p_coverage;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_coverage() const {
	return volumetric_clouds_coverage;
}

void Environment::set_volumetric_clouds_density(float p_density) {
	volumetric_clouds_density = p_density;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_density() const {
	return volumetric_clouds_density;
}

void Environment::set_volumetric_clouds_altitude(float p_altitude) {
	volumetric_clouds_altitude = p_altitude;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_altitude() const {
	return volumetric_clouds_altitude;
}

void Environment::set_volumetric_clouds_thickness(float p_thickness) {
	volumetric_clouds_thickness = p_thickness;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_thickness() const {
	return volumetric_clouds_thickness;
}

void Environment::set_volumetric_clouds_scale(float p_scale) {
	volumetric_clouds_scale = p_scale;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_scale() const {
	return volumetric_clouds_scale;
}

void Environment::set_volumetric_clouds_type(float p_type) {
	volumetric_clouds_type = p_type;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_type() const {
	return volumetric_clouds_type;
}

void Environment::set_volumetric_clouds_brightness(float p_brightness) {
	volumetric_clouds_brightness = p_brightness;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_brightness() const {
	return volumetric_clouds_brightness;
}

void Environment::set_volumetric_clouds_wind_direction(float p_wind_direction) {
	volumetric_clouds_wind_direction = p_wind_direction;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_wind_direction() const {
	return volumetric_clouds_wind_direction;
}

void Environment::set_volumetric_clouds_wind_speed(float p_wind_speed) {
	volumetric_clouds_wind_speed = p_wind_speed;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_wind_speed() const {
	return volumetric_clouds_wind_speed;
}

void Environment::set_volumetric_clouds_shadow_strength(float p_shadow_strength) {
	volumetric_clouds_shadow_strength = p_shadow_strength;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_shadow_strength() const {
	return volumetric_clouds_shadow_strength;
}

void Environment::set_volumetric_clouds_shadow_distance(float p_shadow_distance) {
	volumetric_clouds_shadow_distance = p_shadow_distance;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_shadow_distance() const {
	return volumetric_clouds_shadow_distance;
}

void Environment::set_volumetric_clouds_max_distance(float p_max_distance) {
	volumetric_clouds_max_distance = p_max_distance;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_max_distance() const {
	return volumetric_clouds_max_distance;
}

void Environment::set_volumetric_clouds_albedo(const Color &p_albedo) {
	volumetric_clouds_albedo = p_albedo;
	_update_volumetric_clouds();
}

Color Environment::get_volumetric_clouds_albedo() const {
	return volumetric_clouds_albedo;
}

void Environment::set_volumetric_clouds_ambient_source(CloudsAmbientSource p_source) {
	volumetric_clouds_ambient_source = p_source;
	_update_volumetric_clouds();
}

Environment::CloudsAmbientSource Environment::get_volumetric_clouds_ambient_source() const {
	return volumetric_clouds_ambient_source;
}

void Environment::set_volumetric_clouds_ambient_color(const Color &p_color) {
	volumetric_clouds_ambient_color = p_color;
	_update_volumetric_clouds();
}

Color Environment::get_volumetric_clouds_ambient_color() const {
	return volumetric_clouds_ambient_color;
}

void Environment::set_volumetric_clouds_ambient_energy(float p_energy) {
	volumetric_clouds_ambient_energy = p_energy;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_ambient_energy() const {
	return volumetric_clouds_ambient_energy;
}

void Environment::set_volumetric_clouds_aerial_perspective(float p_aerial_perspective) {
	volumetric_clouds_aerial_perspective = p_aerial_perspective;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_aerial_perspective() const {
	return volumetric_clouds_aerial_perspective;
}

void Environment::set_volumetric_clouds_sun_energy(float p_sun_energy) {
	volumetric_clouds_sun_energy = p_sun_energy;
	_update_volumetric_clouds();
}

float Environment::get_volumetric_clouds_sun_energy() const {
	return volumetric_clouds_sun_energy;
}

void Environment::_update_volumetric_clouds() {
	RS::get_singleton()->environment_set_volumetric_clouds(environment, volumetric_clouds_enabled, volumetric_clouds_coverage, volumetric_clouds_density, volumetric_clouds_altitude, volumetric_clouds_thickness, volumetric_clouds_scale, volumetric_clouds_type);
	RS::get_singleton()->environment_set_volumetric_clouds_look(environment, volumetric_clouds_brightness, volumetric_clouds_wind_direction, volumetric_clouds_wind_speed, volumetric_clouds_shadow_strength, volumetric_clouds_shadow_distance, volumetric_clouds_max_distance);
	RS::get_singleton()->environment_set_volumetric_clouds_light(environment, volumetric_clouds_albedo, RSE::EnvironmentVolumetricCloudsAmbientSource(volumetric_clouds_ambient_source), volumetric_clouds_ambient_color, volumetric_clouds_ambient_energy, volumetric_clouds_aerial_perspective, volumetric_clouds_sun_energy);
}

void Environment::_update_glow() {
	Vector<float> normalized_levels;
	if (glow_normalize_levels) {
		normalized_levels.resize(7);
		float size = 0.0;
		for (int i = 0; i < glow_levels.size(); i++) {
			size += glow_levels[i];
		}
		for (int i = 0; i < glow_levels.size(); i++) {
			normalized_levels.write[i] = glow_levels[i] / size;
		}
	} else {
		normalized_levels = glow_levels;
	}

	float _glow_map_strength = 0.0f;
	RID glow_map_rid;
	if (glow_map.is_valid()) {
		glow_map_rid = glow_map->get_rid();
		_glow_map_strength = glow_map_strength;
	} else {
		glow_map_rid = RID();
	}

	RS::get_singleton()->environment_set_glow(
			environment,
			glow_enabled,
			normalized_levels,
			glow_intensity,
			glow_strength,
			glow_mix,
			glow_bloom,
			RSE::EnvironmentGlowBlendMode(glow_blend_mode),
			glow_hdr_bleed_threshold,
			glow_hdr_bleed_scale,
			glow_hdr_luminance_cap,
			_glow_map_strength,
			glow_map_rid);
}

// Fog

void Environment::set_fog_enabled(bool p_enabled) {
	fog_enabled = p_enabled;
	_update_fog();
}

bool Environment::is_fog_enabled() const {
	return fog_enabled;
}

void Environment::set_fog_mode(FogMode p_mode) {
	if (fog_mode != p_mode && p_mode == FogMode::FOG_MODE_EXPONENTIAL) {
		set_fog_density(0.01);
	} else {
		set_fog_density(1.0);
	}
	fog_mode = p_mode;
	_update_fog();
	notify_property_list_changed();
}

Environment::FogMode Environment::get_fog_mode() const {
	return fog_mode;
}

void Environment::set_fog_light_color(const Color &p_light_color) {
	fog_light_color = p_light_color;
	_update_fog();
}
Color Environment::get_fog_light_color() const {
	return fog_light_color;
}
void Environment::set_fog_light_energy(float p_amount) {
	fog_light_energy = p_amount;
	_update_fog();
}
float Environment::get_fog_light_energy() const {
	return fog_light_energy;
}
void Environment::set_fog_sun_scatter(float p_amount) {
	fog_sun_scatter = p_amount;
	_update_fog();
}
float Environment::get_fog_sun_scatter() const {
	return fog_sun_scatter;
}
void Environment::set_fog_density(float p_amount) {
	fog_density = p_amount;
	_update_fog();
}
float Environment::get_fog_density() const {
	return fog_density;
}
void Environment::set_fog_height(float p_amount) {
	fog_height = p_amount;
	_update_fog();
}
float Environment::get_fog_height() const {
	return fog_height;
}
void Environment::set_fog_height_density(float p_amount) {
	fog_height_density = p_amount;
	_update_fog();
}
float Environment::get_fog_height_density() const {
	return fog_height_density;
}

void Environment::set_fog_aerial_perspective(float p_aerial_perspective) {
	fog_aerial_perspective = p_aerial_perspective;
	_update_fog();
}
float Environment::get_fog_aerial_perspective() const {
	return fog_aerial_perspective;
}

void Environment::set_fog_sky_affect(float p_sky_affect) {
	fog_sky_affect = p_sky_affect;
	_update_fog();
}

float Environment::get_fog_sky_affect() const {
	return fog_sky_affect;
}

void Environment::_update_fog() {
	RS::get_singleton()->environment_set_fog(
			environment,
			fog_enabled,
			fog_light_color,
			fog_light_energy,
			fog_sun_scatter,
			fog_density,
			fog_height,
			fog_height_density,
			fog_aerial_perspective,
			fog_sky_affect,
			RSE::EnvironmentFogMode(fog_mode));
}

// Depth Fog

void Environment::set_fog_depth_curve(float p_curve) {
	fog_depth_curve = p_curve;
	_update_fog_depth();
}

float Environment::get_fog_depth_curve() const {
	return fog_depth_curve;
}

void Environment::set_fog_depth_begin(float p_begin) {
	fog_depth_begin = p_begin;
	if (fog_depth_begin > fog_depth_end) {
		set_fog_depth_end(fog_depth_begin);
	}
	_update_fog_depth();
}

float Environment::get_fog_depth_begin() const {
	return fog_depth_begin;
}

void Environment::set_fog_depth_end(float p_end) {
	fog_depth_end = p_end;
	if (fog_depth_end < fog_depth_begin) {
		set_fog_depth_begin(fog_depth_end);
	}
	_update_fog_depth();
}

float Environment::get_fog_depth_end() const {
	return fog_depth_end;
}

void Environment::_update_fog_depth() {
	RS::get_singleton()->environment_set_fog_depth(
			environment,
			fog_depth_curve,
			fog_depth_begin,
			fog_depth_end);
}

// Volumetric Fog

void Environment::_update_volumetric_fog() {
	RS::get_singleton()->environment_set_volumetric_fog(
			environment,
			volumetric_fog_enabled,
			volumetric_fog_density,
			volumetric_fog_albedo,
			volumetric_fog_emission,
			volumetric_fog_emission_energy,
			volumetric_fog_anisotropy,
			volumetric_fog_length,
			volumetric_fog_detail_spread,
			volumetric_fog_gi_inject,
			volumetric_fog_temporal_reproject,
			volumetric_fog_temporal_reproject_amount,
			volumetric_fog_ambient_inject,
			volumetric_fog_sky_affect);
}

void Environment::set_volumetric_fog_enabled(bool p_enable) {
	volumetric_fog_enabled = p_enable;
	_update_volumetric_fog();
}

bool Environment::is_volumetric_fog_enabled() const {
	return volumetric_fog_enabled;
}
void Environment::set_volumetric_fog_density(float p_density) {
	volumetric_fog_density = p_density;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_density() const {
	return volumetric_fog_density;
}
void Environment::set_volumetric_fog_albedo(Color p_color) {
	volumetric_fog_albedo = p_color;
	_update_volumetric_fog();
}
Color Environment::get_volumetric_fog_albedo() const {
	return volumetric_fog_albedo;
}
void Environment::set_volumetric_fog_emission(Color p_color) {
	volumetric_fog_emission = p_color;
	_update_volumetric_fog();
}
Color Environment::get_volumetric_fog_emission() const {
	return volumetric_fog_emission;
}
void Environment::set_volumetric_fog_emission_energy(float p_begin) {
	volumetric_fog_emission_energy = p_begin;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_emission_energy() const {
	return volumetric_fog_emission_energy;
}
void Environment::set_volumetric_fog_anisotropy(float p_anisotropy) {
	volumetric_fog_anisotropy = p_anisotropy;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_anisotropy() const {
	return volumetric_fog_anisotropy;
}
void Environment::set_volumetric_fog_length(float p_length) {
	volumetric_fog_length = p_length;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_length() const {
	return volumetric_fog_length;
}
void Environment::set_volumetric_fog_detail_spread(float p_detail_spread) {
	p_detail_spread = CLAMP(p_detail_spread, 0.5, 6.0);
	volumetric_fog_detail_spread = p_detail_spread;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_detail_spread() const {
	return volumetric_fog_detail_spread;
}

void Environment::set_volumetric_fog_gi_inject(float p_gi_inject) {
	volumetric_fog_gi_inject = p_gi_inject;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_gi_inject() const {
	return volumetric_fog_gi_inject;
}
void Environment::set_volumetric_fog_ambient_inject(float p_ambient_inject) {
	volumetric_fog_ambient_inject = p_ambient_inject;
	_update_volumetric_fog();
}
float Environment::get_volumetric_fog_ambient_inject() const {
	return volumetric_fog_ambient_inject;
}

void Environment::set_volumetric_fog_sky_affect(float p_sky_affect) {
	volumetric_fog_sky_affect = p_sky_affect;
	_update_volumetric_fog();
}

float Environment::get_volumetric_fog_sky_affect() const {
	return volumetric_fog_sky_affect;
}

void Environment::set_volumetric_fog_temporal_reprojection_enabled(bool p_enable) {
	volumetric_fog_temporal_reproject = p_enable;
	_update_volumetric_fog();
}
bool Environment::is_volumetric_fog_temporal_reprojection_enabled() const {
	return volumetric_fog_temporal_reproject;
}
void Environment::set_volumetric_fog_temporal_reprojection_amount(float p_amount) {
	volumetric_fog_temporal_reproject_amount = p_amount;
	_update_volumetric_fog();
}

float Environment::get_volumetric_fog_temporal_reprojection_amount() const {
	return volumetric_fog_temporal_reproject_amount;
}

// Adjustment

void Environment::set_adjustment_enabled(bool p_enabled) {
	adjustment_enabled = p_enabled;
	_update_adjustment();
}

bool Environment::is_adjustment_enabled() const {
	return adjustment_enabled;
}

void Environment::set_adjustment_brightness(float p_brightness) {
	adjustment_brightness = p_brightness;
	_update_adjustment();
}

float Environment::get_adjustment_brightness() const {
	return adjustment_brightness;
}

void Environment::set_adjustment_contrast(float p_contrast) {
	adjustment_contrast = p_contrast;
	_update_adjustment();
}

float Environment::get_adjustment_contrast() const {
	return adjustment_contrast;
}

void Environment::set_adjustment_saturation(float p_saturation) {
	adjustment_saturation = p_saturation;
	_update_adjustment();
}

float Environment::get_adjustment_saturation() const {
	return adjustment_saturation;
}

void Environment::set_adjustment_color_correction(Ref<Texture> p_color_correction) {
	adjustment_color_correction = p_color_correction;
	Ref<GradientTexture1D> grad_tex = p_color_correction;
	if (grad_tex.is_valid()) {
		grad_tex->connect_changed(callable_mp(this, &Environment::_update_adjustment));
	}
	Ref<Texture2D> adjustment_texture_2d = adjustment_color_correction;
	if (adjustment_texture_2d.is_valid()) {
		use_1d_color_correction = true;
	} else {
		use_1d_color_correction = false;
	}
	_update_adjustment();
}

Ref<Texture> Environment::get_adjustment_color_correction() const {
	return adjustment_color_correction;
}

void Environment::_update_adjustment() {
	RID color_correction = adjustment_color_correction.is_valid() ? adjustment_color_correction->get_rid() : RID();

	RS::get_singleton()->environment_set_adjustment(
			environment,
			adjustment_enabled,
			adjustment_brightness,
			adjustment_contrast,
			adjustment_saturation,
			use_1d_color_correction,
			color_correction);
}

// Color grading

void Environment::set_grading_enabled(bool p_enabled) {
	grading_enabled = p_enabled;
	_update_color_grading();
}

bool Environment::is_grading_enabled() const {
	return grading_enabled;
}

void Environment::set_grading_color_filter(const Color &p_color_filter) {
	grading_color_filter = p_color_filter;
	_update_color_grading();
}

Color Environment::get_grading_color_filter() const {
	return grading_color_filter;
}

void Environment::set_grading_hue_shift(float p_hue_shift) {
	grading_hue_shift = p_hue_shift;
	_update_color_grading();
}

float Environment::get_grading_hue_shift() const {
	return grading_hue_shift;
}

void Environment::set_grading_vibrance(float p_vibrance) {
	grading_vibrance = p_vibrance;
	_update_color_grading();
}

float Environment::get_grading_vibrance() const {
	return grading_vibrance;
}

void Environment::set_grading_lift(const Color &p_lift) {
	grading_lift = p_lift;
	_update_color_grading();
}

Color Environment::get_grading_lift() const {
	return grading_lift;
}

void Environment::set_grading_gamma(const Color &p_gamma) {
	grading_gamma = p_gamma;
	_update_color_grading();
}

Color Environment::get_grading_gamma() const {
	return grading_gamma;
}

void Environment::set_grading_gain(const Color &p_gain) {
	grading_gain = p_gain;
	_update_color_grading();
}

Color Environment::get_grading_gain() const {
	return grading_gain;
}

void Environment::set_grading_shadows(const Color &p_shadows) {
	grading_shadows = p_shadows;
	_update_color_grading_tones();
}

Color Environment::get_grading_shadows() const {
	return grading_shadows;
}

void Environment::set_grading_midtones(const Color &p_midtones) {
	grading_midtones = p_midtones;
	_update_color_grading_tones();
}

Color Environment::get_grading_midtones() const {
	return grading_midtones;
}

void Environment::set_grading_highlights(const Color &p_highlights) {
	grading_highlights = p_highlights;
	_update_color_grading_tones();
}

Color Environment::get_grading_highlights() const {
	return grading_highlights;
}

void Environment::set_grading_shadows_start(float p_shadows_start) {
	grading_shadows_start = p_shadows_start;
	_update_color_grading_tones();
}

float Environment::get_grading_shadows_start() const {
	return grading_shadows_start;
}

void Environment::set_grading_shadows_end(float p_shadows_end) {
	grading_shadows_end = p_shadows_end;
	_update_color_grading_tones();
}

float Environment::get_grading_shadows_end() const {
	return grading_shadows_end;
}

void Environment::set_grading_highlights_start(float p_highlights_start) {
	grading_highlights_start = p_highlights_start;
	_update_color_grading_tones();
}

float Environment::get_grading_highlights_start() const {
	return grading_highlights_start;
}

void Environment::set_grading_highlights_end(float p_highlights_end) {
	grading_highlights_end = p_highlights_end;
	_update_color_grading_tones();
}

float Environment::get_grading_highlights_end() const {
	return grading_highlights_end;
}

void Environment::set_grading_channel_mixer_red(const Vector3 &p_channel_mixer_red) {
	grading_channel_mixer_red = p_channel_mixer_red;
	_update_color_grading_channel_mixer();
}

Vector3 Environment::get_grading_channel_mixer_red() const {
	return grading_channel_mixer_red;
}

void Environment::set_grading_channel_mixer_green(const Vector3 &p_channel_mixer_green) {
	grading_channel_mixer_green = p_channel_mixer_green;
	_update_color_grading_channel_mixer();
}

Vector3 Environment::get_grading_channel_mixer_green() const {
	return grading_channel_mixer_green;
}

void Environment::set_grading_channel_mixer_blue(const Vector3 &p_channel_mixer_blue) {
	grading_channel_mixer_blue = p_channel_mixer_blue;
	_update_color_grading_channel_mixer();
}

Vector3 Environment::get_grading_channel_mixer_blue() const {
	return grading_channel_mixer_blue;
}

void Environment::set_grading_split_toning_shadows(const Color &p_split_toning_shadows) {
	grading_split_toning_shadows = p_split_toning_shadows;
	_update_color_grading_split_toning();
}

Color Environment::get_grading_split_toning_shadows() const {
	return grading_split_toning_shadows;
}

void Environment::set_grading_split_toning_highlights(const Color &p_split_toning_highlights) {
	grading_split_toning_highlights = p_split_toning_highlights;
	_update_color_grading_split_toning();
}

Color Environment::get_grading_split_toning_highlights() const {
	return grading_split_toning_highlights;
}

void Environment::set_grading_split_toning_balance(float p_split_toning_balance) {
	grading_split_toning_balance = p_split_toning_balance;
	_update_color_grading_split_toning();
}

float Environment::get_grading_split_toning_balance() const {
	return grading_split_toning_balance;
}

void Environment::set_grading_curve_master(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_master, p_curve);
}

Ref<Curve> Environment::get_grading_curve_master() const {
	return grading_curve_master;
}

void Environment::set_grading_curve_red(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_red, p_curve);
}

Ref<Curve> Environment::get_grading_curve_red() const {
	return grading_curve_red;
}

void Environment::set_grading_curve_green(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_green, p_curve);
}

Ref<Curve> Environment::get_grading_curve_green() const {
	return grading_curve_green;
}

void Environment::set_grading_curve_blue(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_blue, p_curve);
}

Ref<Curve> Environment::get_grading_curve_blue() const {
	return grading_curve_blue;
}

void Environment::set_grading_curve_hue_vs_hue(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_hue_vs_hue, p_curve);
}

Ref<Curve> Environment::get_grading_curve_hue_vs_hue() const {
	return grading_curve_hue_vs_hue;
}

void Environment::set_grading_curve_hue_vs_sat(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_hue_vs_sat, p_curve);
}

Ref<Curve> Environment::get_grading_curve_hue_vs_sat() const {
	return grading_curve_hue_vs_sat;
}

void Environment::set_grading_curve_sat_vs_sat(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_sat_vs_sat, p_curve);
}

Ref<Curve> Environment::get_grading_curve_sat_vs_sat() const {
	return grading_curve_sat_vs_sat;
}

void Environment::set_grading_curve_lum_vs_sat(const Ref<Curve> &p_curve) {
	_set_color_grading_curve(grading_curve_lum_vs_sat, p_curve);
}

Ref<Curve> Environment::get_grading_curve_lum_vs_sat() const {
	return grading_curve_lum_vs_sat;
}

void Environment::_set_color_grading_curve(Ref<Curve> &r_member, const Ref<Curve> &p_curve) {
	if (r_member == p_curve) {
		return;
	}
	if (r_member.is_valid()) {
		r_member->disconnect_changed(callable_mp(this, &Environment::_update_color_grading_curves));
	}
	r_member = p_curve;
	if (r_member.is_valid()) {
		r_member->connect_changed(callable_mp(this, &Environment::_update_color_grading_curves));
	}
	_update_color_grading_curves();
}

void Environment::_update_color_grading() {
	RS::get_singleton()->environment_set_color_grading(environment, grading_enabled, grading_color_filter, grading_hue_shift, grading_vibrance, grading_lift, grading_gamma, grading_gain);
}

void Environment::_update_color_grading_tones() {
	RS::get_singleton()->environment_set_color_grading_shadows_midtones_highlights(environment, grading_shadows, grading_midtones, grading_highlights, grading_shadows_start, grading_shadows_end, grading_highlights_start, grading_highlights_end);
}

void Environment::_update_color_grading_channel_mixer() {
	RS::get_singleton()->environment_set_color_grading_channel_mixer(environment, grading_channel_mixer_red, grading_channel_mixer_green, grading_channel_mixer_blue);
}

void Environment::_update_color_grading_split_toning() {
	RS::get_singleton()->environment_set_color_grading_split_toning(environment, grading_split_toning_shadows, grading_split_toning_highlights, grading_split_toning_balance);
}

// The rendering server takes each curve as evenly spaced samples over its domain; no curve (or one without points)
// is an empty array, which leaves that channel alone.
static Vector<float> _sample_grading_curve(const Ref<Curve> &p_curve) {
	Vector<float> samples;
	if (p_curve.is_null() || p_curve->get_point_count() == 0) {
		return samples;
	}
	const int count = 256; // RendererColorGrading::CURVE_SAMPLES.
	samples.resize(count);
	float *w = samples.ptrw();
	const float min_domain = p_curve->get_min_domain();
	const float domain = p_curve->get_max_domain() - min_domain;
	for (int i = 0; i < count; i++) {
		w[i] = p_curve->sample(min_domain + domain * float(i) / float(count - 1));
	}
	return samples;
}

void Environment::_update_color_grading_curves() {
	RS::get_singleton()->environment_set_color_grading_curves(environment,
			_sample_grading_curve(grading_curve_master),
			_sample_grading_curve(grading_curve_red),
			_sample_grading_curve(grading_curve_green),
			_sample_grading_curve(grading_curve_blue),
			_sample_grading_curve(grading_curve_hue_vs_hue),
			_sample_grading_curve(grading_curve_hue_vs_sat),
			_sample_grading_curve(grading_curve_sat_vs_sat),
			_sample_grading_curve(grading_curve_lum_vs_sat));
}

// Private methods, constructor and destructor

void Environment::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (p_property.name == "sky" || p_property.name == "sky_custom_fov" || p_property.name == "sky_rotation" || p_property.name == "ambient_light_sky_contribution") {
		if (bg_mode != BG_SKY && ambient_source != AMBIENT_SOURCE_SKY && reflection_source != REFLECTION_SOURCE_SKY) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "fog_depth_curve" || p_property.name == "fog_depth_begin" || p_property.name == "fog_depth_end") {
		if (fog_mode == FOG_MODE_EXPONENTIAL) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "ambient_light_color" || p_property.name == "ambient_light_energy") {
		if (ambient_source == AMBIENT_SOURCE_DISABLED) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "ambient_light_sky_contribution") {
		if (ambient_source == AMBIENT_SOURCE_DISABLED || ambient_source == AMBIENT_SOURCE_COLOR) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "fog_aerial_perspective") {
		if (bg_mode != BG_SKY) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name.begins_with("tonemap_custom_")) {
		const bool grade = p_property.name == "tonemap_custom_pre_saturation" || p_property.name == "tonemap_custom_post_saturation" ||
				p_property.name == "tonemap_custom_blue_correction" ||
				p_property.name == "tonemap_custom_reference_glow" || p_property.name == "tonemap_custom_red_modifier";
		if (tone_mapper != TONE_MAPPER_CUSTOM || (grade && tonemap_custom_working_space != TONEMAP_WORKING_SPACE_ACESCG)) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "tonemap_white") {
		if (tone_mapper == TONE_MAPPER_LINEAR || tone_mapper == TONE_MAPPER_AGX || tone_mapper == TONE_MAPPER_CUSTOM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "tonemap_agx_white") {
		if (tone_mapper != TONE_MAPPER_AGX) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "tonemap_agx_contrast") {
		if (tone_mapper != TONE_MAPPER_AGX) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "glow_intensity") {
		if (glow_blend_mode == GLOW_BLEND_MODE_MIX) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "glow_mix" && glow_blend_mode != GLOW_BLEND_MODE_MIX) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		return;
	}

	if (OS::get_singleton()->get_current_rendering_method() != "forward_plus") {
		// Hide SSAO properties that only work in Forward+.
		if (p_property.name.begins_with("ssao_")) {
			if ((p_property.name != "ssao_enabled") && (p_property.name != "ssao_radius") && (p_property.name != "ssao_intensity")) {
				p_property.usage = PROPERTY_USAGE_NO_EDITOR;
			}
			return;
		}
	}

	if (p_property.name == "background_color") {
		if (bg_mode != BG_COLOR && ambient_source != AMBIENT_SOURCE_COLOR) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "background_canvas_max_layer") {
		if (bg_mode != BG_CANVAS) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "background_camera_feed_id") {
		if (bg_mode != BG_CAMERA_FEED) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		return;
	}

	if (p_property.name == "background_intensity" && !GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

#ifndef DISABLE_DEPRECATED
// Kept for compatibility from 3.x to 4.0.
bool Environment::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == "background_sky") {
		set_sky(p_value);
		return true;
	} else if (p_name == "background_sky_custom_fov") {
		set_sky_custom_fov(p_value);
		return true;
	} else if (p_name == "background_sky_orientation") {
		Vector3 euler = p_value.operator Basis().get_euler();
		set_sky_rotation(euler);
		return true;
	} else {
		return false;
	}
}
#endif

void Environment::_bind_methods() {
	// Background

	ClassDB::bind_method(D_METHOD("set_background", "mode"), &Environment::set_background);
	ClassDB::bind_method(D_METHOD("get_background"), &Environment::get_background);
	ClassDB::bind_method(D_METHOD("set_sky", "sky"), &Environment::set_sky);
	ClassDB::bind_method(D_METHOD("get_sky"), &Environment::get_sky);
	ClassDB::bind_method(D_METHOD("set_sky_custom_fov", "scale"), &Environment::set_sky_custom_fov);
	ClassDB::bind_method(D_METHOD("get_sky_custom_fov"), &Environment::get_sky_custom_fov);
	ClassDB::bind_method(D_METHOD("set_sky_rotation", "euler_radians"), &Environment::set_sky_rotation);
	ClassDB::bind_method(D_METHOD("get_sky_rotation"), &Environment::get_sky_rotation);
	ClassDB::bind_method(D_METHOD("set_bg_color", "color"), &Environment::set_bg_color);
	ClassDB::bind_method(D_METHOD("get_bg_color"), &Environment::get_bg_color);
	ClassDB::bind_method(D_METHOD("set_bg_energy_multiplier", "energy"), &Environment::set_bg_energy_multiplier);
	ClassDB::bind_method(D_METHOD("get_bg_energy_multiplier"), &Environment::get_bg_energy_multiplier);
	ClassDB::bind_method(D_METHOD("set_bg_intensity", "energy"), &Environment::set_bg_intensity);
	ClassDB::bind_method(D_METHOD("get_bg_intensity"), &Environment::get_bg_intensity);
	ClassDB::bind_method(D_METHOD("set_canvas_max_layer", "layer"), &Environment::set_canvas_max_layer);
	ClassDB::bind_method(D_METHOD("get_canvas_max_layer"), &Environment::get_canvas_max_layer);
	ClassDB::bind_method(D_METHOD("set_camera_feed_id", "id"), &Environment::set_camera_feed_id);
	ClassDB::bind_method(D_METHOD("get_camera_feed_id"), &Environment::get_camera_feed_id);

	ADD_GROUP("Background", "background_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "background_mode", PROPERTY_HINT_ENUM, "Clear Color,Custom Color,Sky,Canvas,Keep,Camera Feed"), "set_background", "get_background");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "background_color"), "set_bg_color", "get_bg_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "background_energy_multiplier", PROPERTY_HINT_RANGE, "0,16,0.01"), "set_bg_energy_multiplier", "get_bg_energy_multiplier");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "background_intensity", PROPERTY_HINT_RANGE, "0,100000,0.01,suffix:nt"), "set_bg_intensity", "get_bg_intensity");

	ADD_PROPERTY(PropertyInfo(Variant::INT, "background_canvas_max_layer", PROPERTY_HINT_RANGE, "-1000,1000,1"), "set_canvas_max_layer", "get_canvas_max_layer");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "background_camera_feed_id", PROPERTY_HINT_RANGE, "1,10,1"), "set_camera_feed_id", "get_camera_feed_id");

	ADD_GROUP("Sky", "sky_");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sky", PROPERTY_HINT_RESOURCE_TYPE, Sky::get_class_static()), "set_sky", "get_sky");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sky_custom_fov", PROPERTY_HINT_RANGE, "0,180,0.1,degrees"), "set_sky_custom_fov", "get_sky_custom_fov");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "sky_rotation", PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,radians_as_degrees"), "set_sky_rotation", "get_sky_rotation");

	// Ambient light

	ClassDB::bind_method(D_METHOD("set_ambient_light_color", "color"), &Environment::set_ambient_light_color);
	ClassDB::bind_method(D_METHOD("get_ambient_light_color"), &Environment::get_ambient_light_color);
	ClassDB::bind_method(D_METHOD("set_ambient_source", "source"), &Environment::set_ambient_source);
	ClassDB::bind_method(D_METHOD("get_ambient_source"), &Environment::get_ambient_source);
	ClassDB::bind_method(D_METHOD("set_ambient_light_energy", "energy"), &Environment::set_ambient_light_energy);
	ClassDB::bind_method(D_METHOD("get_ambient_light_energy"), &Environment::get_ambient_light_energy);
	ClassDB::bind_method(D_METHOD("set_ambient_light_sky_contribution", "ratio"), &Environment::set_ambient_light_sky_contribution);
	ClassDB::bind_method(D_METHOD("get_ambient_light_sky_contribution"), &Environment::get_ambient_light_sky_contribution);
	ClassDB::bind_method(D_METHOD("set_reflection_source", "source"), &Environment::set_reflection_source);
	ClassDB::bind_method(D_METHOD("get_reflection_source"), &Environment::get_reflection_source);

	ADD_GROUP("Ambient Light", "ambient_light_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ambient_light_source", PROPERTY_HINT_ENUM, "Background,Disabled,Color,Sky"), "set_ambient_source", "get_ambient_source");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "ambient_light_color"), "set_ambient_light_color", "get_ambient_light_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_light_sky_contribution", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ambient_light_sky_contribution", "get_ambient_light_sky_contribution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_light_energy", PROPERTY_HINT_RANGE, "0,16,0.01"), "set_ambient_light_energy", "get_ambient_light_energy");

	ADD_GROUP("Reflected Light", "reflected_light_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "reflected_light_source", PROPERTY_HINT_ENUM, "Background,Disabled,Sky"), "set_reflection_source", "get_reflection_source");

	// Tonemap

	ClassDB::bind_method(D_METHOD("set_tonemapper", "mode"), &Environment::set_tonemapper);
	ClassDB::bind_method(D_METHOD("get_tonemapper"), &Environment::get_tonemapper);
	ClassDB::bind_method(D_METHOD("set_tonemap_exposure", "exposure"), &Environment::set_tonemap_exposure);
	ClassDB::bind_method(D_METHOD("get_tonemap_exposure"), &Environment::get_tonemap_exposure);
	ClassDB::bind_method(D_METHOD("set_tonemap_white", "white"), &Environment::set_tonemap_white);
	ClassDB::bind_method(D_METHOD("get_tonemap_white"), &Environment::get_tonemap_white);
	ClassDB::bind_method(D_METHOD("set_tonemap_agx_white", "white"), &Environment::set_tonemap_agx_white);
	ClassDB::bind_method(D_METHOD("get_tonemap_agx_white"), &Environment::get_tonemap_agx_white);
	ClassDB::bind_method(D_METHOD("set_tonemap_agx_contrast", "contrast"), &Environment::set_tonemap_agx_contrast);
	ClassDB::bind_method(D_METHOD("get_tonemap_agx_contrast"), &Environment::get_tonemap_agx_contrast);

	ADD_GROUP("Tonemap", "tonemap_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tonemap_mode", PROPERTY_HINT_ENUM, "Linear,Reinhard,Filmic,ACES,AgX,Custom"), "set_tonemapper", "get_tonemapper");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_exposure", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_tonemap_exposure", "get_tonemap_exposure");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_white", PROPERTY_HINT_RANGE, "1,16,0.01,or_greater"), "set_tonemap_white", "get_tonemap_white");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_agx_white", PROPERTY_HINT_RANGE, "2,16.5,0.01,or_greater"), "set_tonemap_agx_white", "get_tonemap_agx_white");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_agx_contrast", PROPERTY_HINT_RANGE, "1.0,2.0,0.01,or_greater"), "set_tonemap_agx_contrast", "get_tonemap_agx_contrast");

	// Custom tonemap

	ClassDB::bind_method(D_METHOD("set_tonemap_custom_slope", "slope"), &Environment::set_tonemap_custom_slope);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_slope"), &Environment::get_tonemap_custom_slope);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_toe", "toe"), &Environment::set_tonemap_custom_toe);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_toe"), &Environment::get_tonemap_custom_toe);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_shoulder", "shoulder"), &Environment::set_tonemap_custom_shoulder);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_shoulder"), &Environment::get_tonemap_custom_shoulder);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_black_clip", "black_clip"), &Environment::set_tonemap_custom_black_clip);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_black_clip"), &Environment::get_tonemap_custom_black_clip);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_white_clip", "white_clip"), &Environment::set_tonemap_custom_white_clip);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_white_clip"), &Environment::get_tonemap_custom_white_clip);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_slope", PROPERTY_HINT_RANGE, "0.01,1.0,0.01"), "set_tonemap_custom_slope", "get_tonemap_custom_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_toe", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_tonemap_custom_toe", "get_tonemap_custom_toe");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_shoulder", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_tonemap_custom_shoulder", "get_tonemap_custom_shoulder");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_black_clip", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_tonemap_custom_black_clip", "get_tonemap_custom_black_clip");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_white_clip", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_tonemap_custom_white_clip", "get_tonemap_custom_white_clip");

	ClassDB::bind_method(D_METHOD("set_tonemap_custom_working_space", "working_space"), &Environment::set_tonemap_custom_working_space);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_working_space"), &Environment::get_tonemap_custom_working_space);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_pre_saturation", "pre_saturation"), &Environment::set_tonemap_custom_pre_saturation);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_pre_saturation"), &Environment::get_tonemap_custom_pre_saturation);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_post_saturation", "post_saturation"), &Environment::set_tonemap_custom_post_saturation);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_post_saturation"), &Environment::get_tonemap_custom_post_saturation);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_blue_correction", "blue_correction"), &Environment::set_tonemap_custom_blue_correction);
	ClassDB::bind_method(D_METHOD("get_tonemap_custom_blue_correction"), &Environment::get_tonemap_custom_blue_correction);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_reference_glow", "enabled"), &Environment::set_tonemap_custom_reference_glow);
	ClassDB::bind_method(D_METHOD("is_tonemap_custom_reference_glow_enabled"), &Environment::is_tonemap_custom_reference_glow_enabled);
	ClassDB::bind_method(D_METHOD("set_tonemap_custom_red_modifier", "enabled"), &Environment::set_tonemap_custom_red_modifier);
	ClassDB::bind_method(D_METHOD("is_tonemap_custom_red_modifier_enabled"), &Environment::is_tonemap_custom_red_modifier_enabled);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "tonemap_custom_working_space", PROPERTY_HINT_ENUM, "Rec. 709,ACEScg"), "set_tonemap_custom_working_space", "get_tonemap_custom_working_space");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_pre_saturation", PROPERTY_HINT_RANGE, "0.0,1.0,0.01,or_greater"), "set_tonemap_custom_pre_saturation", "get_tonemap_custom_pre_saturation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_post_saturation", PROPERTY_HINT_RANGE, "0.0,1.0,0.01,or_greater"), "set_tonemap_custom_post_saturation", "get_tonemap_custom_post_saturation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tonemap_custom_blue_correction", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_tonemap_custom_blue_correction", "get_tonemap_custom_blue_correction");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "tonemap_custom_reference_glow"), "set_tonemap_custom_reference_glow", "is_tonemap_custom_reference_glow_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "tonemap_custom_red_modifier"), "set_tonemap_custom_red_modifier", "is_tonemap_custom_red_modifier_enabled");

	// Scene grading

	ClassDB::bind_method(D_METHOD("set_scene_grading_enabled", "enabled"), &Environment::set_scene_grading_enabled);
	ClassDB::bind_method(D_METHOD("is_scene_grading_enabled"), &Environment::is_scene_grading_enabled);
	ClassDB::bind_method(D_METHOD("set_scene_grading_shadows_max", "shadows_max"), &Environment::set_scene_grading_shadows_max);
	ClassDB::bind_method(D_METHOD("get_scene_grading_shadows_max"), &Environment::get_scene_grading_shadows_max);
	ClassDB::bind_method(D_METHOD("set_scene_grading_highlights_min", "highlights_min"), &Environment::set_scene_grading_highlights_min);
	ClassDB::bind_method(D_METHOD("get_scene_grading_highlights_min"), &Environment::get_scene_grading_highlights_min);
	ClassDB::bind_method(D_METHOD("set_scene_grading_saturation", "range", "saturation"), &Environment::set_scene_grading_saturation);
	ClassDB::bind_method(D_METHOD("get_scene_grading_saturation", "range"), &Environment::get_scene_grading_saturation);
	ClassDB::bind_method(D_METHOD("set_scene_grading_contrast", "range", "contrast"), &Environment::set_scene_grading_contrast);
	ClassDB::bind_method(D_METHOD("get_scene_grading_contrast", "range"), &Environment::get_scene_grading_contrast);
	ClassDB::bind_method(D_METHOD("set_scene_grading_gamma", "range", "gamma"), &Environment::set_scene_grading_gamma);
	ClassDB::bind_method(D_METHOD("get_scene_grading_gamma", "range"), &Environment::get_scene_grading_gamma);
	ClassDB::bind_method(D_METHOD("set_scene_grading_gain", "range", "gain"), &Environment::set_scene_grading_gain);
	ClassDB::bind_method(D_METHOD("get_scene_grading_gain", "range"), &Environment::get_scene_grading_gain);
	ClassDB::bind_method(D_METHOD("set_scene_grading_offset", "range", "offset"), &Environment::set_scene_grading_offset);
	ClassDB::bind_method(D_METHOD("get_scene_grading_offset", "range"), &Environment::get_scene_grading_offset);

	ADD_GROUP("Scene Grading", "scene_grading_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "scene_grading_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_scene_grading_enabled", "is_scene_grading_enabled");
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_saturation", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_saturation", "get_scene_grading_saturation", SCENE_GRADING_RANGE_ALL);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_contrast", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_contrast", "get_scene_grading_contrast", SCENE_GRADING_RANGE_ALL);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_gamma", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gamma", "get_scene_grading_gamma", SCENE_GRADING_RANGE_ALL);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_gain", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gain", "get_scene_grading_gain", SCENE_GRADING_RANGE_ALL);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR3, "scene_grading_offset", PROPERTY_HINT_RANGE, "-1,1,0.001,or_less,or_greater"), "set_scene_grading_offset", "get_scene_grading_offset", SCENE_GRADING_RANGE_ALL);
	ADD_SUBGROUP("Shadows", "scene_grading_shadows_");
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_shadows_saturation", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_saturation", "get_scene_grading_saturation", SCENE_GRADING_RANGE_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_shadows_contrast", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_contrast", "get_scene_grading_contrast", SCENE_GRADING_RANGE_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_shadows_gamma", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gamma", "get_scene_grading_gamma", SCENE_GRADING_RANGE_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_shadows_gain", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gain", "get_scene_grading_gain", SCENE_GRADING_RANGE_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR3, "scene_grading_shadows_offset", PROPERTY_HINT_RANGE, "-1,1,0.001,or_less,or_greater"), "set_scene_grading_offset", "get_scene_grading_offset", SCENE_GRADING_RANGE_SHADOWS);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scene_grading_shadows_max", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater"), "set_scene_grading_shadows_max", "get_scene_grading_shadows_max");
	ADD_SUBGROUP("Midtones", "scene_grading_midtones_");
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_midtones_saturation", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_saturation", "get_scene_grading_saturation", SCENE_GRADING_RANGE_MIDTONES);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_midtones_contrast", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_contrast", "get_scene_grading_contrast", SCENE_GRADING_RANGE_MIDTONES);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_midtones_gamma", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gamma", "get_scene_grading_gamma", SCENE_GRADING_RANGE_MIDTONES);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_midtones_gain", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gain", "get_scene_grading_gain", SCENE_GRADING_RANGE_MIDTONES);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR3, "scene_grading_midtones_offset", PROPERTY_HINT_RANGE, "-1,1,0.001,or_less,or_greater"), "set_scene_grading_offset", "get_scene_grading_offset", SCENE_GRADING_RANGE_MIDTONES);
	ADD_SUBGROUP("Highlights", "scene_grading_highlights_");
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_highlights_saturation", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_saturation", "get_scene_grading_saturation", SCENE_GRADING_RANGE_HIGHLIGHTS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_highlights_contrast", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_contrast", "get_scene_grading_contrast", SCENE_GRADING_RANGE_HIGHLIGHTS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_highlights_gamma", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gamma", "get_scene_grading_gamma", SCENE_GRADING_RANGE_HIGHLIGHTS);
	ADD_PROPERTYI(PropertyInfo(Variant::COLOR, "scene_grading_highlights_gain", PROPERTY_HINT_COLOR_NO_ALPHA), "set_scene_grading_gain", "get_scene_grading_gain", SCENE_GRADING_RANGE_HIGHLIGHTS);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR3, "scene_grading_highlights_offset", PROPERTY_HINT_RANGE, "-1,1,0.001,or_less,or_greater"), "set_scene_grading_offset", "get_scene_grading_offset", SCENE_GRADING_RANGE_HIGHLIGHTS);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scene_grading_highlights_min", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater"), "set_scene_grading_highlights_min", "get_scene_grading_highlights_min");

	// SSR

	ClassDB::bind_method(D_METHOD("set_ssr_enabled", "enabled"), &Environment::set_ssr_enabled);
	ClassDB::bind_method(D_METHOD("is_ssr_enabled"), &Environment::is_ssr_enabled);
	ClassDB::bind_method(D_METHOD("set_ssr_max_steps", "max_steps"), &Environment::set_ssr_max_steps);
	ClassDB::bind_method(D_METHOD("get_ssr_max_steps"), &Environment::get_ssr_max_steps);
	ClassDB::bind_method(D_METHOD("set_ssr_fade_in", "fade_in"), &Environment::set_ssr_fade_in);
	ClassDB::bind_method(D_METHOD("get_ssr_fade_in"), &Environment::get_ssr_fade_in);
	ClassDB::bind_method(D_METHOD("set_ssr_fade_out", "fade_out"), &Environment::set_ssr_fade_out);
	ClassDB::bind_method(D_METHOD("get_ssr_fade_out"), &Environment::get_ssr_fade_out);
	ClassDB::bind_method(D_METHOD("set_ssr_depth_tolerance", "depth_tolerance"), &Environment::set_ssr_depth_tolerance);
	ClassDB::bind_method(D_METHOD("get_ssr_depth_tolerance"), &Environment::get_ssr_depth_tolerance);

	ADD_GROUP("SSR", "ssr_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ssr_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_ssr_enabled", "is_ssr_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ssr_max_steps", PROPERTY_HINT_RANGE, "32,512,1"), "set_ssr_max_steps", "get_ssr_max_steps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssr_fade_in", PROPERTY_HINT_EXP_EASING, "positive_only"), "set_ssr_fade_in", "get_ssr_fade_in");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssr_fade_out", PROPERTY_HINT_EXP_EASING, "positive_only"), "set_ssr_fade_out", "get_ssr_fade_out");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssr_depth_tolerance", PROPERTY_HINT_RANGE, "0.01,128,0.1"), "set_ssr_depth_tolerance", "get_ssr_depth_tolerance");

	// SSAO
	ClassDB::bind_method(D_METHOD("set_ssao_enabled", "enabled"), &Environment::set_ssao_enabled);
	ClassDB::bind_method(D_METHOD("is_ssao_enabled"), &Environment::is_ssao_enabled);
	ClassDB::bind_method(D_METHOD("set_ssao_radius", "radius"), &Environment::set_ssao_radius);
	ClassDB::bind_method(D_METHOD("get_ssao_radius"), &Environment::get_ssao_radius);
	ClassDB::bind_method(D_METHOD("set_ssao_intensity", "intensity"), &Environment::set_ssao_intensity);
	ClassDB::bind_method(D_METHOD("get_ssao_intensity"), &Environment::get_ssao_intensity);
	ClassDB::bind_method(D_METHOD("set_ssao_power", "power"), &Environment::set_ssao_power);
	ClassDB::bind_method(D_METHOD("get_ssao_power"), &Environment::get_ssao_power);
	ClassDB::bind_method(D_METHOD("set_ssao_detail", "detail"), &Environment::set_ssao_detail);
	ClassDB::bind_method(D_METHOD("get_ssao_detail"), &Environment::get_ssao_detail);
	ClassDB::bind_method(D_METHOD("set_ssao_horizon", "horizon"), &Environment::set_ssao_horizon);
	ClassDB::bind_method(D_METHOD("get_ssao_horizon"), &Environment::get_ssao_horizon);
	ClassDB::bind_method(D_METHOD("set_ssao_sharpness", "sharpness"), &Environment::set_ssao_sharpness);
	ClassDB::bind_method(D_METHOD("get_ssao_sharpness"), &Environment::get_ssao_sharpness);
	ClassDB::bind_method(D_METHOD("set_ssao_direct_light_affect", "amount"), &Environment::set_ssao_direct_light_affect);
	ClassDB::bind_method(D_METHOD("get_ssao_direct_light_affect"), &Environment::get_ssao_direct_light_affect);
	ClassDB::bind_method(D_METHOD("set_ssao_ao_channel_affect", "amount"), &Environment::set_ssao_ao_channel_affect);
	ClassDB::bind_method(D_METHOD("get_ssao_ao_channel_affect"), &Environment::get_ssao_ao_channel_affect);

	ADD_GROUP("SSAO", "ssao_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ssao_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_ssao_enabled", "is_ssao_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_radius", PROPERTY_HINT_RANGE, "0.01,16,0.01,or_greater"), "set_ssao_radius", "get_ssao_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_ssao_intensity", "get_ssao_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_power", PROPERTY_HINT_EXP_EASING, "positive_only"), "set_ssao_power", "get_ssao_power");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_detail", PROPERTY_HINT_RANGE, "0,5,0.01"), "set_ssao_detail", "get_ssao_detail");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_horizon", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ssao_horizon", "get_ssao_horizon");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_sharpness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ssao_sharpness", "get_ssao_sharpness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_light_affect", PROPERTY_HINT_RANGE, "0.00,1,0.01"), "set_ssao_direct_light_affect", "get_ssao_direct_light_affect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssao_ao_channel_affect", PROPERTY_HINT_RANGE, "0.00,1,0.01"), "set_ssao_ao_channel_affect", "get_ssao_ao_channel_affect");

	// SSIL
	ClassDB::bind_method(D_METHOD("set_ssil_enabled", "enabled"), &Environment::set_ssil_enabled);
	ClassDB::bind_method(D_METHOD("is_ssil_enabled"), &Environment::is_ssil_enabled);
	ClassDB::bind_method(D_METHOD("set_ssil_radius", "radius"), &Environment::set_ssil_radius);
	ClassDB::bind_method(D_METHOD("get_ssil_radius"), &Environment::get_ssil_radius);
	ClassDB::bind_method(D_METHOD("set_ssil_intensity", "intensity"), &Environment::set_ssil_intensity);
	ClassDB::bind_method(D_METHOD("get_ssil_intensity"), &Environment::get_ssil_intensity);
	ClassDB::bind_method(D_METHOD("set_ssil_sharpness", "sharpness"), &Environment::set_ssil_sharpness);
	ClassDB::bind_method(D_METHOD("get_ssil_sharpness"), &Environment::get_ssil_sharpness);
	ClassDB::bind_method(D_METHOD("set_ssil_normal_rejection", "normal_rejection"), &Environment::set_ssil_normal_rejection);
	ClassDB::bind_method(D_METHOD("get_ssil_normal_rejection"), &Environment::get_ssil_normal_rejection);

	ADD_GROUP("SSIL", "ssil_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ssil_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_ssil_enabled", "is_ssil_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssil_radius", PROPERTY_HINT_RANGE, "0.01,16,0.01,or_greater,suffix:m"), "set_ssil_radius", "get_ssil_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssil_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_ssil_intensity", "get_ssil_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssil_sharpness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ssil_sharpness", "get_ssil_sharpness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ssil_normal_rejection", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ssil_normal_rejection", "get_ssil_normal_rejection");

	// Micro shadows

	ClassDB::bind_method(D_METHOD("set_micro_shadows_enabled", "enabled"), &Environment::set_micro_shadows_enabled);
	ClassDB::bind_method(D_METHOD("is_micro_shadows_enabled"), &Environment::is_micro_shadows_enabled);
	ClassDB::bind_method(D_METHOD("set_micro_shadows_opacity", "opacity"), &Environment::set_micro_shadows_opacity);
	ClassDB::bind_method(D_METHOD("get_micro_shadows_opacity"), &Environment::get_micro_shadows_opacity);

	ADD_GROUP("Micro Shadows", "micro_shadows_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "micro_shadows_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_micro_shadows_enabled", "is_micro_shadows_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "micro_shadows_opacity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_micro_shadows_opacity", "get_micro_shadows_opacity");

	// SDFGI

	ClassDB::bind_method(D_METHOD("set_sdfgi_enabled", "enabled"), &Environment::set_sdfgi_enabled);
	ClassDB::bind_method(D_METHOD("is_sdfgi_enabled"), &Environment::is_sdfgi_enabled);
	ClassDB::bind_method(D_METHOD("set_sdfgi_cascades", "amount"), &Environment::set_sdfgi_cascades);
	ClassDB::bind_method(D_METHOD("get_sdfgi_cascades"), &Environment::get_sdfgi_cascades);
	ClassDB::bind_method(D_METHOD("set_sdfgi_min_cell_size", "size"), &Environment::set_sdfgi_min_cell_size);
	ClassDB::bind_method(D_METHOD("get_sdfgi_min_cell_size"), &Environment::get_sdfgi_min_cell_size);
	ClassDB::bind_method(D_METHOD("set_sdfgi_max_distance", "distance"), &Environment::set_sdfgi_max_distance);
	ClassDB::bind_method(D_METHOD("get_sdfgi_max_distance"), &Environment::get_sdfgi_max_distance);
	ClassDB::bind_method(D_METHOD("set_sdfgi_cascade0_distance", "distance"), &Environment::set_sdfgi_cascade0_distance);
	ClassDB::bind_method(D_METHOD("get_sdfgi_cascade0_distance"), &Environment::get_sdfgi_cascade0_distance);
	ClassDB::bind_method(D_METHOD("set_sdfgi_y_scale", "scale"), &Environment::set_sdfgi_y_scale);
	ClassDB::bind_method(D_METHOD("get_sdfgi_y_scale"), &Environment::get_sdfgi_y_scale);
	ClassDB::bind_method(D_METHOD("set_sdfgi_use_occlusion", "enable"), &Environment::set_sdfgi_use_occlusion);
	ClassDB::bind_method(D_METHOD("is_sdfgi_using_occlusion"), &Environment::is_sdfgi_using_occlusion);
	ClassDB::bind_method(D_METHOD("set_sdfgi_bounce_feedback", "amount"), &Environment::set_sdfgi_bounce_feedback);
	ClassDB::bind_method(D_METHOD("get_sdfgi_bounce_feedback"), &Environment::get_sdfgi_bounce_feedback);
	ClassDB::bind_method(D_METHOD("set_sdfgi_read_sky_light", "enable"), &Environment::set_sdfgi_read_sky_light);
	ClassDB::bind_method(D_METHOD("is_sdfgi_reading_sky_light"), &Environment::is_sdfgi_reading_sky_light);
	ClassDB::bind_method(D_METHOD("set_sdfgi_energy", "amount"), &Environment::set_sdfgi_energy);
	ClassDB::bind_method(D_METHOD("get_sdfgi_energy"), &Environment::get_sdfgi_energy);
	ClassDB::bind_method(D_METHOD("set_sdfgi_normal_bias", "bias"), &Environment::set_sdfgi_normal_bias);
	ClassDB::bind_method(D_METHOD("get_sdfgi_normal_bias"), &Environment::get_sdfgi_normal_bias);
	ClassDB::bind_method(D_METHOD("set_sdfgi_probe_bias", "bias"), &Environment::set_sdfgi_probe_bias);
	ClassDB::bind_method(D_METHOD("get_sdfgi_probe_bias"), &Environment::get_sdfgi_probe_bias);

	ADD_GROUP("SDFGI", "sdfgi_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sdfgi_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_sdfgi_enabled", "is_sdfgi_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sdfgi_use_occlusion"), "set_sdfgi_use_occlusion", "is_sdfgi_using_occlusion");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sdfgi_read_sky_light"), "set_sdfgi_read_sky_light", "is_sdfgi_reading_sky_light");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_bounce_feedback", PROPERTY_HINT_RANGE, "0,1.99,0.01"), "set_sdfgi_bounce_feedback", "get_sdfgi_bounce_feedback");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sdfgi_cascades", PROPERTY_HINT_RANGE, "1,8,1"), "set_sdfgi_cascades", "get_sdfgi_cascades");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_min_cell_size", PROPERTY_HINT_RANGE, "0.01,64,0.01"), "set_sdfgi_min_cell_size", "get_sdfgi_min_cell_size");
	// Don't store the values of `sdfgi_cascade0_distance` and `sdfgi_max_distance`
	// as they're derived from `sdfgi_min_cell_size`.
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_cascade0_distance", PROPERTY_HINT_RANGE, "0.1,16384,0.1,or_greater", PROPERTY_USAGE_EDITOR), "set_sdfgi_cascade0_distance", "get_sdfgi_cascade0_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_max_distance", PROPERTY_HINT_RANGE, "0.1,16384,0.1,or_greater", PROPERTY_USAGE_EDITOR), "set_sdfgi_max_distance", "get_sdfgi_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sdfgi_y_scale", PROPERTY_HINT_ENUM, "50% (Compact),75% (Balanced),100% (Sparse)"), "set_sdfgi_y_scale", "get_sdfgi_y_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_energy"), "set_sdfgi_energy", "get_sdfgi_energy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_normal_bias"), "set_sdfgi_normal_bias", "get_sdfgi_normal_bias");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sdfgi_probe_bias"), "set_sdfgi_probe_bias", "get_sdfgi_probe_bias");

	// Glow

	ClassDB::bind_method(D_METHOD("set_glow_enabled", "enabled"), &Environment::set_glow_enabled);
	ClassDB::bind_method(D_METHOD("is_glow_enabled"), &Environment::is_glow_enabled);
	ClassDB::bind_method(D_METHOD("set_glow_level", "idx", "intensity"), &Environment::set_glow_level);
	ClassDB::bind_method(D_METHOD("get_glow_level", "idx"), &Environment::get_glow_level);
	ClassDB::bind_method(D_METHOD("set_glow_normalized", "normalize"), &Environment::set_glow_normalized);
	ClassDB::bind_method(D_METHOD("is_glow_normalized"), &Environment::is_glow_normalized);
	ClassDB::bind_method(D_METHOD("set_glow_intensity", "intensity"), &Environment::set_glow_intensity);
	ClassDB::bind_method(D_METHOD("get_glow_intensity"), &Environment::get_glow_intensity);
	ClassDB::bind_method(D_METHOD("set_glow_strength", "strength"), &Environment::set_glow_strength);
	ClassDB::bind_method(D_METHOD("get_glow_strength"), &Environment::get_glow_strength);
	ClassDB::bind_method(D_METHOD("set_glow_mix", "mix"), &Environment::set_glow_mix);
	ClassDB::bind_method(D_METHOD("get_glow_mix"), &Environment::get_glow_mix);
	ClassDB::bind_method(D_METHOD("set_glow_bloom", "amount"), &Environment::set_glow_bloom);
	ClassDB::bind_method(D_METHOD("get_glow_bloom"), &Environment::get_glow_bloom);
	ClassDB::bind_method(D_METHOD("set_glow_blend_mode", "mode"), &Environment::set_glow_blend_mode);
	ClassDB::bind_method(D_METHOD("get_glow_blend_mode"), &Environment::get_glow_blend_mode);
	ClassDB::bind_method(D_METHOD("set_glow_hdr_bleed_threshold", "threshold"), &Environment::set_glow_hdr_bleed_threshold);
	ClassDB::bind_method(D_METHOD("get_glow_hdr_bleed_threshold"), &Environment::get_glow_hdr_bleed_threshold);
	ClassDB::bind_method(D_METHOD("set_glow_hdr_bleed_scale", "scale"), &Environment::set_glow_hdr_bleed_scale);
	ClassDB::bind_method(D_METHOD("get_glow_hdr_bleed_scale"), &Environment::get_glow_hdr_bleed_scale);
	ClassDB::bind_method(D_METHOD("set_glow_hdr_luminance_cap", "amount"), &Environment::set_glow_hdr_luminance_cap);
	ClassDB::bind_method(D_METHOD("get_glow_hdr_luminance_cap"), &Environment::get_glow_hdr_luminance_cap);
	ClassDB::bind_method(D_METHOD("set_glow_map_strength", "strength"), &Environment::set_glow_map_strength);
	ClassDB::bind_method(D_METHOD("get_glow_map_strength"), &Environment::get_glow_map_strength);
	ClassDB::bind_method(D_METHOD("set_glow_map", "mode"), &Environment::set_glow_map);
	ClassDB::bind_method(D_METHOD("get_glow_map"), &Environment::get_glow_map);

	ADD_GROUP("Glow", "glow_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glow_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_glow_enabled", "is_glow_enabled");
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/1", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 0);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/2", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/3", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/4", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 3);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/5", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 4);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/6", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 5);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "glow_levels/7", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_glow_level", "get_glow_level", 6);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glow_normalized"), "set_glow_normalized", "is_glow_normalized");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_intensity", PROPERTY_HINT_RANGE, "0.0,8.0,0.01"), "set_glow_intensity", "get_glow_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_strength", PROPERTY_HINT_RANGE, "0.0,2.0,0.01"), "set_glow_strength", "get_glow_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_mix", PROPERTY_HINT_RANGE, "0.0,1.0,0.001"), "set_glow_mix", "get_glow_mix");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_bloom", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_glow_bloom", "get_glow_bloom");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "glow_blend_mode", PROPERTY_HINT_ENUM, "Additive,Screen,Soft Light,Replace,Mix"), "set_glow_blend_mode", "get_glow_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_hdr_threshold", PROPERTY_HINT_RANGE, "0.0,4.0,0.01"), "set_glow_hdr_bleed_threshold", "get_glow_hdr_bleed_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_hdr_scale", PROPERTY_HINT_RANGE, "0.0,4.0,0.01"), "set_glow_hdr_bleed_scale", "get_glow_hdr_bleed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_hdr_luminance_cap", PROPERTY_HINT_RANGE, "0.0,256.0,0.01"), "set_glow_hdr_luminance_cap", "get_glow_hdr_luminance_cap");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glow_map_strength", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_glow_map_strength", "get_glow_map_strength");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "glow_map", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_glow_map", "get_glow_map");

	// Fog

	ClassDB::bind_method(D_METHOD("set_fog_enabled", "enabled"), &Environment::set_fog_enabled);
	ClassDB::bind_method(D_METHOD("is_fog_enabled"), &Environment::is_fog_enabled);
	ClassDB::bind_method(D_METHOD("set_fog_mode", "mode"), &Environment::set_fog_mode);
	ClassDB::bind_method(D_METHOD("get_fog_mode"), &Environment::get_fog_mode);
	ClassDB::bind_method(D_METHOD("set_fog_light_color", "light_color"), &Environment::set_fog_light_color);
	ClassDB::bind_method(D_METHOD("get_fog_light_color"), &Environment::get_fog_light_color);
	ClassDB::bind_method(D_METHOD("set_fog_light_energy", "light_energy"), &Environment::set_fog_light_energy);
	ClassDB::bind_method(D_METHOD("get_fog_light_energy"), &Environment::get_fog_light_energy);
	ClassDB::bind_method(D_METHOD("set_fog_sun_scatter", "sun_scatter"), &Environment::set_fog_sun_scatter);
	ClassDB::bind_method(D_METHOD("get_fog_sun_scatter"), &Environment::get_fog_sun_scatter);

	ClassDB::bind_method(D_METHOD("set_fog_density", "density"), &Environment::set_fog_density);
	ClassDB::bind_method(D_METHOD("get_fog_density"), &Environment::get_fog_density);

	ClassDB::bind_method(D_METHOD("set_fog_height", "height"), &Environment::set_fog_height);
	ClassDB::bind_method(D_METHOD("get_fog_height"), &Environment::get_fog_height);

	ClassDB::bind_method(D_METHOD("set_fog_height_density", "height_density"), &Environment::set_fog_height_density);
	ClassDB::bind_method(D_METHOD("get_fog_height_density"), &Environment::get_fog_height_density);

	ClassDB::bind_method(D_METHOD("set_fog_aerial_perspective", "aerial_perspective"), &Environment::set_fog_aerial_perspective);
	ClassDB::bind_method(D_METHOD("get_fog_aerial_perspective"), &Environment::get_fog_aerial_perspective);

	ClassDB::bind_method(D_METHOD("set_fog_sky_affect", "sky_affect"), &Environment::set_fog_sky_affect);
	ClassDB::bind_method(D_METHOD("get_fog_sky_affect"), &Environment::get_fog_sky_affect);

	ClassDB::bind_method(D_METHOD("set_fog_depth_curve", "curve"), &Environment::set_fog_depth_curve);
	ClassDB::bind_method(D_METHOD("get_fog_depth_curve"), &Environment::get_fog_depth_curve);
	ClassDB::bind_method(D_METHOD("set_fog_depth_begin", "begin"), &Environment::set_fog_depth_begin);
	ClassDB::bind_method(D_METHOD("get_fog_depth_begin"), &Environment::get_fog_depth_begin);
	ClassDB::bind_method(D_METHOD("set_fog_depth_end", "end"), &Environment::set_fog_depth_end);
	ClassDB::bind_method(D_METHOD("get_fog_depth_end"), &Environment::get_fog_depth_end);

	ClassDB::bind_method(D_METHOD("set_lens_flare_enabled", "enabled"), &Environment::set_lens_flare_enabled);
	ClassDB::bind_method(D_METHOD("is_lens_flare_enabled"), &Environment::is_lens_flare_enabled);
	ClassDB::bind_method(D_METHOD("set_lens_flare_intensity", "intensity"), &Environment::set_lens_flare_intensity);
	ClassDB::bind_method(D_METHOD("get_lens_flare_intensity"), &Environment::get_lens_flare_intensity);
	ClassDB::bind_method(D_METHOD("set_lens_flare_threshold", "threshold"), &Environment::set_lens_flare_threshold);
	ClassDB::bind_method(D_METHOD("get_lens_flare_threshold"), &Environment::get_lens_flare_threshold);
	ClassDB::bind_method(D_METHOD("set_lens_flare_ghost_count", "count"), &Environment::set_lens_flare_ghost_count);
	ClassDB::bind_method(D_METHOD("get_lens_flare_ghost_count"), &Environment::get_lens_flare_ghost_count);
	ClassDB::bind_method(D_METHOD("set_lens_flare_halo_intensity", "intensity"), &Environment::set_lens_flare_halo_intensity);
	ClassDB::bind_method(D_METHOD("get_lens_flare_halo_intensity"), &Environment::get_lens_flare_halo_intensity);
	ClassDB::bind_method(D_METHOD("set_lens_flare_chromatic_aberration", "amount"), &Environment::set_lens_flare_chromatic_aberration);
	ClassDB::bind_method(D_METHOD("get_lens_flare_chromatic_aberration"), &Environment::get_lens_flare_chromatic_aberration);
	ClassDB::bind_method(D_METHOD("set_veiling_glare_enabled", "enabled"), &Environment::set_veiling_glare_enabled);
	ClassDB::bind_method(D_METHOD("is_veiling_glare_enabled"), &Environment::is_veiling_glare_enabled);
	ClassDB::bind_method(D_METHOD("set_veiling_glare_strength", "strength"), &Environment::set_veiling_glare_strength);
	ClassDB::bind_method(D_METHOD("get_veiling_glare_strength"), &Environment::get_veiling_glare_strength);
	ClassDB::bind_method(D_METHOD("set_diffusion_filter_enabled", "enabled"), &Environment::set_diffusion_filter_enabled);
	ClassDB::bind_method(D_METHOD("is_diffusion_filter_enabled"), &Environment::is_diffusion_filter_enabled);
	ClassDB::bind_method(D_METHOD("set_diffusion_filter_strength", "strength"), &Environment::set_diffusion_filter_strength);
	ClassDB::bind_method(D_METHOD("get_diffusion_filter_strength"), &Environment::get_diffusion_filter_strength);
	ClassDB::bind_method(D_METHOD("set_diffusion_filter_black", "black"), &Environment::set_diffusion_filter_black);
	ClassDB::bind_method(D_METHOD("is_diffusion_filter_black"), &Environment::is_diffusion_filter_black);

	ClassDB::bind_method(D_METHOD("set_light_shafts_enabled", "enabled"), &Environment::set_light_shafts_enabled);
	ClassDB::bind_method(D_METHOD("is_light_shafts_enabled"), &Environment::is_light_shafts_enabled);
	ClassDB::bind_method(D_METHOD("set_light_shafts_intensity", "intensity"), &Environment::set_light_shafts_intensity);
	ClassDB::bind_method(D_METHOD("get_light_shafts_intensity"), &Environment::get_light_shafts_intensity);
	ClassDB::bind_method(D_METHOD("set_light_shafts_threshold", "threshold"), &Environment::set_light_shafts_threshold);
	ClassDB::bind_method(D_METHOD("get_light_shafts_threshold"), &Environment::get_light_shafts_threshold);
	ClassDB::bind_method(D_METHOD("set_light_shafts_decay", "decay"), &Environment::set_light_shafts_decay);
	ClassDB::bind_method(D_METHOD("get_light_shafts_decay"), &Environment::get_light_shafts_decay);
	ClassDB::bind_method(D_METHOD("set_light_shafts_tint", "tint"), &Environment::set_light_shafts_tint);
	ClassDB::bind_method(D_METHOD("get_light_shafts_tint"), &Environment::get_light_shafts_tint);

	ClassDB::bind_method(D_METHOD("set_atmosphere_enabled", "enabled"), &Environment::set_atmosphere_enabled);
	ClassDB::bind_method(D_METHOD("is_atmosphere_enabled"), &Environment::is_atmosphere_enabled);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_enabled", "enabled"), &Environment::set_volumetric_clouds_enabled);
	ClassDB::bind_method(D_METHOD("is_volumetric_clouds_enabled"), &Environment::is_volumetric_clouds_enabled);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_coverage", "coverage"), &Environment::set_volumetric_clouds_coverage);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_coverage"), &Environment::get_volumetric_clouds_coverage);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_density", "density"), &Environment::set_volumetric_clouds_density);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_density"), &Environment::get_volumetric_clouds_density);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_altitude", "altitude"), &Environment::set_volumetric_clouds_altitude);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_altitude"), &Environment::get_volumetric_clouds_altitude);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_thickness", "thickness"), &Environment::set_volumetric_clouds_thickness);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_thickness"), &Environment::get_volumetric_clouds_thickness);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_scale", "scale"), &Environment::set_volumetric_clouds_scale);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_scale"), &Environment::get_volumetric_clouds_scale);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_type", "type"), &Environment::set_volumetric_clouds_type);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_type"), &Environment::get_volumetric_clouds_type);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_brightness", "brightness"), &Environment::set_volumetric_clouds_brightness);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_brightness"), &Environment::get_volumetric_clouds_brightness);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_wind_direction", "wind_direction"), &Environment::set_volumetric_clouds_wind_direction);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_wind_direction"), &Environment::get_volumetric_clouds_wind_direction);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_wind_speed", "wind_speed"), &Environment::set_volumetric_clouds_wind_speed);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_wind_speed"), &Environment::get_volumetric_clouds_wind_speed);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_shadow_strength", "shadow_strength"), &Environment::set_volumetric_clouds_shadow_strength);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_shadow_strength"), &Environment::get_volumetric_clouds_shadow_strength);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_shadow_distance", "shadow_distance"), &Environment::set_volumetric_clouds_shadow_distance);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_shadow_distance"), &Environment::get_volumetric_clouds_shadow_distance);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_albedo", "albedo"), &Environment::set_volumetric_clouds_albedo);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_albedo"), &Environment::get_volumetric_clouds_albedo);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_ambient_source", "source"), &Environment::set_volumetric_clouds_ambient_source);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_ambient_source"), &Environment::get_volumetric_clouds_ambient_source);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_ambient_color", "color"), &Environment::set_volumetric_clouds_ambient_color);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_ambient_color"), &Environment::get_volumetric_clouds_ambient_color);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_ambient_energy", "energy"), &Environment::set_volumetric_clouds_ambient_energy);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_ambient_energy"), &Environment::get_volumetric_clouds_ambient_energy);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_aerial_perspective", "aerial_perspective"), &Environment::set_volumetric_clouds_aerial_perspective);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_aerial_perspective"), &Environment::get_volumetric_clouds_aerial_perspective);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_sun_energy", "sun_energy"), &Environment::set_volumetric_clouds_sun_energy);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_sun_energy"), &Environment::get_volumetric_clouds_sun_energy);
	ClassDB::bind_method(D_METHOD("set_volumetric_clouds_max_distance", "max_distance"), &Environment::set_volumetric_clouds_max_distance);
	ClassDB::bind_method(D_METHOD("get_volumetric_clouds_max_distance"), &Environment::get_volumetric_clouds_max_distance);
	ClassDB::bind_method(D_METHOD("set_atmosphere_intensity", "intensity"), &Environment::set_atmosphere_intensity);
	ClassDB::bind_method(D_METHOD("get_atmosphere_intensity"), &Environment::get_atmosphere_intensity);
	ClassDB::bind_method(D_METHOD("set_atmosphere_sun_disc_intensity", "sun_disc_intensity"), &Environment::set_atmosphere_sun_disc_intensity);
	ClassDB::bind_method(D_METHOD("get_atmosphere_sun_disc_intensity"), &Environment::get_atmosphere_sun_disc_intensity);
	ClassDB::bind_method(D_METHOD("set_atmosphere_planet_radius", "planet_radius"), &Environment::set_atmosphere_planet_radius);
	ClassDB::bind_method(D_METHOD("get_atmosphere_planet_radius"), &Environment::get_atmosphere_planet_radius);
	ClassDB::bind_method(D_METHOD("set_atmosphere_height", "height"), &Environment::set_atmosphere_height);
	ClassDB::bind_method(D_METHOD("get_atmosphere_height"), &Environment::get_atmosphere_height);
	ClassDB::bind_method(D_METHOD("set_atmosphere_ground_altitude", "ground_altitude"), &Environment::set_atmosphere_ground_altitude);
	ClassDB::bind_method(D_METHOD("get_atmosphere_ground_altitude"), &Environment::get_atmosphere_ground_altitude);
	ClassDB::bind_method(D_METHOD("set_atmosphere_ground_albedo", "ground_albedo"), &Environment::set_atmosphere_ground_albedo);
	ClassDB::bind_method(D_METHOD("get_atmosphere_ground_albedo"), &Environment::get_atmosphere_ground_albedo);
	ClassDB::bind_method(D_METHOD("set_atmosphere_rayleigh_scattering", "rayleigh_scattering"), &Environment::set_atmosphere_rayleigh_scattering);
	ClassDB::bind_method(D_METHOD("get_atmosphere_rayleigh_scattering"), &Environment::get_atmosphere_rayleigh_scattering);
	ClassDB::bind_method(D_METHOD("set_atmosphere_rayleigh_density", "rayleigh_density"), &Environment::set_atmosphere_rayleigh_density);
	ClassDB::bind_method(D_METHOD("get_atmosphere_rayleigh_density"), &Environment::get_atmosphere_rayleigh_density);
	ClassDB::bind_method(D_METHOD("set_atmosphere_mie_density", "mie_density"), &Environment::set_atmosphere_mie_density);
	ClassDB::bind_method(D_METHOD("get_atmosphere_mie_density"), &Environment::get_atmosphere_mie_density);
	ClassDB::bind_method(D_METHOD("set_atmosphere_mie_anisotropy", "mie_anisotropy"), &Environment::set_atmosphere_mie_anisotropy);
	ClassDB::bind_method(D_METHOD("get_atmosphere_mie_anisotropy"), &Environment::get_atmosphere_mie_anisotropy);
	ClassDB::bind_method(D_METHOD("set_atmosphere_ozone_density", "ozone_density"), &Environment::set_atmosphere_ozone_density);
	ClassDB::bind_method(D_METHOD("get_atmosphere_ozone_density"), &Environment::get_atmosphere_ozone_density);
	ClassDB::bind_method(D_METHOD("set_atmosphere_aerial_perspective", "aerial_perspective"), &Environment::set_atmosphere_aerial_perspective);
	ClassDB::bind_method(D_METHOD("get_atmosphere_aerial_perspective"), &Environment::get_atmosphere_aerial_perspective);
	ClassDB::bind_method(D_METHOD("set_atmosphere_aerial_distance_scale", "aerial_distance_scale"), &Environment::set_atmosphere_aerial_distance_scale);
	ClassDB::bind_method(D_METHOD("get_atmosphere_aerial_distance_scale"), &Environment::get_atmosphere_aerial_distance_scale);
	ClassDB::bind_method(D_METHOD("set_atmosphere_affects_sky", "enabled"), &Environment::set_atmosphere_affects_sky);
	ClassDB::bind_method(D_METHOD("is_atmosphere_affecting_sky"), &Environment::is_atmosphere_affecting_sky);
	ClassDB::bind_method(D_METHOD("set_atmosphere_aerial_color", "color"), &Environment::set_atmosphere_aerial_color);
	ClassDB::bind_method(D_METHOD("get_atmosphere_aerial_color"), &Environment::get_atmosphere_aerial_color);
	ClassDB::bind_method(D_METHOD("set_atmosphere_aerial_color_mix", "amount"), &Environment::set_atmosphere_aerial_color_mix);
	ClassDB::bind_method(D_METHOD("get_atmosphere_aerial_color_mix"), &Environment::get_atmosphere_aerial_color_mix);
	ClassDB::bind_method(D_METHOD("set_atmosphere_preset", "preset"), &Environment::set_atmosphere_preset);
	ClassDB::bind_method(D_METHOD("get_atmosphere_preset"), &Environment::get_atmosphere_preset);
	ClassDB::bind_method(D_METHOD("set_atmosphere_sun_angular_size", "value"), &Environment::set_atmosphere_sun_angular_size);
	ClassDB::bind_method(D_METHOD("get_atmosphere_sun_angular_size"), &Environment::get_atmosphere_sun_angular_size);
	ClassDB::bind_method(D_METHOD("set_atmosphere_sun_limb_darkening", "value"), &Environment::set_atmosphere_sun_limb_darkening);
	ClassDB::bind_method(D_METHOD("get_atmosphere_sun_limb_darkening"), &Environment::get_atmosphere_sun_limb_darkening);
	ClassDB::bind_method(D_METHOD("set_atmosphere_sun_corona", "value"), &Environment::set_atmosphere_sun_corona);
	ClassDB::bind_method(D_METHOD("get_atmosphere_sun_corona"), &Environment::get_atmosphere_sun_corona);
	ClassDB::bind_method(D_METHOD("set_atmosphere_sun_corona_size", "value"), &Environment::set_atmosphere_sun_corona_size);
	ClassDB::bind_method(D_METHOD("get_atmosphere_sun_corona_size"), &Environment::get_atmosphere_sun_corona_size);
	ClassDB::bind_method(D_METHOD("set_atmosphere_overcast", "value"), &Environment::set_atmosphere_overcast);
	ClassDB::bind_method(D_METHOD("get_atmosphere_overcast"), &Environment::get_atmosphere_overcast);
	ClassDB::bind_method(D_METHOD("set_atmosphere_overcast_brightness", "value"), &Environment::set_atmosphere_overcast_brightness);
	ClassDB::bind_method(D_METHOD("get_atmosphere_overcast_brightness"), &Environment::get_atmosphere_overcast_brightness);
	ClassDB::bind_method(D_METHOD("set_atmosphere_shafts", "value"), &Environment::set_atmosphere_shafts);
	ClassDB::bind_method(D_METHOD("get_atmosphere_shafts"), &Environment::get_atmosphere_shafts);
	ClassDB::bind_method(D_METHOD("set_atmosphere_moon_enabled", "value"), &Environment::set_atmosphere_moon_enabled);
	ClassDB::bind_method(D_METHOD("is_atmosphere_moon_enabled"), &Environment::is_atmosphere_moon_enabled);
	ClassDB::bind_method(D_METHOD("set_atmosphere_moon_disc_intensity", "value"), &Environment::set_atmosphere_moon_disc_intensity);
	ClassDB::bind_method(D_METHOD("get_atmosphere_moon_disc_intensity"), &Environment::get_atmosphere_moon_disc_intensity);
	ClassDB::bind_method(D_METHOD("set_atmosphere_stars_intensity", "value"), &Environment::set_atmosphere_stars_intensity);
	ClassDB::bind_method(D_METHOD("get_atmosphere_stars_intensity"), &Environment::get_atmosphere_stars_intensity);
	ClassDB::bind_method(D_METHOD("set_atmosphere_milky_way_intensity", "value"), &Environment::set_atmosphere_milky_way_intensity);
	ClassDB::bind_method(D_METHOD("get_atmosphere_milky_way_intensity"), &Environment::get_atmosphere_milky_way_intensity);
	ClassDB::bind_method(D_METHOD("set_atmosphere_stars_rotation", "value"), &Environment::set_atmosphere_stars_rotation);
	ClassDB::bind_method(D_METHOD("get_atmosphere_stars_rotation"), &Environment::get_atmosphere_stars_rotation);
	ClassDB::bind_method(D_METHOD("set_atmosphere_mie_color", "value"), &Environment::set_atmosphere_mie_color);
	ClassDB::bind_method(D_METHOD("get_atmosphere_mie_color"), &Environment::get_atmosphere_mie_color);
	ClassDB::bind_method(D_METHOD("set_atmosphere_ozone_absorption", "value"), &Environment::set_atmosphere_ozone_absorption);
	ClassDB::bind_method(D_METHOD("get_atmosphere_ozone_absorption"), &Environment::get_atmosphere_ozone_absorption);
	ClassDB::bind_method(D_METHOD("set_atmosphere_rayleigh_scale_height", "value"), &Environment::set_atmosphere_rayleigh_scale_height);
	ClassDB::bind_method(D_METHOD("get_atmosphere_rayleigh_scale_height"), &Environment::get_atmosphere_rayleigh_scale_height);
	ClassDB::bind_method(D_METHOD("set_atmosphere_mie_scale_height", "value"), &Environment::set_atmosphere_mie_scale_height);
	ClassDB::bind_method(D_METHOD("get_atmosphere_mie_scale_height"), &Environment::get_atmosphere_mie_scale_height);

	ADD_GROUP("Lens Flare", "lens_flare_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lens_flare_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_lens_flare_enabled", "is_lens_flare_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_flare_intensity", PROPERTY_HINT_RANGE, "0,100,0.01,exp,or_greater"), "set_lens_flare_intensity", "get_lens_flare_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_flare_threshold", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_lens_flare_threshold", "get_lens_flare_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "lens_flare_ghost_count", PROPERTY_HINT_RANGE, "0,8,1"), "set_lens_flare_ghost_count", "get_lens_flare_ghost_count");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_flare_halo_intensity", PROPERTY_HINT_RANGE, "0,100,0.01,exp,or_greater"), "set_lens_flare_halo_intensity", "get_lens_flare_halo_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_flare_chromatic_aberration", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_lens_flare_chromatic_aberration", "get_lens_flare_chromatic_aberration");

	ADD_GROUP("Veiling Glare", "veiling_glare_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "veiling_glare_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_veiling_glare_enabled", "is_veiling_glare_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "veiling_glare_strength", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_veiling_glare_strength", "get_veiling_glare_strength");

	ADD_GROUP("Diffusion Filter", "diffusion_filter_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "diffusion_filter_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_diffusion_filter_enabled", "is_diffusion_filter_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "diffusion_filter_strength", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_diffusion_filter_strength", "get_diffusion_filter_strength");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "diffusion_filter_black"), "set_diffusion_filter_black", "is_diffusion_filter_black");

	ADD_GROUP("Light Shafts", "light_shafts_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "light_shafts_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_light_shafts_enabled", "is_light_shafts_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "light_shafts_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_light_shafts_intensity", "get_light_shafts_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "light_shafts_threshold", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_light_shafts_threshold", "get_light_shafts_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "light_shafts_decay", PROPERTY_HINT_RANGE, "0.01,16,0.01,exp,or_greater"), "set_light_shafts_decay", "get_light_shafts_decay");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "light_shafts_tint", PROPERTY_HINT_COLOR_NO_ALPHA), "set_light_shafts_tint", "get_light_shafts_tint");

	ADD_GROUP("Atmosphere", "atmosphere_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "atmosphere_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_atmosphere_enabled", "is_atmosphere_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_intensity", "get_atmosphere_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_sun_disc_intensity", PROPERTY_HINT_RANGE, "0,10000,0.1,or_greater"), "set_atmosphere_sun_disc_intensity", "get_atmosphere_sun_disc_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_planet_radius", PROPERTY_HINT_RANGE, "1000,100000000,1,or_greater,suffix:m"), "set_atmosphere_planet_radius", "get_atmosphere_planet_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_height", PROPERTY_HINT_RANGE, "1000,10000000,1,or_greater,suffix:m"), "set_atmosphere_height", "get_atmosphere_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_ground_altitude", PROPERTY_HINT_RANGE, "0,100000,1,or_greater,suffix:m"), "set_atmosphere_ground_altitude", "get_atmosphere_ground_altitude");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "atmosphere_ground_albedo", PROPERTY_HINT_COLOR_NO_ALPHA), "set_atmosphere_ground_albedo", "get_atmosphere_ground_albedo");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "atmosphere_rayleigh_scattering", PROPERTY_HINT_COLOR_NO_ALPHA), "set_atmosphere_rayleigh_scattering", "get_atmosphere_rayleigh_scattering");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_rayleigh_density", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_rayleigh_density", "get_atmosphere_rayleigh_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_mie_density", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_mie_density", "get_atmosphere_mie_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_mie_anisotropy", PROPERTY_HINT_RANGE, "-0.99,0.99,0.01"), "set_atmosphere_mie_anisotropy", "get_atmosphere_mie_anisotropy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_ozone_density", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_ozone_density", "get_atmosphere_ozone_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_aerial_perspective", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_atmosphere_aerial_perspective", "get_atmosphere_aerial_perspective");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_aerial_distance_scale", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater"), "set_atmosphere_aerial_distance_scale", "get_atmosphere_aerial_distance_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "atmosphere_affects_sky"), "set_atmosphere_affects_sky", "is_atmosphere_affecting_sky");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "atmosphere_aerial_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_atmosphere_aerial_color", "get_atmosphere_aerial_color");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "atmosphere_preset", PROPERTY_HINT_RESOURCE_TYPE, "AtmospherePreset"), "set_atmosphere_preset", "get_atmosphere_preset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_aerial_color_mix", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_atmosphere_aerial_color_mix", "get_atmosphere_aerial_color_mix");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_sun_angular_size", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater,suffix:°"), "set_atmosphere_sun_angular_size", "get_atmosphere_sun_angular_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_sun_limb_darkening", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_atmosphere_sun_limb_darkening", "get_atmosphere_sun_limb_darkening");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_sun_corona", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_sun_corona", "get_atmosphere_sun_corona");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_sun_corona_size", PROPERTY_HINT_RANGE, "1,64,0.1,or_greater"), "set_atmosphere_sun_corona_size", "get_atmosphere_sun_corona_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_overcast", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_atmosphere_overcast", "get_atmosphere_overcast");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_overcast_brightness", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_atmosphere_overcast_brightness", "get_atmosphere_overcast_brightness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_shafts", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_atmosphere_shafts", "get_atmosphere_shafts");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "atmosphere_moon_enabled", PROPERTY_HINT_NONE, ""), "set_atmosphere_moon_enabled", "is_atmosphere_moon_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_moon_disc_intensity", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater"), "set_atmosphere_moon_disc_intensity", "get_atmosphere_moon_disc_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_stars_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_stars_intensity", "get_atmosphere_stars_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_milky_way_intensity", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_atmosphere_milky_way_intensity", "get_atmosphere_milky_way_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "atmosphere_stars_rotation", PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,radians_as_degrees"), "set_atmosphere_stars_rotation", "get_atmosphere_stars_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "atmosphere_mie_color", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_atmosphere_mie_color", "get_atmosphere_mie_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "atmosphere_ozone_absorption", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_atmosphere_ozone_absorption", "get_atmosphere_ozone_absorption");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_rayleigh_scale_height", PROPERTY_HINT_RANGE, "100,1000000,1,or_greater,suffix:m"), "set_atmosphere_rayleigh_scale_height", "get_atmosphere_rayleigh_scale_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_mie_scale_height", PROPERTY_HINT_RANGE, "100,1000000,1,or_greater,suffix:m"), "set_atmosphere_mie_scale_height", "get_atmosphere_mie_scale_height");

	ADD_GROUP("Volumetric Clouds", "volumetric_clouds_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "volumetric_clouds_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_volumetric_clouds_enabled", "is_volumetric_clouds_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_coverage", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_volumetric_clouds_coverage", "get_volumetric_clouds_coverage");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_density", PROPERTY_HINT_RANGE, "0,8,0.01,or_greater"), "set_volumetric_clouds_density", "get_volumetric_clouds_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_altitude", PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m"), "set_volumetric_clouds_altitude", "get_volumetric_clouds_altitude");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_thickness", PROPERTY_HINT_RANGE, "100,20000,1,or_greater,suffix:m"), "set_volumetric_clouds_thickness", "get_volumetric_clouds_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_scale", PROPERTY_HINT_RANGE, "0.05,20,0.01,or_greater"), "set_volumetric_clouds_scale", "get_volumetric_clouds_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_type", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_volumetric_clouds_type", "get_volumetric_clouds_type");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_brightness", PROPERTY_HINT_RANGE, "0,8,0.01,or_greater"), "set_volumetric_clouds_brightness", "get_volumetric_clouds_brightness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_wind_direction", PROPERTY_HINT_RANGE, "0,360,0.1,degrees"), "set_volumetric_clouds_wind_direction", "get_volumetric_clouds_wind_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_wind_speed", PROPERTY_HINT_RANGE, "0,500,0.1,or_greater,suffix:m/s"), "set_volumetric_clouds_wind_speed", "get_volumetric_clouds_wind_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_shadow_strength", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_volumetric_clouds_shadow_strength", "get_volumetric_clouds_shadow_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_shadow_distance", PROPERTY_HINT_RANGE, "1000,100000,1,or_greater,suffix:m"), "set_volumetric_clouds_shadow_distance", "get_volumetric_clouds_shadow_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_max_distance", PROPERTY_HINT_RANGE, "5000,500000,1,or_greater,suffix:m"), "set_volumetric_clouds_max_distance", "get_volumetric_clouds_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "volumetric_clouds_albedo"), "set_volumetric_clouds_albedo", "get_volumetric_clouds_albedo");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_sun_energy", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_volumetric_clouds_sun_energy", "get_volumetric_clouds_sun_energy");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "volumetric_clouds_ambient_source", PROPERTY_HINT_ENUM, "Atmosphere,Color"), "set_volumetric_clouds_ambient_source", "get_volumetric_clouds_ambient_source");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "volumetric_clouds_ambient_color"), "set_volumetric_clouds_ambient_color", "get_volumetric_clouds_ambient_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_ambient_energy", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_volumetric_clouds_ambient_energy", "get_volumetric_clouds_ambient_energy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_clouds_aerial_perspective", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_volumetric_clouds_aerial_perspective", "get_volumetric_clouds_aerial_perspective");

	ADD_GROUP("Fog", "fog_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fog_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_fog_enabled", "is_fog_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fog_mode", PROPERTY_HINT_ENUM, "Exponential,Depth"), "set_fog_mode", "get_fog_mode");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "fog_light_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_fog_light_color", "get_fog_light_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_light_energy", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_fog_light_energy", "get_fog_light_energy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_sun_scatter", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_fog_sun_scatter", "get_fog_sun_scatter");

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_density", PROPERTY_HINT_RANGE, "0,1,0.0001,or_greater"), "set_fog_density", "get_fog_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_aerial_perspective", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_fog_aerial_perspective", "get_fog_aerial_perspective");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_sky_affect", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_fog_sky_affect", "get_fog_sky_affect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_height", PROPERTY_HINT_RANGE, "-1024,1024,0.01,or_less,or_greater,suffix:m"), "set_fog_height", "get_fog_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_height_density", PROPERTY_HINT_RANGE, "-16,16,0.0001,or_less,or_greater"), "set_fog_height_density", "get_fog_height_density");

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_depth_curve", PROPERTY_HINT_EXP_EASING), "set_fog_depth_curve", "get_fog_depth_curve");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_depth_begin", PROPERTY_HINT_RANGE, "0,4000,0.1,or_greater,or_less,suffix:m"), "set_fog_depth_begin", "get_fog_depth_begin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fog_depth_end", PROPERTY_HINT_RANGE, "0,4000,0.1,or_greater,or_less,suffix:m"), "set_fog_depth_end", "get_fog_depth_end");

	ClassDB::bind_method(D_METHOD("set_volumetric_fog_enabled", "enabled"), &Environment::set_volumetric_fog_enabled);
	ClassDB::bind_method(D_METHOD("is_volumetric_fog_enabled"), &Environment::is_volumetric_fog_enabled);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_emission", "color"), &Environment::set_volumetric_fog_emission);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_emission"), &Environment::get_volumetric_fog_emission);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_albedo", "color"), &Environment::set_volumetric_fog_albedo);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_albedo"), &Environment::get_volumetric_fog_albedo);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_density", "density"), &Environment::set_volumetric_fog_density);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_density"), &Environment::get_volumetric_fog_density);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_emission_energy", "begin"), &Environment::set_volumetric_fog_emission_energy);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_emission_energy"), &Environment::get_volumetric_fog_emission_energy);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_anisotropy", "anisotropy"), &Environment::set_volumetric_fog_anisotropy);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_anisotropy"), &Environment::get_volumetric_fog_anisotropy);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_length", "length"), &Environment::set_volumetric_fog_length);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_length"), &Environment::get_volumetric_fog_length);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_detail_spread", "detail_spread"), &Environment::set_volumetric_fog_detail_spread);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_detail_spread"), &Environment::get_volumetric_fog_detail_spread);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_gi_inject", "gi_inject"), &Environment::set_volumetric_fog_gi_inject);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_gi_inject"), &Environment::get_volumetric_fog_gi_inject);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_ambient_inject", "enabled"), &Environment::set_volumetric_fog_ambient_inject);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_ambient_inject"), &Environment::get_volumetric_fog_ambient_inject);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_sky_affect", "sky_affect"), &Environment::set_volumetric_fog_sky_affect);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_sky_affect"), &Environment::get_volumetric_fog_sky_affect);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_temporal_reprojection_enabled", "enabled"), &Environment::set_volumetric_fog_temporal_reprojection_enabled);
	ClassDB::bind_method(D_METHOD("is_volumetric_fog_temporal_reprojection_enabled"), &Environment::is_volumetric_fog_temporal_reprojection_enabled);
	ClassDB::bind_method(D_METHOD("set_volumetric_fog_temporal_reprojection_amount", "temporal_reprojection_amount"), &Environment::set_volumetric_fog_temporal_reprojection_amount);
	ClassDB::bind_method(D_METHOD("get_volumetric_fog_temporal_reprojection_amount"), &Environment::get_volumetric_fog_temporal_reprojection_amount);

	ADD_GROUP("Volumetric Fog", "volumetric_fog_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "volumetric_fog_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_volumetric_fog_enabled", "is_volumetric_fog_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_density", PROPERTY_HINT_RANGE, "0,1,0.0001,or_greater"), "set_volumetric_fog_density", "get_volumetric_fog_density");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "volumetric_fog_albedo", PROPERTY_HINT_COLOR_NO_ALPHA), "set_volumetric_fog_albedo", "get_volumetric_fog_albedo");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "volumetric_fog_emission", PROPERTY_HINT_COLOR_NO_ALPHA), "set_volumetric_fog_emission", "get_volumetric_fog_emission");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_emission_energy", PROPERTY_HINT_RANGE, "0,1024,0.01,or_greater"), "set_volumetric_fog_emission_energy", "get_volumetric_fog_emission_energy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_gi_inject", PROPERTY_HINT_RANGE, "0.0,16,0.01,exp"), "set_volumetric_fog_gi_inject", "get_volumetric_fog_gi_inject");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_anisotropy", PROPERTY_HINT_RANGE, "-0.9,0.9,0.01"), "set_volumetric_fog_anisotropy", "get_volumetric_fog_anisotropy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_length", PROPERTY_HINT_RANGE, "0.01,1024,0.01,or_greater,suffix:m"), "set_volumetric_fog_length", "get_volumetric_fog_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_detail_spread", PROPERTY_HINT_EXP_EASING, "positive_only"), "set_volumetric_fog_detail_spread", "get_volumetric_fog_detail_spread");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_ambient_inject", PROPERTY_HINT_RANGE, "0.0,16,0.01,exp"), "set_volumetric_fog_ambient_inject", "get_volumetric_fog_ambient_inject");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_sky_affect", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_volumetric_fog_sky_affect", "get_volumetric_fog_sky_affect");
	ADD_SUBGROUP("Temporal Reprojection", "volumetric_fog_temporal_reprojection_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "volumetric_fog_temporal_reprojection_enabled"), "set_volumetric_fog_temporal_reprojection_enabled", "is_volumetric_fog_temporal_reprojection_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_fog_temporal_reprojection_amount", PROPERTY_HINT_RANGE, "0.5,0.99,0.001"), "set_volumetric_fog_temporal_reprojection_amount", "get_volumetric_fog_temporal_reprojection_amount");

	// Adjustment

	ClassDB::bind_method(D_METHOD("set_adjustment_enabled", "enabled"), &Environment::set_adjustment_enabled);
	ClassDB::bind_method(D_METHOD("is_adjustment_enabled"), &Environment::is_adjustment_enabled);
	ClassDB::bind_method(D_METHOD("set_adjustment_brightness", "brightness"), &Environment::set_adjustment_brightness);
	ClassDB::bind_method(D_METHOD("get_adjustment_brightness"), &Environment::get_adjustment_brightness);
	ClassDB::bind_method(D_METHOD("set_adjustment_contrast", "contrast"), &Environment::set_adjustment_contrast);
	ClassDB::bind_method(D_METHOD("get_adjustment_contrast"), &Environment::get_adjustment_contrast);
	ClassDB::bind_method(D_METHOD("set_adjustment_saturation", "saturation"), &Environment::set_adjustment_saturation);
	ClassDB::bind_method(D_METHOD("get_adjustment_saturation"), &Environment::get_adjustment_saturation);
	ClassDB::bind_method(D_METHOD("set_adjustment_color_correction", "color_correction"), &Environment::set_adjustment_color_correction);
	ClassDB::bind_method(D_METHOD("get_adjustment_color_correction"), &Environment::get_adjustment_color_correction);

	ADD_GROUP("Adjustments", "adjustment_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "adjustment_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_adjustment_enabled", "is_adjustment_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "adjustment_brightness", PROPERTY_HINT_RANGE, "0.0,2.0,0.01,or_greater"), "set_adjustment_brightness", "get_adjustment_brightness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "adjustment_contrast", PROPERTY_HINT_RANGE, "0.75,1.25,0.005,or_less,or_greater"), "set_adjustment_contrast", "get_adjustment_contrast");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "adjustment_saturation", PROPERTY_HINT_RANGE, "0.0,2.0,0.01,or_less,or_greater"), "set_adjustment_saturation", "get_adjustment_saturation");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "adjustment_color_correction", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D,Texture3D"), "set_adjustment_color_correction", "get_adjustment_color_correction");

	// Color grading
	ClassDB::bind_method(D_METHOD("set_grading_enabled", "enabled"), &Environment::set_grading_enabled);
	ClassDB::bind_method(D_METHOD("is_grading_enabled"), &Environment::is_grading_enabled);
	ClassDB::bind_method(D_METHOD("set_grading_color_filter", "color_filter"), &Environment::set_grading_color_filter);
	ClassDB::bind_method(D_METHOD("get_grading_color_filter"), &Environment::get_grading_color_filter);
	ClassDB::bind_method(D_METHOD("set_grading_hue_shift", "hue_shift"), &Environment::set_grading_hue_shift);
	ClassDB::bind_method(D_METHOD("get_grading_hue_shift"), &Environment::get_grading_hue_shift);
	ClassDB::bind_method(D_METHOD("set_grading_vibrance", "vibrance"), &Environment::set_grading_vibrance);
	ClassDB::bind_method(D_METHOD("get_grading_vibrance"), &Environment::get_grading_vibrance);
	ClassDB::bind_method(D_METHOD("set_grading_lift", "lift"), &Environment::set_grading_lift);
	ClassDB::bind_method(D_METHOD("get_grading_lift"), &Environment::get_grading_lift);
	ClassDB::bind_method(D_METHOD("set_grading_gamma", "gamma"), &Environment::set_grading_gamma);
	ClassDB::bind_method(D_METHOD("get_grading_gamma"), &Environment::get_grading_gamma);
	ClassDB::bind_method(D_METHOD("set_grading_gain", "gain"), &Environment::set_grading_gain);
	ClassDB::bind_method(D_METHOD("get_grading_gain"), &Environment::get_grading_gain);
	ClassDB::bind_method(D_METHOD("set_grading_shadows", "shadows"), &Environment::set_grading_shadows);
	ClassDB::bind_method(D_METHOD("get_grading_shadows"), &Environment::get_grading_shadows);
	ClassDB::bind_method(D_METHOD("set_grading_midtones", "midtones"), &Environment::set_grading_midtones);
	ClassDB::bind_method(D_METHOD("get_grading_midtones"), &Environment::get_grading_midtones);
	ClassDB::bind_method(D_METHOD("set_grading_highlights", "highlights"), &Environment::set_grading_highlights);
	ClassDB::bind_method(D_METHOD("get_grading_highlights"), &Environment::get_grading_highlights);
	ClassDB::bind_method(D_METHOD("set_grading_shadows_start", "shadows_start"), &Environment::set_grading_shadows_start);
	ClassDB::bind_method(D_METHOD("get_grading_shadows_start"), &Environment::get_grading_shadows_start);
	ClassDB::bind_method(D_METHOD("set_grading_shadows_end", "shadows_end"), &Environment::set_grading_shadows_end);
	ClassDB::bind_method(D_METHOD("get_grading_shadows_end"), &Environment::get_grading_shadows_end);
	ClassDB::bind_method(D_METHOD("set_grading_highlights_start", "highlights_start"), &Environment::set_grading_highlights_start);
	ClassDB::bind_method(D_METHOD("get_grading_highlights_start"), &Environment::get_grading_highlights_start);
	ClassDB::bind_method(D_METHOD("set_grading_highlights_end", "highlights_end"), &Environment::set_grading_highlights_end);
	ClassDB::bind_method(D_METHOD("get_grading_highlights_end"), &Environment::get_grading_highlights_end);
	ClassDB::bind_method(D_METHOD("set_grading_channel_mixer_red", "channel_mixer_red"), &Environment::set_grading_channel_mixer_red);
	ClassDB::bind_method(D_METHOD("get_grading_channel_mixer_red"), &Environment::get_grading_channel_mixer_red);
	ClassDB::bind_method(D_METHOD("set_grading_channel_mixer_green", "channel_mixer_green"), &Environment::set_grading_channel_mixer_green);
	ClassDB::bind_method(D_METHOD("get_grading_channel_mixer_green"), &Environment::get_grading_channel_mixer_green);
	ClassDB::bind_method(D_METHOD("set_grading_channel_mixer_blue", "channel_mixer_blue"), &Environment::set_grading_channel_mixer_blue);
	ClassDB::bind_method(D_METHOD("get_grading_channel_mixer_blue"), &Environment::get_grading_channel_mixer_blue);
	ClassDB::bind_method(D_METHOD("set_grading_split_toning_shadows", "split_toning_shadows"), &Environment::set_grading_split_toning_shadows);
	ClassDB::bind_method(D_METHOD("get_grading_split_toning_shadows"), &Environment::get_grading_split_toning_shadows);
	ClassDB::bind_method(D_METHOD("set_grading_split_toning_highlights", "split_toning_highlights"), &Environment::set_grading_split_toning_highlights);
	ClassDB::bind_method(D_METHOD("get_grading_split_toning_highlights"), &Environment::get_grading_split_toning_highlights);
	ClassDB::bind_method(D_METHOD("set_grading_split_toning_balance", "split_toning_balance"), &Environment::set_grading_split_toning_balance);
	ClassDB::bind_method(D_METHOD("get_grading_split_toning_balance"), &Environment::get_grading_split_toning_balance);
	ClassDB::bind_method(D_METHOD("set_grading_curve_master", "curve"), &Environment::set_grading_curve_master);
	ClassDB::bind_method(D_METHOD("get_grading_curve_master"), &Environment::get_grading_curve_master);
	ClassDB::bind_method(D_METHOD("set_grading_curve_red", "curve"), &Environment::set_grading_curve_red);
	ClassDB::bind_method(D_METHOD("get_grading_curve_red"), &Environment::get_grading_curve_red);
	ClassDB::bind_method(D_METHOD("set_grading_curve_green", "curve"), &Environment::set_grading_curve_green);
	ClassDB::bind_method(D_METHOD("get_grading_curve_green"), &Environment::get_grading_curve_green);
	ClassDB::bind_method(D_METHOD("set_grading_curve_blue", "curve"), &Environment::set_grading_curve_blue);
	ClassDB::bind_method(D_METHOD("get_grading_curve_blue"), &Environment::get_grading_curve_blue);
	ClassDB::bind_method(D_METHOD("set_grading_curve_hue_vs_hue", "curve"), &Environment::set_grading_curve_hue_vs_hue);
	ClassDB::bind_method(D_METHOD("get_grading_curve_hue_vs_hue"), &Environment::get_grading_curve_hue_vs_hue);
	ClassDB::bind_method(D_METHOD("set_grading_curve_hue_vs_sat", "curve"), &Environment::set_grading_curve_hue_vs_sat);
	ClassDB::bind_method(D_METHOD("get_grading_curve_hue_vs_sat"), &Environment::get_grading_curve_hue_vs_sat);
	ClassDB::bind_method(D_METHOD("set_grading_curve_sat_vs_sat", "curve"), &Environment::set_grading_curve_sat_vs_sat);
	ClassDB::bind_method(D_METHOD("get_grading_curve_sat_vs_sat"), &Environment::get_grading_curve_sat_vs_sat);
	ClassDB::bind_method(D_METHOD("set_grading_curve_lum_vs_sat", "curve"), &Environment::set_grading_curve_lum_vs_sat);
	ClassDB::bind_method(D_METHOD("get_grading_curve_lum_vs_sat"), &Environment::get_grading_curve_lum_vs_sat);

	ADD_GROUP("Color Grading", "grading_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "grading_enabled", PROPERTY_HINT_GROUP_ENABLE, ""), "set_grading_enabled", "is_grading_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_color_filter", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_color_filter", "get_grading_color_filter");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_hue_shift", PROPERTY_HINT_RANGE, "-180,180,0.1,degrees"), "set_grading_hue_shift", "get_grading_hue_shift");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_vibrance", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_grading_vibrance", "get_grading_vibrance");
	ADD_SUBGROUP("Lift Gamma Gain", "grading_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_lift", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_lift", "get_grading_lift");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_gamma", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_gamma", "get_grading_gamma");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_gain", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_gain", "get_grading_gain");
	ADD_SUBGROUP("Shadows Midtones Highlights", "grading_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_shadows", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_shadows", "get_grading_shadows");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_midtones", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_midtones", "get_grading_midtones");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_highlights", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_highlights", "get_grading_highlights");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_shadows_start", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_grading_shadows_start", "get_grading_shadows_start");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_shadows_end", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_grading_shadows_end", "get_grading_shadows_end");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_highlights_start", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_grading_highlights_start", "get_grading_highlights_start");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_highlights_end", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_grading_highlights_end", "get_grading_highlights_end");
	ADD_SUBGROUP("Channel Mixer", "grading_");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "grading_channel_mixer_red", PROPERTY_HINT_RANGE, "-2,2,0.01,or_less,or_greater"), "set_grading_channel_mixer_red", "get_grading_channel_mixer_red");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "grading_channel_mixer_green", PROPERTY_HINT_RANGE, "-2,2,0.01,or_less,or_greater"), "set_grading_channel_mixer_green", "get_grading_channel_mixer_green");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "grading_channel_mixer_blue", PROPERTY_HINT_RANGE, "-2,2,0.01,or_less,or_greater"), "set_grading_channel_mixer_blue", "get_grading_channel_mixer_blue");
	ADD_SUBGROUP("Split Toning", "grading_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_split_toning_shadows", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_split_toning_shadows", "get_grading_split_toning_shadows");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "grading_split_toning_highlights", PROPERTY_HINT_COLOR_NO_ALPHA, ""), "set_grading_split_toning_highlights", "get_grading_split_toning_highlights");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grading_split_toning_balance", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_grading_split_toning_balance", "get_grading_split_toning_balance");
	ADD_SUBGROUP("Curves", "grading_curve_");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_master", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_master", "get_grading_curve_master");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_red", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_red", "get_grading_curve_red");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_green", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_green", "get_grading_curve_green");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_blue", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_blue", "get_grading_curve_blue");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_hue_vs_hue", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_hue_vs_hue", "get_grading_curve_hue_vs_hue");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_hue_vs_sat", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_hue_vs_sat", "get_grading_curve_hue_vs_sat");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_sat_vs_sat", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_sat_vs_sat", "get_grading_curve_sat_vs_sat");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grading_curve_lum_vs_sat", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_grading_curve_lum_vs_sat", "get_grading_curve_lum_vs_sat");

	// Constants

	BIND_ENUM_CONSTANT(BG_CLEAR_COLOR);
	BIND_ENUM_CONSTANT(BG_COLOR);
	BIND_ENUM_CONSTANT(BG_SKY);
	BIND_ENUM_CONSTANT(BG_CANVAS);
	BIND_ENUM_CONSTANT(BG_KEEP);
	BIND_ENUM_CONSTANT(BG_CAMERA_FEED);
	BIND_ENUM_CONSTANT(BG_MAX);

	BIND_ENUM_CONSTANT(AMBIENT_SOURCE_BG);
	BIND_ENUM_CONSTANT(AMBIENT_SOURCE_DISABLED);
	BIND_ENUM_CONSTANT(AMBIENT_SOURCE_COLOR);
	BIND_ENUM_CONSTANT(AMBIENT_SOURCE_SKY);

	BIND_ENUM_CONSTANT(REFLECTION_SOURCE_BG);
	BIND_ENUM_CONSTANT(REFLECTION_SOURCE_DISABLED);
	BIND_ENUM_CONSTANT(REFLECTION_SOURCE_SKY);

	BIND_ENUM_CONSTANT(TONE_MAPPER_LINEAR);
	BIND_ENUM_CONSTANT(TONE_MAPPER_REINHARDT);
	BIND_ENUM_CONSTANT(TONE_MAPPER_FILMIC);
	BIND_ENUM_CONSTANT(TONE_MAPPER_ACES);
	BIND_ENUM_CONSTANT(TONE_MAPPER_AGX);
	BIND_ENUM_CONSTANT(TONE_MAPPER_CUSTOM);

	BIND_ENUM_CONSTANT(TONEMAP_WORKING_SPACE_REC709);
	BIND_ENUM_CONSTANT(TONEMAP_WORKING_SPACE_ACESCG);

	BIND_ENUM_CONSTANT(SCENE_GRADING_RANGE_ALL);
	BIND_ENUM_CONSTANT(SCENE_GRADING_RANGE_SHADOWS);
	BIND_ENUM_CONSTANT(SCENE_GRADING_RANGE_MIDTONES);
	BIND_ENUM_CONSTANT(SCENE_GRADING_RANGE_HIGHLIGHTS);
	BIND_ENUM_CONSTANT(SCENE_GRADING_RANGE_MAX);

	BIND_ENUM_CONSTANT(GLOW_BLEND_MODE_ADDITIVE);
	BIND_ENUM_CONSTANT(GLOW_BLEND_MODE_SCREEN);
	BIND_ENUM_CONSTANT(GLOW_BLEND_MODE_SOFTLIGHT);
	BIND_ENUM_CONSTANT(GLOW_BLEND_MODE_REPLACE);
	BIND_ENUM_CONSTANT(GLOW_BLEND_MODE_MIX);

	BIND_ENUM_CONSTANT(FOG_MODE_EXPONENTIAL);
	BIND_ENUM_CONSTANT(FOG_MODE_DEPTH);

	BIND_ENUM_CONSTANT(CLOUDS_AMBIENT_SOURCE_ATMOSPHERE);
	BIND_ENUM_CONSTANT(CLOUDS_AMBIENT_SOURCE_COLOR);

	BIND_ENUM_CONSTANT(SDFGI_Y_SCALE_50_PERCENT);
	BIND_ENUM_CONSTANT(SDFGI_Y_SCALE_75_PERCENT);
	BIND_ENUM_CONSTANT(SDFGI_Y_SCALE_100_PERCENT);
}

Environment::Environment() {
	environment = RS::get_singleton()->environment_create();

	set_camera_feed_id(bg_camera_feed_id);

	glow_levels.resize(7);
	glow_levels.write[0] = 0.0;
	glow_levels.write[1] = 0.8;
	glow_levels.write[2] = 0.4;
	glow_levels.write[3] = 0.1;
	glow_levels.write[4] = 0.0;
	glow_levels.write[5] = 0.0;
	glow_levels.write[6] = 0.0;

	_update_ambient_light();
	_update_tonemap();
	_update_tonemap_custom();
	_update_tonemap_custom_grade();
	_update_scene_grading();
	_update_ssr();
	_update_ssao();
	_update_ssil();
	_update_micro_shadows();
	_update_sdfgi();
	_update_glow();
	_update_fog();
	_update_adjustment();
	_update_color_grading();
	_update_color_grading_tones();
	_update_color_grading_channel_mixer();
	_update_color_grading_split_toning();
	_update_color_grading_curves();
	_update_volumetric_fog();
	_update_bg_energy();
	notify_property_list_changed();
}

Environment::~Environment() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RS::get_singleton()->free_rid(environment);
}
