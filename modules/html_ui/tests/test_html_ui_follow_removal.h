/**************************************************************************/
/*  test_html_ui_follow_removal.h                                         */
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

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/animation/tween.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif

// An element that leaves the page lets go of what was registered for it (task 1170): follow() above all, which crashed the
// engine when its element was removed by bind:for while the followers were being placed.

namespace TestHtmlUIFollowRemoval {

static const char *ROWS = "<style>body{margin:0} b{position:absolute;left:0;top:0;width:40px;height:20px}</style>"
						  "<div id='list'><b bind:for='item in items' bind:key='item' bind:attr.id='item' tabindex='0' title='tip' draggable='true'>x</b></div><div id='other'></div>";

struct Page {
	HtmlView *view;
	Array items;
	Dictionary model;

	Page(const Array &p_items) {
		items = p_items;
		model["items"] = items;
		view = memnew(HtmlView);
		view->set_size(Vector2(400, 400));
		view->load_html_string(ROWS);
		view->set_model(model);
		SceneTree::get_singleton()->get_root()->add_child(view);
		view->update_now();
	}
	~Page() { memdelete(view); }
	Ref<HtmlElement> el(const char *p_id) { return view->get_element_by_id(p_id); }
	// Removes a row from the model and says so; the page takes the row out at its next update.
	void drop(const char *p_item) {
		items.erase(p_item);
		view->notify_list_changed("items");
	}
	void frames(int p_count = 10) {
		for (int i = 0; i < p_count; i++) {
			view->process_frame_for_test(0.016);
			CanvasItemMotion::process_all(0.016);
		}
	}
};

struct ErrorCounter {
	ErrorHandlerList handler;
	int count = 0;
	static void _on_error(void *p_self, const char *, const char *, int, const char *, const char *, bool, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_ERROR) {
			((ErrorCounter *)p_self)->count++;
		}
	}
	ErrorCounter() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCounter() { remove_error_handler(&handler); }
};

static Node2D *make_node(const Vector2 &p_position) {
	Node2D *node = memnew(Node2D);
	node->set_position(p_position);
	SceneTree::get_singleton()->get_root()->add_child(node);
	return node;
}

TEST_CASE("[SceneTree][HtmlUI][Removal] follow: a row that bind:for removes lets go of what it follows") {
	Page page({ "a", "b", "c" });
	Node2D *node = make_node(Vector2(200, 100));
	Ref<HtmlElement> a = page.el("a");
	Ref<HtmlElement> b = page.el("b");
	Ref<HtmlElement> c = page.el("c");
	a->follow(node);
	b->follow(node);
	c->follow(node);

	SUBCASE("One follower, the list taken out at the next frame") {
		page.drop("a");
		page.frames();
		CHECK_FALSE(a->is_valid());
		CHECK_FALSE(a->is_following());
	}
	SUBCASE("The list is taken out while the followers are being placed, after one of them was measured") {
		// No frame of the view in between: the first measurement of the step brings the page up to date, which removes the row.
		node->set_position(Vector2(250, 120));
		page.drop("a");
		CanvasItemMotion::process_all(0.016);
		page.frames();
		CHECK_FALSE(a->is_following());
		CHECK(b->is_following());
		CHECK(c->is_following());
		CHECK(b->get_transformed_bounding_rect().get_center().is_equal_approx(Vector2(250, 110)));
	}
	SUBCASE("One measured before the page was brought up to date is removed by it: the crash of the card") {
		// The first is placed without asking the page anything (its node is hidden), the next one's measurement removes it.
		Node2D *hidden = make_node(Vector2(100, 100));
		a->stop_following();
		b->stop_following();
		c->stop_following();
		a->follow(hidden);
		b->follow(node);
		hidden->set_visible(false);
		page.drop("a");
		CanvasItemMotion::process_all(0.016);
		page.frames();
		CHECK_FALSE(a->is_following());
		CHECK(b->is_following());
		memdelete(hidden);
	}
	SUBCASE("The last of them is removed during the step, and set_style() on it is a warning") {
		node->set_position(Vector2(250, 120));
		page.drop("c");
		page.drop("b");
		CanvasItemMotion::process_all(0.016);
		ERR_PRINT_OFF;
		b->set_style("color", "red");
		b->set_attribute("title", "gone");
		b->follow(node);
		ERR_PRINT_ON;
		CHECK_FALSE(b->is_following());
		CHECK(a->is_following());
	}

	memdelete(node);
}

TEST_CASE("[SceneTree][HtmlUI][Removal] follow: remove(), inner_html and a freed node") {
	Page page({ "a", "b" });
	Node2D *node = make_node(Vector2(200, 100));
	Ref<HtmlElement> a = page.el("a");
	a->follow(node);

	SUBCASE("remove() lets go at once, and putting the element back does not take the follow up again") {
		Ref<HtmlElement> list = page.el("list");
		a->remove();
		CHECK_FALSE(a->is_following());
		a->set_style("color", "red"); // detached, not gone: an ordinary write
		list->append_child(a);
		node->set_position(Vector2(300, 100));
		page.frames();
		CHECK_FALSE(a->is_following());
	}
	SUBCASE("The parent's inner HTML is replaced") {
		ErrorCounter errors;
		page.el("list")->set_inner_html("<i>new</i>"); // the list's template goes first and takes the rows with it
		CHECK_FALSE(a->is_following());
		page.frames();
		CHECK(errors.count == 0);
		CHECK(page.el("list")->get_inner_html() == "<i>new</i>");
	}
	SUBCASE("The node is freed first, then the row goes") {
		memdelete(node);
		node = nullptr;
		page.drop("a");
		page.frames();
		CHECK_FALSE(a->is_following());
	}
	SUBCASE("A follower made before its element is on the page stays") {
		Ref<HtmlElement> made = page.view->create_element("b");
		made->follow(node);
		page.el("other")->append_child(made);
		page.frames();
		CHECK(made->is_following());
		CHECK(made->get_transformed_bounding_rect().get_center().is_equal_approx(Vector2(200, 90)));
	}
	SUBCASE("An element as the target: the script need not hold its handle, and removing it ends the follow") {
		page.el("other")->set_inner_html("<u id='t' style='position:absolute;left:100px;top:100px;width:20px;height:20px'></u>");
		a->follow(page.el("t").ptr()); // the handle is let go of at once
		page.frames();
		CHECK(a->is_following());
		page.el("t")->remove();
		page.frames();
		CHECK_FALSE(a->is_following());
		CHECK(a->get_attribute("data-follow") == "hidden");
	}

	if (node) {
		memdelete(node);
	}
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][HtmlUI][Removal] follow: a Node3D, the row removed while the followers are placed") {
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->set_position(Vector3(0, 0, 5));
	camera->make_current();
	Node3D *thing = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(thing);

	Page page({ "a", "b" });
	Ref<HtmlElement> a = page.el("a");
	Ref<HtmlElement> b = page.el("b");
	a->follow(thing);
	b->follow(thing);
	thing->set_position(Vector3(0.5, 0, 0));
	page.drop("a");
	CanvasItemMotion::process_all(0.016);
	page.frames();
	CHECK_FALSE(a->is_following());
	CHECK(b->is_following());

	memdelete(thing);
	memdelete(camera);
}
#endif

TEST_CASE("[SceneTree][HtmlUI][Removal] motions and tweens on a row that is removed") {
	Page page({ "a", "b" });
	Ref<HtmlElement> a = page.el("a");
	Dictionary options;
	options["duration"] = 1000;

	SUBCASE("translate_to()") {
		Ref<CanvasItemMotion> motion = a->translate_to(Vector2(300, 300), options);
		SIGNAL_WATCH(*motion, "finished");
		page.frames(3);
		page.drop("a");
		page.frames();
		SIGNAL_CHECK("finished", { { false } });
		SIGNAL_UNWATCH(*motion, "finished");
	}
	SUBCASE("translate_to(), removed by remove()") {
		Ref<CanvasItemMotion> motion = a->translate_to(Vector2(300, 300), options);
		page.frames(3);
		a->remove();
		page.frames(90);
		CHECK_FALSE(motion->is_running());
	}
	SUBCASE("play_effect()") {
		Ref<CanvasItemMotion> motion = a->play_effect("pop");
		page.frames(2);
		page.drop("a");
		page.frames(60);
		CHECK_FALSE(motion->is_running());
	}
}

// The other things registered for one element, checked for the same fault.
TEST_CASE("[SceneTree][HtmlUI][Removal] focus, tooltip, pointer capture, tween, animate(), drawing and listeners on a removed row") {
	Page page({ "a", "b" });
	Ref<HtmlElement> a = page.el("a");

	SUBCASE("Focus and hover, with a title tooltip up") {
		page.view->set_tooltip_delay_msec(10);
		a->focus();
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(Vector2(10, 10));
		motion->set_global_position(Vector2(10, 10));
		page.view->gui_input(motion);
		page.frames(5);
		page.drop("a");
		page.frames();
		CHECK(page.view->get_focused_element().is_null());
	}
	SUBCASE("Pointer capture") {
		Ref<InputEventMouseButton> press;
		press.instantiate();
		press->set_button_index(MouseButton::LEFT);
		press->set_pressed(true);
		press->set_position(Vector2(10, 10));
		page.view->gui_input(press);
		a->set_pointer_capture(1);
		CHECK(a->has_pointer_capture(1));
		page.frames(2);
		page.drop("a");
		page.frames();
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(Vector2(100, 100));
		page.view->gui_input(motion);
		page.frames(2);
	}
	SUBCASE("A Tween and animate()") {
		Ref<Tween> tween = SceneTree::get_singleton()->create_tween();
		tween->tween_property(a.ptr(), NodePath("css:opacity"), 0.0, 1.0);
		Dictionary frame;
		frame["opacity"] = 0;
		Array keyframes;
		keyframes.push_back(frame);
		Dictionary options;
		options["duration"] = 1000;
		Ref<HtmlAnimation> animation = a->animate(keyframes, options);
		tween->custom_step(0.1);
		page.frames(2);
		page.drop("a");
		page.frames();
		ERR_PRINT_OFF;
		tween->custom_step(0.1);
		animation->pause();
		animation->play();
		animation->finish();
		ERR_PRINT_ON;
		page.frames();
		tween->kill();
	}
	SUBCASE("on_draw() and a shader parameter do not pass to the element that gets the node's place") {
		a->set_shader_parameter("amount", 0.5);
		page.drop("a");
		page.frames();
		for (int i = 0; i < 8; i++) {
			Ref<HtmlElement> made = page.view->create_element("i");
			page.el("other")->append_child(made);
			CHECK(made->get_shader_parameter("amount") == Variant());
		}
	}
}

} // namespace TestHtmlUIFollowRemoval
