/**************************************************************************/
/*  cinematic_preset.cpp                                                  */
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

#include "cinematic_preset.h"

#ifndef _3D_DISABLED

#include "core/config/project_settings.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

// Ray traced global illumination takes SDFGI's place in the ray tracing tier. Off until its sky occlusion fix (board
// task 1125) and the world radiance cache pass webgpu_tests/lighting_truth: today it is several times too bright indoors.
static constexpr bool RAY_TRACED_GI = false;

// SDFGI's smallest cell in every tier. The lighter tier has no more than this many cascades, which is what SDFGI's frame
// time follows, so it reaches 102 m at most: near the camera its bounce light is the full tiers'.
static constexpr float SDFGI_CELL_SIZE = 0.1f;
static constexpr int SDFGI_LIGHTER_MAX_CASCADES = 4;
// Where an Environment keeps the cells and cascades it had before the lighter tier shortened its reach, with the ones
// the tier set: (cell size, cascades, the tier's cell size, the tier's cascades).
static const char *SDFGI_REACH_PROPERTY = "metadata/_cinematic_preset_sdfgi";

void CinematicPreset::_apply_tone_curve(const Ref<Environment> &p_environment) {
	// The Custom curve's defaults are the film curve (slope 0.88, toe 0.55, shoulder 0.26), run in ACEScg with the
	// other grade properties left at theirs.
	p_environment->set_tonemapper(Environment::TONE_MAPPER_CUSTOM);
	p_environment->set_tonemap_custom_working_space(Environment::TONEMAP_WORKING_SPACE_ACESCG);
}

void CinematicPreset::_apply_metering(const Ref<CameraAttributes> &p_attributes) {
	// Histogram metering between the 10th and 90th percentiles, adapting at 3 stops a second up and 1 down (Unreal's
	// public documentation). The compensation was chosen by eye.
	p_attributes->set_auto_exposure_metering_mode(CameraAttributes::METERING_MODE_HISTOGRAM);
	p_attributes->set_auto_exposure_metering_low_percentile(10.0);
	p_attributes->set_auto_exposure_metering_high_percentile(90.0);
	p_attributes->set_auto_exposure_metering_log_average(false);
	p_attributes->set_auto_exposure_scale(0.4);
	p_attributes->set_auto_exposure_compensation(1.0);
	p_attributes->set_auto_exposure_speed_up(3.0);
	p_attributes->set_auto_exposure_speed_down(1.0);
}

void CinematicPreset::apply_environment(const Ref<Environment> &p_environment) {
	ERR_FAIL_COND(p_environment.is_null());
	_apply_tone_curve(p_environment);

	// Bloom as a lens gives it: a faint, very wide veil (about a tenth of the light, shared equally by the seven
	// levels), no threshold. The weights were chosen by eye.
	p_environment->set_glow_enabled(true);
	p_environment->set_glow_blend_mode(Environment::GLOW_BLEND_MODE_ADDITIVE);
	p_environment->set_glow_hdr_bleed_threshold(0.0);
	p_environment->set_glow_hdr_bleed_scale(1.0);
	p_environment->set_glow_hdr_luminance_cap(256.0);
	p_environment->set_glow_bloom(0.0);
	p_environment->set_glow_intensity(1.0);
	p_environment->set_glow_strength(1.0);
	for (int i = 0; i < RSE::MAX_GLOW_LEVELS; i++) {
		p_environment->set_glow_level(i, 0.015);
	}
}

void CinematicPreset::apply_camera_attributes(const Ref<CameraAttributes> &p_attributes, bool p_auto_exposure, bool p_motion_blur) {
	ERR_FAIL_COND(p_attributes.is_null());
	p_attributes->set_vignetting_enabled(true);
	p_attributes->set_vignetting_strength(1.0); // Stops at the corners.
	p_attributes->set_vignetting_falloff(2.0);
	p_attributes->set_local_exposure_enabled(true);
	p_attributes->set_local_exposure_highlight_contrast(0.6);
	p_attributes->set_local_exposure_shadow_contrast(0.8);
	p_attributes->set_auto_exposure_enabled(p_auto_exposure);
	_apply_metering(p_attributes);
	// A 180 degree shutter on a 30 fps camera: 1/60 s of blur at any render rate.
	p_attributes->set_motion_blur_enabled(p_motion_blur);
	p_attributes->set_motion_blur_shutter_angle(180.0);
	p_attributes->set_frame_rate(30.0);
}

void CinematicPreset::apply_viewport(Viewport *p_viewport, bool p_top_tier) {
	ERR_FAIL_NULL(p_viewport);
	p_viewport->set_use_debanding(true);
	p_viewport->set_anisotropic_filtering_level(Viewport::ANISOTROPY_16X);
	p_viewport->set_msaa_3d(Viewport::MSAA_DISABLED);
	p_viewport->set_use_taa(false);
	p_viewport->set_scaling_3d_scale(1.0);
	// The best temporal mode the device has, at the window's resolution. DLAA only exists in builds made with DLSS. The
	// top tier takes FSR 2 over FSR 3: FSR 3 loses more sharpness than it gains steadiness from an oversized history.
	if (RS::get_singleton()->is_dlss_supported()) {
		p_viewport->set_scaling_3d_mode(Viewport::SCALING_3D_MODE_DLSS);
		p_viewport->set_dlss_quality(Viewport::DLSS_QUALITY_DLAA);
	} else if (!p_top_tier && RS::get_singleton()->is_fsr3_supported()) {
		p_viewport->set_scaling_3d_mode(Viewport::SCALING_3D_MODE_FSR3);
		p_viewport->set_fsr3_quality(Viewport::FSR3_QUALITY_NATIVE_AA);
	} else {
		p_viewport->set_scaling_3d_mode(Viewport::SCALING_3D_MODE_FSR2);
	}
	// The top tier (high-end desktop GPUs: the game's settings menu chooses it) keeps the upscaler's history at twice
	// the window's size. DLSS has no use for it.
	p_viewport->set_scaling_3d_history_scale(p_top_tier ? 2.0 : 1.0);
	// The top tier's sun: the High filter quality, which also gives a sun with an angular size the finer trace of its
	// shadow (task 1172). The filter quality is one for the whole renderer, so the other tier gives the project's own
	// back, and only when the top tier changed it: a game's own choice is left alone.
	static bool raised_sun_filter = false;
	const RSE::ShadowQuality project_quality = RSE::ShadowQuality(int(GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/soft_shadow_filter_quality")));
	if (p_top_tier) {
		RS::get_singleton()->directional_soft_shadow_filter_set_quality(MAX(project_quality, RSE::SHADOW_QUALITY_SOFT_HIGH));
		raised_sun_filter = true;
	} else if (raised_sun_filter) {
		RS::get_singleton()->directional_soft_shadow_filter_set_quality(project_quality);
		raised_sun_filter = false;
	}
}

void CinematicPreset::apply(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier, LightingTier p_lighting_tier) {
	if (p_viewport) {
		apply_viewport(p_viewport, p_top_tier);
	}
	if (p_environment.is_valid()) {
		apply_environment(p_environment);
	}
	if (p_camera) {
		Ref<CameraAttributes> attributes = p_camera->get_attributes();
		if (attributes.is_null()) {
			Ref<CameraAttributesPractical> practical;
			practical.instantiate();
			attributes = practical;
			p_camera->set_attributes(attributes);
		}
		apply_camera_attributes(attributes);
	}
	Node *root = p_viewport;
	if (!root && p_camera) {
		root = p_camera;
		while (root->get_parent() && !Object::cast_to<Viewport>(root)) {
			root = root->get_parent();
		}
	}
	apply_lighting(p_viewport, p_environment, root ? find_sun(root) : nullptr, p_lighting_tier);
}

CinematicPreset::LightingTier CinematicPreset::get_lighting_tier() {
	if (OS::get_singleton()->get_current_rendering_method() != "forward_plus") {
		return LIGHTING_TIER_NONE;
	}
	return RS::get_singleton()->is_raytracing_supported() ? LIGHTING_TIER_RAY_TRACING : LIGHTING_TIER_RASTER;
}

Dictionary CinematicPreset::get_lighting_project_settings(LightingTier p_tier) {
	const LightingTier tier = p_tier == LIGHTING_TIER_AUTO ? get_lighting_tier() : p_tier;
	Dictionary settings;
	if (tier == LIGHTING_TIER_NONE) {
		return settings;
	}
	const bool rt = tier == LIGHTING_TIER_RAY_TRACING;
	const bool lighter = tier == LIGHTING_TIER_LIGHTER;
	const int shadow_atlas_size = lighter ? 4096 : 8192; // The lighter tier keeps the engine's sizes.
	const int rt_quality = int(rt ? Viewport::RAYTRACING_QUALITY_HIGH : Viewport::RAYTRACING_QUALITY_OFF);
	// Short range: GTAO (also what stands in where ray traced AO cannot run) and screen-space contact shadows.
	settings["rendering/environment/ssao/method"] = int(RSE::ENV_SSAO_METHOD_GTAO);
	settings["rendering/lights_and_shadows/contact_shadow/enabled"] = !rt && !lighter;
	// SDFGI (and VoxelGI) evaluated on a quarter of the pixels in the lighter tier. The full tiers set it back.
	settings["rendering/global_illumination/gi/use_half_resolution"] = lighter;
	// Sun shadows: the tuned cascades (get_lighting_sun_properties()), or ray traced with the cascades standing in.
	// The cached clipmap is off: at high quality it spoils sun patches indoors (0.83 of the path traced truth against
	// 1.01 with the cascades, board task 1130) and loses the sun's light through thin skin (1132).
	settings["rendering/lights_and_shadows/directional_shadow/clipmap_quality"] = int(Viewport::SHADOW_CLIPMAP_QUALITY_OFF);
	settings["rendering/lights_and_shadows/directional_shadow/size"] = shadow_atlas_size;
	// Lamp shadows: the first quadrant of an 8192 atlas is one 4096 shadow. The lighter tier keeps the engine's atlas.
	settings["rendering/lights_and_shadows/positional_shadow/atlas_size"] = shadow_atlas_size;
	settings["rendering/lights_and_shadows/positional_shadow/atlas_quadrant_0_subdiv"] = int(lighter ? Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_4 : Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_1);
	settings["rendering/raytracing/shadows/quality"] = rt_quality;
	settings["rendering/raytracing/ambient_occlusion/quality"] = rt_quality;
	settings["rendering/raytracing/reflections/quality"] = rt_quality;
	settings["rendering/raytracing/global_illumination/quality"] = RAY_TRACED_GI ? rt_quality : int(Viewport::RAYTRACING_QUALITY_OFF);
	return settings;
}

Dictionary CinematicPreset::get_lighting_environment_properties(LightingTier p_tier, const Ref<Environment> &p_environment) {
	ERR_FAIL_COND_V(p_environment.is_null(), Dictionary());
	const LightingTier tier = p_tier == LIGHTING_TIER_AUTO ? get_lighting_tier() : p_tier;
	Dictionary properties;
	if (tier == LIGHTING_TIER_NONE) {
		return properties;
	}
	const bool rt_gi = RAY_TRACED_GI && tier == LIGHTING_TIER_RAY_TRACING;
	// Bounce light and sky occlusion. These are the preset's values: the engine's defaults are unchanged.
	properties["sdfgi_enabled"] = !rt_gi;
	// Smaller cells, the same reach (cell size * 64 * 2^cascades): more cascades, never fewer, up to SDFGI's 8; and
	// where 8 are not enough, the smallest cells that reach as far with 8. The lighter tier takes as many as reach that
	// far, up to its own limit.
	const bool lighter = tier == LIGHTING_TIER_LIGHTER;
	float had_cell_size = p_environment->get_sdfgi_min_cell_size();
	int had_cascades = p_environment->get_sdfgi_cascades();
	// After the lighter tier, the reach to keep is the one from before it, unless the scene changed them since.
	const Variant kept = p_environment->get(SDFGI_REACH_PROPERTY);
	if (kept.get_type() == Variant::VECTOR4) {
		const Vector4 record = kept;
		if (Math::is_equal_approx(float(record.z), had_cell_size) && int(record.w) == had_cascades) {
			had_cell_size = record.x;
			had_cascades = int(record.y);
		}
	}
	// Rounding must not add a cascade.
	const float reach = had_cell_size * 64.0f * float(1 << had_cascades) * 0.9999f;
	float cell_size = SDFGI_CELL_SIZE;
	const int max_cascades = lighter ? SDFGI_LIGHTER_MAX_CASCADES : 8;
	int cascades = lighter ? 1 : had_cascades;
	while (cascades < max_cascades && cell_size * 64.0f * float(1 << cascades) < reach) {
		cascades++;
	}
	if (!lighter && cell_size * 64.0f * float(1 << cascades) < reach) {
		cell_size = reach / 0.9999f / (64.0f * float(1 << cascades));
	}
	properties["sdfgi_cascades"] = cascades;
	properties["sdfgi_min_cell_size"] = cell_size;
	if (lighter) {
		properties[SDFGI_REACH_PROPERTY] = Vector4(had_cell_size, had_cascades, cell_size, cascades);
	} else if (kept.get_type() != Variant::NIL) {
		properties[SDFGI_REACH_PROPERTY] = Variant(); // Removes it.
	}
	properties["sdfgi_use_occlusion"] = true;
	properties["sdfgi_read_sky_light"] = true;
	if (rt_gi) {
		properties["ssil_enabled"] = true; // Ray traced global illumination is drawn through it.
	}
	properties["ssao_enabled"] = true;
	properties["ssr_enabled"] = !lighter;
	return properties;
}

Dictionary CinematicPreset::get_lighting_sun_properties(LightingTier p_tier) {
	const LightingTier tier = p_tier == LIGHTING_TIER_AUTO ? get_lighting_tier() : p_tier;
	Dictionary properties;
	if (tier == LIGHTING_TIER_NONE) {
		return properties;
	}
	properties["shadow_enabled"] = true;
	properties["shadow_contact_shadows_allow"] = true;
	// Cascades tuned for a near subject, used wherever ray traced shadows do not run.
	properties["directional_shadow_mode"] = int(DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS);
	properties["directional_shadow_split_1"] = 0.015;
	properties["directional_shadow_split_2"] = 0.06;
	properties["directional_shadow_split_3"] = 0.25;
	return properties;
}

void CinematicPreset::apply_sky(const Ref<Environment> &p_environment, const DirectionalLight3D *p_sun, bool p_atmosphere_supported) {
	ERR_FAIL_COND(p_environment.is_null());
	if (!p_atmosphere_supported || !p_sun || p_sun->get_sky_mode() == DirectionalLight3D::SKY_MODE_LIGHT_ONLY) {
		return;
	}
	// A Sky resource, a background color, a canvas or a camera feed is a sky of the scene's own.
	const Environment::BGMode background = p_environment->get_background();
	if (p_environment->get_sky().is_valid() || (background != Environment::BG_CLEAR_COLOR && background != Environment::BG_SKY)) {
		return;
	}
	p_environment->set_background(Environment::BG_SKY);
	p_environment->set_atmosphere_enabled(true);
	p_environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
}

DirectionalLight3D *CinematicPreset::find_sun(Node *p_root) {
	ERR_FAIL_NULL_V(p_root, nullptr);
	DirectionalLight3D *sun = Object::cast_to<DirectionalLight3D>(p_root);
	if (sun && (!sun->is_visible() || sun->get_sky_mode() == DirectionalLight3D::SKY_MODE_SKY_ONLY)) {
		sun = nullptr;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		if (Object::cast_to<Viewport>(p_root->get_child(i))) {
			continue;
		}
		DirectionalLight3D *found = find_sun(p_root->get_child(i));
		if (found && (!sun || found->get_param(Light3D::PARAM_ENERGY) > sun->get_param(Light3D::PARAM_ENERGY))) {
			sun = found;
		}
	}
	return sun;
}

static void _set_properties(Object *p_object, const Dictionary &p_properties) {
	for (const KeyValue<Variant, Variant> &kv : p_properties) {
		p_object->set(kv.key, kv.value);
	}
}

void CinematicPreset::apply_lighting(Viewport *p_viewport, const Ref<Environment> &p_environment, DirectionalLight3D *p_sun, LightingTier p_tier) {
	const LightingTier tier = p_tier == LIGHTING_TIER_AUTO ? get_lighting_tier() : p_tier;
	if (tier == LIGHTING_TIER_NONE) {
		return;
	}
	if (p_viewport) {
		const Dictionary settings = get_lighting_project_settings(tier);
		// Contact shadows are read from the project setting each frame; the rest are set on the server and the viewport.
		_set_properties(ProjectSettings::get_singleton(), settings);
		RS *rs = RS::get_singleton();
		rs->gi_set_use_half_resolution(settings["rendering/global_illumination/gi/use_half_resolution"]);
		rs->environment_set_ssao_method(RSE::EnvironmentSSAOMethod(int(settings["rendering/environment/ssao/method"])));
		rs->directional_shadow_atlas_set_size(settings["rendering/lights_and_shadows/directional_shadow/size"], GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/16_bits"));
		p_viewport->set_shadow_clipmap_quality(Viewport::ShadowClipmapQuality(int(settings["rendering/lights_and_shadows/directional_shadow/clipmap_quality"])));
		p_viewport->set_positional_shadow_atlas_size(settings["rendering/lights_and_shadows/positional_shadow/atlas_size"]);
		p_viewport->set_positional_shadow_atlas_quadrant_subdiv(0, Viewport::PositionalShadowAtlasQuadrantSubdiv(int(settings["rendering/lights_and_shadows/positional_shadow/atlas_quadrant_0_subdiv"])));
		p_viewport->set_raytracing_quality(Viewport::RAYTRACING_SHADOWS, Viewport::RaytracingQuality(int(settings["rendering/raytracing/shadows/quality"])));
		p_viewport->set_raytracing_quality(Viewport::RAYTRACING_AMBIENT_OCCLUSION, Viewport::RaytracingQuality(int(settings["rendering/raytracing/ambient_occlusion/quality"])));
		p_viewport->set_raytracing_quality(Viewport::RAYTRACING_REFLECTIONS, Viewport::RaytracingQuality(int(settings["rendering/raytracing/reflections/quality"])));
		p_viewport->set_raytracing_quality(Viewport::RAYTRACING_GLOBAL_ILLUMINATION, Viewport::RaytracingQuality(int(settings["rendering/raytracing/global_illumination/quality"])));
	}
	if (p_environment.is_valid()) {
		_set_properties(p_environment.ptr(), get_lighting_environment_properties(tier, p_environment));
		apply_sky(p_environment, p_sun, RS::get_singleton()->is_atmosphere_supported());
	}
	if (p_sun) {
		_set_properties(p_sun, get_lighting_sun_properties(tier));
	}
}

Dictionary CinematicPreset::get_project_settings(LightingTier p_lighting_tier) {
	Dictionary settings;
	settings["rendering/anti_aliasing/quality/use_debanding"] = true;
	settings["rendering/textures/default_filters/anisotropic_filtering_level"] = int(Viewport::ANISOTROPY_16X);
	// FSR 3 at native resolution. Where it cannot run (the web), the engine falls back to FSR 2.
	settings["rendering/scaling_3d/mode"] = int(Viewport::SCALING_3D_MODE_FSR3);
	settings["rendering/scaling_3d/fsr3_quality"] = int(Viewport::FSR3_QUALITY_NATIVE_AA);
	settings["rendering/scaling_3d/scale"] = 1.0;
	settings["rendering/camera/depth_of_field/depth_of_field_bokeh_shape"] = int(RSE::DOF_BOKEH_CIRCLE);
	settings["rendering/camera/depth_of_field/depth_of_field_bokeh_quality"] = int(RSE::DOF_BLUR_QUALITY_HIGH);
	settings["rendering/camera/depth_of_field/depth_of_field_use_jitter"] = true;
	settings["rendering/gpu_driven/enabled"] = true;
	// Diffuse light gives up what the specular reflection takes.
	settings["rendering/shading/diffuse_energy_preservation"] = true;
	// Dense meshes get virtual geometry when they are imported. Every tier has it: it is baked into the content, so a tier
	// the game picks while it runs cannot change it.
	settings["rendering/virtual_geometry/import_above_triangles"] = 100000;
	// Ambient occlusion that does not turn bright surfaces grey.
	settings["rendering/lights_and_shadows/multi_bounce_occlusion/enabled"] = true;
	settings.merge(get_lighting_project_settings(p_lighting_tier));
	return settings;
}

Error CinematicPreset::write_project_settings(LightingTier p_lighting_tier) {
	const Dictionary settings = get_project_settings(p_lighting_tier);
	for (const KeyValue<Variant, Variant> &kv : settings) {
		ProjectSettings::get_singleton()->set_setting(kv.key, kv.value);
	}
	return ProjectSettings::get_singleton()->save();
}

Error CinematicPreset::save_default_resources(const String &p_dir) {
	Ref<Environment> environment;
	environment.instantiate();
	apply_environment(environment);
	// New projects get the portable tier's bounce light, ambient occlusion and reflections. No sky: it takes a sun.
	_set_properties(environment.ptr(), get_lighting_environment_properties(LIGHTING_TIER_RASTER, environment));
	Error err = ResourceSaver::save(environment, p_dir.path_join("default_environment.tres"));
	ERR_FAIL_COND_V(err != OK, err);

	Ref<CameraAttributesPractical> attributes;
	attributes.instantiate();
	apply_camera_attributes(attributes);
	return ResourceSaver::save(attributes, p_dir.path_join("default_camera_attributes.tres"));
}

void CinematicPreset::_bind_methods() {
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply", "viewport", "environment", "camera", "top_tier", "lighting_tier"), &CinematicPreset::apply, DEFVAL(false), DEFVAL(LIGHTING_TIER_AUTO));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("get_lighting_tier"), &CinematicPreset::get_lighting_tier);
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_lighting", "viewport", "environment", "sun", "tier"), &CinematicPreset::apply_lighting, DEFVAL(LIGHTING_TIER_AUTO));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_viewport", "viewport", "top_tier"), &CinematicPreset::apply_viewport, DEFVAL(false));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_environment", "environment"), &CinematicPreset::apply_environment);
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_camera_attributes", "attributes", "auto_exposure", "motion_blur"), &CinematicPreset::apply_camera_attributes, DEFVAL(true), DEFVAL(true));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("get_project_settings", "lighting_tier"), &CinematicPreset::get_project_settings, DEFVAL(LIGHTING_TIER_AUTO));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("write_project_settings", "lighting_tier"), &CinematicPreset::write_project_settings, DEFVAL(LIGHTING_TIER_AUTO));

	BIND_ENUM_CONSTANT(LIGHTING_TIER_AUTO);
	BIND_ENUM_CONSTANT(LIGHTING_TIER_NONE);
	BIND_ENUM_CONSTANT(LIGHTING_TIER_RASTER);
	BIND_ENUM_CONSTANT(LIGHTING_TIER_RAY_TRACING);
	BIND_ENUM_CONSTANT(LIGHTING_TIER_LIGHTER);
}

#endif // _3D_DISABLED
