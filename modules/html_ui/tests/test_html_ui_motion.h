/**************************************************************************/
/*  test_html_ui_motion.h                                                 */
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

#include "scene/2d/camera_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_timing.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif

namespace TestHtmlUIMotion {

static HtmlView *make_view(const String &p_html, const Vector2 &p_position = Vector2(), Size2 p_size = Size2(400, 400)) {
	HtmlView *view = memnew(HtmlView);
	view->set_position(p_position);
	view->set_size(p_size);
	view->load_html_string("<style>body{margin:0}</style>" + p_html);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->update_now();
	view->process_frame_for_test(0.0);
	return view;
}

// HtmlElement's motions take milliseconds; CanvasItem's take seconds.
static Dictionary linear(double p_duration = 1000) {
	Dictionary d;
	d["duration"] = p_duration;
	d["easing"] = "linear";
	return d;
}

static Vector2 middle(HtmlView *p_view, const char *p_id) {
	return p_view->get_global_position() + p_view->get_element_by_id(p_id)->get_transformed_bounding_rect().get_center();
}

static const char *BOX = "<div id='box' style='position:absolute;left:0;top:0;width:40px;height:20px'>x</div>";

TEST_CASE("[SceneTree][HtmlUI][Motion] translate_to: an element to an element of another view, a node to an element") {
	HtmlView *from = make_view(String(BOX) + "<p id='p'>after</p>");
	HtmlView *to = make_view("<div id='slot' style='position:absolute;left:100px;top:50px;width:60px;height:60px'></div>", Vector2(400, 100));
	const Rect2 layout = from->get_element_by_id("p")->get_bounding_rect();
	Ref<CanvasItemMotion> motion = from->get_element_by_id("box")->translate_to(to->get_element_by_id("slot"), linear());
	REQUIRE(motion.is_valid());
	CanvasItemMotion::process_all(0.5);
	// From (20, 10) to (530, 180).
	CHECK(middle(from, "box").is_equal_approx(Vector2(275, 95)));
	to->get_element_by_id("slot")->set_style("left", "200px");
	CanvasItemMotion::process_all(0.5);
	CHECK(middle(from, "box").is_equal_approx(Vector2(630, 180)));
	CHECK(from->get_element_by_id("p")->get_bounding_rect() == layout); // Nothing else moves.

	// A second one starts from where it is.
	from->get_element_by_id("box")->translate_to(Vector2(20, 110), linear());
	CanvasItemMotion::process_all(1);
	CHECK(middle(from, "box").is_equal_approx(Vector2(20, 110)));

	motion = from->get_element_by_id("box")->translate_to(Vector2(300, 300), linear());
	CanvasItemMotion::process_all(0.5);
	motion->cancel();
	CHECK(middle(from, "box").is_equal_approx(Vector2(20, 110)));

	Node2D *node = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(node);
	node->translate_to(to->get_element_by_id("slot"), linear(1));
	CanvasItemMotion::process_all(1);
	CHECK(node->get_position().is_equal_approx(Vector2(630, 180)));

	SUBCASE("The page goes away halfway") {
		motion = from->get_element_by_id("box")->translate_to(node, linear());
		SIGNAL_WATCH(*motion, "finished");
		memdelete(from);
		from = nullptr;
		CanvasItemMotion::process_all(0.1);
		SIGNAL_CHECK("finished", { { false } });
		SIGNAL_UNWATCH(*motion, "finished");
	}
	SUBCASE("Reduced motion: nothing flies, and it still lands, in the next frame") {
		from->set_reduced_motion(HtmlView::MOTION_REDUCE);
		Dictionary o = linear();
		o["count"] = 2;
		motion = from->get_element_by_id("box")->translate_to(node, o);
		SIGNAL_WATCH(*motion, "landed");
		SIGNAL_CHECK_FALSE("landed");
		CanvasItemMotion::process_all(0.01);
		Array both = { { 0 }, { 1 } };
		SIGNAL_CHECK("landed", both);
		SIGNAL_UNWATCH(*motion, "landed");
	}
	if (from) {
		memdelete(from);
	}
	memdelete(to);
	memdelete(node);
	CanvasItemMotion::process_all(0);
	SceneTree::get_singleton()->process(0);
}

TEST_CASE("[SceneTree][HtmlUI][Motion] play_effect adds to an element's own transform and leaves nothing behind") {
	HtmlView *view = make_view("<div id='box' style='position:absolute;left:100px;top:100px;width:40px;height:20px;transform:translateX(10px)'>x</div>");
	const Vector2 still = middle(view, "box");
	Ref<CanvasItemMotion> motion = view->get_element_by_id("box")->play_effect("bounce", linear());
	REQUIRE(motion.is_valid());
	SIGNAL_WATCH(*motion, "finished");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.31);
	CHECK(middle(view, "box").distance_to(still + Vector2(0, -10)) < 0.2);
	Ref<CanvasItemMotion> again = view->get_element_by_id("box")->play_effect("bounce", linear()); // It starts over.
	SIGNAL_CHECK("finished", { { false } });
	SIGNAL_UNWATCH(*motion, "finished");
	SIGNAL_WATCH(*again, "finished");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(5);
	CHECK(middle(view, "box").is_equal_approx(still));
	CanvasItemMotion::process_all(5);
	SIGNAL_CHECK("finished", { { true } });
	SIGNAL_UNWATCH(*again, "finished");
	memdelete(view);
	CanvasItemMotion::process_all(0);
}

TEST_CASE("[SceneTree][HtmlUI][Motion] follow: on a node, through the camera, at the edge, and when the node goes away") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(BOX);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	Node2D *node = memnew(Node2D);
	node->set_position(Vector2(200, 100));
	root->add_child(node);

	SUBCASE("The bottom middle sits on the node, the frame it moves") {
		Dictionary o;
		o["offset"] = Vector2(0, -5);
		box->follow(node, o);
		CHECK(box->is_following());
		CHECK(middle(view, "box").is_equal_approx(Vector2(200, 85)));
		CHECK(box->get_attribute("data-follow") == "shown");
		node->set_position(Vector2(250, 100));
		CanvasItemMotion::process_all(0.016);
		CHECK(middle(view, "box").is_equal_approx(Vector2(250, 85)));
		CanvasLayer *hud = memnew(CanvasLayer); // As a HUD is: the camera does not move it.
		root->add_child(hud);
		view->reparent(hud);
		root->set_canvas_transform(Transform2D(0, Vector2(2, 2), 0, Vector2(-300, 0))); // What a Camera2D sets.
		CanvasItemMotion::process_all(0.016);
		CHECK(middle(view, "box").is_equal_approx(Vector2(200, 185)));
		root->set_canvas_transform(Transform2D());

		node->set_position(Vector2(900, 100));
		CanvasItemMotion::process_all(0.016);
		CHECK(box->get_attribute("data-follow") == "hidden");
		CHECK(box->get_computed_style("visibility") == "hidden");
		node->set_position(Vector2(200, 100));
		CanvasItemMotion::process_all(0.016);
		CHECK(box->get_computed_style("visibility") == "visible");

		box->stop_following();
		CHECK_FALSE(box->is_following());
		node->set_position(Vector2(10, 100));
		CanvasItemMotion::process_all(0.016);
		CHECK(middle(view, "box").is_equal_approx(Vector2(200, 85)));
	}
	SUBCASE("At the edge, with the way to it") {
		Dictionary o;
		o["edge"] = "stay";
		o["margin"] = 10;
		o["anchor"] = "center";
		box->follow(node, o);
		node->set_position(Vector2(1000, 100));
		CanvasItemMotion::process_all(0.016);
		CHECK(box->get_attribute("data-follow") == "edge");
		CHECK(middle(view, "box").is_equal_approx(Vector2(370, 100)));
		CHECK(box->get_style("--follow-angle").to_float() == doctest::Approx(0));
		node->set_position(Vector2(200, 2000));
		CanvasItemMotion::process_all(0.016);
		CHECK(middle(view, "box").is_equal_approx(Vector2(200, 380)));
		CHECK(box->get_style("--follow-angle").to_float() == doctest::Approx(90));
	}
	SUBCASE("The node is freed") {
		box->follow(node);
		memdelete(node);
		node = nullptr;
		CanvasItemMotion::process_all(0.016);
		CHECK_FALSE(box->is_following());
		CHECK(box->get_computed_style("visibility") == "hidden");
	}
#ifndef _3D_DISABLED
	SUBCASE("In 3D: through the camera, smaller further away, hidden behind it") {
		Camera3D *camera = memnew(Camera3D);
		root->add_child(camera);
		camera->make_current();
		Node3D *thing = memnew(Node3D);
		root->add_child(thing);
		thing->set_position(Vector3(0, 0, -4));
		view->set_size(root->get_visible_rect().size);
		view->update_now();
		Dictionary o;
		o["anchor"] = "center";
		o["full_size_distance"] = 2.0;
		box->follow(thing, o);
		const Vector2 screen_middle = Vector2(root->get_visible_rect().size) * 0.5;
		CHECK(middle(view, "box").is_equal_approx(screen_middle));
		CHECK(box->get_transformed_bounding_rect().size.x == doctest::Approx(20));
		thing->set_position(Vector3(0, 0, 4));
		CanvasItemMotion::process_all(0.016);
		CHECK(box->get_attribute("data-follow") == "hidden");
		memdelete(thing);
		memdelete(camera);
	}
#endif
	memdelete(view);
	if (node) {
		memdelete(node);
	}
	CanvasItemMotion::process_all(0);
}

} // namespace TestHtmlUIMotion
