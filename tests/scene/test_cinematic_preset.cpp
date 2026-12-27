/**************************************************************************/
/*  test_cinematic_preset.cpp                                             */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_cinematic_preset)

#ifndef _3D_DISABLED

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/cinematic_preset.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "tests/test_utils.h"

namespace TestCinematicPreset {

TEST_CASE("[SceneTree][CinematicPreset] apply() sets every listed property, in two tiers") {
	SubViewport *viewport = memnew(SubViewport);
	Camera3D *camera = memnew(Camera3D);
	viewport->add_child(camera);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	Ref<Environment> environment;
	environment.instantiate();

	viewport->set_msaa_3d(Viewport::MSAA_4X);
	viewport->set_use_taa(true);
	viewport->set_scaling_3d_scale(0.5);
	CinematicPreset::apply(viewport, environment, camera);

	CHECK(viewport->is_using_debanding());
	CHECK(viewport->get_anisotropic_filtering_level() == Viewport::ANISOTROPY_16X);
	CHECK(viewport->get_msaa_3d() == Viewport::MSAA_DISABLED);
	CHECK_FALSE(viewport->is_using_taa());
	CHECK(viewport->get_scaling_3d_scale() == doctest::Approx(1.0));
	// The dummy rendering server supports neither DLSS nor FSR 3.
	CHECK(viewport->get_scaling_3d_mode() == Viewport::SCALING_3D_MODE_FSR2);
	CHECK(viewport->get_scaling_3d_history_scale() == doctest::Approx(1.0));

	CHECK(environment->get_tonemapper() == Environment::TONE_MAPPER_CUSTOM);
	CHECK(environment->get_tonemap_custom_working_space() == Environment::TONEMAP_WORKING_SPACE_ACESCG);
	CHECK(environment->is_glow_enabled());
	CHECK(environment->get_glow_blend_mode() == Environment::GLOW_BLEND_MODE_ADDITIVE);
	CHECK(environment->get_glow_hdr_bleed_threshold() == doctest::Approx(0.0));
	CHECK(environment->get_glow_hdr_bleed_scale() == doctest::Approx(1.0));
	CHECK(environment->get_glow_hdr_luminance_cap() == doctest::Approx(256.0));
	CHECK(environment->get_glow_bloom() == doctest::Approx(0.0));
	CHECK(environment->get_glow_intensity() == doctest::Approx(1.0));
	CHECK(environment->get_glow_strength() == doctest::Approx(1.0));
	for (int i = 0; i < 7; i++) {
		CHECK(environment->get_glow_level(i) == doctest::Approx(0.015));
	}

	Ref<CameraAttributes> attributes = camera->get_attributes();
	REQUIRE(attributes.is_valid());
	CHECK(attributes->is_vignetting_enabled());
	CHECK(attributes->get_vignetting_strength() == doctest::Approx(1.0));
	CHECK(attributes->get_vignetting_falloff() == doctest::Approx(2.0));
	CHECK(attributes->is_local_exposure_enabled());
	CHECK(attributes->get_local_exposure_highlight_contrast() == doctest::Approx(0.6));
	CHECK(attributes->get_local_exposure_shadow_contrast() == doctest::Approx(0.8));
	CHECK(attributes->is_auto_exposure_enabled());
	CHECK_FALSE(attributes->is_auto_exposure_metering_log_average());
	CHECK(attributes->get_auto_exposure_scale() == doctest::Approx(0.4));
	CHECK(attributes->get_auto_exposure_metering_mode() == CameraAttributes::METERING_MODE_HISTOGRAM);
	CHECK(attributes->get_auto_exposure_compensation() == doctest::Approx(1.0));
	CHECK(attributes->get_auto_exposure_speed_up() == doctest::Approx(3.0));
	CHECK(attributes->get_auto_exposure_speed_down() == doctest::Approx(1.0));
	CHECK(attributes->is_motion_blur_enabled());
	CHECK(attributes->get_motion_blur_shutter_angle() == doctest::Approx(180.0));
	CHECK(attributes->get_frame_rate() == doctest::Approx(30.0));

	// The top tier adds the oversized history, and the standard tier takes it off again. Existing attributes stay.
	CinematicPreset::apply(viewport, environment, camera, true);
	CHECK(viewport->get_scaling_3d_mode() == Viewport::SCALING_3D_MODE_FSR2);
	CHECK(viewport->get_scaling_3d_history_scale() == doctest::Approx(2.0));
	CHECK(camera->get_attributes() == attributes);
	CinematicPreset::apply(viewport, environment, camera);
	CHECK(viewport->get_scaling_3d_history_scale() == doctest::Approx(1.0));

	CinematicPreset::apply_camera_attributes(attributes, false, false);
	CHECK_FALSE(attributes->is_auto_exposure_enabled());
	CHECK_FALSE(attributes->is_motion_blur_enabled());

	memdelete(viewport);
}

TEST_CASE("[CinematicPreset] Nothing is changed unless the preset is asked for") {
	Ref<Environment> environment;
	environment.instantiate();
	CHECK(environment->get_tonemapper() == Environment::TONE_MAPPER_LINEAR);
	CHECK_FALSE(environment->is_glow_enabled());
	CHECK(float(GLOBAL_GET("rendering/scaling_3d/history_scale")) == doctest::Approx(1.0));
	CHECK_FALSE(bool(GLOBAL_GET("rendering/anti_aliasing/quality/use_debanding")));
}

TEST_CASE("[CinematicPreset] Project settings and default resources") {
	const Dictionary settings = CinematicPreset::get_project_settings();
	for (const KeyValue<Variant, Variant> &kv : settings) {
		// Every name is a setting the engine defines.
		CHECK_MESSAGE(ProjectSettings::get_singleton()->has_setting(kv.key), String(kv.key));
	}
	CHECK(int(settings["rendering/scaling_3d/mode"]) == int(Viewport::SCALING_3D_MODE_FSR3));
	CHECK(int(settings["rendering/scaling_3d/fsr3_quality"]) == 0);
	CHECK(int(settings["rendering/textures/default_filters/anisotropic_filtering_level"]) == 4);
	CHECK(int(settings["rendering/camera/depth_of_field/depth_of_field_bokeh_shape"]) == 2);
	CHECK(int(settings["rendering/camera/depth_of_field/depth_of_field_bokeh_quality"]) == 3);
	CHECK(bool(settings["rendering/gpu_driven/enabled"]));
	CHECK(bool(settings["rendering/lights_and_shadows/multi_bounce_occlusion/enabled"]));

	const String dir = TestUtils::get_temp_path("cinematic_preset");
	DirAccess::make_dir_recursive_absolute(dir);
	REQUIRE(CinematicPreset::save_default_resources(dir) == OK);
	Ref<Environment> environment = ResourceLoader::load(dir.path_join("default_environment.tres"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(environment.is_valid());
	CHECK(environment->get_tonemapper() == Environment::TONE_MAPPER_CUSTOM);
	CHECK(environment->is_glow_enabled());
	Ref<CameraAttributes> attributes = ResourceLoader::load(dir.path_join("default_camera_attributes.tres"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(attributes.is_valid());
	CHECK(attributes->is_vignetting_enabled());
	CHECK(attributes->is_auto_exposure_enabled());
}

TEST_CASE("[SceneTree][CinematicPreset] Default camera attributes apply until a WorldEnvironment brings its own") {
	CHECK(ProjectSettings::get_singleton()->has_setting("rendering/environment/defaults/default_camera_attributes"));
	CHECK(String(GLOBAL_GET("rendering/environment/defaults/default_camera_attributes")).is_empty());

	Ref<World3D> world;
	world.instantiate();
	Ref<CameraAttributesPractical> fallback;
	fallback.instantiate();
	Ref<CameraAttributesPractical> own;
	own.instantiate();
	world->set_fallback_camera_attributes(fallback);
	CHECK(world->get_fallback_camera_attributes() == fallback);
	// The world's own attributes are a separate thing: a WorldEnvironment sets and clears them without touching the fallback.
	CHECK(world->get_camera_attributes().is_null());
	world->set_camera_attributes(own);
	world->set_camera_attributes(Ref<CameraAttributes>());
	CHECK(world->get_fallback_camera_attributes() == fallback);
}

} // namespace TestCinematicPreset

#endif // _3D_DISABLED
