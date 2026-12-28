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
#include "scene/3d/light_3d.h"
#include "scene/main/cinematic_preset.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/sky.h"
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
	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_NONE);

	CHECK_FALSE(environment->is_sdfgi_enabled());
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
	CinematicPreset::apply(viewport, environment, camera, true, CinematicPreset::LIGHTING_TIER_NONE);
	CHECK(viewport->get_scaling_3d_mode() == Viewport::SCALING_3D_MODE_FSR2);
	CHECK(viewport->get_scaling_3d_history_scale() == doctest::Approx(2.0));
	CHECK(camera->get_attributes() == attributes);
	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_NONE);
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

// apply_lighting() also writes project settings (they are global): this puts them back.
struct LightingSettingsGuard {
	Dictionary saved;
	LightingSettingsGuard() {
		const Dictionary settings = CinematicPreset::get_lighting_project_settings(CinematicPreset::LIGHTING_TIER_RASTER);
		for (const KeyValue<Variant, Variant> &kv : settings) {
			saved[kv.key] = GLOBAL_GET(kv.key);
		}
	}
	~LightingSettingsGuard() {
		for (const KeyValue<Variant, Variant> &kv : saved) {
			ProjectSettings::get_singleton()->set_setting(kv.key, kv.value);
		}
	}
};

static void check_lighting_tier(bool p_ray_tracing) {
	LightingSettingsGuard guard;
	const CinematicPreset::LightingTier tier = p_ray_tracing ? CinematicPreset::LIGHTING_TIER_RAY_TRACING : CinematicPreset::LIGHTING_TIER_RASTER;
	const Viewport::RaytracingQuality rt = p_ray_tracing ? Viewport::RAYTRACING_QUALITY_HIGH : Viewport::RAYTRACING_QUALITY_OFF;

	SubViewport *viewport = memnew(SubViewport);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	viewport->add_child(sun);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	Ref<Environment> environment;
	environment.instantiate();

	// Every listed property starts at something else.
	viewport->set_shadow_clipmap_quality(Viewport::SHADOW_CLIPMAP_QUALITY_LOW);
	viewport->set_positional_shadow_atlas_size(1024);
	viewport->set_positional_shadow_atlas_quadrant_subdiv(0, Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_16);
	for (int i = 0; i < Viewport::RAYTRACING_FEATURE_MAX; i++) {
		viewport->set_raytracing_quality(Viewport::RaytracingFeature(i), Viewport::RAYTRACING_QUALITY_LOW);
	}
	ProjectSettings::get_singleton()->set_setting("rendering/environment/ssao/method", 0);
	ProjectSettings::get_singleton()->set_setting("rendering/lights_and_shadows/contact_shadow/enabled", p_ray_tracing);
	ProjectSettings::get_singleton()->set_setting("rendering/global_illumination/gi/use_half_resolution", true);
	environment->set_sdfgi_read_sky_light(false);
	sun->set_shadow(false);
	sun->set_allow_contact_shadows(false);
	sun->set_shadow_mode(DirectionalLight3D::SHADOW_ORTHOGONAL);

	CinematicPreset::apply_lighting(viewport, environment, sun, tier);

	CHECK(environment->is_sdfgi_enabled());
	CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(0.1));
	CHECK(environment->get_sdfgi_cascades() == 5);
	CHECK(environment->is_sdfgi_using_occlusion());
	CHECK(environment->is_sdfgi_reading_sky_light());
	CHECK(environment->is_ssao_enabled());
	CHECK(environment->is_ssr_enabled());

	CHECK(sun->has_shadow());
	CHECK(sun->get_allow_contact_shadows());
	CHECK(sun->get_shadow_mode() == DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS);
	CHECK(sun->get_param(Light3D::PARAM_SHADOW_SPLIT_1_OFFSET) == doctest::Approx(0.015));
	CHECK(sun->get_param(Light3D::PARAM_SHADOW_SPLIT_2_OFFSET) == doctest::Approx(0.06));
	CHECK(sun->get_param(Light3D::PARAM_SHADOW_SPLIT_3_OFFSET) == doctest::Approx(0.25));

	CHECK(viewport->get_shadow_clipmap_quality() == Viewport::SHADOW_CLIPMAP_QUALITY_OFF);
	CHECK(viewport->get_positional_shadow_atlas_size() == 8192);
	CHECK(viewport->get_positional_shadow_atlas_quadrant_subdiv(0) == Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_1);
	CHECK(viewport->get_raytracing_quality(Viewport::RAYTRACING_SHADOWS) == rt);
	CHECK(viewport->get_raytracing_quality(Viewport::RAYTRACING_AMBIENT_OCCLUSION) == rt);
	CHECK(viewport->get_raytracing_quality(Viewport::RAYTRACING_REFLECTIONS) == rt);
	// Ray traced GI stays out until it passes the lighting truth tier.
	CHECK(viewport->get_raytracing_quality(Viewport::RAYTRACING_GLOBAL_ILLUMINATION) == Viewport::RAYTRACING_QUALITY_OFF);

	CHECK(int(GLOBAL_GET("rendering/environment/ssao/method")) == 1); // GTAO.
	CHECK(bool(GLOBAL_GET("rendering/lights_and_shadows/contact_shadow/enabled")) == !p_ray_tracing);
	CHECK(int(GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/size")) == 8192);
	CHECK_FALSE(bool(GLOBAL_GET("rendering/global_illumination/gi/use_half_resolution")));

	// The same values as project settings, every one a setting the engine defines.
	const Dictionary settings = CinematicPreset::get_project_settings(tier);
	for (const KeyValue<Variant, Variant> &kv : settings) {
		CHECK_MESSAGE(ProjectSettings::get_singleton()->has_setting(kv.key), String(kv.key));
	}
	CHECK(int(settings["rendering/scaling_3d/mode"]) == int(Viewport::SCALING_3D_MODE_FSR3));
	CHECK(int(settings["rendering/environment/ssao/method"]) == 1);
	CHECK(bool(settings["rendering/lights_and_shadows/contact_shadow/enabled"]) == !p_ray_tracing);
	CHECK(int(settings["rendering/lights_and_shadows/directional_shadow/clipmap_quality"]) == 0);
	CHECK(int(settings["rendering/lights_and_shadows/directional_shadow/size"]) == 8192);
	CHECK(int(settings["rendering/lights_and_shadows/positional_shadow/atlas_size"]) == 8192);
	CHECK(int(settings["rendering/lights_and_shadows/positional_shadow/atlas_quadrant_0_subdiv"]) == 1);
	CHECK(int(settings["rendering/raytracing/shadows/quality"]) == int(rt));
	CHECK(int(settings["rendering/raytracing/ambient_occlusion/quality"]) == int(rt));
	CHECK(int(settings["rendering/raytracing/reflections/quality"]) == int(rt));
	CHECK(int(settings["rendering/raytracing/global_illumination/quality"]) == 0);
	CHECK_FALSE(bool(settings["rendering/global_illumination/gi/use_half_resolution"]));

	memdelete(viewport);
}

TEST_CASE("[SceneTree][CinematicPreset] The lighter tier sets every listed property") {
	LightingSettingsGuard guard;
	SubViewport *viewport = memnew(SubViewport);
	Camera3D *camera = memnew(Camera3D);
	viewport->add_child(camera);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	viewport->add_child(sun);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	Ref<Environment> environment;
	environment.instantiate();

	// Every listed property starts at something else: the full tier first, as a game's settings menu would.
	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_RAY_TRACING);
	environment->set_sdfgi_enabled(false);
	environment->set_sdfgi_use_occlusion(false);
	environment->set_sdfgi_read_sky_light(false);
	environment->set_ssao_enabled(false);
	environment->set_ssr_enabled(true);
	viewport->set_shadow_clipmap_quality(Viewport::SHADOW_CLIPMAP_QUALITY_LOW);
	ProjectSettings::get_singleton()->set_setting("rendering/environment/ssao/method", 0);
	ProjectSettings::get_singleton()->set_setting("rendering/lights_and_shadows/contact_shadow/enabled", true);
	ProjectSettings::get_singleton()->set_setting("rendering/global_illumination/gi/use_half_resolution", false);
	sun->set_shadow(false);
	sun->set_shadow_mode(DirectionalLight3D::SHADOW_ORTHOGONAL);
	sun->set_param(Light3D::PARAM_SHADOW_SPLIT_1_OFFSET, 0.1);

	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_LIGHTER);

	CHECK(environment->is_sdfgi_enabled());
	CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(0.1));
	CHECK(environment->get_sdfgi_cascades() == 4);
	CHECK(environment->is_sdfgi_using_occlusion());
	CHECK(environment->is_sdfgi_reading_sky_light());
	CHECK(environment->is_ssao_enabled());
	CHECK_FALSE(environment->is_ssr_enabled());

	CHECK(sun->has_shadow());
	CHECK(sun->get_shadow_mode() == DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS);
	CHECK(sun->get_param(Light3D::PARAM_SHADOW_SPLIT_1_OFFSET) == doctest::Approx(0.015));

	CHECK(viewport->get_shadow_clipmap_quality() == Viewport::SHADOW_CLIPMAP_QUALITY_OFF);
	CHECK(viewport->get_positional_shadow_atlas_size() == 4096);
	CHECK(viewport->get_positional_shadow_atlas_quadrant_subdiv(0) == Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_4);
	for (int i = 0; i < Viewport::RAYTRACING_FEATURE_MAX; i++) {
		CHECK(viewport->get_raytracing_quality(Viewport::RaytracingFeature(i)) == Viewport::RAYTRACING_QUALITY_OFF);
	}
	CHECK(int(GLOBAL_GET("rendering/environment/ssao/method")) == 1);
	CHECK_FALSE(bool(GLOBAL_GET("rendering/lights_and_shadows/contact_shadow/enabled")));
	CHECK(bool(GLOBAL_GET("rendering/global_illumination/gi/use_half_resolution")));

	const Dictionary settings = CinematicPreset::get_project_settings(CinematicPreset::LIGHTING_TIER_LIGHTER);
	for (const KeyValue<Variant, Variant> &kv : settings) {
		CHECK_MESSAGE(ProjectSettings::get_singleton()->has_setting(kv.key), String(kv.key));
	}
	// The post processing half is the full preset's.
	CHECK(int(settings["rendering/scaling_3d/mode"]) == int(Viewport::SCALING_3D_MODE_FSR3));
	CHECK(environment->is_glow_enabled());
	CHECK(int(settings["rendering/environment/ssao/method"]) == 1);
	CHECK_FALSE(bool(settings["rendering/lights_and_shadows/contact_shadow/enabled"]));
	CHECK(bool(settings["rendering/global_illumination/gi/use_half_resolution"]));
	CHECK(int(settings["rendering/lights_and_shadows/directional_shadow/size"]) == 4096);
	CHECK(int(settings["rendering/lights_and_shadows/positional_shadow/atlas_size"]) == 4096);
	CHECK(int(settings["rendering/lights_and_shadows/positional_shadow/atlas_quadrant_0_subdiv"]) == int(Viewport::SHADOW_ATLAS_QUADRANT_SUBDIV_4));
	CHECK(int(settings["rendering/raytracing/shadows/quality"]) == 0);

	// And back to the full tier, which gets the reach back.
	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_RASTER);
	CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(0.1));
	CHECK(environment->get_sdfgi_cascades() == 5);
	CHECK_FALSE(environment->has_meta("_cinematic_preset_sdfgi"));
	CHECK(environment->is_ssr_enabled());
	CHECK(viewport->get_positional_shadow_atlas_size() == 8192);
	CHECK(bool(GLOBAL_GET("rendering/lights_and_shadows/contact_shadow/enabled")));
	CHECK_FALSE(bool(GLOBAL_GET("rendering/global_illumination/gi/use_half_resolution")));

	memdelete(viewport);
}

TEST_CASE("[CinematicPreset] The lighter tier's SDFGI has four cascades at most and gives the reach back") {
	struct Case {
		float cell_size;
		int cascades;
		int lighter_cascades;
		float full_cell_size;
		int full_cascades;
	};
	const Case cases[] = {
		{ 0.2, 4, 4, 0.1, 5 }, // A new environment.
		{ 0.4, 6, 4, 0.1, 8 },
		{ 1.0, 6, 4, 0.25, 8 },
		{ 0.05, 4, 3, 0.1, 4 }, // A short reach needs fewer (the full tier never takes a cascade away).
	};
	for (const Case &c : cases) {
		CAPTURE(c.cell_size);
		CAPTURE(c.cascades);
		Ref<Environment> environment;
		environment.instantiate();
		environment->set_sdfgi_min_cell_size(c.cell_size);
		environment->set_sdfgi_cascades(c.cascades);
		// Twice each: the second time changes nothing.
		for (int i = 0; i < 2; i++) {
			CinematicPreset::apply_lighting(nullptr, environment, nullptr, CinematicPreset::LIGHTING_TIER_LIGHTER);
			CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(0.1));
			CHECK(environment->get_sdfgi_cascades() == c.lighter_cascades);
		}
		for (int i = 0; i < 2; i++) {
			CinematicPreset::apply_lighting(nullptr, environment, nullptr, CinematicPreset::LIGHTING_TIER_RASTER);
			CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(c.full_cell_size));
			CHECK(environment->get_sdfgi_cascades() == c.full_cascades);
		}
	}
	// Cells or cascades the scene set after the lighter tier count, not the record.
	Ref<Environment> environment;
	environment.instantiate();
	CinematicPreset::apply_lighting(nullptr, environment, nullptr, CinematicPreset::LIGHTING_TIER_LIGHTER);
	environment->set_sdfgi_min_cell_size(0.4);
	environment->set_sdfgi_cascades(6);
	CinematicPreset::apply_lighting(nullptr, environment, nullptr, CinematicPreset::LIGHTING_TIER_RASTER);
	CHECK(environment->get_sdfgi_cascades() == 8);
}

TEST_CASE("[SceneTree][CinematicPreset] Each lighting tier set every listed property") {
	SUBCASE("Without ray tracing") {
		check_lighting_tier(false);
	}
	SUBCASE("With ray tracing") {
		check_lighting_tier(true);
	}
}

TEST_CASE("[CinematicPreset] SDFGI's smaller cells keep the environment's reach") {
	struct Case {
		float cell_size;
		int cascades;
		float wanted_cell_size;
		int wanted_cascades;
	};
	const Case cases[] = {
		{ 0.2, 4, 0.1, 5 }, // A new environment.
		{ 0.4, 6, 0.1, 8 },
		{ 1.0, 6, 0.25, 8 }, // Out of reach of 0.1 m cells: 4096 m with 8 cascades.
		{ 0.2, 7, 0.1, 8 },
		{ 0.05, 6, 0.1, 6 }, // Cascades are never taken away.
	};
	for (const Case &c : cases) {
		CAPTURE(c.cell_size);
		CAPTURE(c.cascades);
		Ref<Environment> environment;
		environment.instantiate();
		environment->set_sdfgi_min_cell_size(c.cell_size);
		environment->set_sdfgi_cascades(c.cascades);
		const float reach = environment->get_sdfgi_max_distance();
		// Twice: the second time changes nothing.
		for (int i = 0; i < 2; i++) {
			CinematicPreset::apply_lighting(nullptr, environment, nullptr, CinematicPreset::LIGHTING_TIER_RASTER);
			CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(c.wanted_cell_size));
			CHECK(environment->get_sdfgi_cascades() == c.wanted_cascades);
			CHECK(environment->get_sdfgi_max_distance() >= reach * 0.999f);
		}
	}
}

TEST_CASE("[SceneTree][CinematicPreset] No lighting tier, apply() finding the sun, and the sky") {
	LightingSettingsGuard guard;
	SubViewport *viewport = memnew(SubViewport);
	Node3D *holder = memnew(Node3D);
	viewport->add_child(holder);
	DirectionalLight3D *moon = memnew(DirectionalLight3D);
	moon->set_param(Light3D::PARAM_ENERGY, 0.1);
	holder->add_child(moon);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	holder->add_child(sun);
	Camera3D *camera = memnew(Camera3D);
	viewport->add_child(camera);
	// Another viewport's light is another world's.
	SubViewport *inner = memnew(SubViewport);
	viewport->add_child(inner);
	DirectionalLight3D *other = memnew(DirectionalLight3D);
	other->set_param(Light3D::PARAM_ENERGY, 9.0);
	inner->add_child(other);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	CHECK(CinematicPreset::find_sun(viewport) == sun);

	Ref<Environment> environment;
	environment.instantiate();
	CinematicPreset::apply_lighting(viewport, environment, sun, CinematicPreset::LIGHTING_TIER_NONE);
	CHECK_FALSE(environment->is_sdfgi_enabled());
	CHECK_FALSE(sun->has_shadow());
	CHECK(CinematicPreset::get_lighting_project_settings(CinematicPreset::LIGHTING_TIER_NONE).is_empty());

	CinematicPreset::apply(viewport, environment, camera, false, CinematicPreset::LIGHTING_TIER_RASTER);
	CHECK(environment->is_sdfgi_enabled());
	CHECK(sun->has_shadow());
	CHECK_FALSE(moon->has_shadow());
	CHECK_FALSE(other->has_shadow());

	// The sky: only for a scene with a sun and no sky of its own, on a renderer with the atmosphere.
	environment.instantiate();
	CinematicPreset::apply_sky(environment, sun, false);
	CinematicPreset::apply_sky(environment, nullptr, true);
	CHECK(environment->get_background() == Environment::BG_CLEAR_COLOR);
	CHECK_FALSE(environment->is_atmosphere_enabled());
	environment->set_background(Environment::BG_COLOR);
	CinematicPreset::apply_sky(environment, sun, true);
	CHECK(environment->get_background() == Environment::BG_COLOR);
	CHECK_FALSE(environment->is_atmosphere_enabled());
	environment->set_background(Environment::BG_CLEAR_COLOR);
	Ref<Sky> sky;
	sky.instantiate();
	environment->set_sky(sky);
	CinematicPreset::apply_sky(environment, sun, true);
	CHECK_FALSE(environment->is_atmosphere_enabled());
	environment->set_sky(Ref<Sky>());
	CinematicPreset::apply_sky(environment, sun, true);
	CHECK(environment->get_background() == Environment::BG_SKY);
	CHECK(environment->is_atmosphere_enabled());
	CHECK(environment->get_ambient_source() == Environment::AMBIENT_SOURCE_SKY);

	memdelete(viewport);
}

TEST_CASE("[CinematicPreset] Project settings and default resources") {
	const Dictionary settings = CinematicPreset::get_project_settings(CinematicPreset::LIGHTING_TIER_NONE);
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
	// The importer's threshold is in every tier: content is baked with it.
	for (CinematicPreset::LightingTier tier : { CinematicPreset::LIGHTING_TIER_NONE, CinematicPreset::LIGHTING_TIER_RASTER, CinematicPreset::LIGHTING_TIER_LIGHTER }) {
		const Dictionary tier_settings = CinematicPreset::get_project_settings(tier);
		CHECK(int(tier_settings.get("rendering/virtual_geometry/import_above_triangles", 0)) == 100000);
	}
	CHECK(bool(settings["rendering/lights_and_shadows/multi_bounce_occlusion/enabled"]));
	CHECK(bool(settings["rendering/shading/diffuse_energy_preservation"]));

	const String dir = TestUtils::get_temp_path("cinematic_preset");
	DirAccess::make_dir_recursive_absolute(dir);
	REQUIRE(CinematicPreset::save_default_resources(dir) == OK);
	Ref<Environment> environment = ResourceLoader::load(dir.path_join("default_environment.tres"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(environment.is_valid());
	CHECK(environment->get_tonemapper() == Environment::TONE_MAPPER_CUSTOM);
	CHECK(environment->is_glow_enabled());
	CHECK(environment->is_sdfgi_enabled());
	CHECK(environment->get_sdfgi_min_cell_size() == doctest::Approx(0.1));
	CHECK(environment->get_sdfgi_cascades() == 5);
	CHECK(environment->is_ssr_enabled());
	CHECK_FALSE(environment->is_atmosphere_enabled());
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
