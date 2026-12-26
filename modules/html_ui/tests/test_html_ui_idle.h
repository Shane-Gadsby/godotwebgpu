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

#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/canvas_item_material.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_fixed_work.h"
#include "modules/html_ui/view/html_element.h"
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

} // namespace TestHtmlUIIdle
