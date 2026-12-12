/**************************************************************************/
/*  test_html_ui_viewport_overflow.h                                      */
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
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// CSS Overflow 3, "Overflow: propagation to the viewport": the root element's overflow (or, when that is visible, the first body
// child's) belongs to the viewport, and the element it came from is used as overflow: visible.

namespace TestHtmlUIViewportOverflow {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int count_ops(HtmlView *p_view, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

static Ref<InputEventMouseButton> wheel(const Vector2 &p_pos) {
	Ref<InputEventMouseButton> w;
	w.instantiate();
	w->set_position(p_pos);
	w->set_button_index(MouseButton::WHEEL_DOWN);
	w->set_pressed(true);
	return w;
}

TEST_CASE("[HtmlUI][ViewportOverflow] the body's overflow passes to the viewport: no clip, used as visible") {
	HtmlView *v = make_view("<style>body{overflow:hidden;height:100px;margin:0} #a{height:50px} #b{height:300px;background:#0f0}</style><div id=a></div><div id=b></div>");
	CHECK(count_ops(v, PAINT_PUSH_CLIP) == 0); // it was one clip, to the body's own 100px
	CHECK(v->get_element_at(Vector2(10, 200)).is_valid()); // below the body's box, still the page
	CHECK(v->get_element_at(Vector2(10, 200))->get_id() == "b");
	CHECK(v->get_computed_style(v->get_body(), "overflow") == "hidden"); // what was written, not the used value
	memdelete(v);
}

TEST_CASE("[HtmlUI][ViewportOverflow] a body that passed its overflow up is not a block formatting context") {
	// The 30px margin of #a collapses through the body: body and #a both start at 30.
	HtmlView *v = make_view("<style>body{overflow:hidden;margin:0} #a{margin-top:30px;height:50px}</style><div id=a></div>");
	CHECK(rect_of(v, "a").position.y == doctest::Approx(30.0f));
	CHECK(v->get_body()->get_bounding_rect().position.y == doctest::Approx(30.0f));
	memdelete(v);
}

TEST_CASE("[HtmlUI][ViewportOverflow] the root's overflow wins, and then the body keeps its own") {
	HtmlView *v = make_view("<style>html{overflow:hidden} body{overflow:auto;margin:0;height:100px} #a{height:300px;background:#0f0}</style><div id=a></div>");
	CHECK(v->get_layout_tree().document_scroll_size.y <= 300.0f); // the body scrolls its 300px, the document does not
	CHECK(v->get_body()->get_scroll_size().y == doctest::Approx(300.0f));
	CHECK(count_ops(v, PAINT_PUSH_CLIP) == 1); // the body clips
	memdelete(v);
}

TEST_CASE("[HtmlUI][ViewportOverflow] hidden on the body stops the wheel, scrollTo still moves the viewport, auto shows a bar") {
	HtmlView *v = make_view("<style>body{overflow:hidden;margin:0} #a{height:900px}</style><div id=a></div>");
	v->gui_input(wheel(Vector2(50, 50)));
	v->update_now();
	CHECK(v->get_scroll_offset().y == 0.0f);
	v->scroll_to(Vector2(0, 200), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	v->update_now();
	CHECK(v->get_scroll_offset().y == doctest::Approx(200.0f));
	memdelete(v);

	v = make_view("<style>body{overflow:auto;margin:0} #a{height:900px}</style><div id=a></div>");
	v->gui_input(wheel(Vector2(50, 50)));
	v->update_now();
	CHECK(v->get_scroll_offset().y > 0.0f);
	memdelete(v);
}

TEST_CASE("[HtmlUI][ViewportOverflow] changing the root's overflow at run time hands the viewport from the body to the root and back") {
	HtmlView *v = make_view("<style>body{overflow:hidden;margin:0;height:100px} #a{height:300px;background:#0f0}</style><div id=a></div>");
	CHECK(count_ops(v, PAINT_PUSH_CLIP) == 0);
	v->get_document_element()->set_style("overflow", "auto");
	v->update_now();
	CHECK(count_ops(v, PAINT_PUSH_CLIP) == 1); // the root's own is not visible any more: the body clips by itself
	v->get_document_element()->set_style("overflow", "");
	v->update_now();
	CHECK(count_ops(v, PAINT_PUSH_CLIP) == 0);
	memdelete(v);
}

} // namespace TestHtmlUIViewportOverflow
