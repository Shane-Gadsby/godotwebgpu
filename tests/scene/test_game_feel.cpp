/**************************************************************************/
/*  test_game_feel.cpp                                                    */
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

TEST_FORCE_LINK(test_game_feel)

#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/animation/floating_text.h"
#include "scene/gui/button.h"
#include "scene/gui/spotlight.h"
#include "scene/main/player_settings.h"
#include "scene/main/scene_transition.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // IWYU pragma: keep. Needed for MODULE_TEXT_SERVER_FB_ENABLED and MODULE_TEXT_SERVER_ADV_ENABLED definitions.

namespace TestGameFeel {

static Dictionary dict(std::initializer_list<KeyValue<String, Variant>> p_items) {
	Dictionary d;
	for (const KeyValue<String, Variant> &item : p_items) {
		d[item.key] = item.value;
	}
	return d;
}

TEST_CASE("[SceneTree][FloatingText] Rises from its place, stays over it, and is gone") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *node = memnew(Node2D);
	node->set_position(Vector2(100, 100));
	root->add_child(node);
	FloatingText::pop("5", node, dict({ { "duration", 1000 }, { "distance", 40 } }));
	SceneTree::get_singleton()->process(0);
	FloatingTextLayer *layer = FloatingTextLayer::get_for(root);
	REQUIRE(layer->get_word_count() == 1);
	CHECK(layer->get_word(0).last.is_equal_approx(Vector2(100, 100)));

	// The camera moves: the words stay in the world.
	root->set_canvas_transform(Transform2D(0, Vector2(30, 0)));
	FloatingText::process_all(0.5);
	CHECK(layer->get_word(0).last.is_equal_approx(Vector2(130, 100)));
	real_t scale, alpha;
	CHECK(FloatingTextLayer::get_motion(layer->get_word(0), scale, alpha).y == doctest::Approx(-35)); // 1 - 0.5 cubed of 40
	root->set_canvas_transform(Transform2D());

	// Another at the same place is put above it, one elsewhere is not.
	FloatingText::process_all(0);
	FloatingText::pop("6", Vector2(100, 65));
	FloatingText::pop("7", Vector2(400, 65));
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
	// Without a text server (the minimal template) a word has no size, so nothing overlaps.
	CHECK(layer->get_word(1).offset.y < 0);
#endif
	CHECK(layer->get_word(2).offset.y == 0);

	memdelete(node); // Where it was is kept.
	FloatingText::process_all(0.2);
	CHECK(layer->get_word_count() == 3);
	FloatingText::process_all(0.4);
	CHECK(layer->get_word_count() == 2);
	for (int i = 0; i < 1000; i++) {
		FloatingText::pop("x", Vector2(i, 0));
	}
	CHECK(layer->get_word_count() == 400);
	FloatingText::set_style("big", dict({ { "font_size", 60 } }));
	FloatingText::clear();
	FloatingText::pop("x", Vector2(), dict({ { "style", "big" } }));
	FloatingText::pop("x", Vector2(300, 300));
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
	CHECK(layer->get_word(0).size.y > layer->get_word(1).size.y * 1.8);
#endif
	FloatingText::clear();
	CHECK(layer->get_word_count() == 0);
}

TEST_CASE("[SceneTree][SceneTransition] Covers, changes the scene, uncovers, and blocks input meanwhile") {
	SceneTree *tree = SceneTree::get_singleton();
	Window *root = tree->get_root();
	Node *old_scene = memnew(Node);
	old_scene->set_name("Old");
	root->add_child(old_scene);
	tree->set_current_scene(old_scene);
	Node *made = memnew(Node);
	made->set_name("New");
	Ref<PackedScene> packed;
	packed.instantiate();
	packed->pack(made);
	memdelete(made);

	tree->set_pause(true);
	Ref<SceneTransition> transition = SceneTransition::start(tree, packed, dict({ { "duration", 100 }, { "unpause", true }, { "effect", "circle" } }));
	REQUIRE(transition.is_valid());
	SIGNAL_WATCH(*transition, "covered");
	SIGNAL_WATCH(*transition, "finished");
	CHECK(root->is_input_disabled());
	ERR_PRINT_OFF;
	CHECK(SceneTransition::start(tree, packed, Dictionary()).is_null()); // One at a time.
	ERR_PRINT_ON;
	SceneTransition::process_all(0.05);
	CHECK(tree->get_current_scene() == old_scene);
	SIGNAL_CHECK_FALSE("covered");
	SceneTransition::process_all(0.05);
	SIGNAL_CHECK("covered", { {} });
	SceneTransition::process_all(0.01);
	tree->process(0); // Where the tree changes the scene.
	REQUIRE(tree->get_current_scene());
	CHECK(tree->get_current_scene()->get_name() == "New");
	CHECK_FALSE(tree->is_paused());
	CHECK(root->is_input_disabled()); // Not before it can be seen.
	int frames = 0;
	while (transition->is_running() && frames++ < 100) {
		SceneTransition::process_all(0.02);
		if (transition->get_phase() == SceneTransition::PHASE_UNCOVERING) {
			CHECK_FALSE(root->is_input_disabled());
		}
	}
	SIGNAL_CHECK("finished", { { true } });
	CHECK(frames > 5);
	CHECK(SceneTransition::get_current().is_null());
	SIGNAL_UNWATCH(*transition, "covered");
	SIGNAL_UNWATCH(*transition, "finished");
	ERR_PRINT_OFF;
	CHECK(SceneTransition::start(tree, "res://no/such.tscn", Dictionary()).is_null());
	ERR_PRINT_ON;
	CHECK_FALSE(root->is_input_disabled());
	Node *scene = tree->get_current_scene();
	tree->set_current_scene(nullptr);
	memdelete(scene);
}

TEST_CASE("[SceneTransition] The built-in effects cover what they should") {
	const Vector2 size(300, 200);
	// How much of a point the triangles cover, and that no two of them do.
	auto covered = [](const SceneTransition::Cover &p_cover, const Vector2 &p_at) {
		real_t alpha = 0;
		int hits = 0;
		for (int i = 0; i < p_cover.indices.size(); i += 3) {
			const Vector2 a = p_cover.points[p_cover.indices[i]], b = p_cover.points[p_cover.indices[i + 1]], c = p_cover.points[p_cover.indices[i + 2]];
			const real_t area = (b - a).cross(c - a);
			const real_t v = (p_at - a).cross(c - a) / area, w = (b - a).cross(p_at - a) / area;
			if (Math::abs(area) > 1e-6 && v >= 0 && w >= 0 && v + w <= 1) {
				alpha = (1 - v - w) * p_cover.colors[p_cover.indices[i]].a + v * p_cover.colors[p_cover.indices[i + 1]].a + w * p_cover.colors[p_cover.indices[i + 2]].a;
				hits++;
			}
		}
		CHECK(hits <= 1);
		return alpha;
	};
	RandomPCG rng(3);
	SceneTransition::Cover cover;
	for (const SceneTransition::Effect effect : { SceneTransition::EFFECT_FADE, SceneTransition::EFFECT_WIPE, SceneTransition::EFFECT_CIRCLE }) {
		for (const Vector2 &direction : { Vector2(1, 0), Vector2(0, -1), Vector2(-0.6, 0.8) }) {
			for (const bool opening : { false, true }) {
				for (const real_t progress : { 0.0, 0.1, 0.5, 0.93, 1.0 }) {
					const Vector2 center(80, 150);
					SceneTransition::build_cover(effect, progress, opening, size, center, direction, Color(0, 0, 0), cover);
					CHECK(cover.indices.is_empty() == (progress == 0));
					for (int i = 0; i < 40; i++) {
						const Vector2 at = Vector2(rng.randf(), rng.randf()) * size;
						real_t inside = 0; // pixels from the edge into what is covered
						if (effect == SceneTransition::EFFECT_WIPE) {
							const real_t span = direction.abs().dot(size);
							const real_t along = (at - size * 0.5).dot(direction) + span * 0.5;
							inside = opening ? along - (1 - progress) * span : progress * span - along;
						} else if (effect == SceneTransition::EFFECT_CIRCLE) {
							inside = at.distance_to(center) - (1 - progress) * Vector2(220, 150).length();
						}
						const real_t alpha = covered(cover, at);
						if (progress == 0 || progress == 1) {
							CHECK(alpha == doctest::Approx(progress));
						} else if (effect == SceneTransition::EFFECT_FADE) {
							CHECK(alpha == doctest::Approx(progress));
						} else if (Math::abs(inside) > 5) {
							CHECK(alpha == doctest::Approx(inside > 0 ? 1 : 0));
						}
					}
				}
			}
		}
	}
}

TEST_CASE("[SceneTree][ParticleBurst] burst: above everything, in its place, and gone by itself") {
	Window *root = SceneTree::get_singleton()->get_root();
	Control *control = memnew(Control);
	control->set_position(Vector2(100, 50));
	control->set_size(Vector2(60, 40));
	root->add_child(control);
	for (const char *look : { "sparkle", "confetti", "puff", "coins" }) {
		CPUParticles2D *burst = Object::cast_to<CPUParticles2D>(control->burst(look, dict({ { "count", 10 }, { "duration", "200ms" } })));
		REQUIRE(burst);
		CHECK(burst->get_position().is_equal_approx(Vector2(130, 70)));
		CHECK(burst->get_amount() == 10);
		CHECK(burst->get_texture().is_valid());
		const ObjectID id = burst->get_instance_id();
		SceneTree::get_singleton()->process(0.1);
		CHECK(ObjectDB::get_instance(id));
		for (int i = 0; i < 4; i++) {
			SceneTree::get_singleton()->process(0.2);
		}
		CHECK_FALSE(ObjectDB::get_instance(id));
	}
	// A scene of the game's own, and one without particles.
	CPUParticles2D *own = memnew(CPUParticles2D);
	own->set_amount(3);
	Ref<PackedScene> packed;
	packed.instantiate();
	packed->pack(own);
	memdelete(own);
	CPUParticles2D *burst = Object::cast_to<CPUParticles2D>(control->burst(packed));
	REQUIRE(burst);
	CHECK(burst->get_amount() == 3);
	CHECK(burst->get_one_shot());
	memdelete(burst);
	ERR_PRINT_OFF;
	CHECK(control->burst("no_such") == nullptr);
	ERR_PRINT_ON;
	memdelete(control);
}

TEST_CASE("[SceneTree][Spotlight] Step by step, with a hole that follows and takes clicks, once for each player") {
	PlayerSettings *settings = PlayerSettings::get_singleton();
	PlayerSettings own;
	if (!settings) {
		settings = PlayerSettings::get_singleton();
	}
	Window *root = SceneTree::get_singleton()->get_root();
	Button *target = memnew(Button);
	target->set_position(Vector2(100, 50));
	target->set_size(Vector2(60, 40));
	root->add_child(target);
	Spotlight::forget("test");

	Array steps = { dict({ { "target", target }, { "text", "Press it" }, { "until", Signal(target, "pressed") } }), dict({ { "target", target }, { "text", "Well done" } }) };
	Ref<Spotlight> spotlight = Spotlight::start(steps, dict({ { "id", "test" } }));
	REQUIRE(spotlight.is_valid());
	SIGNAL_WATCH(*spotlight, "finished");
	SceneTree::get_singleton()->process(0);
	SpotlightOverlay *overlay = spotlight->get_overlay();
	REQUIRE(overlay);
	CHECK(overlay->get_hole() == Rect2(92, 42, 76, 56));
	CHECK_FALSE(overlay->has_point(Vector2(130, 70)));
	CHECK(overlay->has_point(Vector2(300, 70)));
	CHECK_FALSE(overlay->get_next_button()->is_visible());
	target->set_position(Vector2(200, 50));
	Spotlight::process_all(0.016);
	CHECK(overlay->get_hole() == Rect2(192, 42, 76, 56));
	CHECK(Rect2(Vector2(), overlay->get_size()).encloses(overlay->get_bubble()->get_rect()));
	CHECK_FALSE(overlay->get_bubble()->get_rect().intersects(overlay->get_hole()));

	target->emit_signal("pressed");
	CHECK(spotlight->get_step() == 0);
	Spotlight::process_all(0.016);
	CHECK(spotlight->get_step() == 1);
	Spotlight::process_all(0.016);
	CHECK(overlay->get_next_button()->is_visible());
	CHECK(overlay->get_next_button()->has_focus());
	CHECK(overlay->has_point(Vector2(230, 70))); // Only shown.
	SIGNAL_CHECK_FALSE("finished");
	overlay->get_next_button()->emit_signal("pressed");
	SIGNAL_CHECK("finished", { { true } });
	CHECK_FALSE(spotlight->is_running());
	SIGNAL_UNWATCH(*spotlight, "finished");
	CHECK(Spotlight::was_seen("test"));

	// Seen: nothing is shown, and it can be awaited all the same.
	spotlight = Spotlight::start(steps, dict({ { "id", "test" } }));
	SIGNAL_WATCH(*spotlight, "finished");
	CHECK(spotlight->get_overlay() == nullptr);
	SIGNAL_CHECK_FALSE("finished");
	Spotlight::process_all(0.016);
	SIGNAL_CHECK("finished", { { true } });
	SIGNAL_UNWATCH(*spotlight, "finished");
	Spotlight::forget("test");
	CHECK_FALSE(Spotlight::was_seen("test"));

	// Its target goes away: it goes on instead of pointing at nothing.
	spotlight = Spotlight::start({ dict({ { "target", target } }), dict({ { "text", "Bye" } }) });
	memdelete(target);
	Spotlight::process_all(0.016);
	CHECK(spotlight->get_step() == 1);
	spotlight->skip();
	SceneTree::get_singleton()->process(0);

	// A node is lit as large as what its children draw, the light keeps up with it, and the words stay next to it with a place to drag to.
	Node2D *walker = memnew(Node2D);
	Polygon2D *body = memnew(Polygon2D);
	body->set_polygon({ Vector2(-20, -40), Vector2(20, -40), Vector2(20, 40), Vector2(-20, 40) });
	walker->add_child(body);
	walker->set_position(Vector2(150, 400));
	root->add_child(walker);
	Node2D *place = memnew(Node2D);
	place->set_position(Vector2(900, 100));
	root->add_child(place);
	spotlight = Spotlight::start({ dict({ { "target", walker }, { "drag_to", place }, { "text", "Here" } }) });
	REQUIRE(spotlight.is_valid());
	overlay = spotlight->get_overlay();
	overlay->set_anchors_and_offsets_preset(Control::PRESET_TOP_LEFT); // (the test's window is a small one)
	overlay->set_size(Size2(1152, 648));
	for (int i = 0; i < 120; i++) {
		Spotlight::process_all(0.016);
	}
	CHECK(overlay->get_hole() == Rect2(122, 352, 56, 96));
	CHECK(overlay->get_drawn_hole().is_equal_approx(overlay->get_hole()));
	walker->set_position(Vector2(190, 390));
	Spotlight::process_all(0.016);
	CHECK(overlay->get_drawn_hole().get_center().distance_to(Vector2(190, 390)) < 0.1);
	const Rect2 words = overlay->get_bubble()->get_rect();
	CHECK_FALSE(words.intersects(overlay->get_hole()));
	CHECK(MIN(Math::abs(words.position.y - overlay->get_hole().get_end().y), Math::abs(words.get_end().y - overlay->get_hole().position.y)) < 40);
	spotlight->skip();
	memdelete(walker);
	memdelete(place);
	SceneTree::get_singleton()->process(0);
}

} // namespace TestGameFeel
