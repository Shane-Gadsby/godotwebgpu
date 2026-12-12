/**************************************************************************/
/*  test_html_ui_anchor_scope.h                                           */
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

// Task 232, the leftovers of the anchor positioning work: anchor-scope, position-visibility: anchors-visible with scrolled clips,
// anchors in vertical writing modes, and the select control's height. Every expectation was read from Chrome 159 (the parity
// fixtures pos_anchor_scope, pos_anchor_area_wm_* and pos_anchor_fn_wm_* hold the geometry; what is painted is here).

namespace TestHtmlUIAnchorScope {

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

static bool is_hidden(HtmlView *p_view, const char *p_id) {
	const LayoutTree &tree = p_view->get_layout_tree();
	return tree.boxes[tree.node_to_box[p_view->get_element_by_id(p_id)->get_node()]].position_hidden;
}

// What Chrome 159 painted for this page (a green 40x30 target under each anchor, tried in a screenshot): the targets hidden at the start,
// and after each scroll. The nine scenes: the anchor in view (1), beyond the clip (2), half in it (3), scrolled out (4), scrolled in (5),
// a scroller inside a scroller (6), a target inside the clip itself (7), overflow: clip (8), a fixed target whose anchor is far below the fold (9).
static const char *VIS_PAGE = "<style>body{margin:0;height:3000px} .s{position:absolute;width:100px;height:60px;overflow:hidden} .in{position:absolute;width:300px;height:300px}"
							  " .a{position:absolute;width:30px;height:20px;anchor-name:--a} .t{position:absolute;width:40px;height:30px;position-anchor:--a;left:anchor(left);top:anchor(bottom)}</style>"
							  "<div class='s' id='s1' style='left:0;top:0'><div class='in'><div class='a' style='left:10px;top:10px'></div></div></div><div class='t' id='t1'></div>"
							  "<div class='s' id='s2' style='left:200px;top:0'><div class='in'><div class='a' style='left:150px;top:10px'></div></div></div><div class='t' id='t2'></div>"
							  "<div class='s' id='s3' style='left:400px;top:0'><div class='in'><div class='a' style='left:85px;top:10px'></div></div></div><div class='t' id='t3'></div>"
							  "<div class='s' id='s4' style='left:0;top:200px'><div class='in'><div class='a' style='left:10px;top:10px'></div></div></div><div class='t' id='t4'></div>"
							  "<div class='s' id='s5' style='left:200px;top:200px'><div class='in'><div class='a' style='left:150px;top:10px'></div></div></div><div class='t' id='t5'></div>"
							  "<div class='s' id='s6' style='left:400px;top:200px;width:120px'><div class='in' style='width:600px'><div class='s' id='s6i' style='left:150px;top:0'><div class='in' style='width:200px'><div class='a' style='left:10px;top:10px'></div></div></div></div></div><div class='t' id='t6'></div>"
							  "<div class='s' id='s8' style='left:200px;top:400px;overflow:clip'><div class='in'><div class='a' style='left:150px;top:10px'></div></div></div><div class='t' id='t8'></div>"
							  "<div class='a' id='a9' style='left:400px;top:2000px'></div><div class='t' id='t9' style='position:fixed'></div>";

TEST_CASE("[HtmlUI][AnchorScope] anchors-visible hides a box whose anchor is clipped away, and shows it again when a scroll brings the anchor back") {
	HtmlView *view = make_view(VIS_PAGE);
	CHECK_FALSE(is_hidden(view, "t1"));
	CHECK(is_hidden(view, "t2"));
	CHECK_FALSE(is_hidden(view, "t3")); // half in view is in view
	CHECK_FALSE(is_hidden(view, "t4"));
	CHECK(is_hidden(view, "t5"));
	CHECK(is_hidden(view, "t6")); // the inner scroller is outside what the outer one shows
	CHECK(is_hidden(view, "t8")); // overflow: clip clips as well
	CHECK_FALSE(is_hidden(view, "t9")); // the viewport is no clip: the anchor far below the fold does not hide a fixed box
	// Scrolled in.
	view->get_element_by_id("s5")->scroll_to(Vector2(150, 0));
	view->update_now();
	CHECK_FALSE(is_hidden(view, "t5"));
	// Scrolled out (the anchor is at 10 to 40 in a scroller 100 wide).
	view->get_element_by_id("s4")->scroll_to(Vector2(80, 0));
	view->update_now();
	CHECK(is_hidden(view, "t4"));
	view->get_element_by_id("s4")->scroll_to(Vector2(0, 0));
	view->update_now();
	CHECK_FALSE(is_hidden(view, "t4"));
	// The inner scroller sits at 150 in an outer one 120 wide: scrolling the outer by 150 shows it.
	view->get_element_by_id("s6")->scroll_to(Vector2(150, 0));
	view->update_now();
	CHECK_FALSE(is_hidden(view, "t6"));
	// ... and scrolling the inner one by 60 takes the anchor (10 to 40) out of it.
	view->get_element_by_id("s6i")->scroll_to(Vector2(60, 0));
	view->update_now();
	CHECK(is_hidden(view, "t6"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] anchor-scope parses and serialises: none, all, or dashed names") {
	HtmlView *view = make_view("<style>#a{anchor-scope:all} #b{anchor-scope:--x, --y} #c{anchor-scope:--x all} #d{anchor-scope:foo} #e{anchor-scope:none} #f{anchor-scope:all;anchor-scope:bogus}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div><div id='e'></div><div id='f'></div><div id='g'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("anchor-scope") == "all");
	CHECK(view->get_element_by_id("b")->get_computed_style("anchor-scope") == "--x, --y");
	CHECK(view->get_element_by_id("c")->get_computed_style("anchor-scope") == "none"); // `all` does not mix with names
	CHECK(view->get_element_by_id("d")->get_computed_style("anchor-scope") == "none"); // a name needs the dashes
	CHECK(view->get_element_by_id("e")->get_computed_style("anchor-scope") == "none");
	CHECK(view->get_element_by_id("f")->get_computed_style("anchor-scope") == "all"); // the invalid one is dropped
	CHECK(view->get_element_by_id("g")->get_computed_style("anchor-scope") == "none"); // not inherited
	memdelete(view);
}

static const char *SCOPE_CSS = "<style>body{margin:0} .c{position:absolute;width:180px;height:90px} .a{position:absolute;width:20px;height:10px;anchor-name:--a} .a1{left:10px;top:20px} .a3{left:110px;top:20px}"
							   " .t{position:absolute;width:20px;height:10px;position-anchor:--a;left:anchor(left);top:anchor(bottom)}";

TEST_CASE("[HtmlUI][AnchorScope] a scope hides its anchors from boxes outside it, and limits the boxes inside it to its own") {
	// Chrome 159: outside a scope the last anchor wins, a box outside sees none of a scope's, nested scopes see their own only.
	HtmlView *view = make_view(String(SCOPE_CSS) + "</style>"
												   "<div class='c' style='left:0;top:0'><div class='a a1'></div><div class='a a3'></div><div class='t' id='t0'></div></div>"
												   "<div class='c' style='left:200px;top:0'><div style='anchor-scope:--a'><div class='a a1'></div></div><div class='t' id='t1'></div></div>"
												   "<div class='c' style='left:400px;top:0'><div style='anchor-scope:--a'><div class='a a1'></div><div style='anchor-scope:--a'><div class='a a3'></div><div class='t' id='t2i'></div></div>"
												   "<div class='t' id='t2o' style='top:anchor(top)'></div></div></div>"
												   "<div class='c' style='left:600px;top:0'><div style='anchor-scope:all'><div class='a a1'></div></div><div class='t' id='t3'></div></div>"
												   "<div class='c' style='left:0;top:100px'><div style='anchor-scope:--other'><div class='a a1'></div><div class='t' id='t4'></div></div></div>");
	CHECK(rect_of(view, "t0").position == Vector2(110, 30));
	CHECK(rect_of(view, "t1").position == Vector2(200, 0)); // no anchor: both insets auto, the static position
	CHECK(rect_of(view, "t2i").position == Vector2(510, 30));
	CHECK(rect_of(view, "t2o").position == Vector2(410, 20));
	CHECK(rect_of(view, "t3").position == Vector2(600, 0));
	CHECK(rect_of(view, "t4").position == Vector2(10, 130)); // a scope for another name changes nothing
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] an anchor after the box that is positioned absolutely is not used, one in the flow is, and the last of several wins") {
	HtmlView *view = make_view(String(SCOPE_CSS) + " .f{width:20px;height:10px;anchor-name:--a;margin:20px 0 0 50px}</style>"
												   "<div class='c' style='left:0;top:0'><div class='t' id='t0'></div><div class='a a1'></div></div>"
												   "<div class='c' style='left:200px;top:0'><div class='t' id='t1'></div><div class='f'></div></div>"
												   "<div class='c' style='left:400px;top:0'><div class='f' style='margin-left:50px'></div><div class='t' id='t2'></div><div class='f' style='margin-left:150px'></div></div>"
												   "<div class='a a3' style='left:100px;top:300px'></div><div class='c' style='left:600px;top:0'><div class='t' id='t3'></div></div>");
	CHECK(rect_of(view, "t0").position == Vector2(0, 0)); // the anchor is absolutely positioned and later
	CHECK(rect_of(view, "t1").position == Vector2(250, 30)); // in the flow: fine
	CHECK(rect_of(view, "t2").position.x == 550); // the last one, though it comes after the box
	CHECK(rect_of(view, "t3").position == Vector2(600, 0)); // outside the containing block
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] anchors-visible counts the anchors a box is positioned by: the ones its insets name and a position-area's, not a bare position-anchor") {
	// Chrome 159: a box whose only link to a clipped anchor is `position-anchor` or anchor-size() stays; one with any anchor() in view stays;
	// one positioned only by anchors that are clipped away goes.
	HtmlView *view = make_view("<style>body{margin:0} .s{position:absolute;width:100px;height:60px;overflow:hidden} .in{position:absolute;width:300px;height:300px}"
							   " .a{position:absolute;width:30px;height:20px} .t{position:absolute;width:40px;height:30px}</style>"
							   "<div class='s' style='left:0;top:0'><div class='in'><div class='a' style='left:150px;top:10px;anchor-name:--c1'></div><div class='a' style='left:160px;top:10px;anchor-name:--c2'></div></div></div>"
							   "<div class='a' id='v' style='left:300px;top:100px;anchor-name:--v'></div>"
							   "<div class='t' id='bare' style='position-anchor:--c1;left:0;top:100px'></div>"
							   "<div class='t' id='size' style='position-anchor:--c1;left:0;top:200px;width:anchor-size(width)'></div>"
							   "<div class='t' id='one' style='position-anchor:--c1;left:anchor(--c1 left);top:anchor(--v bottom)'></div>"
							   "<div class='t' id='both' style='position-anchor:--c1;left:anchor(--c1 left);top:anchor(--c2 bottom)'></div>"
							   "<div class='t' id='area' style='position-anchor:--c1;inset:auto;position-area:bottom'></div>"
							   "<div class='t' id='default_only_clipped' style='position-anchor:--c1;left:anchor(--v left);top:anchor(--v top)'></div>");
	CHECK_FALSE(is_hidden(view, "bare"));
	CHECK_FALSE(is_hidden(view, "size"));
	CHECK_FALSE(is_hidden(view, "one"));
	CHECK(is_hidden(view, "both"));
	CHECK(is_hidden(view, "area"));
	CHECK_FALSE(is_hidden(view, "default_only_clipped"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] an anchor with no area is in sight while its point is inside the clip, the edge included") {
	HtmlView *view = make_view("<style>body{margin:0} .s{position:absolute;width:100px;height:60px;overflow:hidden;left:0;top:0} .a{position:absolute;width:0;height:0}"
							   " .t{position:absolute;width:20px;height:20px}</style>"
							   "<div class='s'><div class='a' style='left:100px;top:10px;anchor-name:--e'></div></div><div class='t' id='edge' style='left:anchor(--e left);top:anchor(--e top)'></div>"
							   "<div class='s' style='left:200px'><div class='a' style='left:101px;top:10px;anchor-name:--p'></div></div><div class='t' id='past' style='left:anchor(--p left);top:anchor(--p top)'></div>");
	CHECK_FALSE(is_hidden(view, "edge"));
	CHECK(is_hidden(view, "past"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] position-area keywords: physical and logical ones do not mix, and logical ones follow the containing block's writing mode") {
	HtmlView *view = make_view("<style>#a{position-area:top inline-start} #b{position-area:start left} #c{position-area:bottom start} #d{position-area:x-self-start} #e{position-area:x-start y-end}"
							   " #f{position-area:block-start inline-end} #g{position-area:center start} #h{position-area:self-start self-end} #i{position-area:span-all}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div><div id='e'></div><div id='f'></div><div id='g'></div><div id='h'></div><div id='i'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("position-area") == "none");
	CHECK(view->get_element_by_id("b")->get_computed_style("position-area") == "none");
	CHECK(view->get_element_by_id("c")->get_computed_style("position-area") == "none");
	CHECK(view->get_element_by_id("d")->get_computed_style("position-area") == "none"); // Chrome 159 has no x-self-start
	CHECK(view->get_element_by_id("e")->get_computed_style("position-area") == "x-start y-end");
	CHECK(view->get_element_by_id("f")->get_computed_style("position-area") == "block-start inline-end");
	CHECK(view->get_element_by_id("g")->get_computed_style("position-area") == "center start");
	CHECK(view->get_element_by_id("h")->get_computed_style("position-area") == "self-start self-end");
	CHECK(view->get_element_by_id("i")->get_computed_style("position-area") == "span-all");
	memdelete(view);
}

static const char *WM_PAGE = "<style>body{margin:0} .c{position:absolute;width:100px;height:60px;left:0;top:0} .a{position:absolute;left:60px;top:35px;width:30px;height:20px}"
							 " .t{position:absolute;position-anchor:--a;width:10px;height:10px}</style>";

TEST_CASE("[HtmlUI][AnchorScope] anchor() and anchor-size() resolve their logical keywords in a vertical writing mode") {
	// Chrome 159 (pos_anchor_fn_wm_vrl): in vertical-rl block-start is the right side, inline-start the top; sizes follow the axes.
	HtmlView *view = make_view(String(WM_PAGE) + "<div class='c' style='writing-mode:vertical-rl'><div class='a' style='anchor-name:--a'></div>"
												 "<div class='t' id='s' style='left:anchor(start);top:anchor(start)'></div>"
												 "<div class='t' id='e' style='right:anchor(end);bottom:anchor(end)'></div>"
												 "<div class='t' id='i' style='left:0;top:0;width:anchor-size(inline);height:anchor-size(block)'></div>"
												 "<div class='t' id='p' style='left:anchor(50%);top:anchor(25%)'></div></div>");
	CHECK(rect_of(view, "s").position == Vector2(90, 35));
	CHECK(rect_of(view, "e").position == Vector2(50, 45));
	CHECK(rect_of(view, "i") == Rect2(0, 0, 20, 30)); // the inline size is the anchor's height
	CHECK(rect_of(view, "p").position == Vector2(75, 40));
	memdelete(view);
	view = make_view(String(WM_PAGE) + "<div class='c' style='writing-mode:sideways-lr'><div class='a' style='anchor-name:--a'></div>"
									   "<div class='t' id='s' style='left:anchor(start);top:anchor(start)'></div>"
									   "<div class='t' id='p' style='left:anchor(50%);top:anchor(25%)'></div></div>");
	CHECK(rect_of(view, "s").position == Vector2(60, 55)); // lines run upwards: inline-start is the bottom
	CHECK(rect_of(view, "p").position == Vector2(75, 50)); // and a percentage counts from there
	memdelete(view);
	view = make_view(String(WM_PAGE) + "<div class='c'><div class='a' style='anchor-name:--a'></div>"
									   "<div class='t' id='s' style='writing-mode:vertical-rl;left:anchor(self-start);top:anchor(self-start)'></div>"
									   "<div class='t' id='b' style='writing-mode:vertical-rl;left:anchor(start);top:anchor(start)'></div></div>");
	CHECK(rect_of(view, "s").position == Vector2(90, 35)); // the box's own writing mode
	CHECK(rect_of(view, "b").position == Vector2(60, 35)); // start is the containing block's, here horizontal
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] position-area cells and try tactics in a vertical writing mode") {
	HtmlView *view = make_view(String(WM_PAGE) + "<div class='c' style='writing-mode:vertical-rl'><div class='a' style='anchor-name:--a'></div>"
												 "<div class='t' id='bs' style='position-area:block-start;width:auto;height:auto;justify-self:stretch;align-self:stretch'></div>"
												 "<div class='t' id='is' style='position-area:inline-start;width:auto;height:auto;justify-self:stretch;align-self:stretch'></div>"
												 "<div class='t' id='f' style='position-area:inline-end;width:20px;height:20px;position-try-fallbacks:flip-inline'></div></div>");
	CHECK(rect_of(view, "bs") == Rect2(90, 0, 10, 60)); // block-start is the right column
	CHECK(rect_of(view, "is") == Rect2(0, 0, 100, 35)); // inline-start is the top row
	// inline-end is the 5px row under the anchor: a 20px box does not fit, flip-inline (which mirrors the vertical axis here) puts it above.
	CHECK(rect_of(view, "f").position.y == 15);
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] the select of appearance: base-select is sized as Chrome sizes it") {
	// Chrome 159: padding 0.25em 0.5em, a 0.5em gap before the arrow, the face's own line height, the width of what is shown.
	HtmlView *view = make_view("<style>body{margin:0;line-height:20px} select,::picker(select){appearance:base-select} select{font:inherit}</style>"
							   "<select id='a'><option>Aa</option><option>Bbbbbbbbbbbbbbb</option></select>"
							   "<select id='b' style='padding:6px 8px;font-size:24px'><option>Aa</option></select>");
	CHECK(rect_of(view, "a").size.y == 30); // 2 border, 8 padding, 20 line
	CHECK(rect_of(view, "b").size.y == 34); // the 20px line height of the page, not the font's normal one at 24px
	const float shown = rect_of(view, "a").size.x;
	view->get_element_by_id("a")->set_value("Bbbbbbbbbbbbbbb");
	view->update_now();
	CHECK(rect_of(view, "a").size.x > shown); // follows the selected option, not the widest
	memdelete(view);
}

TEST_CASE("[HtmlUI][AnchorScope] the viewport scrolls for a body that passed its overflow up: scrollTop of body is 0 in standards mode, the document's in quirks mode") {
	// Chrome 159: window.scrollTo(0, 200) with body{overflow:auto}: document.documentElement.scrollTop 200, document.body.scrollTop 0,
	// body.scrollHeight 900, documentElement.clientHeight the viewport's; in quirks mode body.scrollTop is the document's.
	const char *style = "<style>body{margin:0;overflow:auto} #a{height:900px}</style><div id=a></div>";
	HtmlView *v = make_view(String("<!DOCTYPE html>") + style, Size2(400, 300));
	v->scroll_to(Vector2(0, 200), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	v->update_now();
	CHECK(v->get_scroll_offset().y == doctest::Approx(200.0f));
	CHECK(v->get_document_element()->get_scroll_position().y == doctest::Approx(200.0f));
	CHECK(v->get_body()->get_scroll_position().y == 0.0f);
	CHECK(v->get_body()->get_scroll_size().y == doctest::Approx(900.0f));
	// A body that passed its overflow up does not clip: the box below its height is still the page.
	CHECK(rect_of(v, "a").size.y == 900);
	memdelete(v);
	v = make_view(style, Size2(400, 300));
	v->scroll_to(Vector2(0, 200), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	v->update_now();
	CHECK(v->get_body()->get_scroll_position().y == doctest::Approx(200.0f));
	memdelete(v);
}

} // namespace TestHtmlUIAnchorScope
