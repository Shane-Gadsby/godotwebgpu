/**************************************************************************/
/*  test_html_ui_scroll.h                                                 */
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
	// The first input after another test used touch or the gamepad switches the input device (a static), which restyles once: settle that first.
	view->gui_input(wheel(inside));
	view->process_frame_for_test(0.016);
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

// The logical scroll-padding and scroll-margin longhands and shorthands name the side margin-inline-start and the like name (the expected
// sides are what Chrome 159 reports for the same declarations).
TEST_CASE("[HtmlUI][Scroll] scroll-padding and scroll-margin have logical longhands") {
	HtmlView *view = make_view("<style>div{scroll-padding-inline-start:7px;scroll-margin-block-end:9px}"
							   "#r{direction:rtl}#v{writing-mode:vertical-rl}#l{writing-mode:vertical-lr}#vr{writing-mode:vertical-rl;direction:rtl}#sl{writing-mode:sideways-lr}"
							   "#s{direction:rtl;scroll-padding-inline:3px 4px;scroll-margin-block:5px 6px}#t{scroll-padding-block-start:11px;scroll-padding-inline-end:12px;scroll-margin-inline-start:13px;scroll-margin-block-start:14px}</style>"
							   "<div id='h'></div><div id='r'></div><div id='v'></div><div id='l'></div><div id='vr'></div><div id='sl'></div><div id='s'></div><div id='t'></div>");
	auto sides = [&](const char *p_id, const char *p_prop) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		String out;
		for (const char *side : { "top", "right", "bottom", "left" }) {
			out += view->get_computed_style(e, vformat("%s-%s", p_prop, side)) + " ";
		}
		return out.strip_edges();
	};
	CHECK(sides("h", "scroll-padding") == "auto auto auto 7px"); // inline-start is the left in a horizontal, left to right element
	CHECK(sides("r", "scroll-padding") == "auto 7px auto auto"); // the right in rtl
	CHECK(sides("v", "scroll-padding") == "7px auto auto auto"); // the top in vertical-rl
	CHECK(sides("vr", "scroll-padding") == "auto auto 7px auto"); // the bottom when that one is rtl
	CHECK(sides("sl", "scroll-padding") == "auto auto 7px auto"); // sideways-lr's lines run bottom to top
	CHECK(sides("h", "scroll-margin") == "0px 0px 9px 0px"); // block-end: the bottom
	CHECK(sides("v", "scroll-margin") == "0px 0px 0px 9px"); // vertical-rl stacks blocks towards the left: its block-end is the left
	CHECK(sides("l", "scroll-margin") == "0px 9px 0px 0px"); // and vertical-lr's is the right
	CHECK(sides("s", "scroll-padding") == "auto 3px auto 4px");
	CHECK(sides("s", "scroll-margin") == "5px 0px 6px 0px");
	CHECK(view->get_computed_style(view->get_element_by_id("s"), "scroll-padding-inline") == "3px 4px");
	CHECK(view->get_computed_style(view->get_element_by_id("s"), "scroll-margin-block") == "5px 6px");
	CHECK(view->get_computed_style(view->get_element_by_id("s"), "scroll-padding-inline-start") == "3px");
	CHECK(sides("t", "scroll-padding") == "11px 12px auto 7px"); // block-start (top) and inline-end (right) from #t, inline-start (left) from the div rule
	CHECK(sides("t", "scroll-margin") == "14px 0px 9px 13px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] logical scroll-padding and scroll-margin move where a snap area rests") {
	// The same page written with physical and with logical properties must snap to the same positions, left to right and right to left.
	auto snapped = [](const char *p_pad, const char *p_margin, const char *p_dir) {
		HtmlView *view = make_view(vformat("<style>body{margin:0}#s{overflow-y:auto;height:100px;width:200px;scroll-snap-type:y mandatory;%s;direction:%s}.i{height:100px;scroll-snap-align:start;%s}</style>"
										   "<div id='s'><div class='i'></div><div class='i' id='b'></div><div class='i'></div><div class='i'></div></div>",
				p_pad, p_dir, p_margin));
		Ref<HtmlElement> s = view->get_element_by_id("s");
		s->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		view->update_now();
		const float y = s->get_scroll_position().y;
		memdelete(view);
		return y;
	};
	const float physical = snapped("scroll-padding-top:30px", "scroll-margin-top:10px", "ltr");
	CHECK(physical == doctest::Approx(60.0f)); // the second item starts at 100, less 30 of padding and 10 of margin
	CHECK(snapped("scroll-padding-block-start:30px", "scroll-margin-block-start:10px", "ltr") == physical);
	CHECK(snapped("scroll-padding-block-start:30px", "scroll-margin-block-start:10px", "rtl") == physical); // block axis: not the direction's
	CHECK(snapped("scroll-padding-block:30px 0px", "scroll-margin-block:10px 0px", "ltr") == physical);
	CHECK(snapped("scroll-padding-block-end:30px", "scroll-margin-block-end:10px", "ltr") == doctest::Approx(100.0f)); // the far side: nothing at the start
}

// Chrome counts a scroll container's end padding, in both axes, where its in-flow content ends (the parity fixture ovf_end_padding holds the
// same cases against Chrome's scrollWidth and scrollHeight): the padding after content that overflows is scrolled to.
TEST_CASE("[HtmlUI][Scroll] the end padding is part of the scrollable overflow") {
	HtmlView *view = make_view("<style>body{margin:0}.s{overflow:auto;width:100px;height:100px;padding:10px 20px 30px 40px;box-sizing:content-box}</style>"
							   "<div id='a' class='s'><div style='height:300px;width:300px'></div></div>"
							   "<div id='b' class='s'><div style='height:300px;width:300px;position:relative;top:100px'></div></div>"
							   "<div id='c' class='s'><div style='position:absolute;height:300px;width:300px'></div></div>"
							   "<div id='d' class='s'><div style='height:130px;width:50px'></div></div>");
	// 40 left + 300 + 20 right, 10 top + 300 + 30 bottom.
	CHECK(view->get_element_by_id("a")->get_scroll_size() == Vector2(360, 340));
	// A relative offset does not move where the end padding goes: the box's own place in the flow does; the shifted box adds its own overflow.
	CHECK(view->get_element_by_id("b")->get_scroll_size() == Vector2(360, 410));
	// An absolutely positioned box is not in the flow, so there is no padding after it: 40 + 300 and 10 + 300 (its static place).
	CHECK(view->get_element_by_id("c")->get_scroll_size() == Vector2(340, 310));
	// Content that fits, but not with the padding after it: 10 + 130 + 30 is 170 against 140.
	CHECK(view->get_element_by_id("d")->get_scroll_size() == Vector2(160, 170));
	memdelete(view);
}

// What Chrome 159 does with `animation` and the timeline: the shorthand takes no timeline (a declaration that has one is dropped) and resets
// animation-timeline to auto and the range to normal, so what comes later in the cascade sets them.
TEST_CASE("[HtmlUI][Scroll] the animation shorthand resets animation-timeline and the range, and takes no timeline") {
	HtmlView *view = make_view("<style>@keyframes k { from { opacity: 0 } to { opacity: 1 } }"
							   "#a { animation-timeline: scroll(); animation-range: entry 10% exit 90%; animation: k 1s }"
							   "#b { animation: k 1s; animation-timeline: scroll(); animation-range: cover }"
							   "#c { animation: k 1s linear view() }"
							   "#d { animation: k 1s linear auto }"
							   "#e { animation-timeline: view(); animation: k 1s linear none }"
							   "#f { animation: --tl 1s }"
							   "#g { animation: k 1s linear, k2 2s scroll() }"
							   "#h { animation-name: k; animation-duration: 1s; animation-timeline: scroll() }"
							   "#i { animation-timeline: scroll(); animation: none }</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div><div id='e'></div><div id='f'></div><div id='g'></div><div id='h'></div><div id='i'></div>");
	auto get = [&](const char *p_id, const char *p_prop) { return view->get_computed_style(view->get_element_by_id(p_id), p_prop); };
	CHECK(get("a", "animation-name") == "k");
	CHECK(get("a", "animation-timeline") == "auto"); // the shorthand came last
	CHECK(get("a", "animation-range-start") == "normal");
	CHECK(get("a", "animation-range-end") == "normal");
	CHECK(get("b", "animation-name") == "k");
	CHECK(get("b", "animation-timeline") == "scroll()"); // set after it
	CHECK(get("b", "animation-range-start") == "cover");
	// A timeline in the shorthand makes the whole declaration invalid.
	CHECK(get("c", "animation-name") == "none");
	CHECK(get("c", "animation-duration") == "0s");
	CHECK(get("d", "animation-name") == "none");
	CHECK(get("e", "animation-name") == "k"); // `none` is a fill mode here
	CHECK(get("e", "animation-timeline") == "auto");
	CHECK(get("f", "animation-name") == "--tl");
	CHECK(get("g", "animation-name") == "none");
	CHECK(get("h", "animation-timeline") == "scroll()");
	CHECK(get("i", "animation-timeline") == "auto");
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
	view->process_frame_for_test(0.1); // the finger rests before it lifts: no fling
	view->gui_input(touch(0, p - Vector2(30, 0), false));
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(200.0f)); // 230 is nearest to 200
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a finger moves a carousel at its end back, instead of scrolling the page around it") {
	// The Razr: a carousel scrolled all the way right took no more swipes, and the page scrolled instead. The container is
	// chosen by the finger's first movement, as browsers do, not by whether it can scroll "any direction" when touched.
	HtmlView *view = make_view(carousel("") + "<div style='height:2000px'></div>");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	c->scroll_to(Vector2(10000, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	const float end = c->get_scroll_position().x;
	REQUIRE(end > 100.0f);
	const Vector2 p = c->get_bounding_rect().get_center();
	view->gui_input(touch(0, p, true));
	view->process_frame_for_test(0.016);
	for (int i = 1; i <= 4; i++) {
		view->gui_input(touch_drag(0, p + Vector2(15.0f * i, 2.0f * i), Vector2(15, 2), Vector2(0, 0))); // right, a little down
		view->process_frame_for_test(0.016);
	}
	view->process_frame_for_test(0.2);
	view->gui_input(touch(0, p + Vector2(60, 8), false));
	CHECK(c->get_scroll_position().x == doctest::Approx(end - 60.0f));
	CHECK(view->get_scroll_offset() == Vector2());
	// Moving on past the end it cannot go: the page takes it (a vertical swipe on the carousel).
	const Vector2 q = c->get_bounding_rect().get_center();
	view->gui_input(touch(0, q, true));
	view->process_frame_for_test(0.016);
	for (int i = 1; i <= 4; i++) {
		view->gui_input(touch_drag(0, q - Vector2(0, 15.0f * i), Vector2(0, -15), Vector2(0, 0)));
		view->process_frame_for_test(0.016);
	}
	view->process_frame_for_test(0.2);
	view->gui_input(touch(0, q - Vector2(0, 60), false));
	CHECK(view->get_scroll_offset().y == doctest::Approx(60.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a touch fling takes the finger's speed over its last moments, not the last drag event's") {
	// On a phone the last drag event before the finger lifts often reports almost no velocity (the Razr's carousel stalled
	// on fast swipes): the fling must still coast, at the speed the finger travelled.
	HtmlView *view = make_view(carousel(""));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	const Vector2 p = c->get_bounding_rect().get_center();
	view->gui_input(touch(0, p, true));
	view->process_frame_for_test(0.016);
	for (int i = 1; i <= 4; i++) {
		view->gui_input(touch_drag(0, p - Vector2(15.0f * i, 0), Vector2(-15, 0), Vector2(i < 4 ? -900 : -5, 0)));
		view->process_frame_for_test(0.016);
	}
	view->gui_input(touch(0, p - Vector2(60, 0), false));
	const float at_lift = c->get_scroll_position().x;
	run(view, 1.5);
	CHECK(at_lift == doctest::Approx(60.0f).epsilon(0.05));
	CHECK(c->get_scroll_position().x > at_lift + 100.0f); // ~750 px/s: about 190 px of coasting
	// The same flick, then the finger rests 0.2 s before it lifts: it stays where the finger left it.
	c->scroll_to(Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	view->gui_input(touch(0, p, true));
	view->process_frame_for_test(0.016);
	for (int i = 1; i <= 4; i++) {
		view->gui_input(touch_drag(0, p - Vector2(15.0f * i, 0), Vector2(-15, 0), Vector2(-900, 0)));
		view->process_frame_for_test(0.016);
	}
	view->process_frame_for_test(0.2);
	view->gui_input(touch(0, p - Vector2(60, 0), false));
	const float rested = c->get_scroll_position().x;
	run(view, 1.0);
	CHECK(c->get_scroll_position().x == doctest::Approx(rested));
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
	for (const String &style : { String(""), String("overscroll-behavior: contain"), String("overscroll-behavior-y: none") }) {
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

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> b;
	b.instantiate();
	b->set_position(p_pos);
	b->set_button_index(MouseButton::LEFT);
	b->set_pressed(p_pressed);
	return b;
}

static Ref<InputEventMouseMotion> mouse_motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> m;
	m.instantiate();
	m->set_position(p_pos);
	return m;
}

static BoxId box_of(HtmlView *p_view, const Ref<HtmlElement> &p_element) {
	return p_view->get_layout_tree().node_to_box[p_element->get_node()];
}

static const char *SCROLL_PAGE = "<style>body{margin:0}</style><div id='s' style='overflow-y:auto;height:100px;width:200px;%s'><div style='height:400px'></div></div>";

TEST_CASE("[HtmlUI][Scroll] classic scrollbars take room, thin and none take less, the gutter stays, custom ones take their own width") {
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:scroll"));
	Ref<HtmlElement> s = view->get_element_by_id("s");
	CHECK(s->get_client_size() == Vector2(200, 100)); // overlay: the bar floats over the content
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	CHECK(s->get_client_size() == Vector2(185, 100));
	CHECK(s->get_scroll_size().y == doctest::Approx(400.0f));
	s->set_style("scrollbar-width", "thin");
	CHECK(s->get_client_size() == Vector2(190, 100));
	s->set_style("scrollbar-width", "none");
	CHECK(s->get_client_size() == Vector2(200, 100));
	s->set_style("scrollbar-width", "auto");
	s->set_style("overflow-x", "scroll");
	CHECK(s->get_client_size() == Vector2(185, 85)); // both bars, and the corner between them
	memdelete(view);

	view = make_view(vformat(SCROLL_PAGE, "overflow-y:auto"));
	s = view->get_element_by_id("s");
	CHECK(s->get_client_size() == Vector2(200, 100)); // overlay
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	CHECK(s->get_client_size() == Vector2(185, 100)); // the content overflows: it gets a bar
	s->get_first_child()->set_style("height", "50px");
	CHECK(s->get_client_size() == Vector2(200, 100)); // and gives it back
	s->set_style("scrollbar-gutter", "stable");
	CHECK(s->get_client_size() == Vector2(185, 100));
	s->set_style("scrollbar-gutter", "stable both-edges");
	CHECK(s->get_client_size() == Vector2(170, 100));
	memdelete(view);

	// A styled bar takes room even where bars are overlays.
	view = make_view("<style>body{margin:0} #s::-webkit-scrollbar{width:12px;height:9px}</style><div id='s' style='overflow:auto;height:100px;width:200px'><div style='height:400px;width:500px'></div></div>");
	s = view->get_element_by_id("s");
	CHECK(s->get_client_size() == Vector2(188, 91));
	// ...unless scrollbar-width or scrollbar-color ask for the standard one.
	s->set_style("scrollbar-width", "thin");
	CHECK(s->get_client_size() == Vector2(200, 100)); // overlay and thin: no room
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] the document's classic scrollbar narrows the page") {
	HtmlView *view = make_view("<style>html{overflow-y:scroll} body{margin:0}</style><div id='w' style='height:20px'></div><div style='height:1000px'></div>", Size2(300, 200));
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	CHECK(view->get_element_by_id("w")->get_bounding_rect().size.x == doctest::Approx(285.0f));
	view->scroll_to(Vector2(0, 5000), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(view->get_scroll_offset().y == doctest::Approx(1020.0f - 200.0f));
	CHECK(view->get_scroll_offset().x == 0.0f); // the bar is not horizontal overflow
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] scrollbar parts take their style by state") {
	HtmlView *view = make_view("<style>#s::-webkit-scrollbar{width:12px} #s::-webkit-scrollbar-thumb{background:#ff0000;border-radius:6px}"
							   "#s::-webkit-scrollbar-thumb:hover{background:#00ff00} #s::-webkit-scrollbar-thumb:active{background:#0000ff}"
							   "#s::-webkit-scrollbar-track:horizontal{background:#111111} #s::-webkit-scrollbar-track:vertical{background:#222222}</style>"
							   "<div id='s' style='overflow:auto;height:100px;width:200px'><div style='height:400px'></div></div><div id='n' style='overflow:auto'></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar", "width") == "12px");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-thumb", "background-color") == "rgb(255, 0, 0)");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-thumb", "border-top-left-radius") == "6px");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-thumb:hover", "background-color") == "rgb(0, 255, 0)");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-thumb:active", "background-color") == "rgb(0, 0, 255)");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-track:vertical", "background-color") == "rgb(34, 34, 34)");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-track:horizontal", "background-color") == "rgb(17, 17, 17)");
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-track", "background-color") == ""); // neither state
	CHECK(view->get_part_computed_style(view->get_element_by_id("n"), "::-webkit-scrollbar", "width") == ""); // no rule for it
	CHECK(view->get_part_computed_style(s, "::-webkit-scrollbar-corner", "background-color") == "");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a classic scrollbar's thumb: size, position, dragging, track clicks, hover") {
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:scroll"));
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = box_of(view, s);
	ViewScrollbars::Geometry g;
	REQUIRE(view->get_scrollbars().geometry(box, g));
	REQUIRE(g.bars[0].present);
	CHECK_FALSE(g.bars[1].present);
	CHECK(g.bars[0].bar == Rect2(185, 0, 15, 100));
	CHECK(g.bars[0].thumb.position.x == doctest::Approx(185.0f));
	// Chrome's bar: a 15 px button at each end, the thumb inset 3 px in what is left (70 px, 64 after the insets) and at least 17 long:
	// 100 of 400 along 64 is 16. The thumb that is hit takes the bar's whole thickness; the one that is drawn is 9 px wide.
	CHECK(g.bars[0].thumb.size.y == doctest::Approx(17.0f));
	CHECK(g.bars[0].thumb.position.y == doctest::Approx(18.0f));
	CHECK(g.bars[0].thumb_visual == Rect2(188, 18, 9, 17));
	CHECK(g.bars[0].button_start == Rect2(185, 0, 15, 15));
	CHECK(g.bars[0].button_end == Rect2(185, 85, 15, 15));

	// Drag the thumb by a quarter of its travel (47): a quarter of the range (300).
	const Vector2 grab = g.bars[0].thumb.get_center();
	view->gui_input(mouse_button(grab, true));
	CHECK(view->get_scroller().bar_dragging());
	view->gui_input(mouse_motion(grab + Vector2(0, 11.75f)));
	CHECK(s->get_scroll_position().y == doctest::Approx(75.0f));
	view->gui_input(mouse_motion(grab + Vector2(40, 75)));
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f)); // sideways does not matter
	view->gui_input(mouse_motion(grab + Vector2(0, 500)));
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f)); // the end
	view->gui_input(mouse_button(grab + Vector2(0, 500), false));
	CHECK_FALSE(view->get_scroller().bar_dragging());
	view->gui_input(mouse_motion(Vector2(30, 30)));
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f)); // let go: motion no longer drags

	// A click on the track above the thumb pages up by 7/8 of the port (smoothly, as in Chrome).
	REQUIRE(view->get_scrollbars().geometry(box, g));
	view->gui_input(mouse_button(Vector2(192, 30), true));
	view->gui_input(mouse_button(Vector2(192, 30), false));
	run(view, 0.6);
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f - 87.5f).epsilon(0.002));
	// ...and below it pages down.
	view->gui_input(mouse_button(Vector2(192, 80), true));
	view->gui_input(mouse_button(Vector2(192, 80), false));
	run(view, 0.6);
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f).epsilon(0.002));

	// The pointer over the thumb: :hover.
	REQUIRE(view->get_scrollbars().geometry(box, g));
	view->gui_input(mouse_motion(g.bars[0].thumb.get_center()));
	CHECK(view->get_scroller().bar_hover().part == ScrollController::PART_THUMB);
	view->gui_input(mouse_motion(Vector2(50, 50)));
	CHECK(view->get_scroller().bar_hover().part == ScrollController::PART_NONE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] Chrome's scrollbar buttons: arrows, a 40 px step, hold to repeat, nothing at the end they scroll towards") {
	HtmlView *view = make_view("<style>body{margin:0}</style><div id='s' style='overflow-y:scroll;height:100px;width:200px'><div style='height:2000px'></div></div>");
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = box_of(view, s);
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box, vis));
	const ScrollbarBarVisual &bar = vis.bars[0];
	// The triangles: 9 x 5, 3 px in from each side of the 15 px bar, 6 px below the top and 12 px above the bottom.
	CHECK(bar.arrows[0].rect == Rect2(188, 6, 9, 5));
	CHECK(bar.arrows[1].rect == Rect2(188, 88, 9, 5));
	CHECK(bar.arrows[0].direction == 0);
	CHECK(bar.arrows[1].direction == 1);
	CHECK(bar.arrows[0].color == Color::from_rgba8(139, 139, 139));
	CHECK(bar.track_color == Color::from_rgba8(252, 252, 252));
	CHECK(bar.thumb_color == Color::from_rgba8(139, 139, 139));
	CHECK(bar.thumb == Rect2(188, 18, 9, 17)); // inset; the radius is the whole width
	CHECK(bar.thumb_radius == doctest::Approx(4.5f));

	// At the top the start button is disabled: no hover colour, no step, no pressed look.
	view->gui_input(mouse_motion(Vector2(192, 7)));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].arrows[0].color == Color::from_rgba8(139, 139, 139));
	view->gui_input(mouse_button(Vector2(192, 7), true));
	run(view, 0.6);
	CHECK(s->get_scroll_position().y == 0.0f);
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK_FALSE(vis.bars[0].arrows[0].pressed);
	view->gui_input(mouse_button(Vector2(192, 7), false));

	// The end button: hover darkens its arrow, a click steps 40 px (smoothly).
	view->gui_input(mouse_motion(Vector2(192, 93)));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].arrows[1].color == Color::from_rgba8(99, 99, 99));
	CHECK(vis.bars[0].arrows[0].color == Color::from_rgba8(139, 139, 139));
	view->gui_input(mouse_button(Vector2(192, 93), true));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].arrows[1].pressed);
	run(view, 0.2);
	CHECK(s->get_scroll_position().y == doctest::Approx(40.0f).epsilon(0.08)); // the first step; the repeat waits 0.25 s
	// Held: after 0.25 s another 40 px every 0.05 s, 800 px a second.
	run(view, 0.05 + 0.5);
	const float held = s->get_scroll_position().y;
	CHECK(held > 40.0f + 0.5f * 800.0f * 0.75f); // (the smooth scroll trails the target by a few tens of px)
	CHECK(held < 40.0f + 0.5f * 800.0f * 1.3f);
	view->gui_input(mouse_button(Vector2(192, 93), false));
	run(view, 0.6);
	const float released = s->get_scroll_position().y;
	run(view, 0.5);
	CHECK(s->get_scroll_position().y == released); // let go: nothing more
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK_FALSE(vis.bars[0].arrows[1].pressed);

	// Scrolled to the end, the end button is disabled in turn.
	s->scroll_to(Vector2(0, 5000), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].arrows[1].color == Color::from_rgba8(139, 139, 139)); // the pointer is still on it
	CHECK(vis.bars[0].arrows[0].color == Color::from_rgba8(139, 139, 139));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] Chrome's scrollbar: thin bars, the dark scheme, scrollbar-color, a horizontal bar's arrows") {
	HtmlView *view = make_view("<style>body{margin:0}.s{overflow:scroll;height:100px;width:100px}.s i{display:block;width:900px;height:900px}</style>"
							   "<div id='t' class='s' style='scrollbar-width:thin'><i></i></div><div id='d' class='s' style='color-scheme:dark'><i></i></div>"
							   "<div id='l' class='s' style='color-scheme:light dark'><i></i></div><div id='c' class='s' style='scrollbar-color:#ff0000 #00ff00'><i></i></div>");
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id("t")), vis));
	// Thin: a 10 px bar, 6 x 3 triangles, the thumb 6 px wide inset 2 px and at least 11 long.
	CHECK(vis.bars[0].bar.size.x == 10.0f);
	CHECK(vis.bars[0].arrows[0].rect.size == Vector2(6, 3));
	CHECK(vis.bars[0].arrows[0].thin);
	CHECK(vis.bars[0].thumb.size == Vector2(6, 11));
	CHECK(vis.bars[0].thumb.position.x == vis.bars[0].bar.position.x + 2.0f);
	// A horizontal bar's arrows point sideways: 5 wide, 9 tall, 5 px from the left and 11 from the right.
	REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id("d")), vis));
	const ScrollbarBarVisual &h = vis.bars[1];
	CHECK(h.arrows[0].direction == 2);
	CHECK(h.arrows[1].direction == 3);
	CHECK(h.arrows[0].rect.size == Vector2(5, 9));
	CHECK(h.arrows[0].rect.position.x == h.bar.position.x + 5.0f);
	CHECK(h.arrows[1].rect.position.x == h.bar.position.x + h.bar.size.x - 11.0f);
	// color-scheme: dark draws the dark palette; `light dark` follows the page's preference (light here); scrollbar-color sets both colours.
	CHECK(h.track_color == Color::from_rgba8(44, 44, 44));
	CHECK(h.thumb_color == Color::from_rgba8(159, 159, 159));
	CHECK(vis.corner_color == Color::from_rgba8(44, 44, 44));
	REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id("l")), vis));
	CHECK(vis.bars[0].track_color == Color::from_rgba8(252, 252, 252));
	REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id("c")), vis));
	CHECK(vis.bars[0].track_color == Color(0, 1, 0, 1));
	CHECK(vis.bars[0].thumb_color == Color(1, 0, 0, 1));
	CHECK(vis.bars[0].arrows[0].color == Color(1, 0, 0, 1));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] Chrome's arrows on bars too short for its triangle table have the rows it draws (task 346)") {
	HtmlView *view = make_view("<style>body{margin:0}.s{position:absolute;overflow:scroll;left:10px}.v{overflow-x:hidden;width:20px}.h{overflow-y:hidden;height:20px}.i{display:block;width:5px;height:600px}.j{display:block;height:5px;width:600px}</style>"
							   "<div id='v6' class='s v' style='top:10px;height:6px'><i class='i'></i></div><div id='v4' class='s v' style='top:30px;height:4px'><i class='i'></i></div>"
							   "<div id='h8' class='s h' style='top:60px;width:8px'><i class='j'></i></div><div id='h12' class='s h' style='top:90px;width:12px'><i class='j'></i></div>"
							   "<div id='h5' class='s h' style='top:120px;width:5px'><i class='j'></i></div>");
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	ScrollbarVisual vis;
	auto bar = [&](const char *p_id, bool p_vertical) -> const ScrollbarBarVisual & {
		REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id(p_id)), vis));
		for (int i = 0; i < 2; i++) {
			if (vis.bars[i].present && vis.bars[i].vertical == p_vertical) {
				return vis.bars[i];
			}
		}
		FAIL("no bar");
		return vis.bars[0];
	};
	// A vertical bar of 6 px: a 1 px tip and a 5 px row at the top, and at the bottom the other way round.
	{
		const ScrollbarBarVisual &b = bar("v6", true);
		CHECK(b.arrows[0].size_count == 2);
		CHECK(b.arrows[0].sizes[0] == 1);
		CHECK(b.arrows[0].sizes[1] == 5);
		CHECK(b.arrows[1].size_count == 2);
		CHECK(b.arrows[1].sizes[0] == 5);
		CHECK(b.arrows[1].sizes[1] == 1);
		CHECK(b.arrows[0].rect.size == Vector2(5, 2));
		CHECK(b.arrows[1].rect.position.y == b.bar.position.y + 4.0f);
	}
	{
		const ScrollbarBarVisual &b = bar("v4", true); // one row of 6 at each end
		CHECK(b.arrows[0].size_count == 1);
		CHECK(b.arrows[0].sizes[0] == 6);
		CHECK(b.arrows[1].rect.position.y == b.bar.position.y + 3.0f);
	}
	// A horizontal bar of 8 px: two columns, 4 and 6 tall, from the edge in (the triangle's tip is cut off).
	{
		const ScrollbarBarVisual &b = bar("h8", false);
		CHECK(b.arrows[0].size_count == 2);
		CHECK(b.arrows[0].sizes[0] == 4);
		CHECK(b.arrows[0].sizes[1] == 6);
		CHECK(b.arrows[1].sizes[0] == 6);
		CHECK(b.arrows[1].sizes[1] == 4);
		CHECK(b.arrows[0].rect.position.x == b.bar.position.x);
	}
	// At 12 px the two ends differ, as Chrome's do: 2, 4, 6 at the start and 8, 6, 4 at the end.
	{
		const ScrollbarBarVisual &b = bar("h12", false);
		CHECK(b.arrows[0].size_count == 3);
		CHECK(b.arrows[0].sizes[0] == 2);
		CHECK(b.arrows[0].sizes[2] == 6);
		CHECK(b.arrows[1].sizes[0] == 8);
		CHECK(b.arrows[1].sizes[2] == 4);
	}
	{
		const ScrollbarBarVisual &b = bar("h5", false); // too short for any
		CHECK(b.arrows[0].size_count == 0);
		CHECK(b.arrows[0].rect.size == Vector2());
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] color-scheme parses, inherits and serialises") {
	HtmlView *view = make_view("<div id='a' style='color-scheme:dark'><p id='b'></p></div><div id='c' style='color-scheme:light dark'></div><div id='d' style='color-scheme:only light'></div><div id='e' style='color-scheme:dark;color-scheme:bogus 3'></div><div id='f'></div>");
	CHECK(view->get_computed_style(view->get_element_by_id("a"), "color-scheme") == "dark");
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "color-scheme") == "dark"); // inherited
	CHECK(view->get_computed_style(view->get_element_by_id("c"), "color-scheme") == "light dark");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "color-scheme") == "light only");
	CHECK(view->get_computed_style(view->get_element_by_id("e"), "color-scheme") == "dark"); // a bad value is dropped
	CHECK(view->get_computed_style(view->get_element_by_id("f"), "color-scheme") == "normal");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a finger drags a scrollbar thumb, and pages or steps from a track or a button") {
	// The overlay thumb: a slim target a finger gets 12 px of room round (a mouse 3).
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:auto"));
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = box_of(view, s);
	ViewScrollbars::Geometry g;
	REQUIRE(view->get_scrollbars().geometry(box, g));
	REQUIRE(g.bars[0].present);
	const Rect2 thumb = g.bars[0].thumb;
	const Vector2 off_by_eight(thumb.position.x - 8.0f, thumb.get_center().y);
	view->gui_input(mouse_button(off_by_eight, true)); // a mouse misses it
	CHECK_FALSE(view->get_scroller().bar_dragging());
	view->gui_input(mouse_button(off_by_eight, false));
	view->gui_input(touch(0, off_by_eight, true));
	CHECK(view->get_scroller().bar_dragging());
	CHECK(view->get_scroller().bar_touch_active(0));
	// The thumb has 75 px of travel for 300 of range: moving the finger 18.75 px scrolls 75.
	view->gui_input(touch_drag(0, off_by_eight + Vector2(0, 18.75f), Vector2(0, 18.75f), Vector2()));
	CHECK(s->get_scroll_position().y == doctest::Approx(75.0f));
	view->gui_input(touch_drag(0, off_by_eight + Vector2(30, 100), Vector2(30, 81.25f), Vector2())); // sideways does not matter; the end
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f));
	// Another finger leaves the bar's finger alone.
	view->gui_input(touch_drag(1, Vector2(100, 50), Vector2(0, -10), Vector2()));
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f));
	view->gui_input(touch(0, off_by_eight + Vector2(30, 100), false));
	CHECK_FALSE(view->get_scroller().bar_dragging());
	CHECK_FALSE(view->get_scroller().bar_touch_active(0));
	view->gui_input(touch_drag(0, Vector2(100, 10), Vector2(0, 30), Vector2())); // let go: a drag no longer moves the thumb
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f));
	memdelete(view);

	// Chrome's own bar: a finger on the end button steps (40 px) and, held, repeats; one on the track pages.
	view = make_view(vformat(SCROLL_PAGE, "overflow-y:scroll"));
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	s = view->get_element_by_id("s");
	view->gui_input(touch(0, Vector2(192, 93), true));
	run(view, 0.2);
	CHECK(s->get_scroll_position().y == doctest::Approx(40.0f).epsilon(0.08));
	run(view, 0.5);
	CHECK(s->get_scroll_position().y > 150.0f); // held: it repeats
	view->gui_input(touch(0, Vector2(192, 93), false));
	run(view, 0.6); // the animation the last step started ends
	const float held = s->get_scroll_position().y;
	run(view, 0.5);
	CHECK(s->get_scroll_position().y == held);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a held track click repeats until the thumb reaches the pointer") {
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:scroll"));
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	Ref<HtmlElement> s = view->get_element_by_id("s");
	view->gui_input(mouse_button(Vector2(192, 80), true));
	run(view, 0.2);
	CHECK(s->get_scroll_position().y == doctest::Approx(87.5f).epsilon(0.08)); // one page at once, and the delay (0.25 s) before repeating
	run(view, 3.0);
	// The thumb (17 long, 47 of travel for 300) is under the click at y = 80 when the scroll is about 280.
	CHECK(s->get_scroll_position().y == doctest::Approx(280.0f).epsilon(0.2));
	CHECK(s->get_scroll_position().y <= 300.0f);
	view->gui_input(mouse_button(Vector2(192, 80), false));
	const float stopped = s->get_scroll_position().y;
	run(view, 1.0);
	CHECK(s->get_scroll_position().y == stopped);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a styled scrollbar paints its parts in their state, buttons included") {
	HtmlView *view = make_view("<style>body{margin:0} #s::-webkit-scrollbar{width:12px} #s::-webkit-scrollbar-track{background:#222222}"
							   "#s::-webkit-scrollbar-thumb{background:#ff0000;min-height:30px} #s::-webkit-scrollbar-thumb:hover{background:#00ff00}"
							   "#s::-webkit-scrollbar-button{display:block;height:10px;background:#333333}</style>"
							   "<div id='s' style='overflow-y:scroll;height:100px;width:200px'><div style='height:2000px'></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = box_of(view, s);
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box, vis));
	const ScrollbarBarVisual &bar = vis.bars[0];
	REQUIRE(bar.present);
	CHECK_FALSE(bar.overlay);
	CHECK(bar.bar == Rect2(188, 0, 12, 100));
	CHECK(bar.button_start == Rect2(188, 0, 12, 10));
	CHECK(bar.button_end == Rect2(188, 90, 12, 10));
	CHECK(bar.track == Rect2(188, 10, 12, 80));
	CHECK(bar.thumb.size.y == doctest::Approx(30.0f)); // 80 * 100 / 2000 is 4: the minimum wins
	CHECK(bar.thumb.position.y == doctest::Approx(10.0f));
	REQUIRE(bar.thumb_style);
	CHECK(bar.thumb_style->background_color == Color(1, 0, 0, 1));
	REQUIRE(bar.track_style);
	CHECK(bar.button_start_style != nullptr);
	view->gui_input(mouse_motion(bar.thumb.get_center()));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	REQUIRE(vis.bars[0].thumb_style);
	CHECK(vis.bars[0].thumb_style->background_color == Color(0, 1, 0, 1)); // hovered
	// A click on the lower button steps by 40.
	view->gui_input(mouse_button(Vector2(194, 95), true));
	view->gui_input(mouse_button(Vector2(194, 95), false));
	run(view, 0.6);
	CHECK(s->get_scroll_position().y == doctest::Approx(40.0f).epsilon(0.002));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] overlay scrollbars: a thin thumb that can be dragged, scrollbar-color and scrollbar-width") {
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:auto;scrollbar-color:#ff0000 #00ff00"));
	Ref<HtmlElement> s = view->get_element_by_id("s");
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	CHECK(vis.bars[0].overlay);
	CHECK(vis.bars[0].thumb.size.x == doctest::Approx(6.0f));
	CHECK(vis.bars[0].thumb_color == Color(1, 0, 0, 1));
	CHECK(vis.bars[0].track_color == Color(0, 1, 0, 1));
	// Under the pointer the thumb takes the hover colour of a scrollbar-color pair, as Chrome's own bar does (task 346).
	view->gui_input(mouse_motion(vis.bars[0].thumb.get_center()));
	view->update_now();
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	CHECK(vis.bars[0].thumb_color != Color(1, 0, 0, 1));
	CHECK(vis.bars[0].thumb_color.r < 0.95f);
	view->gui_input(mouse_motion(Vector2(300, 250)));
	view->update_now();
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	CHECK(vis.bars[0].thumb_color == Color(1, 0, 0, 1));
	s->set_style("scrollbar-width", "thin");
	view->update_now();
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	CHECK(vis.bars[0].thumb.size.x == doctest::Approx(4.0f));
	s->set_style("scrollbar-width", "none");
	view->update_now();
	CHECK_FALSE(view->get_scrollbars().describe(box_of(view, s), vis));
	s->set_style("scrollbar-width", "auto");
	view->update_now();
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	// Dragging the overlay thumb scrolls too.
	const Vector2 grab = vis.bars[0].thumb.get_center();
	view->gui_input(mouse_button(grab, true));
	view->gui_input(mouse_motion(grab + Vector2(0, 20)));
	CHECK(s->get_scroll_position().y > 0.0f);
	view->gui_input(mouse_button(grab + Vector2(0, 20), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a right-to-left container puts its bar on the left") {
	HtmlView *view = make_view(vformat(SCROLL_PAGE, "overflow-y:scroll;direction:rtl"));
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	Ref<HtmlElement> s = view->get_element_by_id("s");
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box_of(view, s), vis));
	CHECK(vis.bars[0].bar == Rect2(0, 0, 15, 100));
	CHECK(s->get_client_size() == Vector2(185, 100));
	memdelete(view);
}

static void settle(HtmlView *p_view) {
	p_view->process_frame_for_test(0.016);
	p_view->process_frame_for_test(0.016);
}

static float num(const String &p_text) {
	return p_text.to_float();
}

TEST_CASE("[HtmlUI][Scroll] animation-timeline: scroll() follows the scroll position, not time") {
	HtmlView *view = make_view("<style>body{margin:0} @keyframes grow { from { width: 0px } to { width: 200px } }"
							   "#s{overflow-y:auto;height:100px;width:300px} #bar{height:10px;animation:grow 5s linear both;animation-timeline:scroll()}</style>"
							   "<div id='s'><div id='bar'></div><div style='height:1100px'></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	Ref<HtmlElement> bar = view->get_element_by_id("bar");
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(0.0f));
	s->scroll_to(Vector2(0, 500), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(100.0f).epsilon(0.01)); // halfway of 1110 - 100 = 1010: 500 / 1010
	s->scroll_to(Vector2(0, 5000), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(200.0f));
	s->scroll_to(Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(0.0f));
	// Time passing changes nothing, and an idle view does not keep running updates for it.
	s->scroll_to(Vector2(0, 505), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	const float held = num(view->get_computed_style(bar, "width"));
	const int64_t updates = view->get_paint_stats()["updates"];
	run(view, 1.0);
	CHECK((int64_t)view->get_paint_stats()["updates"] == updates); // no pass ran while nothing moved
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(held));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] scroll(root) and animation-range with lengths and percentages") {
	HtmlView *view = make_view("<style>body{margin:0} @keyframes fade { from { opacity: 0 } to { opacity: 1 } }"
							   "#a{height:10px;position:fixed;top:0;animation:fade linear both;animation-timeline:scroll(root);animation-range:100px 300px}"
							   "#b{height:10px;position:fixed;top:20px;animation:fade linear both;animation-timeline:scroll(root);animation-range:20% 60%}</style>"
							   "<div id='a'></div><div id='b'></div><div style='height:1200px'></div>",
			Size2(300, 200));
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	// The document scrolls 1000 px.
	view->scroll_to(Vector2(0, 50), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(a, "opacity")) == doctest::Approx(0.0f)); // before the range: the backwards fill
	view->scroll_to(Vector2(0, 200), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(a, "opacity")) == doctest::Approx(0.5f));
	view->scroll_to(Vector2(0, 700), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(a, "opacity")) == doctest::Approx(1.0f)); // after it: the forwards fill
	CHECK(num(view->get_computed_style(b, "opacity")) == doctest::Approx(1.0f)); // 20% to 60% of 1000 is 200 to 600: past it
	view->scroll_to(Vector2(0, 500), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(b, "opacity")) == doctest::Approx(0.75f));
	view->scroll_to(Vector2(0, 400), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(b, "opacity")) == doctest::Approx(0.5f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] view(): reveal on scroll with named ranges") {
	HtmlView *view = make_view("<style>body{margin:0} @keyframes reveal { from { opacity: 0 } to { opacity: 1 } }"
							   "#r{position:absolute;top:700px;left:0;width:100px;height:100px;animation:reveal linear both;animation-timeline:view();animation-range:entry 0% entry 100%}"
							   "#c{position:absolute;top:700px;left:100px;width:100px;height:100px;animation:reveal linear both;animation-timeline:view()}</style>"
							   "<div id='r'></div><div id='c'></div><div style='height:1500px'></div>",
			Size2(300, 200));
	Ref<HtmlElement> r = view->get_element_by_id("r");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	// Entry of r: it starts to enter when its top reaches the bottom of the 200 px port (scroll 500) and is in at 600.
	for (const Vector2 p : { Vector2(0, 400), Vector2(0, 500), Vector2(0, 550), Vector2(0, 600), Vector2(0, 900) }) {
		view->scroll_to(p, HtmlView::SCROLL_BEHAVIOR_INSTANT);
		settle(view);
		const float expect = CLAMP((p.y - 500.0f) / 100.0f, 0.0f, 1.0f);
		CHECK(num(view->get_computed_style(r, "opacity")) == doctest::Approx(expect).epsilon(0.01));
	}
	// Cover, the whole time it is in view: 500 to 800 (its bottom leaves the top of the port).
	view->scroll_to(Vector2(0, 650), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle(view);
	CHECK(num(view->get_computed_style(c, "opacity")) == doctest::Approx(0.5f).epsilon(0.01));
	memdelete(view);
}

// Every named range of a view timeline, for a box shorter and a box taller than the view: where Chrome 159 starts and ends each (measured by
// bisecting the scroll position at which the animation's opacity leaves 0 and reaches 1). Entry and exit are the parts of cover outside
// contain; the crossings are the box's edges passing the view's edges, which for a tall box are longer.
TEST_CASE("[HtmlUI][Scroll] view(): cover, contain, entry, exit, entry-crossing and exit-crossing") {
	const char *names[6] = { "cover", "contain", "entry", "exit", "entry-crossing", "exit-crossing" };
	// A 200 px view; the boxes start at 700 and are 100 and 500 tall, with no inset and with an inset of 20px 30px.
	struct Case {
		float height;
		const char *inset;
		float range[6][2];
	};
	const Case cases[4] = {
		{ 100, "auto", { { 500, 800 }, { 600, 700 }, { 500, 600 }, { 700, 800 }, { 500, 600 }, { 700, 800 } } },
		{ 500, "auto", { { 500, 1200 }, { 700, 1000 }, { 500, 700 }, { 1000, 1200 }, { 500, 1000 }, { 700, 1200 } } },
		{ 100, "20px 30px", { { 530, 780 }, { 630, 680 }, { 530, 630 }, { 680, 780 }, { 530, 630 }, { 680, 780 } } },
		{ 500, "20px 30px", { { 530, 1180 }, { 680, 1030 }, { 530, 680 }, { 1030, 1180 }, { 530, 1030 }, { 680, 1180 } } },
	};
	for (const Case &cs : cases) {
		String css = "body{margin:0} @keyframes k { from { opacity: 0 } to { opacity: 1 } } .t{position:absolute;top:700px;width:10px;animation:k linear both;animation-duration:auto}";
		String body;
		for (int i = 0; i < 6; i++) {
			css += vformat("#r%d{left:%dpx;height:%dpx;animation-timeline:view(block %s);animation-range:%s 0%% %s 100%%}", i, i * 12, (int)cs.height, cs.inset, names[i], names[i]);
			body += vformat("<div class='t' id='r%d'></div>", i);
		}
		HtmlView *view = make_view("<style>" + css + "</style>" + body + "<div style='height:3000px'></div>", Size2(300, 200));
		for (int i = 0; i < 6; i++) {
			Ref<HtmlElement> e = view->get_element_by_id(vformat("r%d", i));
			const float start = cs.range[i][0], end = cs.range[i][1];
			for (const float at : { start - 20.0f, start + (end - start) * 0.5f, end + 20.0f }) {
				view->scroll_to(Vector2(0, at), HtmlView::SCROLL_BEHAVIOR_INSTANT);
				settle(view);
				const float expect = CLAMP((at - start) / (end - start), 0.0f, 1.0f);
				CHECK_MESSAGE(num(view->get_computed_style(e, "opacity")) == doctest::Approx(expect).epsilon(0.02), vformat("%s of a %d px box, inset %s, at scroll %d", names[i], (int)cs.height, cs.inset, (int)at));
			}
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Scroll] named timelines, also across siblings with timeline-scope; an inactive timeline leaves the base value") {
	HtmlView *view = make_view("<style>body{margin:0} @keyframes grow { from { width: 0px } to { width: 100px } }"
							   "#wrap{timeline-scope:--pane} #pane{overflow-y:auto;height:100px;scroll-timeline:--pane y} #bar{height:5px;width:7px;animation:grow linear both;animation-timeline:--pane}"
							   "#none{height:5px;width:7px;animation:grow linear both;animation-timeline:--missing}"
							   "#fixed{overflow-y:auto;height:100px;width:50px} #in{height:5px;width:7px;animation:grow linear both;animation-timeline:scroll()}</style>"
							   "<div id='wrap'><div id='pane'><div style='height:300px'></div></div><div id='bar'></div></div><div id='none'></div>"
							   "<div id='fixed'><div id='in'></div></div>",
			Size2(300, 400));
	Ref<HtmlElement> pane = view->get_element_by_id("pane");
	Ref<HtmlElement> bar = view->get_element_by_id("bar");
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(0.0f));
	pane->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_INSTANT); // of 200
	settle(view);
	CHECK(num(view->get_computed_style(bar, "width")) == doctest::Approx(50.0f));
	CHECK(num(view->get_computed_style(view->get_element_by_id("none"), "width")) == doctest::Approx(7.0f)); // no such timeline
	CHECK(num(view->get_computed_style(view->get_element_by_id("in"), "width")) == doctest::Approx(7.0f)); // the container does not scroll
	memdelete(view);
}

// Right-to-left snapping: start is the right edge, end the left, scroll-padding and scroll-margin are the physical sides (or the logical ones
// that name them). Six 130 px cards in an in-flow flex row in a 300 px container, which in right-to-left text start at the right and spill to
// the left (a container scrolls from its right edge there; what is beyond its right edge cannot be scrolled to). The numbers are where Chrome 159
// ends up: every position it rests at when asked for any of them (scrollLeft, counted from the right edge, on 780 px of content). Each is
// checked here as an offset from the left of the scrollable area (scrollLeft + 480), the cards that clamp at the ends counted once.
static Vector<float> snap_positions(const String &p_container, const String &p_item, int p_axis = 0, const String &p_flex = "") {
	const bool rtl = p_container.contains("direction:rtl");
	HtmlView *view = make_view("<style>body{margin:0} #s{position:relative;width:300px;height:300px;overflow:auto;" + p_container + "} .i{flex:none;width:130px;height:130px;" + p_item + "} #in{" +
			(rtl ? String("display:flex;") : String("position:absolute;left:0;top:0;direction:ltr;display:flex;flex-direction:row-reverse;width:900px;")) + p_flex + "}</style>"
																																									 "<div id='s'><div id='in'><div class='i' id='i0'></div><div class='i' id='i1'></div><div class='i' id='i2'></div><div class='i' id='i3'></div><div class='i' id='i4'></div><div class='i' id='i5'></div></div></div>");
	Vector<float> out;
	const BoxId box = box_of(view, view->get_element_by_id("s"));
	for (int i = 0; i < 6; i++) {
		float pos = -1.0f;
		view->get_scroller().snap_position_of(*view, box, view->get_element_by_id(vformat("i%d", i))->get_node(), p_axis, pos);
		out.push_back(pos);
	}
	memdelete(view);
	return out;
}

TEST_CASE("[HtmlUI][Scroll] snap alignment in right-to-left text starts at the right edge") {
	const String type = "scroll-snap-type:x mandatory;";
	auto same = [](const Vector<float> &p_got, std::initializer_list<float> p_want) {
		if (p_got.size() != (int)p_want.size()) {
			return false;
		}
		int i = 0;
		for (const float w : p_want) {
			if (Math::abs(p_got[i++] - w) > 0.01f) {
				return false;
			}
		}
		return true;
	};
	// The cards of the left-to-right tests run from the right (card 0 is at 770 to 900), which is where a right-to-left flex row puts them; they
	// sit in a box placed at the left, so the scrollable area is to the right of the container's origin. Left to right: start is the left edge, so
	// a card's start is at its left (card 5 at 120).
	CHECK(same(snap_positions(type, "scroll-snap-align:start"), { 600, 600, 510, 380, 250, 120 }));
	CHECK(same(snap_positions(type, "scroll-snap-align:end"), { 600, 470, 340, 210, 80, 0 }));
	// Right to left: start is the right edge. The cards are in the flow and spill to the left (card 0 is at the right: 650 to 780 of 780).
	// Chrome rests at scrollLeft 0, -130 (card 3), -260, -390 and -480 for the start edge: 480 minus those from the left of the area.
	auto unique = [](Vector<float> p_values) {
		p_values.sort();
		Vector<float> r;
		for (const float v : p_values) {
			if (r.is_empty() || Math::abs(r[r.size() - 1] - v) > 0.01f) {
				r.push_back(v);
			}
		}
		return r;
	};
	// start: card 0 at 480, card 1 at 350, card 2 at 220, card 3 at 90, cards 4 and 5 clamp at 0 (Chrome: 0, -130, -260, -390, -480 from the right edge).
	CHECK(same(unique(snap_positions(type + "direction:rtl", "scroll-snap-align:start")), { 0, 90, 220, 350, 480 }));
	// end: the left edge of card i to the left edge of the port (Chrome: 0, -90, -220, -350, -480).
	CHECK(same(unique(snap_positions(type + "direction:rtl", "scroll-snap-align:end")), { 0, 130, 260, 390, 480 }));
	CHECK(same(unique(snap_positions(type + "direction:rtl", "scroll-snap-align:center")), { 0, 45, 175, 305, 435, 480 }));
	// scroll-padding-inline-start is the right side in right-to-left text, and so is the start edge it works on (the cards' own direction is
	// right to left here too, so scroll-margin-right is their start side).
	CHECK(same(unique(snap_positions(type + "direction:rtl;scroll-padding-inline-start:20px", "scroll-snap-align:start;scroll-margin-right:10px")), { 0, 120, 250, 380, 480 }));
	CHECK(same(unique(snap_positions(type + "direction:rtl;scroll-padding-right:20px", "scroll-snap-align:start;scroll-margin-right:10px")), { 0, 120, 250, 380, 480 }));
	CHECK(same(unique(snap_positions(type + "direction:rtl;scroll-padding-right:20px", "scroll-snap-align:end;scroll-margin-left:10px")), { 0, 120, 250, 380, 480 }));
	// scroll-snap-type: inline is the horizontal axis in horizontal text, block is not.
	CHECK(same(unique(snap_positions("scroll-snap-type:inline mandatory;direction:rtl", "scroll-snap-align:start")), { 0, 90, 220, 350, 480 }));
	CHECK(snap_positions("scroll-snap-type:block mandatory;direction:rtl", "scroll-snap-align:start").size() == 6);
}

// In vertical-rl the block axis is horizontal and its start is the right: cards stack leftwards, and a block-start snap aligns a card's right
// edge. Where Chrome 159 puts them (offsets from the left of the scrollable area; six 130 px cards in a 300 px container).
TEST_CASE("[HtmlUI][Scroll] snapping in vertical-rl follows the block axis") {
	auto positions = [](const char *p_align) {
		HtmlView *view = make_view(vformat("<style>body{margin:0} #s{width:300px;height:300px;overflow:auto;writing-mode:vertical-rl;scroll-snap-type:block mandatory} .i{width:130px;height:130px;scroll-snap-align:%s}</style>"
										   "<div id='s'><div class='i' id='i0'></div><div class='i' id='i1'></div><div class='i' id='i2'></div><div class='i' id='i3'></div><div class='i' id='i4'></div><div class='i' id='i5'></div></div>",
				p_align));
		const BoxId box = box_of(view, view->get_element_by_id("s"));
		Vector<float> out;
		for (int i = 0; i < 6; i++) {
			float pos = -1.0f;
			view->get_scroller().snap_position_of(*view, box, view->get_element_by_id(vformat("i%d", i))->get_node(), 0, pos);
			out.push_back(pos);
		}
		memdelete(view);
		return out;
	};
	const float start[6] = { 480, 350, 220, 90, 0, 0 };
	const float end[6] = { 480, 480, 390, 260, 130, 0 };
	const Vector<float> s = positions("start"), e = positions("end");
	for (int i = 0; i < 6; i++) {
		CHECK_MESSAGE(s[i] == doctest::Approx(start[i]), vformat("start of card %d", i));
		CHECK_MESSAGE(e[i] == doctest::Approx(end[i]), vformat("end of card %d", i));
	}
}

TEST_CASE("[HtmlUI][Scroll] a right-to-left container snaps to the right edges") {
	HtmlView *view = make_view("<style>body{margin:0} #s{position:relative;width:300px;height:300px;overflow:auto;direction:rtl;scroll-snap-type:x mandatory} .i{flex:none;width:130px;height:130px;scroll-snap-align:start} #in{display:flex}</style>"
							   "<div id='s'><div id='in'><div class='i'></div><div class='i'></div><div class='i'></div><div class='i'></div><div class='i'></div><div class='i'></div></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	// Chrome 159: scrollLeft counts from the right edge; asked for -50 it comes to rest at 0, for -200 at -260, for -330 at -390, for -470 at -480.
	for (const Vector2 want : { Vector2(-50, 0), Vector2(-200, -260), Vector2(-330, -390), Vector2(-470, -480), Vector2(-70, -130) }) {
		s->scroll_to(Vector2(want.x, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		settle(view);
		CHECK(s->get_scroll_position().x == doctest::Approx(want.y));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a trackpad pan coasts on after it stops, and a snap container lands on a card") {
	// Off by default on macOS, where the system sends its own momentum as more pan events.
	const Variant momentum = ProjectSettings::get_singleton()->get_setting("html_ui/scrolling/trackpad_momentum");
	ProjectSettings::get_singleton()->set_setting("html_ui/scrolling/trackpad_momentum", true);
	HtmlView *view = make_view("<div id='s' style='overflow-y:auto;height:100px;width:200px'><div style='height:3000px'></div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const Vector2 inside = s->get_bounding_rect().get_center();
	for (int i = 0; i < 6; i++) {
		Ref<InputEventPanGesture> pan;
		pan.instantiate();
		pan->set_position(inside);
		pan->set_delta(Vector2(0, 0.5f));
		view->gui_input(pan);
		view->process_frame_for_test(0.016);
	}
	const float during = s->get_scroll_position().y;
	CHECK(during == doctest::Approx(6 * 20.0f));
	run(view, 0.1);
	const float after_stop = s->get_scroll_position().y;
	run(view, 1.0);
	CHECK(after_stop > during); // the coasting began
	CHECK(s->get_scroll_position().y > after_stop + 20.0f);
	run(view, 3.0);
	const float rest = s->get_scroll_position().y;
	run(view, 1.0);
	CHECK(s->get_scroll_position().y == doctest::Approx(rest)); // and it came to rest
	memdelete(view);

	String cards;
	for (int i = 0; i < 12; i++) {
		cards += "<div style='height:100px;scroll-snap-align:start'></div>";
	}
	view = make_view("<div id='s' style='overflow-y:auto;height:300px;width:200px;scroll-snap-type:y mandatory'>" + cards + "</div>");
	s = view->get_element_by_id("s");
	for (int i = 0; i < 6; i++) {
		Ref<InputEventPanGesture> pan;
		pan.instantiate();
		pan->set_position(s->get_bounding_rect().get_center());
		pan->set_delta(Vector2(0, 0.5f));
		view->gui_input(pan);
		view->process_frame_for_test(0.016);
	}
	run(view, 2.0);
	const float landed = s->get_scroll_position().y;
	CHECK(Math::fmod(landed, 100.0f) == doctest::Approx(0.0f).epsilon(0.001)); // on a card
	CHECK(landed >= 100.0f);
	memdelete(view);
	ProjectSettings::get_singleton()->set_setting("html_ui/scrolling/trackpad_momentum", momentum);
}

// Task 1235: a box is found for a slanted movement when either axis may scroll, and then it moved on both.
TEST_CASE("[HtmlUI][Scroll] a slanted swipe, its fling and a trackpad pan leave an overflow-x: hidden axis alone") {
	const Variant momentum = ProjectSettings::get_singleton()->get_setting("html_ui/scrolling/trackpad_momentum");
	ProjectSettings::get_singleton()->set_setting("html_ui/scrolling/trackpad_momentum", true);
	struct Case {
		const char *style;
		bool touch_x; // the finger and its fling scroll sideways
		bool pan_x; // the trackpad does (touch-action is for touches only)
	};
	const Case cases[] = {
		{ "overflow-x:hidden;overflow-y:auto", false, false },
		{ "overflow-y:auto", true, true }, // the other axis becomes auto: the control, which shows that the gesture does reach x
		{ "overflow:auto;touch-action:pan-y", false, true },
	};
	for (const Case &c : cases) {
		CAPTURE(String(c.style));
		HtmlView *view = make_view("<div id='s' style='" + String(c.style) + ";height:100px;width:200px'><div style='height:3000px;width:2000px'></div></div>");
		Ref<HtmlElement> s = view->get_element_by_id("s");

		Vector2 at = s->get_bounding_rect().get_center();
		view->gui_input(touch(0, at, true));
		for (int i = 0; i < 5; i++) {
			const Vector2 move(-10, -10);
			at += move;
			view->gui_input(touch_drag(0, at, move, move / 0.016f));
			view->process_frame_for_test(0.016);
		}
		const Vector2 dragged = s->get_scroll_position();
		CHECK(dragged.y > 20.0f);
		CHECK((dragged.x > 0.0f) == c.touch_x);
		view->gui_input(touch(0, at, false));
		run(view, 0.5);
		const Vector2 flung = s->get_scroll_position();
		CHECK(flung.y > dragged.y + 20.0f);
		CHECK((flung.x > dragged.x) == c.touch_x);
		run(view, 4.0); // at rest

		const Vector2 before = s->get_scroll_position();
		for (int i = 0; i < 6; i++) {
			Ref<InputEventPanGesture> pan;
			pan.instantiate();
			pan->set_position(s->get_bounding_rect().get_center());
			pan->set_delta(Vector2(0.5f, 0.5f));
			view->gui_input(pan);
			view->process_frame_for_test(0.016);
		}
		run(view, 1.0);
		CHECK(s->get_scroll_position().y > before.y + 120.0f); // the six steps, and the coast
		CHECK((s->get_scroll_position().x > before.x) == c.pan_x);

		s->scroll_to(Vector2(30, 0), 1); // a script still scrolls a hidden axis
		CHECK(s->get_scroll_position().x == doctest::Approx(30.0f));
		memdelete(view);
	}
	ProjectSettings::get_singleton()->set_setting("html_ui/scrolling/trackpad_momentum", momentum);
}

// Task 287. The numbers are Chrome 159's (tests/scroll_probe holds the same pages and the probe that reads them from Chrome).

// A transformed box counts in the scrollable overflow of what it is inside where the transform puts it, perspective of its parent included;
// the part of it that goes before the origin is not scrolled to.
TEST_CASE("[HtmlUI][Scroll] a transform adds to the scrollable overflow") {
	HtmlView *view = make_view("<style>body{margin:0}.s{position:absolute;overflow:auto;width:200px;height:100px}.i{width:50px;height:40px}</style>"
							   "<div class='s' id='a'><div class='i' style='transform:translateX(400px)'></div></div>"
							   "<div class='s' id='b'><div class='i' style='transform:translateY(300px)'></div></div>"
							   "<div class='s' id='c'><div class='i' style='transform:scale(6)'></div></div>"
							   "<div class='s' id='d'><div class='i' style='transform:rotate(45deg) translateX(300px)'></div></div>"
							   "<div class='s' id='f'><div class='i' style='translate:300px 200px'></div></div>"
							   "<div class='s' id='g'><div class='i' style='transform:translateX(-100px) translateY(-50px)'></div></div>"
							   "<div class='s' id='h'><div style='width:100px;height:40px;transform:translateX(250px)'><div class='i' style='transform:translateY(200px)'></div></div></div>"
							   "<div class='s' id='i'><div style='overflow:hidden;width:100px;height:40px;transform:translateX(250px)'><div class='i' style='margin-left:400px'></div></div></div>");
	auto size = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_scroll_size(); };
	CHECK(size("a") == Vector2(450, 100));
	CHECK(size("b") == Vector2(200, 340));
	CHECK(size("c") == Vector2(200, 140)); // scaled about its centre: the half before the origin is not counted
	CHECK(size("d").x == doctest::Approx(269.0f).epsilon(0.002)); // Chrome rounds scrollWidth: 268.95
	CHECK(size("d").y == doctest::Approx(264.0f).epsilon(0.002));
	CHECK(size("f") == Vector2(350, 240));
	CHECK(size("g") == Vector2(200, 100));
	CHECK(size("h") == Vector2(350, 240)); // a transformed parent moves what is inside it, and what is inside moves again
	CHECK(size("i") == Vector2(350, 100)); // a clipped child adds only the box that clips
	// What can be scrolled to is what is counted.
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->scroll_to(Vector2(1000, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(a->get_scroll_position().x == 250.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a transform adds to the scrollable overflow of the page") {
	HtmlView *view = make_view("<style>body{margin:0}.i{width:100px;height:40px}</style>"
							   "<div class='i' id='a' style='transform:translate(1200px,900px)'></div>"
							   "<div class='i' id='b' style='transform:translate(-300px,-200px);margin-top:50px'></div>");
	view->set_size(Size2(800, 600));
	view->update_now();
	view->set_scroll_offset(Vector2(1e5, 1e5));
	CHECK(view->get_scroll_offset() == Vector2(500, 340)); // 1300 x 940 of overflow in an 800 x 600 view
	memdelete(view);
}

// Right to left: the box scrolls from its right edge. Overflow past that edge is not scrollable (Chrome reports no overflow for it), the end
// padding after the content and the margin the style gave a child that is wider than the box count as they do from left to right.
TEST_CASE("[HtmlUI][Scroll] right-to-left scrollable overflow starts at the right edge") {
	HtmlView *view = make_view("<style>body{margin:0}.s{position:absolute;overflow:auto;width:200px;height:80px}.w{width:500px;height:20px}</style>"
							   "<div class='s' id='a' dir='rtl' style='padding-left:30px'><div class='w'></div></div>"
							   "<div class='s' id='b' dir='rtl' style='padding:0 20px 0 30px;border:5px solid'><div class='w'></div></div>"
							   "<div class='s' id='c' dir='rtl'><div style='position:absolute;right:-100px;top:5px;width:50px;height:20px'></div></div>"
							   "<div class='s' id='d' dir='rtl'><div style='position:absolute;left:-100px;top:5px;width:50px;height:20px'></div></div>"
							   "<div class='s' id='e' dir='rtl' style='padding:0 0 0 40px'><div class='w' style='margin-left:-100px'></div></div>"
							   "<div class='s' id='f' dir='rtl' style='padding:0 0 0 40px'><div class='w' style='margin-left:30px'></div></div>");
	auto size = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_scroll_size(); };
	auto min_x = [&](const char *p_id) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		e->scroll_to(Vector2(-1e5, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		const float x = e->get_scroll_position().x;
		e->scroll_to(Vector2(1e5, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		CHECK(e->get_scroll_position().x == 0.0f); // nothing to scroll to at the right
		return x;
	};
	CHECK(size("a") == Vector2(530, 80));
	CHECK(min_x("a") == -300.0f);
	CHECK(size("b") == Vector2(550, 80));
	CHECK(min_x("b") == -300.0f);
	CHECK(size("c") == Vector2(200, 80)); // beyond the right edge: not scrollable
	CHECK(min_x("c") == 0.0f);
	CHECK(size("d") == Vector2(300, 80)); // beyond the left edge: it is
	CHECK(min_x("d") == -100.0f);
	CHECK(size("e") == Vector2(500, 80)); // a negative margin takes the end padding back
	CHECK(size("f") == Vector2(570, 80)); // the margin the style gave counts, not the one the width left over made
	CHECK(min_x("f") == -330.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scroll] a right-to-left page does not scroll to what is beyond its right edge") {
	HtmlView *view = make_view("<html dir='rtl'><body style='margin:0'><div style='position:absolute;top:20px;left:-300px;width:100px;height:40px'></div>"
							   "<div style='position:absolute;top:80px;right:-300px;width:100px;height:40px'></div><div style='height:1000px'></div></body></html>");
	view->set_size(Size2(800, 600));
	view->update_now();
	view->set_scroll_offset(Vector2(-1e5, 0));
	CHECK(view->get_scroll_offset().x == -300.0f);
	view->set_scroll_offset(Vector2(1e5, 0));
	CHECK(view->get_scroll_offset().x == 0.0f);
	memdelete(view);
}

// scrollbar-color: a thumb or an arrow under the pointer or pressed is the colour Chrome works out from the thumb and the track
// (native_theme_base.cc GetContrastingColorForScrollbarPart, 1.8 : 1 against itself then 3 : 1 against the track): the numbers are what
// Chrome 159 paints for thumb and track.
TEST_CASE("[HtmlUI][Scroll] scrollbar-color's hover colour is Chrome's") {
	struct Case {
		const char *thumb, *track;
		uint32_t hover;
	};
	const Case cases[] = {
		{ "#ff0000", "#ffeeee", 0xb00c0d },
		{ "#ff0000", "#000000", 0xb21415 },
		{ "#ff0000", "#0000ff", 0xd68283 },
		{ "#808080", "#ff0000", 0x353639 },
		{ "#808080", "#ffffff", 0x575859 },
		{ "#2060d0", "#e0e8ff", 0x5c85cc },
		{ "#ffffff", "#ffffff", 0x949496 },
		{ "#ffff00", "#ffffff", 0x999910 },
		{ "#00ff00", "#ffffff", 0x0cad0d },
		{ "#c0c0c0", "#808080", 0x37373a },
		{ "#202020", "#ffffff", 0x494949 },
		{ "#ffffff", "#000000", 0xc0c0c1 },
		{ "#000000", "#ffffff", 0x393939 },
		{ "#606060", "#ffffff", 0x8a8a8a },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(vformat("<style>body{margin:0}</style><div id='s' style='overflow-y:scroll;height:100px;width:100px;scrollbar-color:%s %s'><div style='height:900px'></div></div>", c.thumb, c.track));
		view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
		view->update_now();
		ViewScrollbars::Geometry g;
		REQUIRE(view->get_scrollbars().geometry(box_of(view, view->get_element_by_id("s")), g));
		const Color got = view->get_scrollbars().palette(*g.style).hover;
		const Color want = Color::from_rgba8((c.hover >> 16) & 255, (c.hover >> 8) & 255, c.hover & 255);
		CHECK_MESSAGE(got.to_html(false) == want.to_html(false), vformat("thumb %s track %s: got %s want %s", c.thumb, c.track, got.to_html(false), want.to_html(false)));
		memdelete(view);
	}
	// The thumb and the arrow take it when the pointer is on them (Chrome: both the same colour), and the rest colours are the ones set.
	HtmlView *view = make_view("<style>body{margin:0}</style><div id='s' style='overflow-y:scroll;height:100px;width:100px;scrollbar-color:#ff0000 #ffeeee'><div style='height:900px'></div></div>");
	view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
	view->update_now();
	const BoxId box = box_of(view, view->get_element_by_id("s"));
	ScrollbarVisual vis;
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].thumb_color == Color(1, 0, 0, 1));
	CHECK(vis.bars[0].arrows[1].color == Color(1, 0, 0, 1));
	view->gui_input(mouse_motion(vis.bars[0].thumb.get_center()));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].thumb_color.to_html(false) == "b00c0d");
	CHECK(vis.bars[0].arrows[1].color == Color(1, 0, 0, 1));
	view->gui_input(mouse_motion(vis.bars[0].button_end.get_center()));
	REQUIRE(view->get_scrollbars().describe(box, vis));
	CHECK(vis.bars[0].arrows[1].color.to_html(false) == "b00c0d");
	CHECK(vis.bars[0].thumb_color == Color(1, 0, 0, 1));
	memdelete(view);
}

// touch-action: none on the scroll container hands a finger on the bar's track or buttons to the page (Chrome 159: the page gets
// pointerdown and pointerup, nothing pages); the thumb is still dragged whatever touch-action says, and the page sees none of that.
TEST_CASE("[HtmlUI][Scroll] touch-action: none gives the page a finger on a scrollbar's buttons and track, not on its thumb") {
	auto page = [](const char *p_touch_action) {
		HtmlView *view = make_view(vformat(SCROLL_PAGE, vformat("overflow-y:scroll;touch-action:%s", p_touch_action)));
		view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
		view->update_now();
		return view;
	};
	for (const char *action : { "auto", "pan-x", "pinch-zoom", "manipulation" }) {
		HtmlView *view = page(action);
		Ref<HtmlElement> s = view->get_element_by_id("s");
		Recorder rec;
		s->add_event_listener("pointerdown", callable_mp(&rec, &Recorder::on).bind("down"));
		view->gui_input(touch(0, Vector2(192, 93), true)); // the end button
		CHECK(view->get_scroller().bar_touch_active(0));
		run(view, 0.2);
		CHECK(s->get_scroll_position().y > 20.0f);
		view->gui_input(touch(0, Vector2(192, 93), false));
		CHECK(rec.count("down") == 0);
		memdelete(view);
	}
	HtmlView *view = page("none");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	Recorder rec;
	s->add_event_listener("pointerdown", callable_mp(&rec, &Recorder::on).bind("down"));
	s->add_event_listener("pointerup", callable_mp(&rec, &Recorder::on).bind("up"));
	view->gui_input(touch(0, Vector2(192, 93), true)); // the end button
	CHECK_FALSE(view->get_scroller().bar_touch_active(0));
	view->gui_input(touch(0, Vector2(192, 93), false));
	view->gui_input(touch(0, Vector2(192, 60), true)); // the track
	CHECK_FALSE(view->get_scroller().bar_touch_active(0));
	view->gui_input(touch(0, Vector2(192, 60), false));
	run(view, 0.5);
	CHECK(s->get_scroll_position().y == 0.0f);
	CHECK(rec.joined() == "down,up,down,up");
	// The thumb is dragged all the same, and the page sees nothing of it.
	ViewScrollbars::Geometry g;
	REQUIRE(view->get_scrollbars().geometry(box_of(view, s), g));
	const Vector2 on_thumb = g.bars[0].thumb.get_center();
	view->gui_input(touch(0, on_thumb, true));
	CHECK(view->get_scroller().bar_touch_active(0));
	view->gui_input(touch_drag(0, on_thumb + Vector2(0, 10), Vector2(0, 10), Vector2()));
	CHECK(s->get_scroll_position().y > 20.0f);
	view->gui_input(touch(0, on_thumb + Vector2(0, 10), false));
	CHECK(rec.joined() == "down,up,down,up");
	memdelete(view);
}

// A bar too short for two buttons has half a pixel-rounded button at each end and the track is what is left; the thumb is drawn inset 3 px (2 thin)
// at each end of it, and as a one pixel line when the track is an odd number of pixels too short for that. The numbers are what Chrome 159 paints
// (tests/pixel sb_short_bars, sb_short_bars_thin hold the pictures).
TEST_CASE("[HtmlUI][Scroll] short scrollbars take Chrome's buttons, arrows and thumb") {
	auto describe = [](int p_length, bool p_thin, ScrollbarVisual &r_vis) {
		HtmlView *view = make_view(vformat("<style>body{margin:0}</style><div id='s' style='overflow-x:hidden;overflow-y:scroll;height:%dpx;width:60px;%s'><div style='height:900px;width:5px'></div></div>", p_length, p_thin ? "scrollbar-width:thin" : ""));
		view->set_scrollbar_style(HtmlView::SCROLLBAR_STYLE_CLASSIC);
		view->update_now();
		REQUIRE(view->get_scrollbars().describe(box_of(view, view->get_element_by_id("s")), r_vis));
		memdelete(view);
	};
	ScrollbarVisual v;
	describe(25, false, v); // buttons of 12, a track of 1: a line for a thumb
	CHECK(v.bars[0].button_start.size.y == 12.0f);
	CHECK(v.bars[0].button_end.size.y == 12.0f);
	CHECK(v.bars[0].track.size.y == 1.0f);
	CHECK(v.bars[0].thumb.size == Vector2(9, 1));
	CHECK(v.bars[0].thumb.position.y == 12.0f);
	describe(26, false, v); // a track of nothing: no thumb
	CHECK(v.bars[0].track.size.y == 0.0f);
	CHECK(v.bars[0].thumb.size.y == 0.0f);
	describe(35, false, v); // the track is 5: a line
	CHECK(v.bars[0].thumb.size.y == 1.0f);
	describe(36, false, v); // 6, inset 3 at each end: nothing
	CHECK(v.bars[0].thumb.size.y == 0.0f);
	describe(37, false, v); // 7: one pixel, the inset leaves
	CHECK(v.bars[0].thumb.size.y == 1.0f);
	describe(44, false, v);
	CHECK(v.bars[0].thumb.size.y == 8.0f);
	// The arrow's rows: for a bar of 20 px (buttons of 10) four rows from a tip 2 wide, starting 3 px in; the end arrow's tail is 3 as well.
	describe(20, false, v);
	CHECK(v.bars[0].arrows[0].tip == 2);
	CHECK(v.bars[0].arrows[0].rect == Rect2(v.bars[0].arrows[0].rect.position.x, 3, 8, 4));
	CHECK(v.bars[0].arrows[1].rect.position.y == 20.0f - 3.0f - 4.0f);
	// Thin: a 10 px bar, a line for a track of 5 (inset 2 leaves 1 px), the thumb 6 wide.
	describe(25, true, v);
	CHECK(v.bars[0].button_start.size.y == 10.0f);
	CHECK(v.bars[0].track.size.y == 5.0f);
	CHECK(v.bars[0].thumb.size == Vector2(6, 1));
	describe(24, true, v); // 4: nothing
	CHECK(v.bars[0].thumb.size.y == 0.0f);
	describe(26, true, v); // 6: 2 px
	CHECK(v.bars[0].thumb.size.y == 2.0f);
}

} // namespace TestHtmlUIScroll
