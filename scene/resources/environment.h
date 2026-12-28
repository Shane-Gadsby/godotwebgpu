/**************************************************************************/
/*  environment.h                                                         */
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

#pragma once

#include "core/io/resource.h"
#include "scene/resources/curve.h"
#include "scene/resources/texture.h"

class Sky;
class AtmospherePreset;

class Environment : public Resource {
	GDCLASS(Environment, Resource);

public:
	enum BGMode {
		BG_CLEAR_COLOR,
		BG_COLOR,
		BG_SKY,
		BG_CANVAS,
		BG_KEEP,
		BG_CAMERA_FEED,
		BG_MAX
	};

	enum AmbientSource {
		AMBIENT_SOURCE_BG,
		AMBIENT_SOURCE_DISABLED,
		AMBIENT_SOURCE_COLOR,
		AMBIENT_SOURCE_SKY,
	};

	enum ReflectionSource {
		REFLECTION_SOURCE_BG,
		REFLECTION_SOURCE_DISABLED,
		REFLECTION_SOURCE_SKY,
	};

	enum ToneMapper {
		TONE_MAPPER_LINEAR,
		TONE_MAPPER_REINHARDT,
		TONE_MAPPER_FILMIC,
		TONE_MAPPER_ACES,
		TONE_MAPPER_AGX,
		TONE_MAPPER_CUSTOM,
	};

	enum TonemapWorkingSpace {
		TONEMAP_WORKING_SPACE_REC709,
		TONEMAP_WORKING_SPACE_ACESCG,
	};

	enum SceneGradingRange {
		SCENE_GRADING_RANGE_ALL,
		SCENE_GRADING_RANGE_SHADOWS,
		SCENE_GRADING_RANGE_MIDTONES,
		SCENE_GRADING_RANGE_HIGHLIGHTS,
		SCENE_GRADING_RANGE_MAX,
	};

	enum SDFGIYScale {
		SDFGI_Y_SCALE_50_PERCENT,
		SDFGI_Y_SCALE_75_PERCENT,
		SDFGI_Y_SCALE_100_PERCENT,
	};

	enum FogMode {
		FOG_MODE_EXPONENTIAL,
		FOG_MODE_DEPTH,
	};

	enum CloudsAmbientSource {
		CLOUDS_AMBIENT_SOURCE_ATMOSPHERE,
		CLOUDS_AMBIENT_SOURCE_COLOR,
	};

	enum GlowBlendMode {
		GLOW_BLEND_MODE_ADDITIVE,
		GLOW_BLEND_MODE_SCREEN,
		GLOW_BLEND_MODE_SOFTLIGHT,
		GLOW_BLEND_MODE_REPLACE,
		GLOW_BLEND_MODE_MIX,
	};

private:
	RID environment;

	// Background
	BGMode bg_mode = BG_CLEAR_COLOR;
	Ref<Sky> bg_sky;
	float bg_sky_custom_fov = 0.0;
	Vector3 bg_sky_rotation;
	Color bg_color;
	int bg_canvas_max_layer = 0;
	int bg_camera_feed_id = 1;
	float bg_energy_multiplier = 1.0;
	float bg_intensity = 30000.0; // Measured in nits or candela/m^2
	void _update_bg_energy();

	// Ambient light
	Color ambient_color;
	AmbientSource ambient_source = AMBIENT_SOURCE_BG;
	float ambient_energy = 1.0;
	float ambient_sky_contribution = 1.0;
	ReflectionSource reflection_source = REFLECTION_SOURCE_BG;
	void _update_ambient_light();

	// Tonemap
	ToneMapper tone_mapper = TONE_MAPPER_LINEAR;
	float tonemap_exposure = 1.0;
	float tonemap_white = 1.0;
	float tonemap_agx_white = 16.29; // Default to Blender's AgX white.
	float tonemap_agx_contrast = 1.25; // Default to approximately Blender's AgX contrast.
	void _update_tonemap();

	// Custom tonemap: Unreal Engine's Film tonemapper parameters, at its defaults.
	float tonemap_custom_slope = 0.88;
	float tonemap_custom_toe = 0.55;
	float tonemap_custom_shoulder = 0.26;
	float tonemap_custom_black_clip = 0.0;
	float tonemap_custom_white_clip = 0.04;
	void _update_tonemap_custom();
	TonemapWorkingSpace tonemap_custom_working_space = TONEMAP_WORKING_SPACE_REC709;
	float tonemap_custom_pre_saturation = 0.96;
	float tonemap_custom_post_saturation = 0.93;
	float tonemap_custom_blue_correction = 1.0;
	bool tonemap_custom_reference_glow = true;
	bool tonemap_custom_red_modifier = true;
	void _update_tonemap_custom_grade();

	// Scene grading
	bool scene_grading_enabled = false;
	float scene_grading_shadows_max = 0.09;
	float scene_grading_highlights_min = 0.5;
	struct SceneGrade {
		Color saturation = Color(1, 1, 1);
		Color contrast = Color(1, 1, 1);
		Color gamma = Color(1, 1, 1);
		Color gain = Color(1, 1, 1);
		Vector3 offset;
	};
	SceneGrade scene_grading[SCENE_GRADING_RANGE_MAX];
	void _update_scene_grading();

	// SSR
	bool ssr_enabled = false;
	int ssr_max_steps = 64;
	float ssr_fade_in = 0.15;
	float ssr_fade_out = 2.0;
	float ssr_depth_tolerance = 0.5;
	void _update_ssr();

	// SSAO
	bool ssao_enabled = false;
	float ssao_radius = 1.0;
	float ssao_intensity = 2.0;
	float ssao_power = 1.5;
	float ssao_detail = 0.5;
	float ssao_horizon = 0.06;
	float ssao_sharpness = 0.98;
	float ssao_direct_light_affect = 0.0;
	float ssao_ao_channel_affect = 0.0;
	void _update_ssao();

	// SSIL
	bool ssil_enabled = false;
	float ssil_radius = 5.0;
	float ssil_intensity = 1.0;
	float ssil_sharpness = 0.98;
	float ssil_normal_rejection = 1.0;

	void _update_ssil();

	// Micro shadows
	bool micro_shadows_enabled = false;
	float micro_shadows_opacity = 1.0;

	void _update_micro_shadows();

	// SDFGI
	bool sdfgi_enabled = false;
	int sdfgi_cascades = 4;
	float sdfgi_min_cell_size = 0.2;
	SDFGIYScale sdfgi_y_scale = SDFGI_Y_SCALE_75_PERCENT;
	bool sdfgi_use_occlusion = false;
	float sdfgi_bounce_feedback = 0.5;
	bool sdfgi_read_sky_light = true;
	float sdfgi_energy = 1.0;
	float sdfgi_normal_bias = 1.1;
	float sdfgi_probe_bias = 1.1;
	void _update_sdfgi();

	// Glow
	bool glow_enabled = false;
	Vector<float> glow_levels;
	bool glow_normalize_levels = false;
	float glow_intensity = 0.3;
	float glow_strength = 1.0;
	float glow_mix = 0.05;
	float glow_bloom = 0.0;
	GlowBlendMode glow_blend_mode = GLOW_BLEND_MODE_SCREEN;
	float glow_hdr_bleed_threshold = 1.0;
	float glow_hdr_bleed_scale = 2.0;
	float glow_hdr_luminance_cap = 12.0;
	float glow_map_strength = 0.8f;
	Ref<Texture> glow_map;
	void _update_glow();

	// Glare
	bool lens_flare_enabled = false;
	float lens_flare_intensity = 1.0;
	float lens_flare_threshold = 1.0;
	int lens_flare_ghost_count = 4;
	float lens_flare_halo_intensity = 1.0;
	float lens_flare_chromatic_aberration = 1.0;
	void _update_lens_flare();
	bool veiling_glare_enabled = false;
	float veiling_glare_strength = 1.0;
	void _update_veiling_glare();
	bool diffusion_filter_enabled = false;
	float diffusion_filter_strength = 0.25;
	bool diffusion_filter_black = false;
	void _update_diffusion_filter();

	// Light shafts
	bool light_shafts_enabled = false;
	float light_shafts_intensity = 1.0;
	float light_shafts_threshold = 1.0;
	float light_shafts_decay = 2.0;
	Color light_shafts_tint = Color(1, 1, 1);
	void _update_light_shafts();

	bool atmosphere_enabled = false;
	float atmosphere_intensity = 1.0;
	float atmosphere_sun_disc_intensity = 100.0;
	float atmosphere_planet_radius = 6360000.0;
	float atmosphere_height = 100000.0;
	float atmosphere_ground_altitude = 0.0;
	Color atmosphere_ground_albedo = Color(0.3, 0.3, 0.3);
	Color atmosphere_rayleigh_scattering = Color(0.1753, 0.4096, 1.0);
	float atmosphere_rayleigh_density = 1.0;
	float atmosphere_mie_density = 1.0;
	float atmosphere_mie_anisotropy = 0.8;
	float atmosphere_ozone_density = 1.0;
	float atmosphere_aerial_perspective = 1.0;
	float atmosphere_aerial_distance_scale = 1.0;
	bool atmosphere_affects_sky = true;
	Color atmosphere_aerial_color = Color(1, 1, 1);
	float atmosphere_aerial_color_mix = 0.0;
	Ref<AtmospherePreset> atmosphere_preset;
	float atmosphere_sun_angular_size = 0.0;
	float atmosphere_sun_limb_darkening = 1.0;
	float atmosphere_sun_corona = 0.0;
	float atmosphere_sun_corona_size = 4.0;
	float atmosphere_shafts = 0.0;
	float atmosphere_overcast = 0.0;
	float atmosphere_overcast_brightness = 1.0;
	bool atmosphere_moon_enabled = false;
	float atmosphere_moon_disc_intensity = 1.0;
	float atmosphere_stars_intensity = 0.0;
	float atmosphere_milky_way_intensity = 0.0;
	Vector3 atmosphere_stars_rotation = Vector3();
	Color atmosphere_mie_color = Color(1, 1, 1);
	Color atmosphere_ozone_absorption = Color(0.3455, 1.0, 0.0452);
	float atmosphere_rayleigh_scale_height = 8000.0;
	float atmosphere_mie_scale_height = 1200.0;
	void _update_atmosphere();

	bool volumetric_clouds_enabled = false;
	float volumetric_clouds_coverage = 0.5;
	float volumetric_clouds_density = 1.0;
	float volumetric_clouds_altitude = 2000.0;
	float volumetric_clouds_thickness = 2500.0;
	float volumetric_clouds_scale = 1.0;
	float volumetric_clouds_type = 0.6;
	float volumetric_clouds_brightness = 1.0;
	float volumetric_clouds_wind_direction = 0.0;
	float volumetric_clouds_wind_speed = 10.0;
	float volumetric_clouds_shadow_strength = 1.0;
	float volumetric_clouds_shadow_distance = 16000.0;
	float volumetric_clouds_max_distance = 80000.0;
	Color volumetric_clouds_albedo = Color(1, 1, 1);
	CloudsAmbientSource volumetric_clouds_ambient_source = CLOUDS_AMBIENT_SOURCE_ATMOSPHERE;
	Color volumetric_clouds_ambient_color = Color(1, 1, 1);
	float volumetric_clouds_ambient_energy = 0.5;
	float volumetric_clouds_aerial_perspective = 1.0;
	float volumetric_clouds_sun_energy = 1.0;
	void _update_volumetric_clouds();

	// Fog
	bool fog_enabled = false;
	FogMode fog_mode = FOG_MODE_EXPONENTIAL;
	Color fog_light_color = Color(0.518, 0.553, 0.608);
	float fog_light_energy = 1.0;
	float fog_sun_scatter = 0.0;
	float fog_density = 0.01;
	float fog_height = 0.0;
	float fog_height_density = 0.0; //can be negative to invert effect
	float fog_aerial_perspective = 0.0;
	float fog_sky_affect = 1.0;

	void _update_fog();

	// Depth Fog
	float fog_depth_curve = 1.0;
	float fog_depth_begin = 10.0;
	float fog_depth_end = 100.0;

	void _update_fog_depth();

	// Volumetric Fog
	bool volumetric_fog_enabled = false;
	float volumetric_fog_density = 0.05;
	Color volumetric_fog_albedo = Color(1.0, 1.0, 1.0);
	Color volumetric_fog_emission = Color(0.0, 0.0, 0.0);
	float volumetric_fog_emission_energy = 1.0;
	float volumetric_fog_anisotropy = 0.2;
	float volumetric_fog_length = 64.0;
	float volumetric_fog_detail_spread = 2.0;
	float volumetric_fog_gi_inject = 1.0;
	float volumetric_fog_ambient_inject = 0.0;
	float volumetric_fog_sky_affect = 1.0;
	bool volumetric_fog_temporal_reproject = true;
	float volumetric_fog_temporal_reproject_amount = 0.9;
	void _update_volumetric_fog();

	// Adjustment
	bool adjustment_enabled = false;
	float adjustment_brightness = 1.0;
	float adjustment_contrast = 1.0;
	float adjustment_saturation = 1.0;
	bool use_1d_color_correction = true;
	Ref<Texture> adjustment_color_correction;
	void _update_adjustment();

	// Color grading
	bool grading_enabled = false;
	Color grading_color_filter = Color(1, 1, 1);
	float grading_hue_shift = 0.0;
	float grading_vibrance = 0.0;
	Color grading_lift = Color(0, 0, 0);
	Color grading_gamma = Color(1, 1, 1);
	Color grading_gain = Color(1, 1, 1);
	Color grading_shadows = Color(1, 1, 1);
	Color grading_midtones = Color(1, 1, 1);
	Color grading_highlights = Color(1, 1, 1);
	float grading_shadows_start = 0.0;
	float grading_shadows_end = 0.3;
	float grading_highlights_start = 0.55;
	float grading_highlights_end = 1.0;
	Vector3 grading_channel_mixer_red = Vector3(1, 0, 0);
	Vector3 grading_channel_mixer_green = Vector3(0, 1, 0);
	Vector3 grading_channel_mixer_blue = Vector3(0, 0, 1);
	Color grading_split_toning_shadows = Color(0.5, 0.5, 0.5);
	Color grading_split_toning_highlights = Color(0.5, 0.5, 0.5);
	float grading_split_toning_balance = 0.0;
	Ref<Curve> grading_curve_master;
	Ref<Curve> grading_curve_red;
	Ref<Curve> grading_curve_green;
	Ref<Curve> grading_curve_blue;
	Ref<Curve> grading_curve_hue_vs_hue;
	Ref<Curve> grading_curve_hue_vs_sat;
	Ref<Curve> grading_curve_sat_vs_sat;
	Ref<Curve> grading_curve_lum_vs_sat;
	void _update_color_grading();
	void _update_color_grading_tones();
	void _update_color_grading_channel_mixer();
	void _update_color_grading_split_toning();
	void _update_color_grading_curves();
	void _set_color_grading_curve(Ref<Curve> &r_member, const Ref<Curve> &p_curve);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
#ifndef DISABLE_DEPRECATED
	// Kept for compatibility from 3.x to 4.0.
	bool _set(const StringName &p_name, const Variant &p_value);
#endif

public:
	virtual RID get_rid() const override;

	// Background
	void set_background(BGMode p_bg);
	BGMode get_background() const;
	void set_sky(const Ref<Sky> &p_sky);
	Ref<Sky> get_sky() const;
	void set_sky_custom_fov(float p_scale);
	float get_sky_custom_fov() const;
	void set_sky_rotation(const Vector3 &p_rotation);
	Vector3 get_sky_rotation() const;
	void set_bg_color(const Color &p_color);
	Color get_bg_color() const;
	void set_bg_energy_multiplier(float p_energy);
	float get_bg_energy_multiplier() const;
	void set_bg_intensity(float p_energy);
	float get_bg_intensity() const;
	void set_canvas_max_layer(int p_max_layer);
	int get_canvas_max_layer() const;
	void set_camera_feed_id(int p_id);
	int get_camera_feed_id() const;

	// Ambient light
	void set_ambient_light_color(const Color &p_color);
	Color get_ambient_light_color() const;
	void set_ambient_source(AmbientSource p_source);
	AmbientSource get_ambient_source() const;
	void set_ambient_light_energy(float p_energy);
	float get_ambient_light_energy() const;
	void set_ambient_light_sky_contribution(float p_ratio);
	float get_ambient_light_sky_contribution() const;
	void set_reflection_source(ReflectionSource p_source);
	ReflectionSource get_reflection_source() const;

	// Tonemap
	void set_tonemapper(ToneMapper p_tone_mapper);
	ToneMapper get_tonemapper() const;
	void set_tonemap_exposure(float p_exposure);
	float get_tonemap_exposure() const;
	void set_tonemap_white(float p_white);
	float get_tonemap_white() const;
	void set_tonemap_agx_white(float p_white);
	float get_tonemap_agx_white() const;
	void set_tonemap_agx_contrast(float p_agx_contrast);
	float get_tonemap_agx_contrast() const;

	// Custom tonemap
	void set_tonemap_custom_slope(float p_slope);
	float get_tonemap_custom_slope() const;
	void set_tonemap_custom_toe(float p_toe);
	float get_tonemap_custom_toe() const;
	void set_tonemap_custom_shoulder(float p_shoulder);
	float get_tonemap_custom_shoulder() const;
	void set_tonemap_custom_black_clip(float p_black_clip);
	float get_tonemap_custom_black_clip() const;
	void set_tonemap_custom_white_clip(float p_white_clip);
	float get_tonemap_custom_white_clip() const;
	void set_tonemap_custom_working_space(TonemapWorkingSpace p_working_space);
	TonemapWorkingSpace get_tonemap_custom_working_space() const;
	void set_tonemap_custom_pre_saturation(float p_pre_saturation);
	float get_tonemap_custom_pre_saturation() const;
	void set_tonemap_custom_post_saturation(float p_post_saturation);
	float get_tonemap_custom_post_saturation() const;
	void set_tonemap_custom_blue_correction(float p_blue_correction);
	float get_tonemap_custom_blue_correction() const;
	void set_tonemap_custom_reference_glow(bool p_enabled);
	bool is_tonemap_custom_reference_glow_enabled() const;
	void set_tonemap_custom_red_modifier(bool p_enabled);
	bool is_tonemap_custom_red_modifier_enabled() const;

	// Scene grading
	void set_scene_grading_enabled(bool p_enabled);
	bool is_scene_grading_enabled() const;
	void set_scene_grading_shadows_max(float p_shadows_max);
	float get_scene_grading_shadows_max() const;
	void set_scene_grading_highlights_min(float p_highlights_min);
	float get_scene_grading_highlights_min() const;
	void set_scene_grading_saturation(SceneGradingRange p_range, const Color &p_saturation);
	Color get_scene_grading_saturation(SceneGradingRange p_range) const;
	void set_scene_grading_contrast(SceneGradingRange p_range, const Color &p_contrast);
	Color get_scene_grading_contrast(SceneGradingRange p_range) const;
	void set_scene_grading_gamma(SceneGradingRange p_range, const Color &p_gamma);
	Color get_scene_grading_gamma(SceneGradingRange p_range) const;
	void set_scene_grading_gain(SceneGradingRange p_range, const Color &p_gain);
	Color get_scene_grading_gain(SceneGradingRange p_range) const;
	void set_scene_grading_offset(SceneGradingRange p_range, const Vector3 &p_offset);
	Vector3 get_scene_grading_offset(SceneGradingRange p_range) const;

	// SSR
	void set_ssr_enabled(bool p_enabled);
	bool is_ssr_enabled() const;
	void set_ssr_max_steps(int p_steps);
	int get_ssr_max_steps() const;
	void set_ssr_fade_in(float p_fade_in);
	float get_ssr_fade_in() const;
	void set_ssr_fade_out(float p_fade_out);
	float get_ssr_fade_out() const;
	void set_ssr_depth_tolerance(float p_depth_tolerance);
	float get_ssr_depth_tolerance() const;

	// SSAO
	void set_ssao_enabled(bool p_enabled);
	bool is_ssao_enabled() const;
	void set_ssao_radius(float p_radius);
	float get_ssao_radius() const;
	void set_ssao_intensity(float p_intensity);
	float get_ssao_intensity() const;
	void set_ssao_power(float p_power);
	float get_ssao_power() const;
	void set_ssao_detail(float p_detail);
	float get_ssao_detail() const;
	void set_ssao_horizon(float p_horizon);
	float get_ssao_horizon() const;
	void set_ssao_sharpness(float p_sharpness);
	float get_ssao_sharpness() const;
	void set_ssao_direct_light_affect(float p_direct_light_affect);
	float get_ssao_direct_light_affect() const;
	void set_ssao_ao_channel_affect(float p_ao_channel_affect);
	float get_ssao_ao_channel_affect() const;

	// SSIL
	void set_ssil_enabled(bool p_enabled);
	bool is_ssil_enabled() const;
	void set_ssil_radius(float p_radius);
	float get_ssil_radius() const;
	void set_ssil_intensity(float p_intensity);
	float get_ssil_intensity() const;
	void set_ssil_sharpness(float p_sharpness);
	float get_ssil_sharpness() const;
	void set_ssil_normal_rejection(float p_normal_rejection);
	float get_ssil_normal_rejection() const;

	// Micro shadows
	void set_micro_shadows_enabled(bool p_enabled);
	bool is_micro_shadows_enabled() const;
	void set_micro_shadows_opacity(float p_opacity);
	float get_micro_shadows_opacity() const;

	// SDFGI
	void set_sdfgi_enabled(bool p_enabled);
	bool is_sdfgi_enabled() const;
	void set_sdfgi_cascades(int p_cascades);
	int get_sdfgi_cascades() const;
	void set_sdfgi_min_cell_size(float p_size);
	float get_sdfgi_min_cell_size() const;
	void set_sdfgi_max_distance(float p_distance);
	float get_sdfgi_max_distance() const;
	void set_sdfgi_cascade0_distance(float p_distance);
	float get_sdfgi_cascade0_distance() const;
	void set_sdfgi_y_scale(SDFGIYScale p_y_scale);
	SDFGIYScale get_sdfgi_y_scale() const;
	void set_sdfgi_use_occlusion(bool p_enabled);
	bool is_sdfgi_using_occlusion() const;
	void set_sdfgi_bounce_feedback(float p_amount);
	float get_sdfgi_bounce_feedback() const;
	void set_sdfgi_read_sky_light(bool p_enabled);
	bool is_sdfgi_reading_sky_light() const;
	void set_sdfgi_energy(float p_energy);
	float get_sdfgi_energy() const;
	void set_sdfgi_normal_bias(float p_bias);
	float get_sdfgi_normal_bias() const;
	void set_sdfgi_probe_bias(float p_bias);
	float get_sdfgi_probe_bias() const;

	// Glow
	void set_glow_enabled(bool p_enabled);
	bool is_glow_enabled() const;
	void set_glow_level(int p_level, float p_intensity);
	float get_glow_level(int p_level) const;
	void set_glow_normalized(bool p_normalized);
	bool is_glow_normalized() const;
	void set_glow_intensity(float p_intensity);
	float get_glow_intensity() const;
	void set_glow_strength(float p_strength);
	float get_glow_strength() const;
	void set_glow_mix(float p_mix);
	float get_glow_mix() const;
	void set_glow_bloom(float p_threshold);
	float get_glow_bloom() const;
	void set_glow_blend_mode(GlowBlendMode p_mode);
	GlowBlendMode get_glow_blend_mode() const;
	void set_glow_hdr_bleed_threshold(float p_threshold);
	float get_glow_hdr_bleed_threshold() const;
	void set_glow_hdr_bleed_scale(float p_scale);
	float get_glow_hdr_bleed_scale() const;
	void set_glow_hdr_luminance_cap(float p_amount);
	float get_glow_hdr_luminance_cap() const;
	void set_glow_map_strength(float p_strength);
	float get_glow_map_strength() const;
	void set_glow_map(Ref<Texture> p_glow_map);
	Ref<Texture> get_glow_map() const;

	// Glare: lens flare, veiling glare and diffusion filter (applied with the camera's glare in the tonemap pass).
	void set_lens_flare_enabled(bool p_value);
	bool is_lens_flare_enabled() const;
	void set_lens_flare_intensity(float p_value);
	float get_lens_flare_intensity() const;
	void set_lens_flare_threshold(float p_value);
	float get_lens_flare_threshold() const;
	void set_lens_flare_ghost_count(int p_value);
	int get_lens_flare_ghost_count() const;
	void set_lens_flare_halo_intensity(float p_value);
	float get_lens_flare_halo_intensity() const;
	void set_lens_flare_chromatic_aberration(float p_value);
	float get_lens_flare_chromatic_aberration() const;
	void set_veiling_glare_enabled(bool p_value);
	bool is_veiling_glare_enabled() const;
	void set_veiling_glare_strength(float p_value);
	float get_veiling_glare_strength() const;
	void set_diffusion_filter_enabled(bool p_value);
	bool is_diffusion_filter_enabled() const;
	void set_diffusion_filter_strength(float p_value);
	float get_diffusion_filter_strength() const;
	void set_diffusion_filter_black(bool p_value);
	bool is_diffusion_filter_black() const;

	// Light shafts
	void set_light_shafts_enabled(bool p_enabled);
	bool is_light_shafts_enabled() const;
	void set_light_shafts_intensity(float p_intensity);
	float get_light_shafts_intensity() const;
	void set_light_shafts_threshold(float p_threshold);
	float get_light_shafts_threshold() const;
	void set_light_shafts_decay(float p_decay);
	float get_light_shafts_decay() const;
	void set_light_shafts_tint(const Color &p_tint);
	Color get_light_shafts_tint() const;

	void set_atmosphere_enabled(bool p_enabled);
	bool is_atmosphere_enabled() const;
	void set_atmosphere_intensity(float p_intensity);
	float get_atmosphere_intensity() const;
	void set_atmosphere_sun_disc_intensity(float p_sun_disc_intensity);
	float get_atmosphere_sun_disc_intensity() const;
	void set_atmosphere_planet_radius(float p_planet_radius);
	float get_atmosphere_planet_radius() const;
	void set_atmosphere_height(float p_height);
	float get_atmosphere_height() const;
	void set_atmosphere_ground_altitude(float p_ground_altitude);
	float get_atmosphere_ground_altitude() const;
	void set_atmosphere_ground_albedo(const Color &p_ground_albedo);
	Color get_atmosphere_ground_albedo() const;
	void set_atmosphere_rayleigh_scattering(const Color &p_rayleigh_scattering);
	Color get_atmosphere_rayleigh_scattering() const;
	void set_atmosphere_rayleigh_density(float p_rayleigh_density);
	float get_atmosphere_rayleigh_density() const;
	void set_atmosphere_mie_density(float p_mie_density);
	float get_atmosphere_mie_density() const;
	void set_atmosphere_mie_anisotropy(float p_mie_anisotropy);
	float get_atmosphere_mie_anisotropy() const;
	void set_atmosphere_ozone_density(float p_ozone_density);
	float get_atmosphere_ozone_density() const;
	void set_atmosphere_aerial_perspective(float p_aerial_perspective);
	float get_atmosphere_aerial_perspective() const;
	void set_atmosphere_aerial_distance_scale(float p_aerial_distance_scale);
	float get_atmosphere_aerial_distance_scale() const;

	void set_volumetric_clouds_enabled(bool p_enabled);
	bool is_volumetric_clouds_enabled() const;
	void set_volumetric_clouds_coverage(float p_coverage);
	float get_volumetric_clouds_coverage() const;
	void set_volumetric_clouds_density(float p_density);
	float get_volumetric_clouds_density() const;
	void set_volumetric_clouds_altitude(float p_altitude);
	float get_volumetric_clouds_altitude() const;
	void set_volumetric_clouds_thickness(float p_thickness);
	float get_volumetric_clouds_thickness() const;
	void set_volumetric_clouds_scale(float p_scale);
	float get_volumetric_clouds_scale() const;
	void set_volumetric_clouds_type(float p_type);
	float get_volumetric_clouds_type() const;
	void set_volumetric_clouds_brightness(float p_brightness);
	float get_volumetric_clouds_brightness() const;
	void set_volumetric_clouds_wind_direction(float p_wind_direction);
	float get_volumetric_clouds_wind_direction() const;
	void set_volumetric_clouds_wind_speed(float p_wind_speed);
	float get_volumetric_clouds_wind_speed() const;
	void set_volumetric_clouds_shadow_strength(float p_shadow_strength);
	float get_volumetric_clouds_shadow_strength() const;
	void set_volumetric_clouds_shadow_distance(float p_shadow_distance);
	float get_volumetric_clouds_shadow_distance() const;
	void set_volumetric_clouds_max_distance(float p_max_distance);
	float get_volumetric_clouds_max_distance() const;
	void set_volumetric_clouds_albedo(const Color &p_albedo);
	Color get_volumetric_clouds_albedo() const;
	void set_volumetric_clouds_ambient_source(CloudsAmbientSource p_source);
	CloudsAmbientSource get_volumetric_clouds_ambient_source() const;
	void set_volumetric_clouds_ambient_color(const Color &p_color);
	Color get_volumetric_clouds_ambient_color() const;
	void set_volumetric_clouds_ambient_energy(float p_energy);
	float get_volumetric_clouds_ambient_energy() const;
	void set_volumetric_clouds_aerial_perspective(float p_aerial_perspective);
	float get_volumetric_clouds_aerial_perspective() const;
	void set_volumetric_clouds_sun_energy(float p_sun_energy);
	float get_volumetric_clouds_sun_energy() const;
	void set_atmosphere_affects_sky(bool p_affects_sky);
	bool is_atmosphere_affecting_sky() const;
	void set_atmosphere_aerial_color(const Color &p_aerial_color);
	Color get_atmosphere_aerial_color() const;
	void set_atmosphere_aerial_color_mix(float p_aerial_color_mix);
	float get_atmosphere_aerial_color_mix() const;
	void set_atmosphere_preset(const Ref<AtmospherePreset> &p_preset);
	Ref<AtmospherePreset> get_atmosphere_preset() const;
	void set_atmosphere_sun_angular_size(float p_value);
	float get_atmosphere_sun_angular_size() const;
	void set_atmosphere_sun_limb_darkening(float p_value);
	float get_atmosphere_sun_limb_darkening() const;
	void set_atmosphere_sun_corona(float p_value);
	float get_atmosphere_sun_corona() const;
	void set_atmosphere_sun_corona_size(float p_value);
	float get_atmosphere_sun_corona_size() const;
	void set_atmosphere_shafts(float p_value);
	float get_atmosphere_shafts() const;
	void set_atmosphere_overcast(float p_value);
	float get_atmosphere_overcast() const;
	void set_atmosphere_overcast_brightness(float p_value);
	float get_atmosphere_overcast_brightness() const;
	void set_atmosphere_moon_enabled(bool p_value);
	bool is_atmosphere_moon_enabled() const;
	void set_atmosphere_moon_disc_intensity(float p_value);
	float get_atmosphere_moon_disc_intensity() const;
	void set_atmosphere_stars_intensity(float p_value);
	float get_atmosphere_stars_intensity() const;
	void set_atmosphere_milky_way_intensity(float p_value);
	float get_atmosphere_milky_way_intensity() const;
	void set_atmosphere_stars_rotation(const Vector3 &p_value);
	Vector3 get_atmosphere_stars_rotation() const;
	void set_atmosphere_mie_color(const Color &p_value);
	Color get_atmosphere_mie_color() const;
	void set_atmosphere_ozone_absorption(const Color &p_value);
	Color get_atmosphere_ozone_absorption() const;
	void set_atmosphere_rayleigh_scale_height(float p_value);
	float get_atmosphere_rayleigh_scale_height() const;
	void set_atmosphere_mie_scale_height(float p_value);
	float get_atmosphere_mie_scale_height() const;

	// Fog

	void set_fog_enabled(bool p_enabled);
	bool is_fog_enabled() const;
	void set_fog_mode(FogMode p_mode);
	FogMode get_fog_mode() const;
	void set_fog_light_color(const Color &p_light_color);
	Color get_fog_light_color() const;
	void set_fog_light_energy(float p_amount);
	float get_fog_light_energy() const;
	void set_fog_sun_scatter(float p_amount);
	float get_fog_sun_scatter() const;

	void set_fog_density(float p_amount);
	float get_fog_density() const;
	void set_fog_height(float p_amount);
	float get_fog_height() const;
	void set_fog_height_density(float p_amount);
	float get_fog_height_density() const;
	void set_fog_aerial_perspective(float p_aerial_perspective);
	float get_fog_aerial_perspective() const;
	void set_fog_sky_affect(float p_sky_affect);
	float get_fog_sky_affect() const;

	// Depth Fog
	void set_fog_depth_curve(float p_curve);
	float get_fog_depth_curve() const;
	void set_fog_depth_begin(float p_begin);
	float get_fog_depth_begin() const;
	void set_fog_depth_end(float p_end);
	float get_fog_depth_end() const;

	// Volumetric Fog
	void set_volumetric_fog_enabled(bool p_enable);
	bool is_volumetric_fog_enabled() const;
	void set_volumetric_fog_density(float p_density);
	float get_volumetric_fog_density() const;
	void set_volumetric_fog_albedo(Color p_color);
	Color get_volumetric_fog_albedo() const;
	void set_volumetric_fog_emission(Color p_color);
	Color get_volumetric_fog_emission() const;
	void set_volumetric_fog_emission_energy(float p_begin);
	float get_volumetric_fog_emission_energy() const;
	void set_volumetric_fog_anisotropy(float p_anisotropy);
	float get_volumetric_fog_anisotropy() const;
	void set_volumetric_fog_length(float p_length);
	float get_volumetric_fog_length() const;
	void set_volumetric_fog_detail_spread(float p_detail_spread);
	float get_volumetric_fog_detail_spread() const;
	void set_volumetric_fog_gi_inject(float p_gi_inject);
	float get_volumetric_fog_gi_inject() const;
	void set_volumetric_fog_ambient_inject(float p_ambient_inject);
	float get_volumetric_fog_ambient_inject() const;
	void set_volumetric_fog_sky_affect(float p_sky_affect);
	float get_volumetric_fog_sky_affect() const;
	void set_volumetric_fog_temporal_reprojection_enabled(bool p_enable);
	bool is_volumetric_fog_temporal_reprojection_enabled() const;
	void set_volumetric_fog_temporal_reprojection_amount(float p_amount);
	float get_volumetric_fog_temporal_reprojection_amount() const;

	// Adjustment
	void set_adjustment_enabled(bool p_enabled);
	bool is_adjustment_enabled() const;
	void set_adjustment_brightness(float p_brightness);
	float get_adjustment_brightness() const;
	void set_adjustment_contrast(float p_contrast);
	float get_adjustment_contrast() const;
	void set_adjustment_saturation(float p_saturation);
	float get_adjustment_saturation() const;
	void set_adjustment_color_correction(Ref<Texture> p_color_correction);
	Ref<Texture> get_adjustment_color_correction() const;

	// Color grading
	void set_grading_enabled(bool p_enabled);
	bool is_grading_enabled() const;
	void set_grading_color_filter(const Color &p_color_filter);
	Color get_grading_color_filter() const;
	void set_grading_hue_shift(float p_hue_shift);
	float get_grading_hue_shift() const;
	void set_grading_vibrance(float p_vibrance);
	float get_grading_vibrance() const;
	void set_grading_lift(const Color &p_lift);
	Color get_grading_lift() const;
	void set_grading_gamma(const Color &p_gamma);
	Color get_grading_gamma() const;
	void set_grading_gain(const Color &p_gain);
	Color get_grading_gain() const;
	void set_grading_shadows(const Color &p_shadows);
	Color get_grading_shadows() const;
	void set_grading_midtones(const Color &p_midtones);
	Color get_grading_midtones() const;
	void set_grading_highlights(const Color &p_highlights);
	Color get_grading_highlights() const;
	void set_grading_shadows_start(float p_shadows_start);
	float get_grading_shadows_start() const;
	void set_grading_shadows_end(float p_shadows_end);
	float get_grading_shadows_end() const;
	void set_grading_highlights_start(float p_highlights_start);
	float get_grading_highlights_start() const;
	void set_grading_highlights_end(float p_highlights_end);
	float get_grading_highlights_end() const;
	void set_grading_channel_mixer_red(const Vector3 &p_channel_mixer_red);
	Vector3 get_grading_channel_mixer_red() const;
	void set_grading_channel_mixer_green(const Vector3 &p_channel_mixer_green);
	Vector3 get_grading_channel_mixer_green() const;
	void set_grading_channel_mixer_blue(const Vector3 &p_channel_mixer_blue);
	Vector3 get_grading_channel_mixer_blue() const;
	void set_grading_split_toning_shadows(const Color &p_split_toning_shadows);
	Color get_grading_split_toning_shadows() const;
	void set_grading_split_toning_highlights(const Color &p_split_toning_highlights);
	Color get_grading_split_toning_highlights() const;
	void set_grading_split_toning_balance(float p_split_toning_balance);
	float get_grading_split_toning_balance() const;
	void set_grading_curve_master(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_master() const;
	void set_grading_curve_red(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_red() const;
	void set_grading_curve_green(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_green() const;
	void set_grading_curve_blue(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_blue() const;
	void set_grading_curve_hue_vs_hue(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_hue_vs_hue() const;
	void set_grading_curve_hue_vs_sat(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_hue_vs_sat() const;
	void set_grading_curve_sat_vs_sat(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_sat_vs_sat() const;
	void set_grading_curve_lum_vs_sat(const Ref<Curve> &p_curve);
	Ref<Curve> get_grading_curve_lum_vs_sat() const;

	Environment();
	~Environment();
};

VARIANT_ENUM_CAST(Environment::BGMode)
VARIANT_ENUM_CAST(Environment::AmbientSource)
VARIANT_ENUM_CAST(Environment::ReflectionSource)
VARIANT_ENUM_CAST(Environment::ToneMapper)
VARIANT_ENUM_CAST(Environment::TonemapWorkingSpace)
VARIANT_ENUM_CAST(Environment::SceneGradingRange)
VARIANT_ENUM_CAST(Environment::SDFGIYScale)
VARIANT_ENUM_CAST(Environment::GlowBlendMode)
VARIANT_ENUM_CAST(Environment::FogMode)
VARIANT_ENUM_CAST(Environment::CloudsAmbientSource)
