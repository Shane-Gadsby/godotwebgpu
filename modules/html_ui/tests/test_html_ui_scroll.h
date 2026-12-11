/**************************************************************************/
/*  test_html_ui_screens.h                                                */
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

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Scrolling: wheel without a forced pass, hit testing under scroll, scroll snapping, smooth scrolling and scrollend, overscroll
// containment, scroll-driven animations and scrollbars. Time is the view's manual clock (process_frame_for_test).

namespace TestHtmlUIScroll {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventMouseButton> wheel(const Vector2 &p_pos, MouseButton p_button = MouseButton::WHEEL_DOWN) {
	Ref<InputEventMouseButton> w;
	w.instantiate();
	w->set_position(p_pos);
	w->set_button_index(p_button);
	w->set_pressed(true);
	return w;
}

static NodeId node_at(HtmlView *p_view, const Vector2 &p_pos) {
	const LayoutTree &tree = p_view->get_layout_tree();
	const BoxId b = tree.hit_test(p_pos);
	return b == INVALID_BOX ? INVALID_NODE : tree.boxes[b].node;
}

TEST_CASE("[HtmlUI][Scroll] a wheel notch does not force a style and layout pass") {
	HtmlView *view = make_view("<div id='s' style='overflow:auto;height:100px'><div style='height:2000px'>tall</div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const Vector2 inside = s->get_bounding_rect().get_center();
	view->process_frame_for_test(0.016);
	const int64_t before = view->get_paint_stats()["updates"];
	view->gui_input(wheel(inside));
	CHECK((int64_t)view->get_paint_stats()["updates"] == before); // the pass the scroll queued runs in the frame, not in the handler
	view->process_frame_for_test(0.016);
	CHECK((int64_t)view->get_paint_stats()["updates"] == before + 1);
	CHECK(view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[s->get_node()]].scroll_offset.y > 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a wheel notch still sees a change made since the last pass") {
	HtmlView *view = make_view("<div id='s' style='overflow:auto;height:100px'><div id='t' style='height:50px'>x</div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const Vector2 inside = s->get_bounding_rect().get_center();
	view->get_element_by_id("t")->set_style("height", "2000px"); // no frame ran: the box tree is still the short one
	view->gui_input(wheel(inside));
	view->process_frame_for_test(0.016);
	CHECK(view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[s->get_node()]].scroll_offset.y > 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] hit testing follows the scroll offsets") {
	HtmlView *view = make_view("<div id='s' style='overflow:auto;height:100px;width:200px'><div id='a' style='height:100px'>a</div><div id='b' style='height:100px'>b</div><div id='c' style='height:100px'>c</div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	CHECK(node_at(view, Vector2(10, 50)) == view->get_element_by_id("a")->get_node());
	view->gui_input(wheel(Vector2(10, 50)));
	view->gui_input(wheel(Vector2(10, 50)));
	view->process_frame_for_test(0.016);
	const float off = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[s->get_node()]].scroll_offset.y;
	REQUIRE(off == doctest::Approx(96.0f));
	// 50 px below the top of the box is 146 px into the content: the second row.
	CHECK(node_at(view, Vector2(10, 50)) == view->get_element_by_id("b")->get_node());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] snap, padding, overscroll and scrollbar properties parse and serialise") {
	HtmlView *view = make_view("<style>#a { scroll-snap-type: x mandatory; scroll-snap-align: center start; scroll-snap-stop: always; scroll-padding: 10px 20px; overscroll-behavior: contain none; scrollbar-width: thin; scrollbar-color: #ff0000 #00ff00; scrollbar-gutter: stable both-edges }"
							   "#b { scroll-snap-type: y; scroll-snap-align: start; scroll-padding-left: 25%; overscroll-behavior-y: contain; scrollbar-gutter: auto }"
							   "#c { scroll-snap-type: both proximity; scroll-snap-align: none end; scrollbar-color: auto; scrollbar-width: none }</style><div id='a'></div><div id='b'></div><div id='c'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(view->get_computed_style(a, "scroll-snap-type") == "x mandatory");
	CHECK(view->get_computed_style(a, "scroll-snap-align") == "center start");
	CHECK(view->get_computed_style(a, "scroll-snap-stop") == "always");
	CHECK(view->get_computed_style(a, "scroll-padding") == "10px 20px");
	CHECK(view->get_computed_style(a, "overscroll-behavior") == "contain none");
	CHECK(view->get_computed_style(a, "scrollbar-width") == "thin");
	CHECK(view->get_computed_style(a, "scrollbar-color") == "rgb(255, 0, 0) rgb(0, 255, 0)");
	CHECK(view->get_computed_style(a, "scrollbar-gutter") == "stable both-edges");
	CHECK(view->get_computed_style(b, "scroll-snap-type") == "y");
	CHECK(view->get_computed_style(b, "scroll-snap-align") == "start");
	CHECK(view->get_computed_style(b, "scroll-padding-left") == "25%");
	CHECK(view->get_computed_style(b, "scroll-padding-top") == "auto");
	CHECK(view->get_computed_style(b, "overscroll-behavior-x") == "auto");
	CHECK(view->get_computed_style(b, "overscroll-behavior-y") == "contain");
	CHECK(view->get_computed_style(b, "scrollbar-gutter") == "auto");
	CHECK(view->get_computed_style(c, "scroll-snap-type") == "both");
	CHECK(view->get_computed_style(c, "scroll-snap-align") == "none end");
	CHECK(view->get_computed_style(c, "scrollbar-color") == "auto");
	CHECK(view->get_computed_style(c, "scrollbar-width") == "none");
	// scrollbar-color is inherited, the rest is not.
	view->get_element_by_id("a")->set_inner_html("<span id='k'></span>");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("k"), "scrollbar-color") == "rgb(255, 0, 0) rgb(0, 255, 0)");
	CHECK(view->get_computed_style(view->get_element_by_id("k"), "scroll-snap-type") == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] invalid values are dropped") {
	HtmlView *view = make_view("<style>#a { scroll-snap-type: sideways; scroll-snap-align: start start start; scrollbar-gutter: both-edges; overscroll-behavior: hidden; scrollbar-width: wide }</style><div id='a'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(view->get_computed_style(a, "scroll-snap-type") == "none");
	CHECK(view->get_computed_style(a, "scroll-snap-align") == "none");
	CHECK(view->get_computed_style(a, "scrollbar-gutter") == "auto");
	CHECK(view->get_computed_style(a, "overscroll-behavior") == "auto");
	CHECK(view->get_computed_style(a, "scrollbar-width") == "auto");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] timeline properties parse and serialise") {
	HtmlView *view = make_view("<style>@keyframes k { from { opacity: 0 } to { opacity: 1 } }"
							   "#a { animation: k 1s linear; animation-timeline: scroll(); animation-range: entry 10% exit 90% }"
							   "#b { animation-name: k, k, k, k; animation-timeline: scroll(root inline), view(y 10px 20px), --named, none; animation-range-start: cover 25%; animation-range-end: 80% }"
							   "#c { scroll-timeline: --bar x; view-timeline-name: --card; view-timeline-axis: inline; view-timeline-inset: 10px auto; timeline-scope: --bar, --card }"
							   "#d { animation-name: k; animation-range: contain }</style><div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(view->get_computed_style(a, "animation-timeline") == "scroll()");
	CHECK(view->get_computed_style(a, "animation-range-start") == "entry 10%");
	CHECK(view->get_computed_style(a, "animation-range-end") == "exit 90%");
	CHECK(view->get_computed_style(b, "animation-timeline") == "scroll(root inline), view(y 10px 20px), --named, none");
	CHECK(view->get_computed_style(b, "animation-range-start") == "cover 25%, cover 25%, cover 25%, cover 25%");
	CHECK(view->get_computed_style(b, "animation-range-end") == "80%, 80%, 80%, 80%");
	CHECK(view->get_computed_style(c, "scroll-timeline-name") == "--bar");
	CHECK(view->get_computed_style(c, "scroll-timeline-axis") == "x");
	CHECK(view->get_computed_style(c, "view-timeline-name") == "--card");
	CHECK(view->get_computed_style(c, "view-timeline-axis") == "inline");
	CHECK(view->get_computed_style(c, "view-timeline-inset") == "10px auto");
	CHECK(view->get_computed_style(c, "timeline-scope") == "--bar, --card");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "animation-range-start") == "contain");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "animation-range-end") == "contain 100%");
	memdelete(view);
}

} // namespace TestHtmlUIScroll
