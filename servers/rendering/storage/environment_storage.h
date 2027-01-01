/**************************************************************************/
/*  environment_storage.h                                                 */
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

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/templates/rid_owner.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/storage/camera_attributes_storage.h"
#include "servers/rendering/storage/color_grading.h"

class RendererEnvironmentStorage {
public:
	// Screen-space light shafts (Environment.light_shafts_*): what the renderers need of them, with the sample count
	// already resolved from the project's quality. See environment_storage.cpp for the model.
	struct LightShafts {
		bool enabled = false;
		float intensity = 1.0;
		float threshold = 1.0; // Scene-linear luminance a sky pixel must exceed to scatter, as glow's HDR threshold.
		float decay = 2.0; // Extinction per frame height along the shaft: weight exp(-decay * distance).
		Color tint = Color(1, 1, 1);
		uint32_t sample_count = 32;
	};

	// Physically based atmosphere (Environment.atmosphere_*): the sky, the sun's colour and aerial perspective from one
	// model (Hillaire 2020). Distances are in meters here; the renderer converts to kilometers. See atmosphere.h.
	struct Atmosphere {
		bool enabled = false;
		float planet_radius = 6360000.0; // m
		float atmosphere_height = 100000.0; // m
		float ground_altitude = 0.0; // m above sea level at world y = 0
		Color ground_albedo = Color(0.3, 0.3, 0.3);
		float intensity = 1.0;
		float sun_disc_intensity = 100.0;
		Color rayleigh_scattering = Color(0.1753, 0.4096, 1.0); // Relative to rayleigh_density.
		float rayleigh_density = 1.0;
		float mie_density = 1.0;
		float mie_anisotropy = 0.8;
		float ozone_density = 1.0;
		float aerial_perspective = 1.0;
		float aerial_distance_scale = 1.0;
		bool affects_sky = true; // false: a custom sky shader draws the sky untouched; only geometry haze and sun tint remain.
		Color aerial_color = Color(1, 1, 1); // Linear, scaled to luminance 1. Inscatter is mixed towards it by aerial_color_mix.
		float aerial_color_mix = 0.0;
		// Phase 2 (webgpu_notes/TASKS.md section 2.77): the sun's disc, shafts, a moon, stars and the medium's colours.
		float sun_angular_size = 0.0; // Degrees across; 0 takes the DirectionalLight3D's own, or the real sun's 0.533.
		float sun_limb_darkening = 1.0;
		float sun_corona = 0.0;
		float sun_corona_size = 4.0; // In sun radii.
		float shafts = 0.0; // 0 is off; the strength of the shadowed light shafts in the aerial perspective volume.
		bool moon_enabled = false; // The second brightest directional light scatters and shows as a moon.
		float moon_disc_intensity = 1.0;
		float stars_intensity = 0.0;
		float milky_way_intensity = 0.0;
		Basis stars_rotation;
		Color mie_color = Color(1, 1, 1);
		Color ozone_absorption = Color(0.3455, 1.0, 0.0452); // Earth's ozone, relative to its green.
		float rayleigh_scale_height = 8000.0; // m
		float mie_scale_height = 1200.0; // m
		// A uniform grey cloud deck over the sky (Environment.atmosphere_overcast), lit by the day and not by the sun's energy.
		float overcast = 0.0;
		float overcast_brightness = 1.0;
		uint32_t quality = 1; // The storage's, from the project quality.
	};

	// Volumetric clouds (Environment.volumetric_clouds_*): one raymarched shell above the atmosphere's planet. Distances
	// are in meters. See renderer_rd/environment/clouds.h.
	struct VolumetricClouds {
		bool enabled = false;
		float coverage = 0.5;
		float density = 1.0;
		float altitude = 2000.0; // m, base of the layer above world y = 0.
		float thickness = 2500.0; // m
		float scale = 1.0;
		float cloud_type = 0.6; // 0 flat stratus, 1 towering cumulus.
		float brightness = 1.0;
		float wind_direction = 0.0; // Degrees, the heading the wind blows toward, clockwise from -Z seen from above.
		float wind_speed = 10.0; // m/s
		float shadow_strength = 1.0;
		float shadow_distance = 16000.0; // m
		float max_distance = 80000.0; // m
		Color albedo = Color(1, 1, 1); // Multiplies the clouds' light.
		RSE::EnvironmentVolumetricCloudsAmbientSource ambient_source = RSE::ENV_VOLUMETRIC_CLOUDS_AMBIENT_ATMOSPHERE;
		Color ambient_color = Color(1, 1, 1); // The flat ambient light, when the source is the color.
		float ambient_energy = 0.5;
		float aerial_perspective = 1.0; // How much of the atmosphere's haze the clouds take.
		float sun_energy = 1.0; // Multiplies the sun's light on the clouds.
		uint32_t quality = RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_MEDIUM; // The storage's, from the project quality.
	};

	union TonemapParameters {
		// Shader vec4:
		float tonemapper_params[4];

		// Reinhard:
		struct {
			float white_squared;
		};

		// Filmic and ACES:
		struct {
			float white_tonemapped;
		};

		// AgX:
		struct {
			float awp_contrast;
			float awp_toe_a;
			float awp_slope;
			float awp_w;
		};
	};

	/* Custom tonemap */

	// The EnvironmentEffects uniform buffer (environment_effects_inc.glsl): Environment parameters the tonemap pass reads
	// that do not fit its push constant. std140, 256 bytes; each group of parameters owns a header word, whose bits say
	// which of its features run, and a region. The renderers bind an all-zero buffer when nothing in it is used.
	// - header[0], tonemap_custom[3], tonemap_custom_grade, tonemap_custom_sweeteners: the Custom tonemapper's curve and its
	//   ACEScg grade (ENVIRONMENT_EFFECTS_TONEMAP_*).
	// - header[1..3], reserved[10]: free, for later Environment post parameters (an HDR grading mode, for example).
	enum {
		ENVIRONMENT_EFFECTS_TONEMAP_CUSTOM = 1 << 0,
	};
	struct EnvironmentEffectsUBO {
		uint32_t header[4] = {};
		float tonemap_custom[3][4] = {};
		float tonemap_custom_grade[4] = {}; // Saturation before and after the curve, blue correction, unused.
		float tonemap_custom_sweeteners[4] = {}; // ACEScg working space, reference glow, red modifier (0 or 1).
		float reserved[10][4] = {};
		// The scene grade (scene_grading_inc.glsl): for shadows, midtones and highlights in turn, saturation, contrast,
		// power (1 / gamma), gain and offset; [0][3] is the shadows max, [1][3] the highlights min.
		float scene_grading[15][4] = {};
	};
	static_assert(sizeof(EnvironmentEffectsUBO) == 496, "EnvironmentEffectsUBO must match environment_effects_inc.glsl.");

private:
	static RendererEnvironmentStorage *singleton;

	uint32_t light_shafts_sample_count = 32; // From ProjectSettings rendering/environment/light_shafts/quality.
	uint32_t atmosphere_quality = 1; // From ProjectSettings rendering/environment/atmosphere/quality.
	RID atmosphere_fallback_sky;
	uint32_t volumetric_clouds_quality = RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_MEDIUM; // From ProjectSettings rendering/environment/volumetric_clouds/quality.

	// Environment
	struct Environment {
		// Note, we capture and store all environment parameters received from Godot here.
		// Not all renderers support all effects and should just ignore the bits they don't support.

		// Background
		RSE::EnvironmentBG background = RSE::ENV_BG_CLEAR_COLOR;
		RID sky;
		float sky_custom_fov = 0.0;
		Basis sky_orientation;
		Color bg_color;
		float bg_energy_multiplier = 1.0;
		float bg_intensity = 1.0; // Measured in nits or candela/m^2. Default to 1.0 so this doesn't impact rendering when Physical Light Units disabled.
		int canvas_max_layer = 0;
		RSE::EnvironmentAmbientSource ambient_source = RSE::ENV_AMBIENT_SOURCE_BG;
		Color ambient_light;
		float ambient_light_energy = 1.0;
		float ambient_sky_contribution = 1.0;
		RSE::EnvironmentReflectionSource reflection_source = RSE::ENV_REFLECTION_SOURCE_BG;
		int camera_feed_id = 0;

		// Tonemap
		RSE::EnvironmentToneMapper tone_mapper;
		float exposure = 1.0;
		float white = 1.0;
		float tonemap_agx_contrast = 1.25; // Default to approximately Blender's AgX contrast
		float max_value = 1.0;
		// Custom tonemapper: Unreal Engine's Film tonemapper parameters, at its defaults (see environment_storage.cpp).
		float tonemap_custom_slope = 0.88;
		float tonemap_custom_toe = 0.55;
		float tonemap_custom_shoulder = 0.26;
		float tonemap_custom_black_clip = 0.0;
		float tonemap_custom_white_clip = 0.04;
		// The Custom curve's working space and, in ACEScg, its grade (see tonemap_custom_inc.glsl).
		RSE::EnvironmentTonemapWorkingSpace tonemap_custom_working_space = RSE::ENV_TONEMAP_WORKING_SPACE_REC709;
		float tonemap_custom_pre_saturation = 0.96;
		float tonemap_custom_post_saturation = 0.93;
		float tonemap_custom_blue_correction = 1.0;
		bool tonemap_custom_reference_glow = true;
		bool tonemap_custom_red_modifier = true;

		// Fog
		bool fog_enabled = false;
		RSE::EnvironmentFogMode fog_mode = RSE::EnvironmentFogMode::ENV_FOG_MODE_EXPONENTIAL;
		Color fog_light_color = Color(0.518, 0.553, 0.608);
		float fog_light_energy = 1.0;
		float fog_sun_scatter = 0.0;
		float fog_density = 0.01;
		float fog_sky_affect = 1.0;
		float fog_height = 0.0;
		float fog_height_density = 0.0; //can be negative to invert effect
		float fog_aerial_perspective = 0.0;

		// Depth Fog
		float fog_depth_curve = 1.0;
		float fog_depth_begin = 10.0;
		float fog_depth_end = 100.0;

		// Volumetric Fog
		bool volumetric_fog_enabled = false;
		float volumetric_fog_density = 0.01;
		Color volumetric_fog_scattering = Color(1, 1, 1);
		Color volumetric_fog_emission = Color(0, 0, 0);
		float volumetric_fog_emission_energy = 0.0;
		float volumetric_fog_anisotropy = 0.2;
		float volumetric_fog_length = 64.0;
		float volumetric_fog_detail_spread = 2.0;
		float volumetric_fog_gi_inject = 1.0;
		float volumetric_fog_ambient_inject = 0.0;
		float volumetric_fog_sky_affect = 1.0;
		bool volumetric_fog_temporal_reprojection = true;
		float volumetric_fog_temporal_reprojection_amount = 0.9;

		// Glow
		bool glow_enabled = false;
		Vector<float> glow_levels;
		float glow_intensity = 0.3;
		float glow_strength = 1.0;
		float glow_bloom = 0.0;
		float glow_mix = 0.01;
		RSE::EnvironmentGlowBlendMode glow_blend_mode = RSE::ENV_GLOW_BLEND_MODE_SCREEN;
		float glow_hdr_bleed_threshold = 1.0;
		float glow_hdr_luminance_cap = 12.0;
		float glow_hdr_bleed_scale = 2.0;
		float glow_map_strength = 0.0f; // 1.0f in GLES3 ??
		RID glow_map;

		// Glare (lens flare, veiling glare, diffusion filter): applied by the tonemap pass from the glare chain.
		CameraGlareEnvironment glare;

		// Light shafts (sample_count is the storage's, from the project quality).
		LightShafts light_shafts;

		// Physically based atmosphere (quality is the storage's, from the project quality).
		Atmosphere atmosphere;

		VolumetricClouds volumetric_clouds;

		// SSR
		bool ssr_enabled = false;
		int ssr_max_steps = 64;
		float ssr_fade_in = 0.15;
		float ssr_fade_out = 2.0;
		float ssr_depth_tolerance = 0.5;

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

		// SSIL
		bool ssil_enabled = false;
		float ssil_radius = 5.0;
		float ssil_intensity = 1.0;
		float ssil_sharpness = 0.98;
		float ssil_normal_rejection = 1.0;

		// Micro shadows (scene shaders' directional light term).
		bool micro_shadows_enabled = false;
		float micro_shadows_opacity = 1.0;

		// SDFGI
		bool sdfgi_enabled = false;
		int sdfgi_cascades = 4;
		float sdfgi_min_cell_size = 0.2;
		bool sdfgi_use_occlusion = false;
		float sdfgi_bounce_feedback = 0.5;
		bool sdfgi_read_sky_light = true;
		float sdfgi_energy = 1.0;
		float sdfgi_normal_bias = 1.1;
		float sdfgi_probe_bias = 1.1;
		RSE::EnvironmentSDFGIYScale sdfgi_y_scale = RSE::ENV_SDFGI_Y_SCALE_75_PERCENT;

		// Adjustments
		bool adjustments_enabled = false;
		float adjustments_brightness = 1.0f;
		float adjustments_contrast = 1.0f;
		float adjustments_saturation = 1.0f;
		bool use_1d_color_correction = false;
		RID color_correction;

		/* Scene grading */
		struct SceneGradingRange {
			Color saturation = Color(1, 1, 1);
			Color contrast = Color(1, 1, 1);
			Color gamma = Color(1, 1, 1);
			Color gain = Color(1, 1, 1);
			Vector3 offset;
		};
		bool scene_grading_enabled = false;
		float scene_grading_shadows_max = 0.09;
		float scene_grading_highlights_min = 0.5;
		SceneGradingRange scene_grading[RSE::ENV_SCENE_GRADING_RANGE_MAX];

		/* Color grading */
		RendererColorGrading::Params color_grading;
		// Bumped by every color grading setter, so a renderer rebakes its LUT only when something changed.
		uint64_t color_grading_version = 1;
	};

	mutable RID_Owner<Environment, true> environment_owner;

public:
	static RendererEnvironmentStorage *get_singleton() { return singleton; }

	RendererEnvironmentStorage();
	virtual ~RendererEnvironmentStorage();

	// Environment
	RID environment_allocate();
	void environment_initialize(RID p_rid);
	void environment_free(RID p_rid);

	bool is_environment(RID p_environment) const {
		return environment_owner.owns(p_environment);
	}

	// Background
	void environment_set_background(RID p_env, RSE::EnvironmentBG p_bg);
	void environment_set_sky(RID p_env, RID p_sky);
	void environment_set_sky_custom_fov(RID p_env, float p_scale);
	void environment_set_sky_orientation(RID p_env, const Basis &p_orientation);
	void environment_set_bg_color(RID p_env, const Color &p_color);
	void environment_set_bg_energy(RID p_env, float p_multiplier, float p_exposure_value);
	void environment_set_canvas_max_layer(RID p_env, int p_max_layer);
	void environment_set_ambient_light(RID p_env, const Color &p_color, RSE::EnvironmentAmbientSource p_ambient = RSE::ENV_AMBIENT_SOURCE_BG, float p_energy = 1.0, float p_sky_contribution = 0.0, RSE::EnvironmentReflectionSource p_reflection_source = RSE::ENV_REFLECTION_SOURCE_BG);
	void environment_set_camera_feed_id(RID p_env, int p_camera_feed_id);
	int environment_get_camera_feed_id(RID p_env) const;

	RSE::EnvironmentBG environment_get_background(RID p_env) const;
	RID environment_get_sky(RID p_env) const;
	// The sky an Environment with the atmosphere on and BG_SKY but no Sky resource draws: made by a renderer that has the atmosphere.
	void environment_set_atmosphere_fallback_sky(RID p_sky) { atmosphere_fallback_sky = p_sky; }
	float environment_get_sky_custom_fov(RID p_env) const;
	Basis environment_get_sky_orientation(RID p_env) const;
	Color environment_get_bg_color(RID p_env) const;
	float environment_get_bg_energy_multiplier(RID p_env) const;
	float environment_get_bg_intensity(RID p_env) const;
	int environment_get_canvas_max_layer(RID p_env) const;
	RSE::EnvironmentAmbientSource environment_get_ambient_source(RID p_env) const;
	Color environment_get_ambient_light(RID p_env) const;
	float environment_get_ambient_light_energy(RID p_env) const;
	float environment_get_ambient_sky_contribution(RID p_env) const;
	RSE::EnvironmentReflectionSource environment_get_reflection_source(RID p_env) const;

	// Tonemap
	void environment_set_tonemap(RID p_env, RSE::EnvironmentToneMapper p_tone_mapper, float p_exposure, float p_white);
	RSE::EnvironmentToneMapper environment_get_tone_mapper(RID p_env) const;
	float environment_get_exposure(RID p_env) const;
	float environment_get_white(RID p_env, bool p_limit_agx_white, float p_output_max_value) const;
	void environment_set_tonemap_agx_contrast(RID p_env, float p_agx_contrast);
	float environment_get_tonemap_agx_contrast(RID p_env) const;
	TonemapParameters environment_get_tonemap_parameters(RID p_env, bool p_limit_agx_white, float p_output_max_value) const;

	/* Custom tonemap */

	// The curve's constants, as the shaders' tonemap_custom_curve() reads them (tonemap_custom_inc.glsl).
	struct TonemapCustomCurve {
		float params[3][4] = {};
		float white = 1.0; // The scene value the curve shows as white (for glow's Screen blend).
	};
	static TonemapCustomCurve tonemap_custom_compute_curve(float p_slope, float p_toe, float p_shoulder, float p_black_clip, float p_white_clip);
	void environment_set_tonemap_custom(RID p_env, float p_slope, float p_toe, float p_shoulder, float p_black_clip, float p_white_clip);
	void environment_set_tonemap_custom_grade(RID p_env, RSE::EnvironmentTonemapWorkingSpace p_working_space, float p_pre_saturation, float p_post_saturation, float p_blue_correction, bool p_reference_glow, bool p_red_modifier);
	RSE::EnvironmentTonemapWorkingSpace environment_get_tonemap_custom_working_space(RID p_env) const;
	float environment_get_tonemap_custom_slope(RID p_env) const;
	float environment_get_tonemap_custom_toe(RID p_env) const;
	float environment_get_tonemap_custom_shoulder(RID p_env) const;
	float environment_get_tonemap_custom_black_clip(RID p_env) const;
	float environment_get_tonemap_custom_white_clip(RID p_env) const;
	// Fills the EnvironmentEffects uniform buffer for this environment; false when nothing in it is used, so that the
	// renderer can bind its all-zero buffer instead.
	bool environment_fill_effects_buffer(RID p_env, EnvironmentEffectsUBO &r_ubo) const;

	// Fog
	void environment_set_fog(RID p_env, bool p_enable, const Color &p_light_color, float p_light_energy, float p_sun_scatter, float p_density, float p_height, float p_height_density, float p_aerial_perspective, float p_sky_affect, RSE::EnvironmentFogMode p_mode);
	bool environment_get_fog_enabled(RID p_env) const;
	RSE::EnvironmentFogMode environment_get_fog_mode(RID p_env) const;
	Color environment_get_fog_light_color(RID p_env) const;
	float environment_get_fog_light_energy(RID p_env) const;
	float environment_get_fog_sun_scatter(RID p_env) const;
	float environment_get_fog_density(RID p_env) const;
	float environment_get_fog_sky_affect(RID p_env) const;
	float environment_get_fog_height(RID p_env) const;
	float environment_get_fog_height_density(RID p_env) const;
	float environment_get_fog_aerial_perspective(RID p_env) const;

	// Depth Fog
	void environment_set_fog_depth(RID p_env, float p_curve, float p_begin, float p_end);
	float environment_get_fog_depth_curve(RID p_env) const;
	float environment_get_fog_depth_begin(RID p_env) const;
	float environment_get_fog_depth_end(RID p_env) const;

	// Volumetric Fog
	void environment_set_volumetric_fog(RID p_env, bool p_enable, float p_density, const Color &p_albedo, const Color &p_emission, float p_emission_energy, float p_anisotropy, float p_length, float p_detail_spread, float p_gi_inject, bool p_temporal_reprojection, float p_temporal_reprojection_amount, float p_ambient_inject, float p_sky_affect);
	bool environment_get_volumetric_fog_enabled(RID p_env) const;
	float environment_get_volumetric_fog_density(RID p_env) const;
	Color environment_get_volumetric_fog_scattering(RID p_env) const;
	Color environment_get_volumetric_fog_emission(RID p_env) const;
	float environment_get_volumetric_fog_emission_energy(RID p_env) const;
	float environment_get_volumetric_fog_anisotropy(RID p_env) const;
	float environment_get_volumetric_fog_length(RID p_env) const;
	float environment_get_volumetric_fog_detail_spread(RID p_env) const;
	float environment_get_volumetric_fog_gi_inject(RID p_env) const;
	float environment_get_volumetric_fog_sky_affect(RID p_env) const;
	bool environment_get_volumetric_fog_temporal_reprojection(RID p_env) const;
	float environment_get_volumetric_fog_temporal_reprojection_amount(RID p_env) const;
	float environment_get_volumetric_fog_ambient_inject(RID p_env) const;

	// GLOW
	void environment_set_glow(RID p_env, bool p_enable, Vector<float> p_levels, float p_intensity, float p_strength, float p_mix, float p_bloom_threshold, RSE::EnvironmentGlowBlendMode p_blend_mode, float p_hdr_bleed_threshold, float p_hdr_bleed_scale, float p_hdr_luminance_cap, float p_glow_map_strength, RID p_glow_map);
	bool environment_get_glow_enabled(RID p_env) const;
	Vector<float> environment_get_glow_levels(RID p_env) const;
	float environment_get_glow_intensity(RID p_env) const;
	float environment_get_glow_strength(RID p_env) const;
	float environment_get_glow_bloom(RID p_env) const;
	float environment_get_glow_mix(RID p_env) const;
	RSE::EnvironmentGlowBlendMode environment_get_glow_blend_mode(RID p_env) const;
	float environment_get_glow_hdr_bleed_threshold(RID p_env) const;
	float environment_get_glow_hdr_luminance_cap(RID p_env) const;
	float environment_get_glow_hdr_bleed_scale(RID p_env) const;
	float environment_get_glow_map_strength(RID p_env) const;
	RID environment_get_glow_map(RID p_env) const;

	// Glare
	void environment_set_lens_flare(RID p_env, bool p_enable, float p_intensity, float p_threshold, int p_ghost_count, float p_halo_intensity, float p_chromatic_aberration);
	void environment_set_veiling_glare(RID p_env, bool p_enable, float p_strength);
	void environment_set_diffusion_filter(RID p_env, bool p_enable, float p_strength, bool p_black);
	CameraGlareEnvironment environment_get_camera_glare(RID p_env) const;

	// Light shafts
	void environment_set_light_shafts(RID p_env, bool p_enable, float p_intensity, float p_threshold, float p_decay, const Color &p_tint);
	void environment_set_light_shafts_quality(RSE::EnvironmentLightShaftsQuality p_quality);
	LightShafts environment_get_light_shafts(RID p_env) const;

	// Atmosphere
	void environment_set_atmosphere(RID p_env, bool p_enable, float p_planet_radius, float p_atmosphere_height, float p_ground_altitude, const Color &p_ground_albedo, float p_intensity, float p_sun_disc_intensity);
	void environment_set_atmosphere_scattering(RID p_env, const Color &p_rayleigh_scattering, float p_rayleigh_density, float p_mie_density, float p_mie_anisotropy, float p_ozone_density, float p_aerial_perspective, float p_aerial_distance_scale);
	void environment_set_atmosphere_look(RID p_env, bool p_affects_sky, const Color &p_aerial_color, float p_aerial_color_mix);
	void environment_set_atmosphere_sun(RID p_env, float p_angular_size, float p_limb_darkening, float p_corona, float p_corona_size, float p_shafts);
	void environment_set_atmosphere_overcast(RID p_env, float p_overcast, float p_brightness);
	void environment_set_atmosphere_night(RID p_env, bool p_moon_enabled, float p_moon_disc_intensity, float p_stars_intensity, float p_milky_way_intensity, const Basis &p_stars_rotation);
	void environment_set_atmosphere_medium(RID p_env, const Color &p_mie_color, const Color &p_ozone_absorption, float p_rayleigh_scale_height, float p_mie_scale_height);

	// Volumetric clouds
	void environment_set_volumetric_clouds(RID p_env, bool p_enable, float p_coverage, float p_density, float p_altitude, float p_thickness, float p_scale, float p_cloud_type);
	void environment_set_volumetric_clouds_look(RID p_env, float p_brightness, float p_wind_direction, float p_wind_speed, float p_shadow_strength, float p_shadow_distance, float p_max_distance);
	void environment_set_volumetric_clouds_light(RID p_env, const Color &p_albedo, RSE::EnvironmentVolumetricCloudsAmbientSource p_ambient_source, const Color &p_ambient_color, float p_ambient_energy, float p_aerial_perspective, float p_sun_energy);
	void environment_set_volumetric_clouds_quality(RSE::EnvironmentVolumetricCloudsQuality p_quality);
	RSE::EnvironmentVolumetricCloudsQuality environment_get_volumetric_clouds_quality() const;
	VolumetricClouds environment_get_volumetric_clouds(RID p_env) const;
	void environment_set_atmosphere_quality(RSE::EnvironmentAtmosphereQuality p_quality);
	RSE::EnvironmentAtmosphereQuality environment_get_atmosphere_quality() const;
	Atmosphere environment_get_atmosphere(RID p_env) const;

	// Where the sun is on screen for one view, as the shaders' sun parameter (xy: the sun in uv, z = 1; or, for an
	// orthogonal camera, z = 0 and xy the direction toward it in frame-height units; w: the aspect), and how much of
	// the shafts to show. p_sun_direction points from the scene toward the sun. p_flip_y: uv y runs down the image.
	struct LightShaftsSun {
		float position[4] = {};
		float fade = 0.0; // 0 behind the camera, falling to 0 as the sun leaves the frame.
	};
	static LightShaftsSun light_shafts_compute_sun(const Vector3 &p_sun_direction, const Transform3D &p_camera_transform, const Projection &p_projection, bool p_orthogonal, float p_aspect, bool p_flip_y = true);

	// SSR
	void environment_set_ssr(RID p_env, bool p_enable, int p_max_steps, float p_fade_int, float p_fade_out, float p_depth_tolerance);
	bool environment_get_ssr_enabled(RID p_env) const;
	int environment_get_ssr_max_steps(RID p_env) const;
	float environment_get_ssr_fade_in(RID p_env) const;
	float environment_get_ssr_fade_out(RID p_env) const;
	float environment_get_ssr_depth_tolerance(RID p_env) const;

	// SSAO
	void environment_set_ssao(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_power, float p_detail, float p_horizon, float p_sharpness, float p_light_affect, float p_ao_channel_affect);
	bool environment_get_ssao_enabled(RID p_env) const;
	float environment_get_ssao_radius(RID p_env) const;
	float environment_get_ssao_intensity(RID p_env) const;
	float environment_get_ssao_power(RID p_env) const;
	float environment_get_ssao_detail(RID p_env) const;
	float environment_get_ssao_horizon(RID p_env) const;
	float environment_get_ssao_sharpness(RID p_env) const;
	float environment_get_ssao_direct_light_affect(RID p_env) const;
	float environment_get_ssao_ao_channel_affect(RID p_env) const;

	// SSIL
	void environment_set_ssil(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_sharpness, float p_normal_rejection);
	bool environment_get_ssil_enabled(RID p_env) const;
	float environment_get_ssil_radius(RID p_env) const;
	float environment_get_ssil_intensity(RID p_env) const;
	float environment_get_ssil_sharpness(RID p_env) const;
	float environment_get_ssil_normal_rejection(RID p_env) const;

	// Micro shadows
	void environment_set_micro_shadows(RID p_env, bool p_enable, float p_opacity);
	bool environment_get_micro_shadows_enabled(RID p_env) const;
	float environment_get_micro_shadows_opacity(RID p_env) const;

	// SDFGI
	void environment_set_sdfgi(RID p_env, bool p_enable, int p_cascades, float p_min_cell_size, RSE::EnvironmentSDFGIYScale p_y_scale, bool p_use_occlusion, float p_bounce_feedback, bool p_read_sky, float p_energy, float p_normal_bias, float p_probe_bias);
	bool environment_get_sdfgi_enabled(RID p_env) const;
	int environment_get_sdfgi_cascades(RID p_env) const;
	float environment_get_sdfgi_min_cell_size(RID p_env) const;
	bool environment_get_sdfgi_use_occlusion(RID p_env) const;
	float environment_get_sdfgi_bounce_feedback(RID p_env) const;
	bool environment_get_sdfgi_read_sky_light(RID p_env) const;
	float environment_get_sdfgi_energy(RID p_env) const;
	float environment_get_sdfgi_normal_bias(RID p_env) const;
	float environment_get_sdfgi_probe_bias(RID p_env) const;
	RSE::EnvironmentSDFGIYScale environment_get_sdfgi_y_scale(RID p_env) const;

	// Adjustment
	void environment_set_adjustment(RID p_env, bool p_enable, float p_brightness, float p_contrast, float p_saturation, bool p_use_1d_color_correction, RID p_color_correction);
	bool environment_get_adjustments_enabled(RID p_env) const;
	float environment_get_adjustments_brightness(RID p_env) const;
	float environment_get_adjustments_contrast(RID p_env) const;
	float environment_get_adjustments_saturation(RID p_env) const;
	bool environment_get_use_1d_color_correction(RID p_env) const;
	RID environment_get_color_correction(RID p_env) const;

	/* Scene grading */
	void environment_set_scene_grading(RID p_env, bool p_enable, float p_shadows_max, float p_highlights_min);
	void environment_set_scene_grading_range(RID p_env, RSE::EnvironmentSceneGradingRange p_range, const Color &p_saturation, const Color &p_contrast, const Color &p_gamma, const Color &p_gain, const Vector3 &p_offset);
	// True when scene grading is on and some setting is not neutral: the renderers leave it out of the frame otherwise.
	bool environment_is_scene_grading_active(RID p_env) const;

	/* Color grading */
	void environment_set_color_grading(RID p_env, bool p_enable, const Color &p_color_filter, float p_hue_shift, float p_vibrance, const Color &p_lift, const Color &p_gamma, const Color &p_gain);
	void environment_set_color_grading_shadows_midtones_highlights(RID p_env, const Color &p_shadows, const Color &p_midtones, const Color &p_highlights, float p_shadows_start, float p_shadows_end, float p_highlights_start, float p_highlights_end);
	void environment_set_color_grading_channel_mixer(RID p_env, const Vector3 &p_red, const Vector3 &p_green, const Vector3 &p_blue);
	void environment_set_color_grading_split_toning(RID p_env, const Color &p_shadows, const Color &p_highlights, float p_balance);
	void environment_set_color_grading_curves(RID p_env, const Vector<float> &p_master, const Vector<float> &p_red, const Vector<float> &p_green, const Vector<float> &p_blue, const Vector<float> &p_hue_vs_hue, const Vector<float> &p_hue_vs_sat, const Vector<float> &p_sat_vs_sat, const Vector<float> &p_lum_vs_sat);
	bool environment_get_color_grading_enabled(RID p_env) const;
	uint64_t environment_get_color_grading_version(RID p_env) const;
	// The grading LUT (RendererColorGrading::bake()); a renderer calls it only when the version changed.
	Vector<uint8_t> environment_bake_color_grading(RID p_env) const;
};
