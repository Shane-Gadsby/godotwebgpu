/**************************************************************************/
/*  test_html_ui_node2d_parent.h                                          */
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

#include "scene/2d/node_2d.h"
#include "scene/gui/color_rect.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_view.h"

// A full-rect HtmlView under a Node2D (which has no rect for anchors to resolve against) fills the viewport, as it does as the
// root of the scene in the 2D view, instead of collapsing to its minimum size around the Node2D's origin. Only stretched anchors
// do; a centred HtmlView still sits on the origin, and stock Controls keep stock behaviour.

namespace TestHtmlUINode2DParent {

static HtmlView *add_view(Node *p_parent, Control::LayoutPreset p_preset) {
	HtmlView *view = memnew(HtmlView);
	view->load_html_string("<div>Start</div><div>Options</div><div>Credits</div>");
	p_parent->add_child(view);
	view->set_anchors_and_offsets_preset(p_preset);
	return view;
}

TEST_CASE("[SceneTree][HtmlUI] a full-rect HtmlView under a Node2D fills the viewport") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2 viewport_size = root->get_visible_rect().size;
	REQUIRE(viewport_size.x > 0);
	REQUIRE(viewport_size.y > 0);

	Node2D *holder = memnew(Node2D);
	root->add_child(holder);

	SUBCASE("full rect fills the viewport from the Node2D's origin") {
		HtmlView *view = add_view(holder, Control::PRESET_FULL_RECT);
		CHECK(view->get_position() == Point2());
		CHECK(view->get_size() == viewport_size);
		// It moves with the Node2D: the page is laid out in the Node2D's space.
		holder->set_position(Point2(100, 50));
		CHECK(view->get_global_position() == Point2(100, 50));
		CHECK(view->get_size() == viewport_size);
	}

	SUBCASE("a stretch on one axis takes the viewport on that axis only") {
		HtmlView *view = add_view(holder, Control::PRESET_TOP_WIDE);
		CHECK(view->get_size().x == viewport_size.x);
		CHECK(view->get_size().y == view->get_combined_minimum_size().y);
	}

	SUBCASE("centred anchors still sit on the Node2D's origin") {
		HtmlView *view = add_view(holder, Control::PRESET_CENTER);
		const Size2 min_size = view->get_combined_minimum_size();
		CHECK(view->get_size() == min_size);
		CHECK(view->get_position() == (-min_size / 2).floor());
	}

	SUBCASE("a stock Control keeps stock behaviour") {
		ColorRect *rect = memnew(ColorRect);
		holder->add_child(rect);
		rect->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(rect->get_size() == Size2());
	}

	SUBCASE("it follows the viewport when the window is resized") {
		HtmlView *view = add_view(holder, Control::PRESET_FULL_RECT);
		const Size2i old_size = root->get_size();
		root->set_size(old_size + Size2i(64, 32));
		const Size2 resized = root->get_visible_rect().size;
		if (resized != viewport_size) {
			CHECK(view->get_size() == resized);
		}
		root->set_size(old_size);
		CHECK(view->get_size() == root->get_visible_rect().size);
	}

	SUBCASE("moved out from under the Node2D it stops following the viewport") {
		HtmlView *view = add_view(holder, Control::PRESET_FULL_RECT);
		Control *parent = memnew(Control);
		root->add_child(parent);
		parent->set_size(Size2(200, 100));
		view->reparent(parent, false);
		CHECK(view->get_size() == Size2(200, 100));
		parent->set_size(Size2(300, 150));
		CHECK(view->get_size() == Size2(300, 150));
		root->remove_child(parent);
		memdelete(parent);
	}

	root->remove_child(holder);
	memdelete(holder);
}

} // namespace TestHtmlUINode2DParent
