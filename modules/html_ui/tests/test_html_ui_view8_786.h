/**************************************************************************/
/*  test_html_ui_view8_786.h                                              */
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

#include "core/os/os.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_event_cost.h"
#include "modules/html_ui/tests/test_html_ui_prompts.h"
#include "modules/html_ui/tests/test_html_ui_screens.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

#include <functional>

// Task 786 (VIEW-8): a style change that starts no animation used to set `animating`, which bought a whole extra pass on the next frame
// with nothing in it. The counter is the number of updates that did work (get_paint_stats()["updates"]). The cases show one pass for a
// change, none for a quiet page, a transition that still runs to its end, and the writers of the first step of a pass (glyph labels, the
// theme variant, the popover toggle events) still answering a forced update and a frame on that one pass. `[Bench786]` is the build
// queue's timing (it does nothing unless HTML_UI_BENCH_786 is set). Public API only, so it builds on the tree before the change.

namespace TestHtmlUIView8 {

using namespace HtmlUI;

static int passes(HtmlView *p_view) {
	return int(Dictionary(p_view->get_paint_stats())["updates"]);
}

static void frames(HtmlView *p_view, int p_count) {
	for (int i = 0; i < p_count; i++) {
		p_view->process_frame_for_test(0.016);
	}
}

static String rows(int p_count) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='row'><span>%d</span></div>", i);
	}
	return h;
}

static const char *STYLE = "<style>body{margin:0} .row{height:10px;width:100px} #a{color:#111} #t{width:50px;height:10px;opacity:1;transition:opacity 0.2s linear}</style>";

TEST_CASE("[HtmlUI][View8] a quiet page makes no pass, and one change makes one") {
	HtmlView *view = TestHtmlUIEventCost::make_view(String(STYLE) + "<div id='a'>x</div><div id='t'></div>" + rows(50));
	frames(view, 4);
	const int quiet = passes(view);
	frames(view, 10);
	CHECK_MESSAGE(passes(view) - quiet == 0, "a quiet page: passes in 10 frames");
	view->get_element_by_id("a")->set_style("color", "red");
	frames(view, 8);
	print_line(vformat("VIEW8 counts: one style change then 8 frames: %d passes", passes(view) - quiet));
	CHECK_MESSAGE(passes(view) - quiet == 1, "one style change, 8 frames: passes");
	CHECK(view->get_element_by_id("a")->get_computed_style("color") == "rgb(255, 0, 0)");
	// A class or attribute change, again and again: one pass each.
	const int before = passes(view);
	for (int i = 0; i < 5; i++) {
		view->get_element_by_id("a")->set_style("color", i % 2 ? "blue" : "green");
		frames(view, 4);
	}
	CHECK_MESSAGE(passes(view) - before == 5, "five changes with quiet frames between: passes");
	memdelete(view);
}

TEST_CASE("[HtmlUI][View8] a transition started by a style change still runs to its end, then the page is quiet") {
	HtmlView *view = TestHtmlUIEventCost::make_view(String(STYLE) + "<div id='a'>x</div><div id='t'></div>" + rows(20));
	frames(view, 4);
	Ref<HtmlElement> t = view->get_element_by_id("t");
	t->set_style("opacity", "0.2");
	const int start = passes(view);
	frames(view, 6);
	const double mid = t->get_computed_style("opacity").to_float();
	CHECK(mid < 1.0);
	CHECK(mid > 0.2);
	CHECK(passes(view) - start >= 6); // a pass a frame while it runs
	frames(view, 20);
	CHECK(Math::is_equal_approx((float)t->get_computed_style("opacity").to_float(), 0.2f));
	const int done = passes(view);
	frames(view, 10);
	CHECK_MESSAGE(passes(view) == done, "after the transition ended: passes in 10 frames");
	memdelete(view);
}

TEST_CASE("[HtmlUI][View8][Prompts] glyph labels follow the device on one pass, a frame or a forced update") {
	TestHtmlUIPrompts::DeviceGuard device;
	TestHtmlUIScreens::ActionGuard guard;
	guard.add("v8_act", TestHtmlUIScreens::key(Key::ENTER));
	guard.add("v8_act", TestHtmlUIScreens::joy_button(JoyButton::A, true));
	String h = String(STYLE);
	for (int i = 0; i < 20; i++) {
		h += vformat("<godot-input id='p%d' action='v8_act'></godot-input>", i);
	}
	HtmlView *view = TestHtmlUIEventCost::make_view(h + rows(20));
	frames(view, 4);
	Ref<HtmlElement> p0 = view->get_element_by_id("p0");
	Ref<HtmlElement> p19 = view->get_element_by_id("p19");
	CHECK(p0->get_attribute("data-glyph-label") == "Enter");
	const int quiet = passes(view);
	HtmlView::set_input_device("gamepad", "xbox");
	frames(view, 6);
	print_line(vformat("VIEW8 counts: 20 prompts, the device changes, 6 frames: %d passes", passes(view) - quiet));
	CHECK_MESSAGE(passes(view) - quiet == 1, "device change, 6 frames: passes");
	CHECK(p0->get_attribute("data-glyph-label") == "A");
	CHECK(p19->get_attribute("data-glyph-label") == "A");
	// A forced update sees a device change nothing queued.
	HtmlView::set_input_device("gamepad", "playstation");
	view->update_now();
	CHECK(p0->get_attribute("data-glyph-label") == "Cross");
	CHECK(p19->get_attribute("data-glyph-label") == "Cross");
	// And a settled one is not made to run again.
	const int settled = passes(view);
	view->update_now();
	view->update_now();
	CHECK(passes(view) == settled);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View8][SceneTree] a theme variant reaches the page on one pass, from a frame or a forced update") {
	ThemeDB *db = ThemeDB::get_singleton();
	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->set_manual_clock(true);
	holder->add_child(view);
	view->load_html_string(String(STYLE) + "<div id='a'>x</div>" + rows(20));
	view->update_now();
	frames(view, 4);
	const NodeId root = view->get_dom().get_document_element();
	static const StringName attribute("data-theme");
	CHECK(view->get_dom().get_attribute(root, attribute) == nullptr);
	const int quiet = passes(view);
	db->set_theme_variant("dark");
	frames(view, 6);
	print_line(vformat("VIEW8 counts: the theme variant changes, 6 frames: %d passes", passes(view) - quiet));
	CHECK_MESSAGE(passes(view) - quiet == 1, "theme switch, 6 frames: passes");
	REQUIRE(view->get_dom().get_attribute(root, attribute) != nullptr);
	CHECK(*view->get_dom().get_attribute(root, attribute) == "dark");
	// A Theme above the page: its variant reaches the page through a forced update, as it does through a frame.
	Ref<Theme> panel;
	panel.instantiate();
	holder->set_theme(panel);
	db->set_theme_variant(String());
	panel->set_stylesheet_variant("colour-blind");
	view->update_now();
	REQUIRE(view->get_dom().get_attribute(root, attribute) != nullptr);
	CHECK(*view->get_dom().get_attribute(root, attribute) == "colour-blind");
	memdelete(holder);
}

static double cycle_us(HtmlView *p_view, const std::function<void(int)> &p_change, int p_frames) {
	Vector<double> times;
	int n = 0;
	for (int rep = 0; rep < 15; rep++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 40; i++) {
			p_change(n++);
			frames(p_view, p_frames);
		}
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (rep > 0) {
			times.push_back(double(t1 - t0) / 40.0);
		}
	}
	times.sort();
	return times[times.size() / 2];
}

TEST_CASE("[HtmlUI][Bench786] a change and three quiet frames, a quiet frame, a forced update of a settled page") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_786").is_empty()) {
		return;
	}
	TestHtmlUIPrompts::DeviceGuard device;
	TestHtmlUIScreens::ActionGuard guard;
	guard.add("v8_act", TestHtmlUIScreens::key(Key::ENTER));
	guard.add("v8_act", TestHtmlUIScreens::joy_button(JoyButton::A, true));
	String h = String(STYLE) + "<div id='a'>x</div>";
	HtmlView *view = TestHtmlUIEventCost::make_view(h + rows(1500));
	frames(view, 6);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	const double change_us = cycle_us(view, [&](int i) { a->set_style("color", i % 2 ? "red" : "blue"); }, 3);
	const double quiet_us = cycle_us(view, [&](int) {}, 3) / 3.0;
	double force_us = 0.0;
	{
		Vector<double> times;
		for (int rep = 0; rep < 15; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 400; i++) {
				view->update_now();
			}
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0) / 400.0);
			}
		}
		times.sort();
		force_us = times[times.size() / 2];
	}
	memdelete(view);
	String p = String(STYLE);
	for (int i = 0; i < 30; i++) {
		p += String("<godot-input action='v8_act'></godot-input>");
	}
	view = TestHtmlUIEventCost::make_view(p + rows(1500));
	frames(view, 6);
	const double prompts_us = cycle_us(view, [&](int i) { HtmlView::set_input_device("gamepad", i % 2 ? "xbox" : "playstation"); }, 3);
	memdelete(view);
	print_line(vformat("BENCH_RESULT {\"b786\":{\"change_cycle_us\":%.1f,\"quiet_frame_us\":%.2f,\"forced_settled_us\":%.2f,\"prompts_cycle_us\":%.1f}}", change_us, quiet_us, force_us, prompts_us));
}

} // namespace TestHtmlUIView8
