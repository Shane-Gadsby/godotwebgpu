/**************************************************************************/
/*  test_html_ui_anchor.h                                                 */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Anchor positioning: the properties, anchor() and anchor-size(), position-area, the try fallbacks, position-visibility, the implicit
// anchor of a popover, and the order boxes that anchor to each other are laid out in. (Layout against Chrome is in the parity
// fixtures pos_anchor_*.)

namespace TestHtmlUIAnchor {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_bounding_rect() : Rect2();
}

static const char *BASE = "<style>body{margin:0} .a{position:absolute;width:100px;height:40px} .t{position:absolute;width:60px;height:30px}";

TEST_CASE("[HtmlUI][Anchor] the properties parse, serialise and reject what they should") {
	HtmlView *view = make_view(String(BASE) + " #a{anchor-name:--x, --y;position-anchor:--x;position-area:top span-left;position-try-fallbacks:flip-block, --named flip-inline, bottom;position-try-order:most-width;position-visibility:no-overflow}"
											  " #b{position-anchor:auto;position-try:most-height flip-start;position-visibility:always} #c{position-area:nonsense;anchor-name:foo;position-try-order:big}</style><div id='a'></div><div id='b'></div><div id='c'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_computed_style("anchor-name") == "--x, --y");
	CHECK(a->get_computed_style("position-anchor") == "--x");
	CHECK(a->get_computed_style("position-area") == "top span-left");
	CHECK(a->get_computed_style("position-try-fallbacks") == "flip-block, --named flip-inline, bottom");
	CHECK(a->get_computed_style("position-try-order") == "most-width");
	CHECK(a->get_computed_style("position-visibility") == "no-overflow");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK(b->get_computed_style("position-anchor") == "auto");
	CHECK(b->get_computed_style("position-try-order") == "most-height");
	CHECK(b->get_computed_style("position-try-fallbacks") == "flip-start");
	CHECK(b->get_computed_style("position-visibility") == "always");
	Ref<HtmlElement> c = view->get_element_by_id("c"); // invalid declarations leave the initial values
	CHECK(c->get_computed_style("position-area") == "none");
	CHECK(c->get_computed_style("anchor-name") == "none");
	CHECK(c->get_computed_style("position-try-order") == "normal");
	CHECK(c->get_computed_style("position-anchor") == "normal");
	CHECK(c->get_computed_style("position-visibility") == "anchors-visible");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] anchor() and anchor-size() place a box against its anchor, and follow it") {
	HtmlView *view = make_view(String(BASE) + " #a{left:200px;top:100px;anchor-name:--a} #t{position-anchor:--a;top:anchor(bottom);left:calc(anchor(left) + 10px);width:anchor-size(width);height:anchor-size(self-block, 7px)}"
											  " #u{position-anchor:--a;top:anchor(--none bottom, 11px);left:anchor(--a 50%);bottom:anchor(--a top)}</style><div class='a' id='a'></div><div class='t' id='t'></div><div class='t' id='u'></div>");
	CHECK(rect_of(view, "t") == Rect2(210, 140, 100, 40)); // anchor-size(self-block) is the anchor's height here
	// A missing anchor takes the fallback; the box's other insets still apply.
	CHECK(rect_of(view, "u").position.x == doctest::Approx(250.0f));
	CHECK(rect_of(view, "u").position.y == doctest::Approx(11.0f));
	// The anchor moves: the box follows without being touched.
	view->get_element_by_id("a")->set_style("left", "300px");
	view->update_now();
	CHECK(rect_of(view, "t").position.x == doctest::Approx(310.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] an anchor() with no anchor, or on the wrong axis, makes the inset auto") {
	HtmlView *view = make_view(String(BASE) + " #a{left:200px;top:100px;anchor-name:--a} #t{top:anchor(--missing bottom);left:anchor(--a top);}"
											  " #u{position-anchor:--a;top:anchor(bottom);left:anchor(left)} #v{top:anchor(bottom);left:anchor(left)}</style><div class='a' id='a'></div><div class='t' id='t'></div><div class='t' id='u'></div><div class='t' id='v'></div>");
	CHECK(rect_of(view, "t").position == Vector2(0, 0)); // both auto: the static position
	CHECK(rect_of(view, "u").position == Vector2(200, 140));
	CHECK(rect_of(view, "v").position == Vector2(0, 0)); // the default anchor needs position-anchor (or auto)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] position-area, its alignment and the try fallbacks") {
	HtmlView *view = make_view(String(BASE) + " #a{left:350px;top:10px;anchor-name:--a} #t{position-anchor:--a;position-area:top;position-try-fallbacks:bottom} #u{position-anchor:--a;position-area:bottom right}</style>"
											  "<div class='a' id='a'></div><div class='t' id='t'></div><div class='t' id='u'></div>");
	// `top` has no room above an anchor at y=10: the box takes the `bottom` fallback, centred under the anchor.
	CHECK(rect_of(view, "t") == Rect2(370, 50, 60, 30));
	// `bottom right`: below and to the right of the anchor, against it.
	CHECK(rect_of(view, "u") == Rect2(450, 50, 60, 30));
	// With room, the first option stays.
	view->get_element_by_id("a")->set_style("top", "200px");
	view->update_now();
	CHECK(rect_of(view, "t") == Rect2(370, 170, 60, 30));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] position-visibility hides a box whose anchor is clipped away or that overflows") {
	HtmlView *view = make_view(String(BASE) + " #clip{position:absolute;left:0;top:0;width:100px;height:50px;overflow:hidden} #a{position:absolute;left:10px;top:80px;anchor-name:--a}"
											  " #t{position-anchor:--a;top:anchor(bottom);left:0} #o{top:anchor(--b bottom);left:700px;width:200px;position-visibility:no-overflow;position-anchor:--b}"
											  " #b{left:10px;top:10px;anchor-name:--b}</style><div id='clip'><div class='a' id='a'></div></div><div class='t' id='t'></div><div class='t' id='o'></div><div class='a' id='b'></div>");
	const LayoutTree &tree = view->get_layout_tree();
	auto hidden = [&](const char *p_id) { return tree.boxes[tree.node_to_box[view->get_element_by_id(p_id)->get_node()]].position_hidden; };
	CHECK(hidden("t")); // its anchor is outside what #clip shows
	CHECK(hidden("o")); // 700 + 200 overflows the 800px view
	CHECK_FALSE(hidden("b"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a popover opened by a popovertarget button is anchored to it") {
	HtmlView *view = make_view(String(BASE) + " button{position:absolute;left:300px;top:200px;width:80px;height:30px;padding:0;border:0;margin:0} #p{margin:0;inset:auto;width:100px;height:40px;padding:0;border:0;position-area:bottom}"
											  " #q{margin:0;inset:auto;width:100px;height:40px;padding:0;border:0;top:anchor(bottom);left:anchor(left)}</style><button id='b' popovertarget='p'>b</button><div id='p' popover>p</div><div id='q' popover=manual>q</div>");
	view->get_element_by_id("b")->click();
	view->update_now();
	CHECK(rect_of(view, "p") == Rect2(290, 230, 100, 40)); // centred under the button
	// The implicit anchor is for position-area; anchor() needs `position-anchor: auto`.
	view->get_element_by_id("q")->show_popover(view->get_element_by_id("b"));
	view->update_now();
	CHECK(rect_of(view, "q").position == Vector2(0, 0)); // anchor() found no anchor: both insets auto, the static position (as Chrome)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] boxes anchored to each other settle in dependency order, and a cycle ends") {
	HtmlView *view = make_view(String(BASE) + " #a{left:100px;top:100px;anchor-name:--a} #t1{position-anchor:--a;left:anchor(left);top:anchor(bottom);anchor-name:--t1;width:50px;height:20px}"
											  " #t2{position-anchor:--t1;left:anchor(right);top:anchor(top);width:50px;height:20px}"
											  " #c1{position-anchor:--c2;left:anchor(left);top:anchor(bottom);anchor-name:--c1;width:10px;height:10px}"
											  " #c2{position-anchor:--c1;left:anchor(left);top:anchor(bottom);anchor-name:--c2;width:10px;height:10px}</style>"
											  "<div class='a' id='a'></div><div id='t1' class='t'></div><div id='t2' class='t'></div><div id='c1' class='t'></div><div id='c2' class='t'></div>");
	// t2 anchors to t1, which anchors to `a`: t1 is placed before t2 reads it. (Chrome ignores an absolutely positioned anchor that comes
	// after the box in tree order, so the boxes are in dependency order in the document.)
	CHECK(rect_of(view, "t1") == Rect2(100, 140, 50, 20));
	CHECK(rect_of(view, "t2") == Rect2(150, 140, 50, 20));
	// The cycle does not hang: one of the pair is placed against the other, the other has no valid anchor.
	CHECK(rect_of(view, "c1").size == Vector2(10, 10));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a box anchored to something in a scrolled list follows it, and goes when the anchor is scrolled out") {
	HtmlView *view = make_view(String(BASE) + " #list{position:absolute;left:50px;top:50px;width:200px;height:100px;overflow:auto} .row{height:40px;width:150px}"
											  " #row3{anchor-name:--r} #tip{inset:auto;margin:0;padding:0;border:0;position-anchor:--r;top:anchor(bottom);left:anchor(right);width:60px;height:20px;position-visibility:anchors-visible}</style>"
											  "<div id='list'><div class='row'></div><div class='row'></div><div class='row'></div><div class='row' id='row3'></div><div class='row'></div><div class='row'></div></div><div class='t' id='tip' popover=manual></div>");
	view->get_element_by_id("tip")->show_popover();
	view->update_now();
	// row3 is at y = 50 + 120 = 170, below the list's 100px window (50..150): its anchor is clipped away, so the tooltip is hidden.
	const LayoutTree &tree = view->get_layout_tree();
	auto hidden = [&]() { return tree.boxes[tree.node_to_box[view->get_element_by_id("tip")->get_node()]].position_hidden; };
	CHECK(hidden());
	// Scroll the list by 60: row3 is drawn at y = 110, inside the window; the tooltip sits under it and shows.
	view->get_element_by_id("list")->scroll_to(Vector2(0, 60));
	view->update_now();
	CHECK_FALSE(hidden());
	CHECK(rect_of(view, "tip").position == Vector2(200, 150));
	view->get_element_by_id("list")->scroll_to(Vector2(0, 70));
	view->update_now();
	CHECK(rect_of(view, "tip").position == Vector2(200, 140));
	memdelete(view);
}

} // namespace TestHtmlUIAnchor
