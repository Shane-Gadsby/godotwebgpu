/**************************************************************************/
/*  test_lighting_environment_2d.cpp                                      */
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

TEST_FORCE_LINK(test_lighting_environment_2d)

#include "core/object/class_db.h"
#include "scene/2d/light_2d.h"
#include "scene/2d/light_beam_2d.h"
#include "scene/2d/light_occluder_2d.h"
#include "scene/2d/lighting_environment_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/rendering/canvas_lighting_2d.h"
#include "servers/rendering/canvas_lighting_environment_2d.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace TestLightingEnvironment2D {

TEST_CASE("[LightingEnvironment2D] The settings dictionary: defaults, values, clamps, unknown keys") {
	CanvasLightingEnvironment2D defaults = CanvasLightingEnvironment2D::from_dictionary(Dictionary());
	CHECK_FALSE(defaults.ambient_occlusion);
	CHECK_FALSE(defaults.volumetric);
	CHECK(defaults == CanvasLightingEnvironment2D());

	Dictionary settings;
	settings["ambient_occlusion_enabled"] = true;
	settings["ambient_occlusion_radius"] = 30.0;
	settings["ambient_occlusion_intensity"] = 0.25;
	settings["ambient_occlusion_power"] = 2.0;
	settings["volumetric_enabled"] = true;
	settings["a_key_of_a_later_phase"] = 7;
	CanvasLightingEnvironment2D env = CanvasLightingEnvironment2D::from_dictionary(settings);
	CHECK(env.ambient_occlusion);
	CHECK(env.ambient_occlusion_radius == doctest::Approx(30.0f));
	CHECK(env.ambient_occlusion_intensity == doctest::Approx(0.25f));
	CHECK(env.ambient_occlusion_power == doctest::Approx(2.0f));
	CHECK(env.volumetric);
	CHECK(env != defaults);

	Dictionary wild;
	wild["ambient_occlusion_radius"] = -5.0;
	wild["ambient_occlusion_intensity"] = 9.0;
	wild["ambient_occlusion_power"] = 0.0;
	CanvasLightingEnvironment2D clamped = CanvasLightingEnvironment2D::from_dictionary(wild);
	CHECK(clamped.ambient_occlusion_radius == doctest::Approx(0.0f));
	CHECK(clamped.ambient_occlusion_intensity == doctest::Approx(1.0f));
	CHECK(clamped.ambient_occlusion_power > 0.0f);
}

TEST_CASE("[LightingEnvironment2D] The global illumination keys: defaults, values and clamps") {
	CanvasLightingEnvironment2D defaults;
	CHECK_FALSE(defaults.gi_enabled);
	CHECK(defaults.gi_bounce_strength == doctest::Approx(1.0f));
	CHECK(defaults.gi_item_mask == 1);

	Dictionary settings;
	settings["gi_enabled"] = true;
	settings["gi_bounce_strength"] = 0.5;
	settings["gi_item_mask"] = 6;
	CanvasLightingEnvironment2D env = CanvasLightingEnvironment2D::from_dictionary(settings);
	CHECK(env.gi_enabled);
	CHECK(env.gi_bounce_strength == doctest::Approx(0.5f));
	CHECK(env.gi_item_mask == 6);
	CHECK(env != defaults);

	Dictionary wild;
	wild["gi_bounce_strength"] = -3.0;
	CHECK(CanvasLightingEnvironment2D::from_dictionary(wild).gi_bounce_strength == doctest::Approx(0.0f));
}

TEST_CASE("[SceneTree][LightingEnvironment2D][CanvasItem] The global illumination properties of the nodes") {
	LightingEnvironment2D *env = memnew(LightingEnvironment2D);
	CHECK_FALSE(env->is_gi_enabled());
	CHECK(env->get_gi_bounce_strength() == doctest::Approx(1.0f));
	CHECK(env->get_gi_item_mask() == 1);
	CHECK(env->get_configuration_warnings().size() == 1); // It enables nothing yet.
	env->set_gi_enabled(true);
	env->set_gi_bounce_strength(-2.0f);
	env->set_gi_item_mask(3);
	CHECK(env->is_gi_enabled());
	CHECK(env->get_gi_bounce_strength() == doctest::Approx(0.0f));
	CHECK(env->get_gi_item_mask() == 3);
	CHECK(env->get_configuration_warnings().is_empty());
	memdelete(env);

	Node2D *item = memnew(Node2D);
	CHECK(item->get_gi_mode() == CanvasItem::GI_MODE_NONE);
	CHECK(item->get_gi_emission_energy() == doctest::Approx(1.0f));
	CHECK(item->is_gi_emit_color());
	item->set_gi_mode(CanvasItem::GI_MODE_BOTH);
	item->set_gi_emission_energy(-1.0f);
	item->set_gi_emit_color(false);
	CHECK(item->get_gi_mode() == CanvasItem::GI_MODE_BOTH);
	CHECK(item->get_gi_emission_energy() == doctest::Approx(0.0f));
	CHECK_FALSE(item->is_gi_emit_color());
	memdelete(item);
}

TEST_CASE("[LightingEnvironment2D] A volumetric beam is lit by its light alone") {
	typedef RendererCanvasRender::Item Item;
	typedef RendererCanvasRender::Light Light;

	Light own;
	own.render_index_cache = 3;
	own.item_mask = 2; // The beam's item mask (1) shares no bit with it.
	own.z_min = 500; // And its z is outside the light's range.
	own.z_max = 600;
	own.rect_cache = Rect2(-64, -64, 128, 128);
	Light other;
	other.render_index_cache = 1;
	other.rect_cache = Rect2(-64, -64, 128, 128);
	other.next_ptr = &own;
	Light *head = &other;

	Item beam;
	beam.global_rect_cache = Rect2(0, 0, 100, 100);
	beam.z_final = 0;
	beam.beam_light = &own;

	uint8_t index[CanvasLighting2D::MAX_ITEM_LIGHTS];
	uint16_t shadow_mask = 0;
	uint32_t candidates = 0;
	uint32_t count = CanvasLighting2D::select_item_lights(&beam, head, CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, CanvasLighting2D::MAX_ITEM_LIGHTS, index, shadow_mask, candidates);
	CHECK(count == 1);
	CHECK(candidates == 1);
	CHECK(index[0] == 3);
	CHECK(shadow_mask == 1);

	// An item of the same place that is not a beam: the masks and the z range keep the light out, the other light is used.
	Item plain;
	plain.global_rect_cache = beam.global_rect_cache;
	plain.z_final = 0;
	count = CanvasLighting2D::select_item_lights(&plain, head, CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, CanvasLighting2D::MAX_ITEM_LIGHTS, index, shadow_mask, candidates);
	CHECK(count == 1);
	CHECK(index[0] == 1);

	// A beam whose light is not among the canvas's lights draws none.
	Light stranger;
	stranger.render_index_cache = 5;
	beam.beam_light = &stranger;
	count = CanvasLighting2D::select_item_lights(&beam, head, CanvasLighting2D::LIGHT_SELECTION_IMPORTANCE, CanvasLighting2D::MAX_ITEM_LIGHTS, index, shadow_mask, candidates);
	CHECK(count == 0);

	// No directional light touches a beam, whatever the setting, and an ordinary item is not excluded from any.
	CanvasLighting2D::FrameState state;
	state.begin();
	CHECK((state.directional_exclude_bits(&beam) >> CanvasLighting2D::DIRECTIONAL_EXCLUDE_SHIFT) == 0xFFu);
	CHECK(state.directional_exclude_bits(&plain) == 0);
}

TEST_CASE("[SceneTree][LightingEnvironment2D] The first environment of a viewport is the active one") {
	Window *root = SceneTree::get_singleton()->get_root();
	LightingEnvironment2D *first = memnew(LightingEnvironment2D);
	LightingEnvironment2D *second = memnew(LightingEnvironment2D);
	first->set_name("First");
	second->set_name("Second");
	second->set_ambient_occlusion_enabled(true);

	CHECK(LightingEnvironment2D::get_active(first) == nullptr); // Not in a tree.
	CHECK(first->get_configuration_warnings().size() == 1); // It enables nothing.
	CHECK(second->get_configuration_warnings().is_empty());

	root->add_child(first);
	root->add_child(second);
	CHECK(LightingEnvironment2D::get_active(first) == first);
	CHECK(LightingEnvironment2D::get_active(second) == first);
	CHECK(first->get_configuration_warnings().size() == 1);
	// The second warns that it has no effect.
	CHECK(second->get_configuration_warnings().size() == 1);

	root->remove_child(first);
	CHECK(LightingEnvironment2D::get_active(second) == second);
	CHECK(second->get_configuration_warnings().is_empty());

	root->remove_child(second);
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][LightingEnvironment2D] Properties clamp and read back") {
	LightingEnvironment2D *env = memnew(LightingEnvironment2D);
	env->set_ambient_occlusion_intensity(3.0);
	CHECK(env->get_ambient_occlusion_intensity() == doctest::Approx(1.0f));
	env->set_ambient_occlusion_radius(-1.0);
	CHECK(env->get_ambient_occlusion_radius() == doctest::Approx(0.0f));
	env->set_ambient_occlusion_power(0.0);
	CHECK(env->get_ambient_occlusion_power() > 0.0f);
	env->set_volumetric_dust_strength(2.0);
	CHECK(env->get_volumetric_dust_strength() == doctest::Approx(1.0f));
	env->set_volumetric_dust_scale(0.0);
	CHECK(env->get_volumetric_dust_scale() >= 1.0f);
	CHECK(env->get_dust().texture.is_null());
	CHECK(env->get_dust().strength == doctest::Approx(0.0f)); // No texture, no dust.
	memdelete(env);
}

TEST_CASE("[SceneTree][LightingEnvironment2D] A PointLight2D takes a volumetric intensity of 0 or more") {
	PointLight2D *light = memnew(PointLight2D);
	CHECK(light->get_volumetric_intensity() == doctest::Approx(0.0f));
	light->set_volumetric_intensity(2.5);
	CHECK(light->get_volumetric_intensity() == doctest::Approx(2.5f));
	light->set_volumetric_intensity(-1.0);
	CHECK(light->get_volumetric_intensity() == doctest::Approx(0.0f));
	memdelete(light);
}

TEST_CASE("[SceneTree][LightingEnvironment2D] A PointLight2D's beam follows its energy only when volumetric_use_energy is on") {
	PointLight2D *light = memnew(PointLight2D);
	light->set_shape(PointLight2D::SHAPE_RADIAL); // A shaped light needs no texture to have a beam.

	// The default is off, so a scene made before the property reads as it did.
	CHECK_FALSE(light->get_volumetric_use_energy());
	CHECK(ClassDB::class_get_default_property_value("PointLight2D", "volumetric_use_energy") == Variant(false));

	// No intensity, no beam; the property is kept anyway.
	light->set_volumetric_use_energy(true);
	CHECK(light->get_volumetric_use_energy());
	CHECK(light->get_beam() == nullptr);
	light->set_volumetric_use_energy(false);

	// A beam made while it is off does not use the energy; turning it on reaches the beam, and so does turning it off.
	light->set_volumetric_intensity(1.0);
	REQUIRE(light->get_beam() != nullptr);
	CHECK_FALSE(light->get_beam()->get_use_energy());
	light->set_volumetric_use_energy(true);
	REQUIRE(light->get_beam() != nullptr);
	CHECK(light->get_beam()->get_use_energy());
	light->set_volumetric_use_energy(false);
	CHECK_FALSE(light->get_beam()->get_use_energy());

	// The beam reads the energy from its light as it renders, so changing the energy keeps the setting and leaves the beam alone.
	light->set_volumetric_use_energy(true);
	light->set_energy(3.0);
	REQUIRE(light->get_beam() != nullptr);
	CHECK(light->get_beam()->get_use_energy());
	CHECK(light->get_energy() == doctest::Approx(3.0f));

	// A beam made after the property was set starts with it.
	light->set_volumetric_intensity(0.0);
	CHECK(light->get_beam() == nullptr);
	light->set_volumetric_intensity(0.5);
	REQUIRE(light->get_beam() != nullptr);
	CHECK(light->get_beam()->get_use_energy());

	// It is a property of the class.
	CHECK(light->get("volumetric_use_energy") == Variant(true));
	light->set("volumetric_use_energy", false);
	CHECK_FALSE(light->get_volumetric_use_energy());
	memdelete(light);
}

// Ambient occlusion belongs to the canvases that hold occluders (board task 602): the cull asks each canvas before it renders it, so a
// HUD on its own CanvasLayer takes none. The pixels are checked by webgpu_tests/lighting_2d (ao_hud); this is the question the cull asks.
TEST_CASE("[SceneTree][LightingEnvironment2D] A canvas takes ambient occlusion only with an enabled SDF occluder of its own") {
	Window *root = SceneTree::get_singleton()->get_root();

	auto make_occluder = [](bool p_sdf_collision) {
		LightOccluder2D *occluder = memnew(LightOccluder2D);
		Ref<OccluderPolygon2D> polygon;
		polygon.instantiate();
		Vector<Vector2> points;
		points.push_back(Vector2(0, 0));
		points.push_back(Vector2(16, 0));
		points.push_back(Vector2(16, 16));
		polygon->set_polygon(points);
		occluder->set_occluder_polygon(polygon);
		occluder->set_as_sdf_collision(p_sdf_collision);
		return occluder;
	};

	// The world's occluder is on the viewport's own canvas, the HUD is a CanvasLayer with a canvas of its own.
	LightOccluder2D *world_occluder = make_occluder(true);
	root->add_child(world_occluder);
	CanvasLayer *hud = memnew(CanvasLayer);
	hud->set_layer(1);
	root->add_child(hud);
	Node2D *hud_item = memnew(Node2D);
	hud->add_child(hud_item);

	const RID world_canvas = world_occluder->get_canvas();
	const RID hud_canvas = hud->get_canvas();
	CHECK(world_canvas != hud_canvas);
	CHECK_MESSAGE(RSG::canvas->canvas_has_sdf_occluders(world_canvas), "The canvas of the occluder takes it.");
	CHECK_MESSAGE(!RSG::canvas->canvas_has_sdf_occluders(hud_canvas), "A HUD layer with no occluder takes no ambient occlusion.");

	// An occluder that is not in the SDF does not count.
	LightOccluder2D *light_only = make_occluder(false);
	hud->add_child(light_only);
	CHECK_MESSAGE(!RSG::canvas->canvas_has_sdf_occluders(hud_canvas), "An occluder with sdf_collision off does not make the layer take it.");

	// A hidden occluder is disabled and does not count either.
	LightOccluder2D *hud_occluder = make_occluder(true);
	hud->add_child(hud_occluder);
	CHECK_MESSAGE(RSG::canvas->canvas_has_sdf_occluders(hud_canvas), "A layer with an occluder in the SDF takes it.");
	hud_occluder->hide();
	CHECK_MESSAGE(!RSG::canvas->canvas_has_sdf_occluders(hud_canvas), "A disabled occluder does not make the layer take it.");
	hud_occluder->show();
	CHECK(RSG::canvas->canvas_has_sdf_occluders(hud_canvas));
	hud_occluder->set_as_sdf_collision(false);
	CHECK_MESSAGE(!RSG::canvas->canvas_has_sdf_occluders(hud_canvas), "Turning sdf_collision off takes it away again.");

	root->remove_child(world_occluder);
	root->remove_child(hud);
	memdelete(world_occluder);
	memdelete(hud);
}

} // namespace TestLightingEnvironment2D
