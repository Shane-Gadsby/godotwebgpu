/**************************************************************************/
/*  test_html_ui_containing_block.h                                       */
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

#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// A transform other than `none` makes its element the containing block of absolutely positioned and fixed descendants
// (CSS Transforms 1, section 2) and a stacking context. The style engine used to class every transform change as
// paint-only, so toggling it left those descendants where the old containing block had put them.

namespace TestHtmlUIContainingBlock {

using namespace HtmlUI;

static const char *PAGE =
		"<body style='margin:0'><div id='host' style='margin:50px 0 0 40px;width:200px;height:100px;%s'>"
		"<div id='fx' style='position:fixed;left:10px;top:10px;width:20px;height:20px'></div>"
		"<div id='ab' style='position:absolute;right:5px;bottom:5px;width:10px;height:10px'></div>"
		"<div id='inner' style='position:fixed;left:3px;top:4px;width:5px;height:5px'></div>"
		"</div></body>";

static HtmlView *make_view(const String &p_host_style) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(vformat(String(PAGE), p_host_style));
	view->update_now();
	return view;
}

static Rect2 layout_rect(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	return t.boxes[t.node_to_box[e->get_node()]].border_rect;
}

// The out-of-flow descendants must sit where a page loaded with the final style puts them.
static void check_same_as_fresh(HtmlView *p_view, const String &p_host_style, const String &p_what) {
	HtmlView *fresh = make_view(p_host_style);
	for (const char *id : { "host", "fx", "ab", "inner" }) {
		const Rect2 got = layout_rect(p_view, id);
		const Rect2 want = layout_rect(fresh, id);
		CHECK_MESSAGE(got.is_equal_approx(want), p_what, " #", id, ": ", got, " instead of ", want);
	}
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][Layout] toggling transform moves the containing block of absolute and fixed descendants") {
	HtmlView *view = make_view("");
	// The three arms differ: no transform (viewport and initial containing block), transform (the host).
	HtmlView *with_transform = make_view("transform:translate(0,0)");
	CHECK_FALSE(layout_rect(view, "fx").is_equal_approx(layout_rect(with_transform, "fx")));
	memdelete(with_transform);

	view->get_element_by_id("host")->set_style("transform", "translate(0, 0)");
	view->update_now();
	check_same_as_fresh(view, "transform:translate(0,0)", "none -> transform");

	view->get_element_by_id("host")->set_style("transform", "none");
	view->update_now();
	check_same_as_fresh(view, "", "transform -> none");

	view->get_element_by_id("host")->set_style("transform", "scale(2)");
	view->update_now();
	view->get_element_by_id("host")->set_style("transform", "translate(30px, 20px) rotate(10deg)");
	view->update_now();
	check_same_as_fresh(view, "transform:translate(30px,20px) rotate(10deg)", "transform -> another transform");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Layout] a class toggling transform relays the fixed descendants out too") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(String("<style>.t{transform:translateX(10px)}</style>") + vformat(String(PAGE), ""));
	view->update_now();
	Ref<HtmlElement> host = view->get_element_by_id("host");
	host->add_class("t");
	view->update_now();
	HtmlView *fresh = memnew(HtmlView);
	fresh->set_size(Size2(400, 300));
	fresh->load_html_string(String("<style>.t{transform:translateX(10px)}</style>") + vformat(String(PAGE), "").replace("id='host'", "id='host' class='t'"));
	fresh->update_now();
	CHECK(layout_rect(view, "fx").is_equal_approx(layout_rect(fresh, "fx")));
	CHECK(layout_rect(view, "ab").is_equal_approx(layout_rect(fresh, "ab")));
	memdelete(fresh);
	memdelete(view);
}

} // namespace TestHtmlUIContainingBlock
