/**************************************************************************/
/*  test_canvas_item_motion.cpp                                           */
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

TEST_FORCE_LINK(test_canvas_item_motion)

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "scene/2d/camera_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/gui/box_container.h"
#include "scene/gui/control.h"
#include "scene/main/camera_knocks.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED

namespace TestCanvasItemMotion {

static Dictionary options(const String &p_key = String(), const Variant &p_value = Variant(), const String &p_key_2 = String(), const Variant &p_value_2 = Variant()) {
	Dictionary d;
	d["duration"] = 1000;
	d["easing"] = "linear";
	if (!p_key.is_empty()) {
		d[p_key] = p_value;
	}
	if (!p_key_2.is_empty()) {
		d[p_key_2] = p_value_2;
	}
	return d;
}

static CanvasLayer *pictures() {
	Window *root = SceneTree::get_singleton()->get_root();
	MessageQueue::get_singleton()->flush();
	for (int i = 0; i < root->get_child_count(true); i++) {
		CanvasLayer *layer = Object::cast_to<CanvasLayer>(root->get_child(i, true));
		if (layer && layer->get_layer() == 1000) {
			return layer;
		}
	}
	return nullptr;
}

static Vector<Vector2> shown_pictures() {
	Vector<Vector2> out;
	CanvasLayer *layer = pictures();
	for (int i = 0; layer && i < layer->get_child_count(); i++) {
		Node2D *holder = Object::cast_to<Node2D>(layer->get_child(i));
		if (holder->is_visible() && !holder->is_queued_for_deletion()) {
			out.push_back(holder->get_position());
		}
	}
	return out;
}

TEST_CASE("[SceneTree][CanvasItemMotion] A Node2D moves to a target that moves meanwhile, through both parents' transforms") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *parent = memnew(Node2D);
	parent->set_position(Vector2(100, 0));
	parent->set_scale(Vector2(2, 2));
	Node2D *node = memnew(Node2D);
	Node2D *target = memnew(Node2D);
	root->add_child(parent);
	parent->add_child(node);
	root->add_child(target);
	target->set_position(Vector2(300, 100));

	Ref<CanvasItemMotion> motion = node->translate_to(target, options("scale", 0.5, "opacity", 0.0));
	REQUIRE(motion.is_valid());
	SIGNAL_WATCH(*motion, "finished");
	CanvasItemMotion::process_all(0.5);
	CHECK(node->get_global_position().is_equal_approx(Vector2(200, 50)));
	CHECK(node->get_scale().is_equal_approx(Vector2(0.75, 0.75)));
	CHECK(node->get_modulate().a == doctest::Approx(0.5));
	CHECK(motion->get_progress() == doctest::Approx(0.5));
	target->set_position(Vector2(300, 300));
	CanvasItemMotion::process_all(0.25);
	CHECK(node->get_global_position().is_equal_approx(Vector2(250, 225)));
	SIGNAL_CHECK_FALSE("finished");

	SUBCASE("It arrives, and says so") {
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_global_position().is_equal_approx(Vector2(300, 300)));
		CHECK_FALSE(motion->is_running());
		SIGNAL_CHECK("finished", { { true } });
	}
	SUBCASE("finish() arrives at once") {
		motion->finish();
		CHECK(node->get_global_position().is_equal_approx(Vector2(300, 300)));
		SIGNAL_CHECK("finished", { { true } });
	}
	SUBCASE("cancel() puts everything back") {
		motion->cancel();
		CHECK(node->get_position().is_equal_approx(Vector2()));
		CHECK(node->get_scale().is_equal_approx(Vector2(1, 1)));
		CHECK(node->get_modulate().a == doctest::Approx(1));
		SIGNAL_CHECK("finished", { { false } });
	}
	SUBCASE("A target that goes away is where it last was") {
		memdelete(target);
		target = nullptr;
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_global_position().is_equal_approx(Vector2(300, 300)));
		SIGNAL_CHECK("finished", { { true } });
	}
	SUBCASE("The thing itself goes away") {
		memdelete(node);
		CanvasItemMotion::process_all(0.1);
		SIGNAL_CHECK("finished", { { false } });
	}
	SIGNAL_UNWATCH(*motion, "finished");
	memdelete(parent);
	if (target) {
		memdelete(target);
	}
}

TEST_CASE("[SceneTree][CanvasItemMotion] Options: delay, arc, easing, positions, and mistakes") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *node = memnew(Node2D);
	root->add_child(node);

	SUBCASE("A delay in text, and an arc that bends up both ways") {
		node->translate_to(Vector2(200, 0), options("arc", 40, "delay", "500ms"));
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2()));
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2(100, -40)));
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2(200, 0)));
		node->translate_to(Vector2(0, 0), options("arc", 40));
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2(100, -40)));
	}
	SUBCASE("Easings") {
		const char *slow_start[] = { "ease-in", "ease-in-quad", "cubic-bezier(0.42, 0, 1, 1)" };
		for (const char *easing : slow_start) {
			node->set_position(Vector2());
			Ref<CanvasItemMotion> motion = node->translate_to(Vector2(100, 0), options("easing", easing));
			CanvasItemMotion::process_all(0.5);
			CHECK(node->get_position().x > 15);
			CHECK(node->get_position().x < 35);
			motion->cancel();
		}
		Ref<CanvasItemMotion> motion = node->translate_to(Vector2(100, 0), options("easing", "ease-out-back"));
		CanvasItemMotion::process_all(0.6);
		CHECK(node->get_position().x > 100);
		motion->finish();
		CHECK(node->get_position().is_equal_approx(Vector2(100, 0)));
	}
	SUBCASE("What cannot be done") {
		ERR_PRINT_OFF;
		CHECK(node->translate_to(Vector2(1, 1), options("easing", "fast")).is_null());
		CHECK(node->translate_to(Vector2(1, 1), options("duration", "quick")).is_null());
		CHECK(node->translate_to("there").is_null());
		CHECK(node->translate_to(Variant((Object *)nullptr)).is_null());
		Node2D *outside = memnew(Node2D);
		CHECK(node->translate_to(outside).is_null());
		CHECK(outside->translate_to(node).is_null());
		memdelete(outside);
		ERR_PRINT_ON;
	}
	SUBCASE("It waits while its node is paused") {
		node->translate_to(Vector2(100, 0), options());
		SceneTree::get_singleton()->set_pause(true);
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2()));
		SceneTree::get_singleton()->set_pause(false);
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_position().is_equal_approx(Vector2(50, 0)));
	}
	memdelete(node);
	CanvasItemMotion::process_all(0);
}

TEST_CASE("[SceneTree][CanvasItemMotion] A Control: free, and placed by a container") {
	Window *root = SceneTree::get_singleton()->get_root();
	HBoxContainer *box = memnew(HBoxContainer);
	box->set_position(Vector2(10, 10));
	Control *a = memnew(Control);
	a->set_custom_minimum_size(Vector2(40, 40));
	Control *b = memnew(Control);
	b->set_custom_minimum_size(Vector2(40, 40));
	box->add_child(a);
	box->add_child(b);
	root->add_child(box);
	Control *free_one = memnew(Control);
	free_one->set_size(Vector2(20, 20));
	root->add_child(free_one);
	SceneTree::get_singleton()->process(0);

	a->translate_to(free_one, options());
	free_one->set_position(Vector2(190, 90)); // its middle: 200, 100
	CanvasItemMotion::process_all(1);
	Vector2 middle;
	REQUIRE(CanvasItemMotion::get_window_position(a, nullptr, middle));
	CHECK(middle.is_equal_approx(Vector2(200, 100)));
	const Vector2 place = b->get_position();
	box->notification(Container::NOTIFICATION_SORT_CHILDREN);
	SceneTree::get_singleton()->process(0);
	CHECK(b->get_position().is_equal_approx(place)); // Its neighbour has not moved up.
	REQUIRE(CanvasItemMotion::get_window_position(a, nullptr, middle));
	CHECK(middle.is_equal_approx(Vector2(200, 100))); // Sorting the container does not undo it.

	free_one->translate_to(Vector2(50, 60), options("scale", 2.0));
	CanvasItemMotion::process_all(1);
	REQUIRE(CanvasItemMotion::get_window_position(free_one, nullptr, middle));
	CHECK(middle.is_equal_approx(Vector2(50, 60)));
	memdelete(free_one);
	memdelete(box);
	CanvasItemMotion::process_all(0);
}

TEST_CASE("[SceneTree][CanvasItemMotion] Copies: above everything, staggered, and the original stays") {
	Window *root = SceneTree::get_singleton()->get_root();
	CanvasLayer *hud = memnew(CanvasLayer);
	hud->set_layer(20);
	Control *counter = memnew(Control);
	counter->set_position(Vector2(290, 90));
	counter->set_size(Vector2(20, 20));
	hud->add_child(counter);
	Sprite2D *coin = memnew(Sprite2D);
	root->add_child(hud);
	root->add_child(coin);

	Dictionary o = options("count", 3, "stagger", 500);
	o["spread"] = 30.0;
	Ref<CanvasItemMotion> motion = coin->translate_to(counter, o);
	SIGNAL_WATCH(*motion, "landed");
	SIGNAL_WATCH(*motion, "finished");
	CHECK(shown_pictures().size() == 1); // The others have not set out.
	CHECK(shown_pictures()[0].is_equal_approx(Vector2()));
	CanvasItemMotion::process_all(0.5);
	CHECK(shown_pictures().size() == 2);
	CHECK(shown_pictures()[0].distance_to(Vector2(150, 50)) <= 30.01);
	CHECK(coin->get_position() == Vector2());
	memdelete(coin); // Sold and gone: its pictures fly on.
	CanvasItemMotion::process_all(0.5);
	SIGNAL_CHECK("landed", { { 0 } });
	CHECK(shown_pictures().size() == 2);
	CanvasItemMotion::process_all(1);
	Array later = { { 1 }, { 2 } };
	SIGNAL_CHECK("landed", later);
	SIGNAL_CHECK("finished", { { true } });
	SceneTree::get_singleton()->process(0);
	CHECK(pictures()->get_child_count() == 0);
	SIGNAL_UNWATCH(*motion, "landed");
	SIGNAL_UNWATCH(*motion, "finished");
	memdelete(hud);
}

static Dictionary tilt(real_t p_t, real_t p_strength, const Vector2 &p_direction) {
	Dictionary d;
	d["rotation"] = p_t * p_strength;
	return d;
}

TEST_CASE("[SceneTree][CanvasItemMotion] Effects change what is drawn and no property") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *node = memnew(Node2D);
	node->set_position(Vector2(10, 20));
	node->set_rotation(1);
	root->add_child(node);
	Transform2D mine = node->get_transform();

	SUBCASE("Bounce goes up and comes back, twice at once too") {
		Ref<CanvasItemMotion> first = node->play_effect("bounce", options());
		CanvasItemMotion::process_all(0.31);
		CHECK(node->get_transform() == mine);
		CHECK(node->get_drawn_transform_for_test().get_origin().is_equal_approx(Vector2(10, 10)));
		for (int i = 0; i < 12; i++) {
			node->play_effect("bounce", options()); // Starts over: not twelve times as high.
		}
		CHECK_FALSE(first->is_running());
		CanvasItemMotion::process_all(0.31);
		CHECK(node->get_drawn_transform_for_test().get_origin().is_equal_approx(Vector2(10, 10)));
		node->set_position(Vector2(50, 20)); // It may move meanwhile.
		CHECK(node->get_drawn_transform_for_test().get_origin().is_equal_approx(Vector2(50, 10)));
		CanvasItemMotion::process_all(2);
		CHECK(node->get_drawn_transform_for_test() == node->get_transform());
		CHECK_FALSE(first->is_running());
	}
	SUBCASE("Repeated until cancelled") {
		Ref<CanvasItemMotion> motion = node->play_effect("pulse", options("repeat", 0));
		CanvasItemMotion::process_all(100.5);
		CHECK(node->get_drawn_transform_for_test().get_scale().x == doctest::Approx(1.1));
		motion->cancel();
		CHECK(node->get_drawn_transform_for_test().is_equal_approx(mine));
	}
	SUBCASE("The game's own, and one that does not exist") {
		CanvasItemMotion::register_effect("tilt", callable_mp_static(&tilt));
		node->play_effect("tilt", options("strength", 2.0));
		CanvasItemMotion::process_all(0.5);
		CHECK(node->get_drawn_transform_for_test().get_rotation() == doctest::Approx(2.0));
		CHECK(node->get_rotation() == doctest::Approx(1.0));
		CanvasItemMotion::unregister_effect("tilt");
		ERR_PRINT_OFF;
		CHECK(node->play_effect("tilt").is_null());
		ERR_PRINT_ON;
	}
	SUBCASE("A Control, round its middle") {
		Control *control = memnew(Control);
		control->set_size(Vector2(100, 100));
		root->add_child(control);
		control->play_effect("pulse", options());
		CanvasItemMotion::process_all(0.5);
		CHECK(control->get_drawn_transform_for_test().xform(Vector2(50, 50)).is_equal_approx(Vector2(50, 50)));
		CHECK(control->get_drawn_transform_for_test().get_scale().x == doctest::Approx(1.1));
		memdelete(control); // Gone halfway.
		CanvasItemMotion::process_all(0.1);
	}
	memdelete(node);
	CanvasItemMotion::process_all(0);
}

TEST_CASE("[SceneTree][CameraShake] Knocks add up to a limit, die away, and follow the player's setting") {
	CameraKnocks one, many;
	one.add(10, 1);
	for (int i = 0; i < 10; i++) {
		many.add(10, 1);
	}
	real_t most_one = 0, most_many = 0;
	for (int i = 0; i < 50; i++) {
		most_one = MAX(most_one, Math::abs(one.step(0.005).x));
		most_many = MAX(most_many, Math::abs(many.step(0.005).x));
	}
	CHECK(most_one > 3);
	CHECK(most_one <= 10);
	CHECK(most_many > 10);
	CHECK(most_many <= 20);
	(void)one.step(1);
	CHECK_FALSE(one.is_active());
	CHECK(one.get_value() == Vector3());

	CameraKnocks::set_player_scale(0, true);
	many.add(10, 1);
	(void)many.step(0.05);
	CHECK(many.get_value() == Vector3());
	CameraKnocks::set_player_scale(1, false);
}

TEST_CASE("[SceneTree][CameraShake] Camera2D.shake moves the view and no property") {
	SceneTree *tree = SceneTree::get_singleton();
	Camera2D *camera = memnew(Camera2D);
	tree->get_root()->add_child(camera);
	camera->make_current();
	tree->process(0.016);
	const Transform2D still = tree->get_root()->get_canvas_transform();
	camera->shake(20, 0.3);
	real_t most = 0;
	for (int i = 0; i < 10; i++) {
		tree->process(0.016);
		most = MAX(most, tree->get_root()->get_canvas_transform().get_origin().distance_to(still.get_origin()));
	}
	CHECK(most > 2);
	CHECK(most < 30);
	CHECK(camera->get_offset() == Vector2());
	for (int i = 0; i < 20; i++) {
		tree->process(0.016);
	}
	CHECK_FALSE(camera->is_shaking());
	CHECK(tree->get_root()->get_canvas_transform() == still);
	memdelete(camera);
}

TEST_CASE("[SceneTree][HitStop] Two that overlap end in their own time, and time_scale stays the game's") {
	SceneTree *tree = SceneTree::get_singleton();
	Engine *engine = Engine::get_singleton();
	engine->set_time_scale(0.5);
	tree->hit_stop(0.1, 0.0);
	tree->hit_stop(0.3, 0.2);
	CHECK(engine->get_effective_time_scale() == doctest::Approx(0));
	CHECK(engine->get_time_scale() == doctest::Approx(0.5));
	tree->process_hit_stops_for_test(0.2);
	CHECK(engine->get_effective_time_scale() == doctest::Approx(0.1));
	CHECK(tree->is_hit_stopped());
	tree->process_hit_stops_for_test(0.2);
	CHECK(engine->get_effective_time_scale() == doctest::Approx(0.5));
	CHECK_FALSE(tree->is_hit_stopped());
	engine->set_time_scale(1);
}

TEST_CASE("[SceneTree][CameraShake] A script's shake duration is milliseconds, or a string with a unit") {
	SceneTree *tree = SceneTree::get_singleton();
	Camera2D *camera = memnew(Camera2D);
	tree->get_root()->add_child(camera);
	camera->make_current();
	for (const Variant &duration : { Variant(300), Variant("0.3s") }) {
		camera->call("shake", 20, duration);
		tree->process(0.016);
		CHECK(camera->is_shaking());
		for (int i = 0; i < 30; i++) {
			tree->process(0.016);
		}
		CHECK_FALSE(camera->is_shaking());
	}
#ifndef _3D_DISABLED
	Camera3D *camera_3d = memnew(Camera3D);
	tree->get_root()->add_child(camera_3d);
	camera_3d->call("shake", 1, 300);
	tree->process(0.016);
	CHECK(camera_3d->is_shaking());
	for (int i = 0; i < 30; i++) {
		tree->process(0.016);
	}
	CHECK_FALSE(camera_3d->is_shaking());
	memdelete(camera_3d);
#endif
	memdelete(camera);
}

TEST_CASE("[SceneTree][HitStop] A script's duration is milliseconds, or a string with a unit") {
	SceneTree *tree = SceneTree::get_singleton();
	for (const Variant &duration : { Variant(100), Variant("0.1s") }) {
		tree->call("hit_stop", duration, 0.0);
		tree->process_hit_stops_for_test(0.05);
		CHECK(tree->is_hit_stopped());
		tree->process_hit_stops_for_test(0.1);
		CHECK_FALSE(tree->is_hit_stopped());
	}
}

} // namespace TestCanvasItemMotion
