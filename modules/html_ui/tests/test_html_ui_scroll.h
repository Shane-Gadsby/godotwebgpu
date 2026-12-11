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

struct ActionGuard {
	Vector<StringName> added;
	InputMap *owned_map = nullptr;
	Input *owned_input = nullptr;
	ActionGuard() {
		if (!InputMap::get_singleton()) {
			owned_map = memnew(InputMap);
			owned_map->load_default(); // the ui_* actions
		}
		HtmlView::ensure_input_actions();
		if (!Input::get_singleton()) {
			owned_input = memnew(Input);
		}
	}
	void add(const StringName &p_action, const Ref<InputEvent> &p_event) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.2f);
			added.push_back(p_action);
		}
		if (added.has(p_action)) {
			map->action_add_event(p_action, p_event);
		}
	}
	~ActionGuard() {
		for (const StringName &a : added) {
			InputMap::get_singleton()->erase_action(a);
		}
		if (owned_input) {
			memdelete(owned_input);
		}
		if (owned_map) {
			memdelete(owned_map);
		}
	}
};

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

struct Recorder : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
	void on_snap(const Ref<HtmlEvent> &p_event, const String &p_name) {
		const Ref<HtmlElement> inl = p_event->get_snap_target_inline();
		const Ref<HtmlElement> blk = p_event->get_snap_target_block();
		log.push_back(p_name + ":" + (inl.is_valid() ? inl->get_id() : String("-")) + "/" + (blk.is_valid() ? blk->get_id() : String("-")));
	}
	String joined() const { return String(",").join(log); }
	int count(const String &p_prefix) const {
		int n = 0;
		for (const String &l : log) {
			n += l.begins_with(p_prefix) ? 1 : 0;
		}
		return n;
	}
};

static void run(HtmlView *p_view, double p_seconds, double p_step = 1.0 / 60.0) {
	for (double t = 0.0; t < p_seconds; t += p_step) {
		p_view->process_frame_for_test(p_step);
	}
}

static Ref<InputEventScreenTouch> touch(int p_index, const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(p_index);
	t->set_position(p_pos);
	t->set_pressed(p_pressed);
	return t;
}

static Ref<InputEventScreenDrag> touch_drag(int p_index, const Vector2 &p_pos, const Vector2 &p_relative, const Vector2 &p_velocity) {
	Ref<InputEventScreenDrag> d;
	d.instantiate();
	d->set_index(p_index);
	d->set_position(p_pos);
	d->set_relative(p_relative);
	d->set_velocity(p_velocity);
	return d;
}

static Ref<InputEventKey> key(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	return k;
}

// Eight 100 px cards in a 300 px flex row that scrolls sideways (500 px of range), ids c0 to c7.
static String carousel(const String &p_container_style, const String &p_card_style = "scroll-snap-align: start") {
	String html = "<div id='c' tabindex='0' style='display:flex;overflow-x:auto;width:300px;height:50px;" + p_container_style + "'>";
	for (int i = 0; i < 8; i++) {
		html += vformat("<div id='c%d' style='flex:none;width:100px;height:50px;%s'>%d</div>", i, i == 3 ? p_card_style + ";" + "" : p_card_style, i);
	}
	return html + "</div>";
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

TEST_CASE("[HtmlUI][Scroll] mandatory snapping: a wheel notch moves one card, programmatic scrolls land on a card") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(view->get_computed_style(c, "scroll-snap-type") == "x mandatory");
	const Vector2 inside = c->get_bounding_rect().get_center();
	view->gui_input(wheel(inside, MouseButton::WHEEL_RIGHT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(100.0f));
	view->gui_input(wheel(inside, MouseButton::WHEEL_RIGHT));
	view->gui_input(wheel(inside, MouseButton::WHEEL_RIGHT)); // two notches in a row, the second while the first still moves
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f));
	view->gui_input(wheel(inside, MouseButton::WHEEL_LEFT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f));
	c->scroll_to(Vector2(330, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f)); // the nearest card, at once
	c->scroll_to(Vector2(370, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(400.0f));
	c->scroll_to(Vector2(9999, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(500.0f)); // the range ends there: the last two cards cannot both be at the start
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] proximity snapping only snaps when the scroll ends near a snap position") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x proximity", "scroll-snap-align: start; margin-right: 200px"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	// Cards are now 300 px apart; a proximity snap reaches a third of the 300 px port.
	c->scroll_to(Vector2(80, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(0.0f));
	c->scroll_to(Vector2(150, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(150.0f)); // 150 px from either: out of reach, stays
	c->scroll_to(Vector2(320, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] snap alignment, scroll-padding and scroll-margin set the snap positions") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory; scroll-padding: 0 30px", "scroll-snap-align: center"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	// Center: the card's middle (x + 50) at the middle of the 240 px between the paddings (30 + 120).
	c->scroll_to(Vector2(1, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(0.0f)); // card 0 would want -100: the range starts at 0
	c->scroll_to(Vector2(95, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(100.0f)); // card 2: 250 - 150 = 100
	memdelete(view);
	view = make_view(carousel("scroll-snap-type: x mandatory; scroll-padding-left: 25px; scroll-padding-right: 40px", "scroll-snap-align: start"));
	c = view->get_element_by_id("c");
	c->scroll_to(Vector2(190, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(175.0f)); // card 2 at 200, minus the 25 px of padding
	memdelete(view);
	view = make_view(carousel("scroll-snap-type: x mandatory", "scroll-snap-align: end"));
	c = view->get_element_by_id("c");
	c->scroll_to(Vector2(190, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f)); // card 2 ends at 300: 300 - 300 + 200
	memdelete(view);
	view = make_view(carousel("scroll-snap-type: x mandatory", "scroll-snap-align: start; scroll-margin-left: 20px"));
	c = view->get_element_by_id("c");
	c->scroll_to(Vector2(190, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(c->get_scroll_position().x == doctest::Approx(180.0f)); // the margin grows the area to the left
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] scroll-snap-stop: always cannot be scrolled past") {
	HtmlView *view = make_view("<div id='c' style='display:flex;overflow-x:auto;width:300px;height:50px;scroll-snap-type:x mandatory'>"
							   "<div style='flex:none;width:100px;scroll-snap-align:start'></div><div style='flex:none;width:100px;scroll-snap-align:start'></div>"
							   "<div id='stop' style='flex:none;width:100px;scroll-snap-align:start;scroll-snap-stop:always'></div><div style='flex:none;width:100px;scroll-snap-align:start'></div>"
							   "<div style='flex:none;width:100px;scroll-snap-align:start'></div><div style='flex:none;width:100px;scroll-snap-align:start'></div></div>");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(view->get_computed_style(view->get_element_by_id("stop"), "scroll-snap-stop") == "always");
	c->scroll_by(Vector2(300, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT); // would end at 300, the card after the stop
	// Programmatic scrolls have only an end position: no direction, so no stop to respect.
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f));
	c->scroll_to(Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	view->gui_input(wheel(c->get_bounding_rect().get_center(), MouseButton::WHEEL_RIGHT));
	view->gui_input(wheel(c->get_bounding_rect().get_center(), MouseButton::WHEEL_RIGHT));
	view->gui_input(wheel(c->get_bounding_rect().get_center(), MouseButton::WHEEL_RIGHT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f).epsilon(0.001)); // three notches: the 3rd card is the stop's neighbour: 100, 200, 300
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a snap container stays on its card when the layout changes") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	c->scroll_to(Vector2(300, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	run(view, 0.3); // the scroll ends, and the container remembers the card
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f));
	view->get_element_by_id("c0")->set_style("width", "150px"); // everything after it moves 50 px
	view->update_now();
	CHECK(c->get_scroll_position().x == doctest::Approx(350.0f)); // still on card 3
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a mandatory container starts on a snap position") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory; padding-left: 0", "scroll-snap-align: start; margin-left: 0"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(c->get_scroll_position().x == doctest::Approx(0.0f));
	view->get_element_by_id("c0")->set_style("margin-left", "30px"); // card 0's snap position is 30 now; the range starts at 0
	view->update_now();
	CHECK(c->get_scroll_position().x == doctest::Approx(30.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a touch fling lands on the card its coasting would end near") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	const Vector2 p = c->get_bounding_rect().get_center();
	view->gui_input(touch(0, p, true));
	view->process_frame_for_test(0.016);
	for (int i = 1; i <= 4; i++) {
		view->gui_input(touch_drag(0, p - Vector2(10.0f * i, 0), Vector2(-10, 0), Vector2(-600, 0)));
		view->process_frame_for_test(0.016);
	}
	view->gui_input(touch(0, p - Vector2(40, 0), false));
	// 40 px dragged, 600 px/s: a plain fling would coast another 150 px; the cards are 100 apart, so it ends on the second one.
	run(view, 1.5);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f));
	// A slow drag that stops lands on the nearest card.
	view->gui_input(touch(0, p, true));
	view->process_frame_for_test(0.016);
	view->gui_input(touch_drag(0, p - Vector2(30, 0), Vector2(-30, 0), Vector2(0, 0)));
	view->process_frame_for_test(0.016);
	view->gui_input(touch(0, p - Vector2(30, 0), false));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f)); // 230 is nearest to 200
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] keyboard and page scrolling move one snap position at a time") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory;", "scroll-snap-align: start") + "<button id='b'>b</button>", Size2(400, 300));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	c->focus();
	view->gui_input(key(Key::RIGHT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(100.0f));
	view->gui_input(key(Key::RIGHT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f));
	view->gui_input(key(Key::LEFT));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(100.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] focus scrolls a card to its snap alignment") {
	HtmlView *view = make_view("<div id='c' style='display:flex;overflow-x:auto;width:300px;height:50px;scroll-snap-type:x mandatory;scroll-padding:0 100px'>"
							   "<button id='b0' style='flex:none;width:100px;scroll-snap-align:center'>0</button><button id='b1' style='flex:none;width:100px;scroll-snap-align:center'>1</button>"
							   "<button id='b2' style='flex:none;width:100px;scroll-snap-align:center'>2</button><button id='b3' style='flex:none;width:100px;scroll-snap-align:center'>3</button>"
							   "<button id='b4' style='flex:none;width:100px;scroll-snap-align:center'>4</button><button id='b5' style='flex:none;width:100px;scroll-snap-align:center'>5</button></div>");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	view->get_element_by_id("b3")->focus();
	view->get_element_by_id("b3")->scroll_into_view();
	run(view, 1.0);
	// Card 3 spans 300-400; centred in the 100 px between the paddings it is at 350 - (100 + 50) = 200.
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] scrollend, scrollsnapchange and scrollsnapchanging events") {
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	Recorder rec;
	c->add_event_listener("scrollend", callable_mp(&rec, &Recorder::on).bind("end"));
	c->add_event_listener("scrollsnapchange", callable_mp(&rec, &Recorder::on_snap).bind("change"));
	c->add_event_listener("scrollsnapchanging", callable_mp(&rec, &Recorder::on_snap).bind("changing"));
	view->process_frame_for_test(0.016);
	CHECK(rec.joined() == ""); // the first snap, at layout, is silent
	view->gui_input(wheel(c->get_bounding_rect().get_center(), MouseButton::WHEEL_RIGHT));
	run(view, 0.05);
	CHECK(rec.count("end") == 0); // still moving
	CHECK(rec.count("changing:c1/") == 1); // announced when the animation to card 1 begins
	run(view, 1.0);
	CHECK(rec.count("end") == 1);
	CHECK(rec.count("change:c1/") == 1);
	CHECK(rec.joined().find("change") > rec.joined().find("changing"));
	run(view, 1.0);
	CHECK(rec.count("end") == 1); // once
	// A programmatic scroll to a position far away: one more of each.
	c->scroll_to(Vector2(400, 0), HtmlView::SCROLL_BEHAVIOR_SMOOTH);
	run(view, 2.0);
	CHECK(rec.count("end") == 2);
	CHECK(rec.count("change:c4/") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] smooth scrolling: progress over frames, scrollend at the end, instant on request") {
	HtmlView *view = make_view("<div id='s' style='overflow-y:auto;height:100px;scroll-behavior:smooth'><div style='height:1000px'></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	Recorder rec;
	s->add_event_listener("scrollend", callable_mp(&rec, &Recorder::on).bind("end"));
	s->add_event_listener("scroll", callable_mp(&rec, &Recorder::on).bind("scroll"));
	s->scroll_to(Vector2(0, 500));
	CHECK(s->get_scroll_position().y == 0.0f);
	view->process_frame_for_test(0.05);
	const float a = s->get_scroll_position().y;
	view->process_frame_for_test(0.05);
	const float b = s->get_scroll_position().y;
	CHECK(a > 0.0f);
	CHECK(b > a);
	CHECK(b < 500.0f);
	CHECK(rec.count("end") == 0);
	run(view, 2.0);
	CHECK(s->get_scroll_position().y == doctest::Approx(500.0f));
	CHECK(rec.count("end") == 1);
	CHECK(rec.count("scroll") > 3);
	s->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(s->get_scroll_position().y == doctest::Approx(100.0f));
	run(view, 0.5);
	CHECK(rec.count("end") == 2);
	s->scroll_by(Vector2(0, 50), HtmlView::SCROLL_BEHAVIOR_SMOOTH);
	s->scroll_by(Vector2(0, 50), HtmlView::SCROLL_BEHAVIOR_SMOOTH); // adds to where the first is going
	run(view, 2.0);
	CHECK(s->get_scroll_position().y == doctest::Approx(200.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] scrollend follows a wheel scroll after a pause") {
	HtmlView *view = make_view("<div id='s' style='overflow-y:auto;height:100px'><div style='height:1000px'></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	Recorder rec;
	s->add_event_listener("scrollend", callable_mp(&rec, &Recorder::on).bind("end"));
	view->gui_input(wheel(s->get_bounding_rect().get_center()));
	run(view, 0.05);
	CHECK(rec.count("end") == 0);
	view->gui_input(wheel(s->get_bounding_rect().get_center()));
	run(view, 0.05);
	CHECK(rec.count("end") == 0);
	run(view, 0.2);
	CHECK(rec.count("end") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] anchor links scroll to the target's start and honour scroll-padding and smooth scrolling") {
	HtmlView *view = make_view("<style>html { scroll-padding-top: 40px }</style><a id='l' href='#t'>go</a><div style='height:800px'></div><div id='t' style='height:50px'>target</div><div style='height:800px'></div>", Size2(300, 200));
	view->get_element_by_id("l")->click();
	// Target at 800 + link height: its top goes to the padding line, 40 px down.
	const float top = view->get_element_by_id("t")->get_bounding_rect().position.y;
	CHECK(top == doctest::Approx(40.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] the shoulder buttons page a snap container") {
	ActionGuard guard;
	HtmlView *view = make_view(carousel("scroll-snap-type: x mandatory;") + "<button id='b'>b</button>", Size2(400, 300));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	c->focus();
	Ref<InputEventJoypadButton> next;
	next.instantiate();
	next->set_button_index(JoyButton::RIGHT_SHOULDER);
	next->set_pressed(true);
	view->gui_input(next);
	run(view, 1.0);
	// A page is 262 px of the 300; the nearest snap position past that is the third card's.
	CHECK(c->get_scroll_position().x == doctest::Approx(300.0f));
	Ref<InputEventJoypadButton> previous;
	previous.instantiate();
	previous->set_button_index(JoyButton::LEFT_SHOULDER);
	previous->set_pressed(true);
	view->gui_input(previous);
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(0.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] overscroll-behavior stops the scroll from chaining to the container outside") {
	const String page = "<div id='outer' style='overflow-y:auto;height:150px;width:200px'><div id='inner' style='overflow-y:auto;height:100px;%s'><div style='height:300px'></div></div><div style='height:600px'></div></div>";
	for (const String style : { String(""), String("overscroll-behavior: contain"), String("overscroll-behavior-y: none") }) {
		HtmlView *view = make_view(vformat(page, style));
		Ref<HtmlElement> inner = view->get_element_by_id("inner");
		Ref<HtmlElement> outer = view->get_element_by_id("outer");
		const Vector2 p = inner->get_bounding_rect().get_center();
		inner->scroll_to(Vector2(0, 1000), HtmlView::SCROLL_BEHAVIOR_INSTANT); // its end: 200 px
		REQUIRE(inner->get_scroll_position().y == doctest::Approx(200.0f));
		view->gui_input(wheel(p));
		run(view, 0.2);
		if (style.is_empty()) {
			CHECK(outer->get_scroll_position().y > 0.0f); // the chain goes on
		} else {
			CHECK(outer->get_scroll_position().y == 0.0f);
		}
		// Away from its end the inner box scrolls first either way.
		inner->scroll_to(Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		outer->scroll_to(Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		view->gui_input(wheel(p));
		run(view, 0.2);
		CHECK(inner->get_scroll_position().y == doctest::Approx(48.0f));
		CHECK(outer->get_scroll_position().y == 0.0f);
		memdelete(view);
	}
}

} // namespace TestHtmlUIScroll
