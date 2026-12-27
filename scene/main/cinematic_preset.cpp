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
#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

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
}

void CinematicPreset::apply(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier) {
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
	_apply_lighting(p_viewport, p_environment, p_camera, p_top_tier);
}

void CinematicPreset::_apply_lighting(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier) {
	// The preset's lighting half (bounce light, shadows and ambient occlusion per tier, with the SDFGI values that are
	// the preset's only, engine defaults unchanged) belongs here: board task 1126.
}

Dictionary CinematicPreset::get_project_settings() {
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
	// Ambient occlusion that does not turn bright surfaces grey.
	settings["rendering/lights_and_shadows/multi_bounce_occlusion/enabled"] = true;
	return settings;
}

Error CinematicPreset::write_project_settings() {
	const Dictionary settings = get_project_settings();
	for (const KeyValue<Variant, Variant> &kv : settings) {
		ProjectSettings::get_singleton()->set_setting(kv.key, kv.value);
	}
	return ProjectSettings::get_singleton()->save();
}

Error CinematicPreset::save_default_resources(const String &p_dir) {
	Ref<Environment> environment;
	environment.instantiate();
	apply_environment(environment);
	Error err = ResourceSaver::save(environment, p_dir.path_join("default_environment.tres"));
	ERR_FAIL_COND_V(err != OK, err);

	Ref<CameraAttributesPractical> attributes;
	attributes.instantiate();
	apply_camera_attributes(attributes);
	return ResourceSaver::save(attributes, p_dir.path_join("default_camera_attributes.tres"));
}

void CinematicPreset::_bind_methods() {
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply", "viewport", "environment", "camera", "top_tier"), &CinematicPreset::apply, DEFVAL(false));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_viewport", "viewport", "top_tier"), &CinematicPreset::apply_viewport, DEFVAL(false));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_environment", "environment"), &CinematicPreset::apply_environment);
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("apply_camera_attributes", "attributes", "auto_exposure", "motion_blur"), &CinematicPreset::apply_camera_attributes, DEFVAL(true), DEFVAL(true));
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("get_project_settings"), &CinematicPreset::get_project_settings);
	ClassDB::bind_static_method("CinematicPreset", D_METHOD("write_project_settings"), &CinematicPreset::write_project_settings);
}

#endif // _3D_DISABLED
