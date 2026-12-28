/**************************************************************************/
/*  renderer_scene_render.h                                               */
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
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/paged_array.h"
#include "core/variant/typed_array.h"
#include "servers/rendering/renderer_geometry_instance.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/compositor_storage.h"
#include "servers/rendering/storage/environment_storage.h"
#include "servers/rendering/storage/render_scene_buffers.h"

class RendererSceneRender {
private:
	RendererEnvironmentStorage environment_storage;
	RendererCompositorStorage compositor_storage;

public:
	enum {
		MAX_DIRECTIONAL_LIGHTS = 8,
		MAX_DIRECTIONAL_LIGHT_CASCADES = 4,
		MAX_RENDER_VIEWS = 2
	};

	/* Geometry Instance */

	virtual RenderGeometryInstance *geometry_instance_create(RID p_base) = 0;
	virtual void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) = 0;
	virtual uint32_t geometry_instance_get_pair_mask() = 0;

	/* Lights matched up to Geometry Instances */
	virtual uint32_t get_max_lights_total() = 0;
	virtual uint32_t get_max_lights_per_mesh() = 0;

	/* PIPELINES */

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) = 0;
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) = 0;
	virtual bool is_pipeline_precompile_supported() const { return false; }
	virtual void precompile_pipelines(BitField<RSE::PipelineFeature> p_features) {}
	virtual uint32_t get_pipeline_compilations_pending() const { return 0; }

	/* SDFGI UPDATE */

	virtual void sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) = 0;
	virtual int sdfgi_get_pending_region_count(const Ref<RenderSceneBuffers> &p_render_buffers) const = 0;
	virtual AABB sdfgi_get_pending_region_bounds(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const = 0;
	virtual uint32_t sdfgi_get_pending_region_cascade(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const = 0;

	/* SKY API */

	virtual RID sky_allocate() = 0;
	virtual void sky_initialize(RID p_rid) = 0;

	virtual void sky_set_radiance_size(RID p_sky, int p_radiance_size) = 0;
	virtual void sky_set_mode(RID p_sky, RSE::SkyMode p_samples) = 0;
	virtual void sky_set_material(RID p_sky, RID p_material) = 0;
	virtual Ref<Image> sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size) = 0;

	/* COMPOSITOR EFFECT API */

	RID compositor_effect_allocate();
	void compositor_effect_initialize(RID p_rid);
	void compositor_effect_free(RID p_rid);

	bool is_compositor_effect(RID p_compositor) const;
	void compositor_effect_set_enabled(RID p_compositor, bool p_enabled);
	void compositor_effect_set_callback(RID p_compositor, RSE::CompositorEffectCallbackType p_callback_type, const Callable &p_callback);
	void compositor_effect_set_flag(RID p_compositor, RSE::CompositorEffectFlags p_flag, bool p_set);

	/* COMPOSITOR API */

	RID compositor_allocate();
	void compositor_initialize(RID p_rid);
	void compositor_free(RID p_rid);

	bool is_compositor(RID p_compositor) const;

	void compositor_set_compositor_effects(RID p_compositor, const TypedArray<RID> &p_effects);

	/* ENVIRONMENT API */

	RID environment_allocate();
	void environment_initialize(RID p_rid);
	void environment_free(RID p_rid);

	bool is_environment(RID p_env) const;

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

	RSE::EnvironmentBG environment_get_background(RID p_env) const;
	RID environment_get_sky(RID p_env) const;
	void environment_set_atmosphere_fallback_sky(RID p_sky);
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
	int environment_get_camera_feed_id(RID p_env) const;

	// Tonemap
	void environment_set_tonemap(RID p_env, RSE::EnvironmentToneMapper p_tone_mapper, float p_exposure, float p_white);
	RSE::EnvironmentToneMapper environment_get_tone_mapper(RID p_env) const;
	float environment_get_exposure(RID p_env) const;
	float environment_get_white(RID p_env, bool p_limit_agx_white, float p_output_max_value) const;
	void environment_set_tonemap_agx_contrast(RID p_env, float p_agx_contrast);
	float environment_get_tonemap_agx_contrast(RID p_env) const;
	RendererEnvironmentStorage::TonemapParameters environment_get_tonemap_parameters(RID p_env, bool p_limit_agx_white, float p_output_max_value) const;
	void environment_set_tonemap_custom(RID p_env, float p_slope, float p_toe, float p_shoulder, float p_black_clip, float p_white_clip);
	void environment_set_tonemap_custom_grade(RID p_env, RSE::EnvironmentTonemapWorkingSpace p_working_space, float p_pre_saturation, float p_post_saturation, float p_blue_correction, bool p_reference_glow, bool p_red_modifier);
	void environment_set_scene_grading(RID p_env, bool p_enable, float p_shadows_max, float p_highlights_min);
	void environment_set_scene_grading_range(RID p_env, RSE::EnvironmentSceneGradingRange p_range, const Color &p_saturation, const Color &p_contrast, const Color &p_gamma, const Color &p_gain, const Vector3 &p_offset);
	bool environment_is_scene_grading_active(RID p_env) const;
	bool environment_fill_effects_buffer(RID p_env, RendererEnvironmentStorage::EnvironmentEffectsUBO &r_ubo) const;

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

	virtual void environment_set_volumetric_fog_volume_size(int p_size, int p_depth) = 0;
	virtual void environment_set_volumetric_fog_filter_active(bool p_enable) = 0;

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
	RendererEnvironmentStorage::LightShafts environment_get_light_shafts(RID p_env) const;

	void environment_set_atmosphere(RID p_env, bool p_enable, float p_planet_radius, float p_atmosphere_height, float p_ground_altitude, const Color &p_ground_albedo, float p_intensity, float p_sun_disc_intensity);
	void environment_set_atmosphere_scattering(RID p_env, const Color &p_rayleigh_scattering, float p_rayleigh_density, float p_mie_density, float p_mie_anisotropy, float p_ozone_density, float p_aerial_perspective, float p_aerial_distance_scale);
	void environment_set_atmosphere_look(RID p_env, bool p_affects_sky, const Color &p_aerial_color, float p_aerial_color_mix);
	void environment_set_atmosphere_sun(RID p_env, float p_angular_size, float p_limb_darkening, float p_corona, float p_corona_size, float p_shafts);
	void environment_set_atmosphere_overcast(RID p_env, float p_overcast, float p_brightness);
	void environment_set_atmosphere_night(RID p_env, bool p_moon_enabled, float p_moon_disc_intensity, float p_stars_intensity, float p_milky_way_intensity, const Basis &p_stars_rotation);
	void environment_set_atmosphere_medium(RID p_env, const Color &p_mie_color, const Color &p_ozone_absorption, float p_rayleigh_scale_height, float p_mie_scale_height);

	void environment_set_volumetric_clouds(RID p_env, bool p_enable, float p_coverage, float p_density, float p_altitude, float p_thickness, float p_scale, float p_cloud_type);
	void environment_set_volumetric_clouds_look(RID p_env, float p_brightness, float p_wind_direction, float p_wind_speed, float p_shadow_strength, float p_shadow_distance, float p_max_distance);
	void environment_set_volumetric_clouds_light(RID p_env, const Color &p_albedo, RSE::EnvironmentVolumetricCloudsAmbientSource p_ambient_source, const Color &p_ambient_color, float p_ambient_energy, float p_aerial_perspective, float p_sun_energy);
	void environment_set_volumetric_clouds_quality(RSE::EnvironmentVolumetricCloudsQuality p_quality);
	RSE::EnvironmentVolumetricCloudsQuality environment_get_volumetric_clouds_quality() const;
	RendererEnvironmentStorage::VolumetricClouds environment_get_volumetric_clouds(RID p_env) const;
	virtual bool volumetric_clouds_is_supported() const { return false; }
	void environment_set_atmosphere_quality(RSE::EnvironmentAtmosphereQuality p_quality);
	RSE::EnvironmentAtmosphereQuality environment_get_atmosphere_quality() const;
	RendererEnvironmentStorage::Atmosphere environment_get_atmosphere(RID p_env) const;
	virtual bool atmosphere_is_supported() const { return false; }
	virtual bool particle_lights_is_supported() const { return false; }

	virtual void environment_glow_set_use_bicubic_upscale(bool p_enable) = 0;

	// SSR
	void environment_set_ssr(RID p_env, bool p_enable, int p_max_steps, float p_fade_int, float p_fade_out, float p_depth_tolerance);
	bool environment_get_ssr_enabled(RID p_env) const;
	int environment_get_ssr_max_steps(RID p_env) const;
	float environment_get_ssr_fade_in(RID p_env) const;
	float environment_get_ssr_fade_out(RID p_env) const;
	float environment_get_ssr_depth_tolerance(RID p_env) const;

	virtual void environment_set_ssr_half_size(bool p_half_size) = 0;
	virtual void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) = 0;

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

	virtual void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) = 0;
	// GTAO: only Forward+ has it; Mobile has no SSAO and Compatibility keeps its own, so they ignore the method.
	virtual void environment_set_ssao_method(RSE::EnvironmentSSAOMethod p_method) {}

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

	virtual void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) = 0;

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

	virtual void environment_set_sdfgi_ray_count(RSE::EnvironmentSDFGIRayCount p_ray_count) = 0;
	virtual void environment_set_sdfgi_frames_to_converge(RSE::EnvironmentSDFGIFramesToConverge p_frames) = 0;
	virtual void environment_set_sdfgi_frames_to_update_light(RSE::EnvironmentSDFGIFramesToUpdateLight p_update) = 0;

	// Adjustment
	void environment_set_adjustment(RID p_env, bool p_enable, float p_brightness, float p_contrast, float p_saturation, bool p_use_1d_color_correction, RID p_color_correction);
	bool environment_get_adjustments_enabled(RID p_env) const;
	float environment_get_adjustments_brightness(RID p_env) const;
	float environment_get_adjustments_contrast(RID p_env) const;
	float environment_get_adjustments_saturation(RID p_env) const;
	bool environment_get_use_1d_color_correction(RID p_env) const;
	RID environment_get_color_correction(RID p_env) const;

	/* Color grading */
	void environment_set_color_grading(RID p_env, bool p_enable, const Color &p_color_filter, float p_hue_shift, float p_vibrance, const Color &p_lift, const Color &p_gamma, const Color &p_gain);
	void environment_set_color_grading_shadows_midtones_highlights(RID p_env, const Color &p_shadows, const Color &p_midtones, const Color &p_highlights, float p_shadows_start, float p_shadows_end, float p_highlights_start, float p_highlights_end);
	void environment_set_color_grading_channel_mixer(RID p_env, const Vector3 &p_red, const Vector3 &p_green, const Vector3 &p_blue);
	void environment_set_color_grading_split_toning(RID p_env, const Color &p_shadows, const Color &p_highlights, float p_balance);
	void environment_set_color_grading_curves(RID p_env, const Vector<float> &p_master, const Vector<float> &p_red, const Vector<float> &p_green, const Vector<float> &p_blue, const Vector<float> &p_hue_vs_hue, const Vector<float> &p_hue_vs_sat, const Vector<float> &p_sat_vs_sat, const Vector<float> &p_lum_vs_sat);
	bool environment_get_color_grading_enabled(RID p_env) const;
	uint64_t environment_get_color_grading_version(RID p_env) const;
	Vector<uint8_t> environment_bake_color_grading(RID p_env) const;

	virtual Ref<Image> environment_bake_panorama(RID p_env, bool p_bake_irradiance, const Size2i &p_size) = 0;

	virtual void positional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) = 0;
	virtual void directional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) = 0;

	virtual RID fog_volume_instance_create(RID p_fog_volume) = 0;
	virtual void fog_volume_instance_set_transform(RID p_fog_volume_instance, const Transform3D &p_transform) = 0;
	virtual void fog_volume_instance_set_active(RID p_fog_volume_instance, bool p_active) = 0;
	virtual RID fog_volume_instance_get_volume(RID p_fog_volume_instance) const = 0;
	virtual Vector3 fog_volume_instance_get_position(RID p_fog_volume_instance) const = 0;

	virtual RID voxel_gi_instance_create(RID p_voxel_gi) = 0;
	virtual void voxel_gi_instance_set_transform_to_data(RID p_probe, const Transform3D &p_xform) = 0;
	virtual bool voxel_gi_needs_update(RID p_probe) const = 0;
	virtual void voxel_gi_update(RID p_probe, bool p_update_light_instances, const Vector<RID> &p_light_instances, const PagedArray<RenderGeometryInstance *> &p_dynamic_objects) = 0;

	virtual void voxel_gi_set_quality(RSE::VoxelGIQuality) = 0;

	struct RenderShadowData {
		RID light;
		int pass = 0;
		PagedArray<RenderGeometryInstance *> instances;

		// A shadow clipmap pass (clipmap_level >= 0, TASKS.md 2.89): one rectangle of one level, seen from the light.
		// `pass` is unused and `light` is the light the clipmap shadows.
		int clipmap_level = -1;
		int clipmap_layer = 0; // Layer of the depth array it draws into (the dynamic layer of a level is another one).
		Rect2i clipmap_rect; // In texels of the level's map.
		Projection clipmap_projection;
		Transform3D clipmap_transform;
		float clipmap_zfar = 0.0;
	};

	struct RenderSDFGIData {
		int region = 0;
		PagedArray<RenderGeometryInstance *> instances;
	};

	struct RenderSDFGIUpdateData {
		bool update_static = false;
		uint32_t static_cascade_count;
		uint32_t *static_cascade_indices = nullptr;
		PagedArray<RID> *static_positional_lights;

		const Vector<RID> *directional_lights;
		const RID *positional_light_instances;
		uint32_t positional_light_count;
	};

	// Camera3D's monitoring overlays, as RendererSceneCull's camera holds them; drawn by the camera finish pass.
	struct CameraMonitoring {
		bool zebras = false;
		float zebras_level = 95.0; // IRE %.
		bool zebras_second = false;
		float zebras_second_level = 70.0; // IRE %, the center of a +-5 IRE window.
		Color zebras_color = Color(0.0, 0.0, 0.0); // Display-encoded stripe colors.
		Color zebras_second_color = Color(1.0, 1.0, 1.0);
		bool focus_peaking = false;
		Color focus_peaking_color = Color(1.0, 0.0, 0.0);
		float focus_peaking_sensitivity = 0.5;
		bool false_color = false;
		bool histogram = false; // Drawn: counted every frame and drawn over the image.
		RSE::CameraMonitoringHistogramMode histogram_mode = RSE::CAMERA_MONITORING_HISTOGRAM_LUMA;
		RSE::CameraMonitoringHistogramPosition histogram_position = RSE::CAMERA_MONITORING_HISTOGRAM_BOTTOM_RIGHT;
		float histogram_size = 0.25; // Width as a fraction of the frame width.
		float histogram_opacity = 0.75;
		// Read back for scripts (Camera3D.get_monitoring_histogram()): counted on the frames a readback is due,
		// drawn or not. `camera` keys the result, so each camera has its own counts.
		bool histogram_readback = false;
		float histogram_readback_interval = 0.0; // Seconds; 0 = every frame.
		RID camera;
		// Camera3D.get_monitoring_clean_texture(): a texture the renderer copies the image into before the overlays are
		// drawn, every frame, while it is set. Invalid (the default) costs nothing.
		RID clean_texture;

		bool is_overlay_active() const { return zebras || zebras_second || focus_peaking || false_color || histogram; }
		bool is_active() const { return is_overlay_active() || histogram_readback || clean_texture.is_valid(); }
	};

	/* Camera monitoring histogram readback
	 *
	 * The renderer publishes each camera's latest histogram here from the render thread (in the readback's callback);
	 * the getters run on any thread, so Camera3D reads it without going through the RenderingServer command queue.
	 */
	struct CameraHistogramReadback {
		PackedInt32Array channels[RSE::CAMERA_MONITORING_HISTOGRAM_CHANNEL_BLUE + 1]; // Indexed by the channel enum.
		uint64_t serial = 0;
	};

private:
	mutable Mutex camera_histogram_mutex;
	HashMap<RID, CameraHistogramReadback> camera_histograms;
	uint64_t camera_histogram_serial = 0;

public:
	void camera_monitoring_histogram_publish(RID p_camera, const CameraHistogramReadback &p_readback);
	PackedInt32Array camera_monitoring_histogram_get(RID p_camera, RSE::CameraMonitoringHistogramChannel p_channel) const;
	uint64_t camera_monitoring_histogram_get_serial(RID p_camera) const;
	// The camera was freed, or stopped reading back: drop its result (and, in RD, its GPU buffer).
	virtual void camera_monitoring_free(RID p_camera);
	// The camera stopped asking for its clean frame: free the renderer's copy (the server texture is freed by its owner).
	virtual void camera_monitoring_clean_texture_free(RID p_camera) {}

	struct CameraData {
		// flags
		uint32_t view_count;
		bool is_orthogonal;
		uint32_t visible_layers;
		bool vaspect;

		// Main/center projection
		Transform3D main_transform;
		Projection main_projection;

		Transform3D view_offset[RendererSceneRender::MAX_RENDER_VIEWS];
		Projection view_projection[RendererSceneRender::MAX_RENDER_VIEWS];
		Vector2 taa_jitter;
		float taa_frame_count = 0.0f;
		CameraMonitoring monitoring; // Only RendererSceneCull::render_camera() sets it: probes and the like have none.

		void set_camera(const Transform3D p_transform, const Projection p_projection, bool p_is_orthogonal, bool p_vaspect, const Vector2 &p_taa_jitter = Vector2(), float p_taa_frame_count = 0.0f, uint32_t p_visible_layers = 0xFFFFFFFF);
		void set_multiview_camera(const Transform3D &p_transform, const LocalVector<Transform3D> &p_offsets, const LocalVector<Projection> &p_projection, bool p_is_orthogonal, bool p_vaspect, uint32_t p_visible_layers = 0xFFFFFFFF);
	};

	virtual void render_scene(const Ref<RenderSceneBuffers> &p_render_buffers, const CameraData *p_camera_data, const CameraData *p_prev_camera_data, const PagedArray<RenderGeometryInstance *> &p_instances, const PagedArray<RID> &p_lights, const PagedArray<RID> &p_reflection_probes, const PagedArray<RID> &p_voxel_gi_instances, const PagedArray<RID> &p_decals, const PagedArray<RID> &p_lightmaps, const PagedArray<RID> &p_fog_volumes, RID p_environment, RID p_camera_attributes, RID p_compositor, RID p_shadow_atlas, RID p_occluder_debug_tex, RID p_reflection_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, const RenderShadowData *p_render_shadows, int p_render_shadow_count, const RenderSDFGIData *p_render_sdfgi_regions, int p_render_sdfgi_region_count, float p_window_output_max_value, const RenderSDFGIUpdateData *p_sdfgi_update_data = nullptr, RenderingServerTypes::RenderInfo *r_render_info = nullptr) = 0;

	// How far (radians) a renderer that keeps far shadow splits over several frames lets the camera turn meanwhile. 0: every
	// split is drawn every frame. With a light instance, the answer for one of its splits, to cull its casters for.
	virtual real_t shadow_split_reuse_margin(RID p_light_instance = RID(), int p_split = 0) const { return 0.0; }

	virtual void render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) = 0;
	virtual void render_particle_collider_heightfield(RID p_collider, const Transform3D &p_transform, const PagedArray<RenderGeometryInstance *> &p_instances) = 0;

	/* HARDWARE RAY TRACING (Vulkan ray queries, Forward+ only; every other renderer ignores it) */

	struct RaytracingInstance {
		RenderGeometryInstance *geometry_instance = nullptr;
		bool casts_shadows = true;
		bool shadows_only = false; // Invisible to everything but shadow rays.
	};

	virtual bool raytracing_is_supported() const { return false; }
	// Asked by the scene cull before it gathers the scenario's geometry: does p_viewport use any ray tracing feature this frame?
	virtual bool raytracing_wants_scene(RID p_viewport) { return false; }
	// Hands over the scenario's meshes, and its visible omni and spot light instances wherever they are (off screen hits are
	// lit by them), for the render_scene() call that follows. Consumed by that one call.
	virtual void raytracing_set_scene(RID p_scenario, RID p_viewport, const RaytracingInstance *p_instances, uint32_t p_count, const RID *p_lights, uint32_t p_light_count) {}

	/* SHADOW CLIPMAPS (Forward+ on Vulkan only, see ShadowClipmap) */

	virtual bool shadow_clipmap_is_supported() const { return false; }
	// Makes sure the render buffers hold the depth array for this size; returns a number that changes whenever it was
	// made again (the cache in it is then gone), or 0 when unsupported.
	virtual uint64_t shadow_clipmap_prepare(const Ref<RenderSceneBuffers> &p_render_buffers, uint32_t p_resolution, uint32_t p_levels) { return 0; }
	// Hands over the frame's data for the render_scene() call that follows (the passes come in its render shadows).
	// Consumed by that one call.
	// Bit per near level: whether pixels of a recent frame were within its reach (all bits when that is not known).
	virtual uint32_t shadow_clipmap_get_near_wanted(const Ref<RenderSceneBuffers> &p_render_buffers) { return 0xFFFFFFFF; }
	virtual void shadow_clipmap_set_frame(const Ref<RenderSceneBuffers> &p_render_buffers, const void *p_gpu_data, RID p_light, float p_max_distance) {}

	virtual void set_scene_pass(uint64_t p_pass) = 0;
	virtual void set_time(double p_time, double p_step) = 0;
	virtual void set_debug_draw_mode(RSE::ViewportDebugDraw p_debug_draw) = 0;
	virtual void set_virtual_geometry_settings(bool p_enabled, float p_error_threshold, float p_shadow_error_threshold) {}
	virtual void set_gpu_driven_settings(bool p_enabled, int p_quality) {}

	virtual Ref<RenderSceneBuffers> render_buffers_create() = 0;
	virtual void gi_set_use_half_resolution(bool p_enable) = 0;

	virtual void screen_space_roughness_limiter_set_active(bool p_enable, float p_amount, float p_limit) = 0;
	virtual bool screen_space_roughness_limiter_is_active() const = 0;

	virtual void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) = 0;
	virtual void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) = 0;

	virtual TypedArray<Image> bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size) = 0;
	// For a renderer whose bake_render_uv2() can wait for the GPU. A RenderingDevice renderer overrides this.
	virtual void bake_render_uv2_async(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size, const Callable &p_callback) {
		p_callback.call_deferred(bake_render_uv2(p_base, p_material_overrides, p_image_size));
	}

	virtual PackedByteArray bake_render_area_light_atlas(const TypedArray<RID> &p_area_light_textures, const TypedArray<Rect2> &p_area_light_atlas_texture_rects, const Size2i &p_size, int p_mipmaps) = 0;

	virtual bool free(RID p_rid) = 0;

	virtual void sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) = 0;

	virtual void decals_set_filter(RSE::DecalFilter p_filter) = 0;
	virtual void light_projectors_set_filter(RSE::LightProjectorFilter p_filter) = 0;
	virtual void lightmaps_set_bicubic_filter(bool p_enable) = 0;
	virtual void material_set_use_debanding(bool p_enable) = 0;

	virtual void update() = 0;
	virtual ~RendererSceneRender() {}
};
