/**************************************************************************/
/*  test_html_ui_idle.h                                                   */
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

#include "core/config/project_settings.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/theme.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_fixed_work.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

// Task 922: a view with nothing changed and nothing timed does no per-frame work (it was about 1 us a view a frame natively and 3.5 us on the
// web). get_frames_worked_for_test() counts the frames a view did run; what still has to move a view is checked beside it, since a
// condition missing from HtmlView::_needs_frame() is a page that stops updating.

namespace TestHtmlUIIdle {

static void frames(int p_count) {
	for (int i = 0; i < p_count; i++) {
		SceneTree::get_singleton()->process(0.016);
	}
}

static uint64_t worked_in(HtmlView *p_view, int p_count) {
	const uint64_t before = p_view->get_frames_worked_for_test();
	frames(p_count);
	return p_view->get_frames_worked_for_test() - before;
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string(p_html);
	frames(4);
	return view;
}

TEST_CASE("[HtmlUI][Idle][SceneTree] a view with nothing changed does no per-frame work, and a change brings it back for that change") {
	HtmlView *view = make_view("<style>div { width: 10px; height: 10px; background: red }</style><div id=\"a\">one</div><button>b</button>");
	CHECK(worked_in(view, 30) == 0);

	const uint64_t serial = view->get_paint_stats().get("updates", 0);
	view->get_element_by_id("a")->set_text_content("two");
	CHECK(worked_in(view, 1) == 1);
	CHECK((uint64_t)view->get_paint_stats().get("updates", 0) > serial);
	CHECK(worked_in(view, 30) == 0);

	view->get_element_by_id("a")->set_style("width", "40px");
	CHECK(worked_in(view, 1) == 1);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(40.0f));
	CHECK(worked_in(view, 30) == 0);

	// The material of an item has no notification: the frame after still takes it.
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	view->set_material(material);
	CHECK(worked_in(view, 1) == 1);
	CHECK(worked_in(view, 30) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] focus, a CSS animation and a polled binding keep the frames coming, and only while they last") {
	HtmlView *view = make_view("<input id=\"f\" type=\"text\" value=\"x\">");
	CHECK(worked_in(view, 30) == 0);
	view->get_element_by_id("f")->focus();
	CHECK(worked_in(view, 30) == 30); // the caret blinks
	view->get_element_by_id("f")->blur();
	view->release_focus();
	frames(4);
	CHECK(worked_in(view, 30) == 0);
	memdelete(view);

	view = make_view("<style>@keyframes k { from { opacity: 0 } to { opacity: 1 } } #a.go { animation: k 0.2s }</style><div id=\"a\">a</div>");
	CHECK(worked_in(view, 30) == 0);
	view->get_element_by_id("a")->set_attribute("class", "go");
	CHECK(worked_in(view, 10) == 10);
	frames(20);
	CHECK(worked_in(view, 30) == 0);
	memdelete(view);

	Dictionary model;
	model["n"] = 1;
	view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_bind_poll(true);
	view->load_html_string("<div id=\"a\">{{ n }}</div>");
	view->set_model(model);
	frames(4);
	CHECK(worked_in(view, 30) == 30);
	model["n"] = 2; // nothing is told: polling finds it
	frames(2);
	CHECK(view->get_element_by_id("a")->get_text_content() == "2");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] a hidden view waits: a change to it runs no frame until it is shown") {
	HtmlView *view = make_view("<div id=\"a\">one</div>");
	view->hide();
	frames(2);
	view->get_element_by_id("a")->set_text_content("two");
	CHECK(worked_in(view, 30) == 0);
	view->show();
	CHECK(worked_in(view, 1) == 1);
	CHECK(worked_in(view, 30) == 0);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Idle] an idle view looks for a scroll-driven animation once, not every frame (task 998)") {
	HtmlView *view = make_view("<div style='height:20px'>HP 100</div>");
	frames(5);
	const uint64_t looked = HtmlUI::FixedWork::timeline_checks;
	CHECK(worked_in(view, 20) == 0);
	CHECK(HtmlUI::FixedWork::timeline_checks == looked);
	memdelete(view);
}

// Task 1004: a view with nothing to do for a few frames leaves the process list; one sweep after each frame's processing asks every such
// view what _needs_frame() asks, and runs the frame of one that has something to do.

static bool sleeping(const HtmlView *p_view) {
	return !p_view->is_processing_internal();
}

static HtmlView *make_sleeper(const String &p_html) {
	HtmlView *view = make_view(p_html);
	frames(20);
	return view;
}

// After a change to a sleeping view: the frame that follows runs it, and it goes to sleep again once it has nothing to do.
static void check_woken_and_back(HtmlView *p_view) {
	CHECK(worked_in(p_view, 1) == 1);
	frames(20);
	CHECK(sleeping(p_view));
	CHECK(worked_in(p_view, 30) == 0);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] two hundred idle views leave the process list (task 1004)") {
	LocalVector<HtmlView *> views;
	for (int i = 0; i < 200; i++) {
		views.push_back(make_view("<div id=\"a\">one</div>"));
	}
	frames(20);
	int processed = 0;
	uint64_t worked = 0;
	for (HtmlView *view : views) {
		processed += sleeping(view) ? 0 : 1;
		worked += view->get_frames_worked_for_test();
	}
	CHECK(processed == 0);
	frames(10);
	uint64_t after = 0;
	for (HtmlView *view : views) {
		after += view->get_frames_worked_for_test();
	}
	CHECK(after == worked);
	for (HtmlView *view : views) {
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Idle][SceneTree] each source of change reaches a view that sleeps, in the next frame (task 1004)") {
	HtmlView *view = make_sleeper("<style>#a:hover { color: red } div { width: 20px; height: 20px }</style><div id=\"a\">one</div>");
	REQUIRE(sleeping(view));

	// The document.
	view->get_element_by_id("a")->set_text_content("two");
	check_woken_and_back(view);
	view->get_element_by_id("a")->set_style("width", "40px");
	check_woken_and_back(view);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(40.0f));
	view->add_stylesheet_string("div { height: 30px }");
	check_woken_and_back(view);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.y == doctest::Approx(30.0f));

	// Canvas state: no notification at all.
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	view->set_material(material);
	check_woken_and_back(view);
	view->set_light_mask(2);
	frames(1);
	CHECK(sleeping(view)); // the painter is told by the sweep itself: nothing is drawn again

	// Size, theme variant, translation and DPI.
	view->set_size(Size2(300, 120));
	check_woken_and_back(view);
	view->notification(Control::NOTIFICATION_WM_DPI_CHANGE);
	check_woken_and_back(view);
	view->notification(Node::NOTIFICATION_TRANSLATION_CHANGED);
	check_woken_and_back(view);

	// Hidden and shown.
	view->hide();
	frames(20);
	view->get_element_by_id("a")->set_text_content("three");
	CHECK(worked_in(view, 5) == 0);
	view->show();
	check_woken_and_back(view);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] a material inherited from the parent reaches a view that sleeps (task 1004)") {
	Control *parent = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	view->set_use_parent_material(true);
	parent->add_child(view);
	view->load_html_string("<div>one</div>");
	frames(20);
	REQUIRE(sleeping(view));
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	parent->set_material(material); // nothing tells the view
	check_woken_and_back(view);
	memdelete(parent);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] clocks, focus and model changes wake a view that sleeps, and keep it awake only while they last (task 1004)") {
	HtmlView *view = make_sleeper("<style>@keyframes k { from { opacity: 0 } to { opacity: 1 } } #a.go { animation: k 0.2s }</style><div id=\"a\">a</div><input id=\"f\">");
	view->get_element_by_id("a")->set_attribute("class", "go");
	CHECK(worked_in(view, 10) == 10);
	frames(30);
	CHECK(sleeping(view));

	view->get_element_by_id("f")->focus();
	CHECK(worked_in(view, 30) == 30);
	CHECK_FALSE(sleeping(view));
	view->get_element_by_id("f")->blur();
	view->release_focus();
	frames(20);
	CHECK(sleeping(view));
	memdelete(view);

	Dictionary model;
	model["n"] = 1;
	// (A debug build samples the bindings for changes nobody announced, which keeps a view with bindings working: off here.)
	const Variant warned = ProjectSettings::get_singleton()->get_setting("html_ui/debug/warn_unnotified_changes", true);
	ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", false);
	view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string("<div id=\"a\">{{ n }}</div>");
	view->set_model(model);
	frames(20);
	ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", warned);
	REQUIRE(sleeping(view));
	model["n"] = 2;
	view->notify_changed("n");
	frames(1);
	CHECK(view->get_element_by_id("a")->get_text_content() == "2");

	view->set_bind_poll(true); // asked of the view while it sleeps
	frames(20);
	CHECK_FALSE(sleeping(view));
	model["n"] = 3;
	frames(2);
	CHECK(view->get_element_by_id("a")->get_text_content() == "3");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] what a timer changes on a view that sleeps is drawn in the same frame (task 1004)") {
	HtmlView *view = make_sleeper("<div id=\"a\">one</div>");
	const uint64_t worked = view->get_frames_worked_for_test();
	Ref<SceneTreeTimer> timer = SceneTree::get_singleton()->create_timer(0.02);
	timer->connect("timeout", callable_mp(view, &HtmlView::add_stylesheet_string).bind("div { height: 30px }"));
	frames(1); // 0.016: not yet
	CHECK(view->get_frames_worked_for_test() == worked);
	frames(1); // the timer fires after the nodes have processed; the sweep comes after it
	CHECK(view->get_frames_worked_for_test() == worked + 1);
	memdelete(view);
}

// Task 1008: with many sleepers a part of them is asked each frame, in turn.
TEST_CASE("[HtmlUI][Idle][SceneTree] a page that was busy joins its canvas items again once it has been quiet, and only once (task 1008)") {
	const char *page = "<style>body{margin:0}.r{position:absolute;left:0;width:90px;height:18px;overflow:hidden;white-space:nowrap}</style>"
					   "<div class='r' style='top:0'>Unit 1</div><div class='r' style='top:20px'><div id='f' style='width:50px;height:18px;background:#d33'></div></div>"
					   "<div class='r' id='v' style='top:40px'>HP 100</div><div class='r' style='top:60px'>Use</div>";
	HtmlView *view = make_view(page);
	const int joined = view->get_paint_stats()["items"];
	const auto busy = [&]() {
		for (int i = 0; i < 40; i++) { // (enough for the smaller groups too, _choose_bucket_size())
			view->get_element_by_id("f")->set_style("width", vformat("%dpx", 20 + i));
			view->get_element_by_id("v")->set_text_content(vformat("HP %d", 10 + i));
			frames(1);
		}
	};
	for (int round = 0; round < 2; round++) {
		busy();
		const int split = view->get_paint_stats()["items"];
		CHECK(split > joined);
		CHECK(view->get_painter().has_split_items());
		frames(40); // asleep, and not long enough
		REQUIRE(sleeping(view));
		CHECK(int(view->get_paint_stats()["items"]) == split);
		frames(60);
		CHECK(int(view->get_paint_stats()["items"]) == joined);
		CHECK_FALSE(view->get_painter().has_split_items());
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		REQUIRE(sleeping(view));
		CHECK(worked_in(view, 200) == 0);
	}
	// Hidden while it is due: nothing runs until it is shown.
	busy();
	view->hide();
	frames(20);
	CHECK(worked_in(view, 200) == 0);
	view->show();
	frames(140);
	CHECK(int(view->get_paint_stats()["items"]) == joined);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] many sleeping views are asked in turn, and no change is lost or late (task 1008)") {
	Control *parent = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	LocalVector<HtmlView *> views;
	for (int i = 0; i < 200; i++) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(200, 100));
		view->set_use_parent_material(true);
		parent->add_child(view);
		view->load_html_string("<div id=\"a\">one</div><input id=\"f\"><div id=\"s\" style=\"height: 20px; overflow: auto\"><p style=\"height: 400px\"></p></div>");
		views.push_back(view);
	}
	frames(30);
	for (HtmlView *view : views) {
		REQUIRE(sleeping(view));
	}
	uint64_t asked = HtmlView::get_sweep_asked_for_test();
	frames(32);
	CHECK(HtmlView::get_sweep_asked_for_test() - asked == 200); // each once in 32 frames
	asked = HtmlView::get_sweep_asked_for_test();
	parent->set_light_mask(3); // an item's material or light mask was set, whichever item's: each once in the next four, then slowly again
	frames(4);
	CHECK(HtmlView::get_sweep_asked_for_test() - asked == 200);
	frames(32);
	CHECK(HtmlView::get_sweep_asked_for_test() - asked == 400);

	// Set while the views are paused: they have it when they go on.
	SceneTree::get_singleton()->set_pause(true);
	{
		Ref<CanvasItemMaterial> material;
		material.instantiate();
		parent->set_material(material);
		frames(10);
		LocalVector<uint64_t> before;
		for (HtmlView *view : views) {
			before.push_back(view->get_frames_worked_for_test());
		}
		SceneTree::get_singleton()->set_pause(false);
		frames(2);
		int late = 0;
		for (uint32_t i = 0; i < views.size(); i++) {
			late += views[i]->get_frames_worked_for_test() == before[i] ? 1 : 0;
		}
		CHECK(late == 0);
		parent->set_material(Ref<Material>());
		frames(30);
	}

	// What is announced arrives in the next frame, whichever view it is.
	for (int i = 60; i < 68; i++) {
		views[i]->get_element_by_id("a")->set_text_content("two");
		CHECK(worked_in(views[i], 1) == 1);
	}
	frames(20);
	for (int i = 60; i < 68; i++) {
		views[i]->set_size(Size2(600, 100)); // wider than the page's input in any font, which the view is at least
		CHECK(worked_in(views[i], 1) == 1);
	}
	frames(20);
	views[70]->get_element_by_id("f")->focus();
	CHECK(worked_in(views[70], 10) == 10);
	views[70]->get_element_by_id("f")->blur();
	views[70]->release_focus();
	frames(20);
	CHECK(sleeping(views[70]));

	// What only needs ticks, with nothing on the page changed: a smooth scroll and a finger that is down.
	for (int i = 72; i < 80; i++) {
		if (i % 2) {
			views[i]->get_element_by_id("s")->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_SMOOTH);
		} else {
			Ref<InputEventScreenTouch> touch;
			touch.instantiate();
			touch->set_position(Vector2(5, 5));
			touch->set_pressed(true);
			views[i]->gui_input(touch);
		}
		CHECK(worked_in(views[i], 1) == 1);
		if (i % 2 == 0) {
			Ref<InputEventScreenTouch> touch;
			touch.instantiate();
			touch->set_position(Vector2(5, 5));
			views[i]->gui_input(touch);
			views[i]->release_focus(); // (a tap focuses the view, and a focused view stays awake)
		}
	}
	frames(90);
	for (int i = 72; i < 80; i++) {
		CHECK(sleeping(views[i]));
	}

	// From a timer, which fires after the nodes have processed: in the same frame.
	for (int i = 80; i < 84; i++) {
		const uint64_t worked = views[i]->get_frames_worked_for_test();
		SceneTree::get_singleton()->create_timer(0.001)->connect("timeout", callable_mp(views[i], &HtmlView::add_stylesheet_string).bind("div { height: 30px }"));
		frames(1);
		CHECK(views[i]->get_frames_worked_for_test() == worked + 1);
	}
	frames(20);

	// A material, which no view is told of: every view has it within four frames.
	for (int on = 0; on < 2; on++) { // inherited from the parent, by all of them
		LocalVector<uint64_t> before;
		for (HtmlView *view : views) {
			before.push_back(view->get_frames_worked_for_test());
		}
		Ref<CanvasItemMaterial> material;
		if (on == 0) {
			material.instantiate(); // on, then off again: one material for another needs no frame of the view
		}
		parent->set_material(material);
		frames(4);
		int late = 0;
		for (uint32_t i = 0; i < views.size(); i++) {
			late += views[i]->get_frames_worked_for_test() == before[i] ? 1 : 0;
		}
		CHECK(late == 0);
		frames(21);
	}
	for (HtmlView *view : views) {
		view->set_use_parent_material(false);
	}
	frames(20);
	// Some of them, another mix each round: those that wake leave the list, and the others may not lose their turn by it.
	for (int round = 0; round < 8; round++) {
		LocalVector<HtmlView *> some;
		LocalVector<uint64_t> before;
		for (int i = 0; i < 60; i++) {
			HtmlView *view = views[(i * 37 + i * i * 3 + round * 11) % 200];
			if (some.find(view) < 0) {
				some.push_back(view);
			}
		}
		for (HtmlView *view : some) {
			before.push_back(view->get_frames_worked_for_test());
			Ref<CanvasItemMaterial> material;
			if (view->get_material().is_null()) {
				material.instantiate();
			}
			view->set_material(material);
		}
		frames(4);
		int late = 0;
		for (uint32_t i = 0; i < some.size(); i++) {
			late += some[i]->get_frames_worked_for_test() == before[i] ? 1 : 0;
		}
		CHECK(late == 0);
		frames(21); // (25 frames in all: the next round starts in another turn)
	}

	// A counter that all of them read: every view is asked at once.
	asked = HtmlView::get_sweep_asked_for_test();
	HtmlUI::ImageDecode::note_invalidated("res://not_there_1008.png");
	frames(1);
	CHECK(HtmlView::get_sweep_asked_for_test() - asked >= 200);
	frames(20);

	// The clocks of a view that was not asked are right when it wakes, whichever turn it was in and whoever woke it.
	for (int i = 100; i < 108; i++) {
		CHECK(sleeping(views[i]));
		views[i]->get_element_by_id("a")->set_text_content("x");
		frames(1);
		const double clock = views[i]->get_ui_sound_clock();
		frames(40 + i % 4);
		REQUIRE(sleeping(views[i]));
		if (i % 2) {
			views[i]->get_element_by_id("a")->set_text_content("y");
			frames(1);
		} else {
			SceneTree::get_singleton()->create_timer(0.001)->connect("timeout", callable_mp(views[i], &HtmlView::add_stylesheet_string).bind("div { height: 31px }"));
			frames(1);
		}
		CHECK(Math::abs(views[i]->get_ui_sound_clock() - clock - 0.016 * (41 + i % 4)) < 0.004); // (a quarter of a frame)
	}
	memdelete(parent);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] a sleeping view that is paused, removed or freed, and the setting that keeps views awake (task 1004)") {
	HtmlView *view = make_sleeper("<div id=\"a\">one</div>");
	view->set_process_mode(Node::PROCESS_MODE_DISABLED);
	view->get_element_by_id("a")->set_text_content("two");
	CHECK(worked_in(view, 5) == 0);
	view->set_process_mode(Node::PROCESS_MODE_INHERIT);
	CHECK(worked_in(view, 1) == 1);

	frames(20);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	view->get_element_by_id("a")->set_text_content("three");
	CHECK(worked_in(view, 5) == 0);
	SceneTree::get_singleton()->get_root()->add_child(view);
	CHECK(worked_in(view, 1) == 1);

	// Two that sleep, one freed while asleep.
	HtmlView *other = make_sleeper("<div>x</div>");
	frames(20);
	memdelete(view);
	other->set_size(Size2(100, 50));
	CHECK(worked_in(other, 1) == 1);
	memdelete(other);

	ProjectSettings::get_singleton()->set_setting("html_ui/performance/idle_views_sleep", false);
	view = make_sleeper("<div>one</div>");
	CHECK_FALSE(sleeping(view));
	CHECK(worked_in(view, 30) == 0); // awake, and still with nothing to do
	ProjectSettings::get_singleton()->set_setting("html_ui/performance/idle_views_sleep", true);
	memdelete(view);
}

// Task 1189: a view that was never given a page has nothing to style, lay out or paint, so it sleeps like any idle view.

static uint64_t updates_of(const HtmlView *p_view) {
	return p_view->get_paint_stats().get("updates", 0);
}

static HtmlView *make_empty_view() {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	frames(20);
	return view;
}

static void check_still_asleep(HtmlView *p_view) {
	frames(20);
	CHECK(sleeping(p_view));
	const uint64_t updates = updates_of(p_view);
	CHECK(worked_in(p_view, 30) == 0);
	CHECK(updates_of(p_view) == updates);
}

// The page a woken view was given is styled, laid out and drawn: nothing it missed while it had none is lost.
static void check_page(HtmlView *p_view, const Size2 &p_size) {
	REQUIRE(p_view->get_element_by_id("a").is_valid());
	CHECK(p_view->get_element_by_id("a")->get_bounding_rect().size == p_size);
	CHECK((int)p_view->get_paint_stats().get("items", 0) > 0);
}

static const char *const PAGE_1189 = "<style>body { margin: 0 } #a { height: 10px; background: red }</style><div id=\"a\"></div>";

TEST_CASE("[HtmlUI][Idle][SceneTree] a view with no page stops updating and leaves the process list (task 1189)") {
	HtmlView *view = make_empty_view();
	CHECK(updates_of(view) <= 2);
	check_still_asleep(view);

	// The player switching device is told to every view: one with no page takes it in and goes back to sleep.
	const HtmlInputDevice::Device device = HtmlInputDevice::get_device();
	HtmlInputDevice::set_device(device == HtmlInputDevice::DEVICE_GAMEPAD ? HtmlInputDevice::DEVICE_KEYBOARD : HtmlInputDevice::DEVICE_GAMEPAD);
	check_still_asleep(view);
	HtmlInputDevice::set_device(device);
	check_still_asleep(view);

	// Held awake by focus, it still updates nothing.
	view->set_focus_mode(Control::FOCUS_ALL);
	view->grab_focus();
	frames(2);
	const uint64_t updates = updates_of(view);
	frames(30);
	CHECK(updates_of(view) == updates);
	view->release_focus();
	check_still_asleep(view);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] a sleeping view with no page wakes when it is given one (task 1189)") {
	// load_html_string().
	HtmlView *view = make_empty_view();
	REQUIRE(sleeping(view));
	view->load_html_string(PAGE_1189);
	CHECK(worked_in(view, 1) == 1);
	check_page(view, Size2(200, 10));
	check_still_asleep(view);

	// The page taken away again, and another given.
	view->load_html_string("");
	CHECK(worked_in(view, 1) == 1);
	CHECK((int)view->get_paint_stats().get("items", 0) == 0);
	check_still_asleep(view);
	view->load_html_string(PAGE_1189);
	CHECK(worked_in(view, 1) == 1);
	check_page(view, Size2(200, 10));
	memdelete(view);

	// A document, then an edit of its source (hot reload), from an empty one too.
	view = make_empty_view();
	Ref<HtmlDocument> document;
	document.instantiate();
	view->set_document(document);
	check_still_asleep(view);
	document->set_source(PAGE_1189);
	CHECK(worked_in(view, 1) == 1);
	check_page(view, Size2(200, 10));
	memdelete(view);

	view = make_empty_view();
	view->set_document(document);
	CHECK(worked_in(view, 1) == 1);
	check_page(view, Size2(200, 10));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Idle][SceneTree] what reaches a view with no page is in the page it is given, and it sleeps in between (task 1189)") {
	HtmlView *view = make_empty_view();

	// Properties set by a script.
	Dictionary model;
	model["n"] = 7;
	view->set_model(model);
	check_still_asleep(view);
	view->set_bind_poll(true);
	check_still_asleep(view);
	view->add_stylesheet_string("#a { height: 30px !important }");
	check_still_asleep(view);

	// Size, theme, canvas state, DPI, translation.
	view->set_size(Size2(300, 120));
	check_still_asleep(view);
	Ref<Theme> theme;
	theme.instantiate();
	view->set_theme(theme);
	check_still_asleep(view);
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	view->set_material(material);
	check_still_asleep(view);
	view->notification(Control::NOTIFICATION_WM_DPI_CHANGE);
	check_still_asleep(view);
	view->notification(Node::NOTIFICATION_TRANSLATION_CHANGED);
	check_still_asleep(view);

	// Hidden and shown, paused, removed and added again.
	view->hide();
	check_still_asleep(view);
	view->show();
	check_still_asleep(view);
	view->set_process_mode(Node::PROCESS_MODE_DISABLED);
	view->set_process_mode(Node::PROCESS_MODE_INHERIT);
	check_still_asleep(view);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	SceneTree::get_singleton()->get_root()->add_child(view);
	check_still_asleep(view);

	view->load_html_string("<style>body { margin: 0 } #a { height: 10px; background: red }</style><div id=\"a\">{{ n }}</div>");
	CHECK(worked_in(view, 1) == 1);
	check_page(view, Size2(300, 30));
	CHECK(view->get_element_by_id("a")->get_text_content() == "7");
	memdelete(view);
}

} // namespace TestHtmlUIIdle
