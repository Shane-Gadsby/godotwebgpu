/**************************************************************************/
/*  test_html_ui_viewport_height_min.h                                    */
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

#include "core/object/message_queue.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_view.h"

// An HtmlView's minimum height is its content's height (content_minimum_size), and a page as tall as the view (100vh, or
// html and body at 100%) with a margin around it is always that margin taller than the view: measured at the view's own height,
// the minimum followed the view and a full-rect view grew by the margins every frame, forever (a menu at 11,488 px in a 720 px
// window). The content's height is measured with no height to fill, and a page whose styles read the view's height gives none.

namespace TestHtmlUIViewportHeightMin {

static HtmlView *add_full_rect(const String &p_html, const String &p_css) {
	HtmlView *view = memnew(HtmlView);
	if (!p_css.is_empty()) {
		view->add_stylesheet_string(p_css);
	}
	view->load_html_string(p_html);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	return view;
}

// Frames of the loop that grew the view: lay out, measure, let the Control take its new minimum size.
static void run_frames(HtmlView *p_view, int p_frames) {
	for (int i = 0; i < p_frames; i++) {
		p_view->update_now();
		(void)p_view->get_combined_minimum_size();
		MessageQueue::get_singleton()->flush();
	}
}

TEST_CASE("[SceneTree][HtmlUI] a page as tall as the view does not make a full-rect HtmlView grow") {
	const Size2 viewport_size = SceneTree::get_singleton()->get_root()->get_visible_rect().size;
	REQUIRE(viewport_size.y > 0);
	const char *menu = "<div class='menu'><div>Start</div><div>Options</div><div>Credits</div></div>";

	SUBCASE("a 100vh div inside the body's margin") {
		HtmlView *view = add_full_rect(String("<!DOCTYPE html>") + menu, ".menu{display:flex;flex-direction:column;justify-content:center;height:100vh;gap:20px}");
		run_frames(view, 12);
		CHECK(view->get_size() == viewport_size);
		CHECK(view->get_position() == Point2());
		// Its height is the view's: it gives no minimum height of its own.
		CHECK(view->get_measured_min_size().y == 0.0f);
		memdelete(view);
	}

	SUBCASE("the same page in quirks mode") {
		HtmlView *view = add_full_rect(menu, ".menu{height:100vh}");
		run_frames(view, 12);
		CHECK(view->get_size() == viewport_size);
		memdelete(view);
	}

	SUBCASE("html and body at 100% with the body's margin") {
		HtmlView *view = add_full_rect(String("<!DOCTYPE html>") + menu, "html,body{height:100%}");
		run_frames(view, 12);
		CHECK(view->get_size() == viewport_size);
		CHECK(view->get_position() == Point2());
		memdelete(view);
	}

	SUBCASE("a page with a height of its own still gives it as the minimum") {
		HtmlView *view = add_full_rect("<!DOCTYPE html><div style='height:1500px'>tall</div>", "body{margin:10px}");
		run_frames(view, 12);
		CHECK(view->get_measured_min_size().y == 1520.0f);
		CHECK(view->get_size().y == 1520.0f);
		run_frames(view, 12);
		CHECK(view->get_size().y == 1520.0f); // and stays there
		memdelete(view);
	}
}

} // namespace TestHtmlUIViewportHeightMin
