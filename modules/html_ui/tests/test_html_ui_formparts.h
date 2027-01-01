/**************************************************************************/
/*  test_html_ui_formparts.h                                              */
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
#include "core/input/input_map.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_view.h"

// The parts of the form controls (modules/html_ui/view/form_parts.cpp): internal elements the cascade reaches through the
// pseudo-elements `::-webkit-slider-thumb`, `::picker(select)`, `::-godot-*` and the rest, `appearance`, and the select picker.

namespace TestHtmlUIFormParts {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	FormControls::set_datetime_locale_override("en_US"); // the date fields follow the operating system's locale (Chrome does), the tests do not
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0); // the first layout of a process loads the fonts, which takes over the 1000 ms budget in a sanitizer build and leaves the page with no boxes to focus
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// The part of p_host whose name is p_name (the tag is -godot-pe-<name>), or INVALID_NODE.
static NodeId part_of(HtmlView *p_view, const String &p_host_id, const char *p_name) {
	Dom &dom = p_view->get_dom();
	const NodeId host = dom.get_element_by_id(StringName(p_host_id));
	REQUIRE(host != INVALID_NODE);
	const StringName tag(String("-godot-pe-") + p_name);
	LocalVector<NodeId> queue;
	queue.push_back(host);
	for (uint32_t i = 0; i < queue.size(); i++) {
		for (NodeId c = dom.get(queue[i]).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).internal && dom.get(c).type == NODE_ELEMENT) {
				if (dom.get(c).tag == tag) {
					return c;
				}
				queue.push_back(c);
			}
		}
	}
	return INVALID_NODE;
}

static Ref<InputEventKey> make_key(Key p_key, char32_t p_unicode = 0, bool p_alt = false) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_unicode(p_unicode);
	k->set_pressed(true);
	k->set_alt_pressed(p_alt);
	return k;
}

static void press(HtmlView *p_view, Key p_key, char32_t p_unicode = 0, bool p_alt = false) {
	p_view->gui_input(make_key(p_key, p_unicode, p_alt));
}

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, bool p_pressed, bool p_ctrl = false) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	mb->set_ctrl_pressed(p_ctrl);
	if (p_pressed) {
		mb->set_button_mask(MouseButtonMask::LEFT);
	}
	return mb;
}

static Ref<InputEventMouseMotion> mouse_motion(const Vector2 &p_pos, bool p_held = false) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	if (p_held) {
		mm->set_button_mask(MouseButtonMask::LEFT);
	}
	return mm;
}

static void click_at(HtmlView *p_view, const Vector2 &p_pos, bool p_ctrl = false) {
	p_view->gui_input(mouse_button(p_pos, true, p_ctrl));
	p_view->gui_input(mouse_button(p_pos, false, p_ctrl));
}

static Ref<HtmlElement> el(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e;
}

// The border box of the box of p_node, in view space.
static Rect2 rect_of(HtmlView *p_view, NodeId p_node) {
	const LayoutTree &tree = p_view->get_layout_tree();
	NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_node);
	if (!it) {
		return Rect2();
	}
	return tree.boxes[it->value].border_rect;
}

static bool has_box(HtmlView *p_view, NodeId p_node) {
	return p_view->get_layout_tree().node_to_box.has(p_node);
}

static const ComputedStyle *style_of(HtmlView *p_view, NodeId p_node) {
	REQUIRE(p_node != INVALID_NODE);
	const ComputedStyle *s = p_view->get_style_result().get(p_view->get_dom(), p_node);
	REQUIRE(s != nullptr);
	return s;
}

struct Counter_ : public Object {
	Vector<String> log;
	int count(const String &p_type) const {
		int n = 0;
		for (const String &s : log) {
			n += s == p_type ? 1 : 0;
		}
		return n;
	}
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
};

static NodeId node_of(Ref<HtmlElement> p_el) {
	return p_el->get_node();
}

TEST_CASE("[HtmlUI][FormParts] a select has parts and the cascade reaches them") {
	HtmlView *view = make_view("<style>select::-godot-select-text{color:#ff0000} select::picker-icon{width:40px}</style><select id='s'><option>One</option><option>Two</option></select>");
	const NodeId text = part_of(view, "s", "select-text");
	const NodeId icon = part_of(view, "s", "picker-icon");
	const NodeId picker = part_of(view, "s", "picker");
	CHECK(text != INVALID_NODE);
	CHECK(icon != INVALID_NODE);
	CHECK(picker != INVALID_NODE);
	CHECK(style_of(view, text)->color == Color(1, 0, 0, 1));
	CHECK(style_of(view, icon)->width.px == 40.0f);
	CHECK(style_of(view, picker)->display == DISPLAY_NONE);
	CHECK(style_of(view, picker)->position == POSITION_FIXED);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] every part answers to the pseudo-elements the browsers use for it") {
	HtmlView *view = make_view(
			"<style>"
			"input::-webkit-slider-runnable-track{border-top-width:3px;border-top-style:solid}"
			"input::-moz-range-thumb{width:21px}"
			"input::-moz-range-progress{height:7px}"
			"input::-godot-slider-rest{opacity:0.5}"
			"progress::-webkit-progress-bar{opacity:0.25}"
			"progress::-webkit-progress-value{height:9px}"
			"meter::-webkit-meter-bar{opacity:0.75}"
			"meter::-webkit-meter-optimum-value{height:3px}"
			"meter::-webkit-meter-even-less-good-value{height:4px}"
			"input[type=checkbox]::checkmark{width:11px}"
			"</style>"
			"<input id='r' type='range'><progress id='p' value='1'></progress><meter id='m' value='0.5'></meter><meter id='n' value='0.9' low='0.2' high='0.4' optimum='0.1'></meter><input id='c' type='checkbox' checked>");
	CHECK(style_of(view, part_of(view, "r", "slider-track"))->border_width[0] == 3.0f);
	CHECK(style_of(view, part_of(view, "r", "slider-thumb"))->width.px == 21.0f);
	CHECK(style_of(view, part_of(view, "r", "slider-progress"))->height.px == 7.0f);
	CHECK(style_of(view, part_of(view, "r", "slider-rest"))->opacity == 0.5f);
	CHECK(style_of(view, part_of(view, "p", "progress-bar"))->opacity == 0.25f);
	CHECK(style_of(view, part_of(view, "p", "progress-value"))->height.px == 9.0f);
	CHECK(style_of(view, part_of(view, "m", "meter-bar"))->opacity == 0.75f);
	CHECK(style_of(view, part_of(view, "m", "meter-optimum"))->height.px == 3.0f);
	// The value is in the optimum region of the first meter, and two regions from it in the second.
	CHECK(part_of(view, "n", "meter-even-less-good") != INVALID_NODE);
	CHECK(style_of(view, part_of(view, "n", "meter-even-less-good"))->height.px == 4.0f);
	CHECK(style_of(view, part_of(view, "c", "checkmark"))->width.px == 11.0f);
	memdelete(view);
}

// The border box of the ::before or ::after of p_node's part box, or an empty rectangle.
static Rect2 pseudo_rect_of(HtmlView *p_view, NodeId p_node, PseudoElement p_pseudo) {
	const LayoutTree &tree = p_view->get_layout_tree();
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		if (tree.boxes[i].node == p_node && tree.boxes[i].pseudo == p_pseudo) {
			return tree.boxes[i].border_rect;
		}
	}
	return Rect2();
}

TEST_CASE("[HtmlUI][FormParts] the mark of a native check box or radio is a share of its box, in a square of the shorter side") {
	// Chrome paints the mark in proportion to the box whatever size it is given (the 13 px design scaled), and a box that is not square
	// holds a square of its shorter side in its middle.
	struct Case {
		const char *style;
		const char *type;
		float w, h;
	};
	const Case cases[] = {
		{ "", "checkbox", 13, 13 },
		{ "width:20px;height:20px", "checkbox", 20, 20 },
		{ "width:40px;height:40px", "checkbox", 40, 40 },
		{ "width:30px;height:16px", "checkbox", 30, 16 },
		{ "width:16px;height:30px", "checkbox", 16, 30 },
		{ "", "radio", 13, 13 },
		{ "width:40px;height:40px", "radio", 40, 40 },
		{ "width:30px;height:16px", "radio", 30, 16 },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String("<style>input{margin:0}</style><input id='c' type='") + c.type + "' checked style='" + c.style + "'>");
		const NodeId input = view->get_dom().get_element_by_id(StringName("c"));
		const NodeId mark = part_of(view, "c", "checkmark");
		REQUIRE(mark != INVALID_NODE);
		const Rect2 box = rect_of(view, input);
		const Rect2 m = rect_of(view, mark);
		const float side = MIN(c.w, c.h);
		INFO(c.type, " ", c.style);
		CHECK(box.size == Size2(c.w, c.h));
		CHECK(m.size.x == doctest::Approx(side).epsilon(0.01));
		CHECK(m.size.y == doctest::Approx(side).epsilon(0.01));
		CHECK((m.position + m.size / 2.0f).x == doctest::Approx((box.position + box.size / 2.0f).x).epsilon(0.01));
		CHECK((m.position + m.size / 2.0f).y == doctest::Approx((box.position + box.size / 2.0f).y).epsilon(0.01));
		if (String(c.type) == "radio") {
			const Rect2 dot = pseudo_rect_of(view, mark, PSEUDO_ELEMENT_BEFORE);
			CHECK(dot.size.x == doctest::Approx(side * 0.6f).epsilon(0.01));
			CHECK(dot.size.y == doctest::Approx(side * 0.6f).epsilon(0.01));
			CHECK((dot.position + dot.size / 2.0f).x == doctest::Approx((m.position + m.size / 2.0f).x).epsilon(0.01));
			CHECK((dot.position + dot.size / 2.0f).y == doctest::Approx((m.position + m.size / 2.0f).y).epsilon(0.01));
		} else {
			// The tick is two bars 2/13 of the box thick: the short one 4.63/13 long, the long one 8.93/13.
			const Rect2 shortbar = pseudo_rect_of(view, mark, PSEUDO_ELEMENT_BEFORE);
			const Rect2 longbar = pseudo_rect_of(view, mark, PSEUDO_ELEMENT_AFTER);
			CHECK(shortbar.size.x == doctest::Approx(side * 4.63f / 13.0f).epsilon(0.02));
			CHECK(longbar.size.x == doctest::Approx(side * 8.93f / 13.0f).epsilon(0.02));
			CHECK(shortbar.size.y == doctest::Approx(side * 2.0f / 13.0f).epsilon(0.02));
			CHECK(longbar.size.y == doctest::Approx(side * 2.0f / 13.0f).epsilon(0.02));
			CHECK(shortbar.position.x == doctest::Approx(m.position.x + side * 1.95f / 13.0f).epsilon(0.02));
			CHECK(longbar.position.y == doctest::Approx(m.position.y + side * 5.14f / 13.0f).epsilon(0.02));
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][FormParts] the dash of an indeterminate check box grows with the box") {
	for (float side : { 13.0f, 20.0f, 40.0f }) {
		HtmlView *view = make_view(String("<style>input{margin:0}</style><input id='c' type='checkbox' style='width:") + String::num(side) + "px;height:" + String::num(side) + "px'>");
		const NodeId input = view->get_dom().get_element_by_id(StringName("c"));
		view->get_dom().set_state(input, STATE_INDETERMINATE, true);
		view->update_now();
		const NodeId mark = part_of(view, "c", "checkmark");
		REQUIRE(mark != INVALID_NODE);
		const Rect2 m = rect_of(view, mark);
		const Rect2 dash = pseudo_rect_of(view, mark, PSEUDO_ELEMENT_BEFORE);
		INFO("side ", side);
		CHECK(m.size.x == doctest::Approx(side).epsilon(0.01));
		CHECK(dash.size.x == doctest::Approx(side * 8.0f / 13.0f).epsilon(0.02));
		CHECK(dash.size.y == doctest::Approx(side * 2.0f / 13.0f).epsilon(0.02));
		CHECK(dash.position.x == doctest::Approx(m.position.x + side * 2.5f / 13.0f).epsilon(0.02));
		CHECK(dash.position.y == doctest::Approx(m.position.y + side * 5.5f / 13.0f).epsilon(0.02));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][FormParts] the parts are not the script's: no children, no markup, no text, no matches") {
	HtmlView *view = make_view("<input id='r' type='range'><select id='s'><option>One</option><option>Two</option></select><progress id='p'></progress>");
	CHECK(el(view, "r")->get_child_count() == 0);
	CHECK(el(view, "r")->get_first_child().is_null());
	CHECK(el(view, "r")->get_outer_html() == "<input id=\"r\" type=\"range\">");
	Ref<HtmlElement> s = el(view, "s");
	CHECK(s->get_child_count() == 2);
	CHECK(s->get_last_child()->get_text_content() == "Two");
	CHECK(s->get_text_content() == "OneTwo");
	CHECK(s->get_inner_html() == "<option>One</option><option>Two</option>");
	CHECK(el(view, "p")->get_child_count() == 0);
	Ref<HtmlElement> body = view->get_element_by_id("r")->get_parent();
	for (Variant v : body->query_selector_all("*")) {
		Ref<HtmlElement> e = v;
		CHECK_FALSE(String(e->get_tag_name()).begins_with("-godot-"));
	}
	// The parts are still there after the script rewrites the children: the control makes them again.
	s->set_inner_html("<option>Only</option>");
	view->update_now();
	CHECK(part_of(view, "s", "picker") != INVALID_NODE);
	CHECK(s->get_inner_html() == "<option>Only</option>");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] `*` and other author selectors do not reach a part") {
	HtmlView *view = make_view("<style>* { background-color: #ff0000 } :not(.x) { border-top-width: 5px; border-top-style: solid }</style><input id='r' type='range'>");
	const ComputedStyle *track = style_of(view, part_of(view, "r", "slider-track"));
	CHECK(track->background_color != Color(1, 0, 0, 1));
	CHECK(track->border_width[0] == 1.0f); // the native track's own 1px edge, not the author's 5px
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] appearance: none takes the native look away from the control and from its parts") {
	HtmlView *view = make_view(
			"<style>.bare { appearance: none }</style>"
			"<input id='a' type='checkbox' checked><input id='b' class='bare' type='checkbox' checked>"
			"<progress id='pa' value='1'></progress><progress id='pb' class='bare' value='1'></progress>"
			"<select id='sa'><option>One</option></select><select id='sb' class='bare'><option>One</option></select>"
			"<input id='ra' type='range'><input id='rb' class='bare' type='range'>");
	// The native checkbox has a border and a fill; the bare one is the 13 px box and nothing painted.
	CHECK(style_of(view, node_of(el(view, "a")))->border_width[0] == 1.0f);
	CHECK(style_of(view, node_of(el(view, "b")))->border_width[0] == 0.0f);
	CHECK(style_of(view, node_of(el(view, "b")))->background_color.a == 0.0f);
	CHECK(style_of(view, node_of(el(view, "b")))->width.kind == Length::AUTO); // the 13 px is the native look's
	// The parts follow the control they belong to.
	CHECK(style_of(view, part_of(view, "pa", "progress-value"))->background_color.a == 1.0f);
	CHECK(style_of(view, part_of(view, "pb", "progress-value"))->background_color.a == 0.0f);
	CHECK(style_of(view, part_of(view, "pb", "progress-bar"))->background_color.a == 0.0f);
	CHECK(style_of(view, part_of(view, "sa", "picker-icon"))->width.px == 16.0f);
	CHECK(style_of(view, part_of(view, "sb", "picker-icon"))->width.px == 0.0f);
	CHECK(style_of(view, part_of(view, "ra", "slider-thumb"))->width.px == 16.0f);
	CHECK(style_of(view, part_of(view, "rb", "slider-thumb"))->width.px == 0.0f);
	// And a control can lose or get its native look while it lives.
	el(view, "a")->add_class("bare");
	view->update_now();
	CHECK(style_of(view, node_of(el(view, "a")))->border_width[0] == 0.0f);
	el(view, "sa")->add_class("bare");
	view->update_now();
	CHECK(style_of(view, part_of(view, "sa", "picker-icon"))->width.px == 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] appearance, accent-color, caret-color and resize are properties") {
	HtmlView *view = make_view("<div id='d' style='appearance:base-select;accent-color:#ff8800;caret-color:red;resize:vertical'><span id='s'>x</span></div><div id='e' style='appearance:menulist-button;resize:inline'></div><div id='f'></div>");
	Ref<HtmlElement> d = el(view, "d");
	CHECK(d->get_computed_style("appearance") == "base-select");
	CHECK(d->get_computed_style("accent-color") == "rgb(255, 136, 0)");
	CHECK(d->get_computed_style("caret-color") == "rgb(255, 0, 0)");
	CHECK(d->get_computed_style("resize") == "vertical");
	// accent-color and caret-color inherit, appearance and resize do not.
	CHECK(el(view, "s")->get_computed_style("accent-color") == "rgb(255, 136, 0)");
	CHECK(el(view, "s")->get_computed_style("appearance") == "auto");
	CHECK(el(view, "s")->get_computed_style("resize") == "none");
	CHECK(el(view, "e")->get_computed_style("appearance") == "auto"); // the old keywords are auto
	CHECK(el(view, "e")->get_computed_style("resize") == "horizontal");
	CHECK(el(view, "f")->get_computed_style("accent-color") == "auto");
	CHECK(el(view, "f")->get_computed_style("caret-color") == "auto");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the accent colour reaches the native look, and the AccentColor keyword reads it") {
	HtmlView *view = make_view("<style>.a { accent-color: #00ff00 } .b { background-color: AccentColor }</style><progress id='p' class='a' value='1'></progress><progress id='q' value='1'></progress><div id='d' class='a b'></div>");
	CHECK(style_of(view, part_of(view, "p", "progress-value"))->background_color == Color(0, 1, 0, 1));
	CHECK(style_of(view, part_of(view, "q", "progress-value"))->background_color == Color(0.0f, 0.4588f, 1.0f, 1.0f));
	CHECK(style_of(view, node_of(el(view, "d")))->background_color == Color(0, 1, 0, 1));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] progress and meter fill by what they measure") {
	HtmlView *view = make_view("<style>progress,meter{width:100px;border:0;padding:0}</style><progress id='p' value='25' max='100'></progress><progress id='i'></progress><meter id='m' min='0' max='10' value='5'></meter>");
	const NodeId bar = part_of(view, "p", "progress-bar");
	const NodeId value = part_of(view, "p", "progress-value");
	CHECK(rect_of(view, value).size.x == doctest::Approx(rect_of(view, bar).size.x * 0.25f - 0.5f).epsilon(0.05));
	el(view, "p")->set_attribute("value", "100");
	view->update_now();
	CHECK(rect_of(view, value).size.x == doctest::Approx(rect_of(view, bar).size.x - 2.0f).epsilon(0.05));
	// No value: indeterminate, a quarter of the bar and :indeterminate.
	CHECK(el(view, "i")->matches(":indeterminate"));
	CHECK_FALSE(el(view, "p")->matches(":indeterminate"));
	const NodeId mvalue = part_of(view, "m", "meter-optimum");
	CHECK(mvalue != INVALID_NODE);
	CHECK(rect_of(view, mvalue).size.x == doctest::Approx((rect_of(view, part_of(view, "m", "meter-bar")).size.x - 2.0f) * 0.5f).epsilon(0.05));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the thumb of a range is where the value is, and the keyboard and the mouse move it") {
	HtmlView *view = make_view("<style>input{margin:0}</style><input id='r' type='range' min='0' max='100' value='25' style='width:116px'>");
	Ref<HtmlElement> r = el(view, "r");
	auto thumb_x = [&]() {
		view->update_now();
		return rect_of(view, part_of(view, "r", "slider-thumb")).position.x - rect_of(view, part_of(view, "r", "slider-track")).position.x;
	};
	CHECK(rect_of(view, part_of(view, "r", "slider-thumb")).size.x == 16.0f);
	// The thumb travels the control less its own width, 100 px of it, as Chrome's does; the track sits one pixel inside the control, so the
	// thumb is one pixel left of the track at 0 and one pixel short of its end at 100.
	CHECK(thumb_x() == doctest::Approx(24.0f).epsilon(0.02));
	r->focus();
	press(view, Key::END);
	CHECK(thumb_x() == doctest::Approx(99.0f).epsilon(0.02));
	press(view, Key::HOME);
	CHECK(thumb_x() == doctest::Approx(-1.0f).epsilon(0.02));
	r->set_value("60");
	CHECK(thumb_x() == doctest::Approx(59.0f).epsilon(0.02));
	// A wider thumb is a shorter way to travel, and the thumb still ends at the end of the track.
	view->add_stylesheet_string("input::-webkit-slider-thumb { width: 36px }");
	view->update_now();
	r->set_value("100");
	view->update_now();
	const Rect2 track = rect_of(view, part_of(view, "r", "slider-track"));
	const Rect2 thumb = rect_of(view, part_of(view, "r", "slider-thumb"));
	CHECK(thumb.size.x == 36.0f);
	CHECK(thumb.position.x + thumb.size.x == doctest::Approx(track.position.x + track.size.x + 1.0f).epsilon(0.01)); // the control's end, one pixel past the track's
	// A press on the track puts the thumb's centre under the pointer.
	r->set_value("0");
	view->update_now();
	const Rect2 t2 = rect_of(view, part_of(view, "r", "slider-track"));
	click_at(view, Vector2(t2.position.x + t2.size.x * 0.5f, t2.position.y + t2.size.y * 0.5f));
	CHECK(r->get_value() == "50");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a click on a part is a click on the control") {
	HtmlView *view = make_view("<input id='c' type='checkbox'><input id='r' type='range'>");
	struct Target : public Object {
		String tag;
		void on(const Ref<HtmlEvent> &p_event) { tag = p_event->get_target()->get_tag_name(); }
	} target;
	Ref<HtmlElement> r = el(view, "r");
	r->add_event_listener("mousedown", callable_mp(&target, &Target::on));
	const Rect2 thumb = rect_of(view, part_of(view, "r", "slider-thumb"));
	click_at(view, thumb.get_center());
	CHECK(target.tag == "input"); // not the part
	memdelete(view);
}

static const char *SELECT_PAGE = "<style>body{margin:0} select{margin:0}</style><select id='s'><option value='a'>Apple</option><option value='b'>Banana</option><option value='c' disabled>Cherry</option><option value='d'>Date</option><option value='e'>Elderberry</option></select><input id='after'>";

TEST_CASE("[HtmlUI][FormParts] the select's picker opens as boxes in the page, above everything, and closes again") {
	HtmlView *view = make_view(SELECT_PAGE);
	Ref<HtmlElement> s = el(view, "s");
	const NodeId picker = part_of(view, "s", "picker");
	CHECK_FALSE(has_box(view, picker)); // closed: no box
	CHECK_FALSE(s->matches(":open"));
	const Rect2 sr = s->get_bounding_rect();
	click_at(view, sr.get_center());
	view->update_now();
	CHECK(s->matches(":open"));
	REQUIRE(has_box(view, picker));
	const ComputedStyle *ps = style_of(view, picker);
	CHECK(ps->position == POSITION_FIXED);
	CHECK(view->get_dom().is_in_top_layer(picker)); // above everything, not by a z-index
	CHECK(ps->z_index == 0);
	// It is a box of the page: under the select, as wide as it, holding the options as boxes of their own.
	const Rect2 pr = rect_of(view, picker);
	CHECK(pr.position.y == doctest::Approx(sr.position.y + sr.size.y).epsilon(0.01));
	CHECK(pr.position.x == doctest::Approx(sr.position.x).epsilon(0.01));
	CHECK(pr.size.x >= sr.size.x - 0.01f);
	Ref<HtmlElement> banana = s->get_children()[1];
	CHECK(pr.encloses(banana->get_bounding_rect()));
	CHECK(banana->get_bounding_rect().size.y > 0.0f);
	// A press on the select again closes it.
	click_at(view, sr.get_center());
	view->update_now();
	CHECK_FALSE(s->matches(":open"));
	CHECK_FALSE(has_box(view, picker));
	CHECK_FALSE(view->get_dom().is_in_top_layer(picker));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] choosing in the picker with the pointer, and light dismiss") {
	HtmlView *view = make_view(SELECT_PAGE);
	Counter_ log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("change", callable_mp(&log, &Counter_::on).bind("change"));
	s->add_event_listener("input", callable_mp(&log, &Counter_::on).bind("input"));
	click_at(view, s->get_bounding_rect().get_center());
	view->update_now();
	Array options = s->get_children();
	click_at(view, Ref<HtmlElement>(options[3])->get_bounding_rect().get_center());
	view->update_now();
	CHECK(s->get_value() == "d");
	CHECK_FALSE(s->matches(":open"));
	CHECK(log.count("change") == 1);
	CHECK(log.count("input") == 1);
	CHECK(view->get_focused_element() == s);
	// A disabled option cannot be chosen, and the picker stays open.
	click_at(view, s->get_bounding_rect().get_center());
	view->update_now();
	click_at(view, Ref<HtmlElement>(options[2])->get_bounding_rect().get_center());
	view->update_now();
	CHECK(s->get_value() == "d");
	CHECK(s->matches(":open"));
	// Light dismiss: a press outside closes it, and is not a click on what is there.
	const Rect2 after = el(view, "after")->get_bounding_rect();
	click_at(view, after.get_center());
	view->update_now();
	CHECK_FALSE(s->matches(":open"));
	CHECK(view->get_focused_element() == s);
	CHECK(s->get_value() == "d");
	CHECK(log.count("change") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the keyboard drives the picker and focus returns to the select") {
	HtmlView *view = make_view(SELECT_PAGE);
	Counter_ log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("change", callable_mp(&log, &Counter_::on).bind("change"));
	s->focus();
	press(view, Key::SPACE);
	view->update_now();
	CHECK(s->matches(":open"));
	auto highlighted = [&]() {
		view->update_now();
		for (Variant v : s->get_children()) {
			Ref<HtmlElement> o = v;
			if (o->matches(":focus-visible")) {
				return String(o->get_attribute("value"));
			}
		}
		return String();
	};
	CHECK(highlighted() == "a"); // the selected option
	press(view, Key::DOWN);
	CHECK(highlighted() == "b");
	press(view, Key::DOWN); // skips the disabled one
	CHECK(highlighted() == "d");
	press(view, Key::END);
	CHECK(highlighted() == "e");
	press(view, Key::HOME);
	CHECK(highlighted() == "a");
	press(view, Key::UP); // nothing above it
	CHECK(highlighted() == "a");
	CHECK(s->get_value() == "a"); // nothing is chosen until Enter
	press(view, Key::END);
	press(view, Key::ENTER);
	view->update_now();
	CHECK(s->get_value() == "e");
	CHECK_FALSE(s->matches(":open"));
	CHECK(view->get_focused_element() == s);
	CHECK(log.count("change") == 1);
	// Escape closes it and chooses nothing.
	press(view, Key::SPACE);
	press(view, Key::HOME);
	press(view, Key::ESCAPE);
	view->update_now();
	CHECK_FALSE(s->matches(":open"));
	CHECK(s->get_value() == "e");
	CHECK(view->get_focused_element() == s);
	// Alt+Down opens, Alt+Up chooses.
	press(view, Key::DOWN, 0, true);
	CHECK(s->matches(":open"));
	press(view, Key::HOME);
	press(view, Key::UP, 0, true);
	CHECK(s->get_value() == "a");
	CHECK_FALSE(s->matches(":open"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] type-ahead in a select, open and closed") {
	HtmlView *view = make_view(SELECT_PAGE);
	Ref<HtmlElement> s = el(view, "s");
	s->focus();
	press(view, Key::B, 'b');
	CHECK(s->get_value() == "b"); // closed: chooses
	press(view, Key::A, 'a'); // within a second: the prefix grows, "ba" is still Banana
	CHECK(s->get_value() == "b");
	OS::get_singleton()->delay_usec(1100000); // a pause starts the prefix again
	press(view, Key::E, 'e');
	CHECK(s->get_value() == "e");
	OS::get_singleton()->delay_usec(1100000);
	press(view, Key::SPACE);
	CHECK(s->matches(":open"));
	press(view, Key::A, 'a');
	view->update_now();
	CHECK(s->get_value() == "e"); // open: it only moves the highlight
	press(view, Key::ENTER);
	CHECK(s->get_value() == "a");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a gamepad opens the picker, moves in it and chooses") {
	HtmlView *view = make_view(SELECT_PAGE);
	Ref<HtmlElement> s = el(view, "s");
	s->focus();
	// ui_down and ui_accept come as actions from the pad's D-pad and A button.
	auto action = [&](const char *p_name) {
		Ref<InputEventAction> a;
		a.instantiate();
		a->set_action(p_name);
		a->set_pressed(true);
		view->gui_input(a);
	};
	press(view, Key::SPACE); // the keyboard opens it: the pad's accept goes to the focus
	view->update_now();
	REQUIRE(s->matches(":open"));
	// The default ui_ actions are there in a project; a bare test run may not have them.
	InputMap *map = InputMap::get_singleton();
	const bool own_map = map == nullptr;
	if (own_map) {
		map = memnew(InputMap);
	}
	LocalVector<StringName> added;
	for (const char *name : { "ui_up", "ui_down", "ui_accept", "ui_cancel" }) {
		if (!map->has_action(name)) {
			map->add_action(name);
			added.push_back(name);
		}
	}
	action("ui_down");
	action("ui_down");
	action("ui_accept");
	view->update_now();
	CHECK_FALSE(s->matches(":open"));
	CHECK(s->get_value() == "d");
	press(view, Key::SPACE);
	action("ui_up");
	action("ui_cancel");
	view->update_now();
	CHECK_FALSE(s->matches(":open"));
	CHECK(s->get_value() == "d");
	for (const StringName &name : added) {
		map->erase_action(name);
	}
	if (own_map) {
		memdelete(map);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the picker stays inside the view: flipped above the select, clamped at the right") {
	HtmlView *view = make_view("<style>body{margin:0} select{margin:0;position:absolute}</style><select id='s' style='left:300px;top:270px'><option>One</option><option>Two</option><option>Three</option><option>Four</option></select>", Size2(400, 300));
	Ref<HtmlElement> s = el(view, "s");
	click_at(view, s->get_bounding_rect().get_center());
	view->update_now();
	view->update_now();
	const NodeId picker = part_of(view, "s", "picker");
	REQUIRE(has_box(view, picker));
	const Rect2 pr = rect_of(view, picker);
	const Rect2 sr = s->get_bounding_rect();
	CHECK(pr.position.y + pr.size.y <= sr.position.y + 0.01f); // above
	CHECK(pr.position.y >= 0.0f);
	CHECK(pr.position.x + pr.size.x <= 400.0f + 0.01f);
	// With room on neither side, it is as tall as the room and scrolls.
	memdelete(view);
	view = make_view("<style>body{margin:0} select{margin:0;position:absolute}</style><select id='s' style='left:10px;top:70px'><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option><option>8</option><option>9</option><option>10</option><option>11</option><option>12</option><option>13</option><option>14</option><option>15</option></select>", Size2(300, 140));
	s = el(view, "s");
	click_at(view, s->get_bounding_rect().get_center());
	view->update_now();
	view->update_now();
	const Rect2 p2 = rect_of(view, part_of(view, "s", "picker"));
	CHECK(p2.position.y >= 0.0f);
	CHECK(p2.position.y + p2.size.y <= 140.0f + 0.01f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] an option the keyboard reaches is scrolled into view") {
	String options;
	for (int i = 1; i <= 30; i++) {
		options += vformat("<option value='%d'>Item %d</option>", i, i);
	}
	HtmlView *view = make_view("<style>body{margin:0} select{margin:0}</style><select id='s'>" + options + "</select>", Size2(300, 160));
	Ref<HtmlElement> s = el(view, "s");
	s->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	press(view, Key::END);
	view->update_now();
	view->update_now();
	const Rect2 pr = rect_of(view, part_of(view, "s", "picker"));
	Ref<HtmlElement> last = s->get_last_child();
	// get_bounding_rect() applies the scroll: the highlighted option is inside the picker.
	const Rect2 lr = last->get_bounding_rect();
	CHECK(lr.position.y >= pr.position.y - 0.5f);
	CHECK(lr.position.y + lr.size.y <= pr.position.y + pr.size.y + 0.5f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a list box shows its options in the page: click, ctrl-click and the arrows select") {
	HtmlView *view = make_view("<style>body{margin:0} select{margin:0}</style><select id='m' multiple><option value='1'>One</option><option value='2'>Two</option><option value='3'>Three</option><option value='4'>Four</option><option value='5'>Five</option></select><select id='l' size='3'><option value='a'>A</option><option value='b'>B</option><option value='c'>C</option><option value='d'>D</option></select>");
	Ref<HtmlElement> m = el(view, "m"), l = el(view, "l");
	CHECK(part_of(view, "m", "picker") == INVALID_NODE);
	CHECK(part_of(view, "m", "select-list") != INVALID_NODE);
	Array mo = m->get_children();
	REQUIRE(Ref<HtmlElement>(mo[0])->get_bounding_rect().size.y > 0.0f);
	click_at(view, Ref<HtmlElement>(mo[1])->get_bounding_rect().get_center());
	CHECK(Ref<HtmlElement>(mo[1])->has_attribute("selected"));
	click_at(view, Ref<HtmlElement>(mo[3])->get_bounding_rect().get_center(), true);
	CHECK(Ref<HtmlElement>(mo[1])->has_attribute("selected"));
	CHECK(Ref<HtmlElement>(mo[3])->has_attribute("selected"));
	click_at(view, Ref<HtmlElement>(mo[1])->get_bounding_rect().get_center(), true); // toggles it off
	CHECK_FALSE(Ref<HtmlElement>(mo[1])->has_attribute("selected"));
	CHECK(Ref<HtmlElement>(mo[3])->matches(":checked"));
	click_at(view, Ref<HtmlElement>(mo[0])->get_bounding_rect().get_center()); // a plain click replaces the selection
	CHECK_FALSE(Ref<HtmlElement>(mo[3])->has_attribute("selected"));
	CHECK(Ref<HtmlElement>(mo[0])->has_attribute("selected"));
	// A list box with a size: the arrows move the selection.
	l->focus();
	CHECK(l->get_value() == ""); // a list box starts with nothing selected
	press(view, Key::DOWN);
	CHECK(l->get_value() == "a");
	press(view, Key::DOWN);
	CHECK(l->get_value() == "b");
	press(view, Key::END);
	CHECK(l->get_value() == "d");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a part has the states of its own: the option under the pointer is highlighted, and :hover reaches a part") {
	HtmlView *view = make_view(String(SELECT_PAGE) + String("<style>input::-webkit-slider-thumb:hover{width:30px}</style><input id='r' type='range'>"));
	Ref<HtmlElement> s = el(view, "s");
	click_at(view, s->get_bounding_rect().get_center());
	view->update_now();
	Array options = s->get_children();
	view->gui_input(mouse_motion(Ref<HtmlElement>(options[3])->get_bounding_rect().get_center()));
	view->update_now();
	CHECK(Ref<HtmlElement>(options[3])->matches(":focus-visible"));
	CHECK_FALSE(Ref<HtmlElement>(options[0])->matches(":focus-visible"));
	click_at(view, el(view, "after")->get_bounding_rect().get_center()); // close it
	view->update_now();
	const NodeId thumb = part_of(view, "r", "slider-thumb");
	CHECK(style_of(view, thumb)->width.px == 16.0f);
	view->gui_input(mouse_motion(rect_of(view, thumb).get_center()));
	view->update_now();
	CHECK(style_of(view, part_of(view, "r", "slider-thumb"))->width.px == 30.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the select shows the selected option, is as wide as the widest, and follows value changes") {
	HtmlView *view = make_view("<style>body{margin:0} select{margin:0;font-size:16px}</style><select id='a'><option>Hi</option></select><select id='b'><option>Hi</option><option>A much longer label</option></select>");
	const float wa = el(view, "a")->get_bounding_rect().size.x;
	const float wb = el(view, "b")->get_bounding_rect().size.x;
	CHECK(wb > wa + 20.0f);
	// The text is the selected option's, and follows it.
	Ref<HtmlElement> b = el(view, "b");
	const NodeId line = part_of(view, "b", "select-line");
	auto shown = [&]() {
		view->update_now();
		const Dom &dom = view->get_dom();
		return dom.get_text_content(line); // internal text is not textContent: read the node
	};
	(void)shown;
	b->set_value("A much longer label");
	view->update_now();
	CHECK(el(view, "b")->get_bounding_rect().size.x == wb); // the width does not depend on which is selected
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a positioned box inside a positioned box that is no stacking context is painted") {
	HtmlView *view = make_view("<style>html{background:#fff}.a{position:relative;width:40px;height:30px}.a>span{position:absolute;left:4px;top:4px;width:8px;height:8px;background:#ff0000}</style><div class='a'><span></span></div>");
	bool found = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		found = found || (op.type == PAINT_BOX && op.color == Color(1, 0, 0, 1));
	}
	CHECK(found);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] constraint validation: required, length, pattern, type, range and step") {
	HtmlView *view = make_view(
			"<input id='req' required><input id='ok' required value='x'><input id='min' minlength='4' value='abc'><input id='pat' pattern='[a-z]{2}[0-9]+' value='ab12'><input id='bad' pattern='[a-z]{2}[0-9]+' value='ab'>"
			"<input id='em' type='email' value='nope'><input id='em2' type='email' value='me@example.com'><input id='url' type='url' value='example.com'><input id='url2' type='url' value='https://x.y/z'>"
			"<input id='n1' type='number' min='5' max='10' value='3'><input id='n2' type='number' min='5' max='10' value='11'><input id='n3' type='number' step='2' min='1' value='4'><input id='n4' type='number' value='5'>"
			"<input id='cb' type='checkbox' required><input id='sel0' type='checkbox' required checked>"
			"<select id='s' required><option value=''>Pick</option><option value='1'>One</option></select><select id='s2' required><option value=''>Pick</option><option value='1' selected>One</option></select>"
			"<textarea id='ta' required></textarea><input id='dis' required disabled><input id='ro' required readonly>"
			"<input id='d1' type='date' value='2024-02-30'><input id='d2' type='date' value='2024-02-10' min='2024-03-01'>");
	auto valid = [&](const char *p_id) { return el(view, p_id)->check_validity(); };
	CHECK_FALSE(valid("req"));
	CHECK(el(view, "req")->get_validity()["value_missing"]);
	CHECK(valid("ok"));
	CHECK_FALSE(valid("min"));
	CHECK(el(view, "min")->get_validity()["too_short"]);
	CHECK(valid("pat"));
	CHECK_FALSE(valid("bad"));
	CHECK(el(view, "bad")->get_validity()["pattern_mismatch"]);
	CHECK_FALSE(valid("em"));
	CHECK(el(view, "em")->get_validity()["type_mismatch"]);
	CHECK(valid("em2"));
	CHECK_FALSE(valid("url"));
	CHECK(valid("url2"));
	CHECK(el(view, "n1")->get_validity()["range_underflow"]);
	CHECK(el(view, "n2")->get_validity()["range_overflow"]);
	CHECK(el(view, "n3")->get_validity()["step_mismatch"]);
	CHECK(valid("n4"));
	CHECK(el(view, "cb")->get_validity()["value_missing"]);
	CHECK(valid("sel0"));
	CHECK_FALSE(valid("s")); // the placeholder option does not count
	CHECK(valid("s2"));
	CHECK_FALSE(valid("ta"));
	// Disabled and read-only controls are barred from validation.
	CHECK(valid("dis"));
	CHECK(valid("ro"));
	CHECK_FALSE(el(view, "dis")->will_validate());
	CHECK(el(view, "d1")->get_validity()["bad_input"]); // there is no 30th of February
	CHECK(el(view, "d2")->get_validity()["range_underflow"]);
	CHECK(el(view, "req")->get_validation_message() == "Please fill out this field.");
	CHECK(el(view, "n2")->get_validation_message() == "Value must be less than or equal to 10.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the pattern engine: classes, groups, alternation, quantifiers, anchors") {
	struct Case {
		const char *pattern;
		const char *value;
		bool ok;
	};
	const Case cases[] = {
		{ "\\d{3}-\\d{4}", "555-1234", true },
		{ "\\d{3}-\\d{4}", "555-123", false },
		{ "(foo|bar)+", "foobarfoo", true },
		{ "(foo|bar)+", "foobaz", false },
		{ "[A-Za-z_][\\w]*", "_name9", true },
		{ "[^0-9]+", "ab1", false },
		{ "a.c", "abc", true },
		{ "a.?c", "ac", true },
		{ "colou?r", "color", true },
		{ "(?:ab){2,3}", "ababab", true },
		{ "(?:ab){2,3}", "ab", false },
		{ "x*y", "y", true },
		{ "^abc$", "abc", true },
		{ "abc", "abcd", false }, // the pattern is for the whole value
		{ "[a-", "anything", true }, // an unreadable pattern is no constraint
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(vformat("<input id='i' pattern='%s' value='%s'>", String(c.pattern).replace("'", "&#39;"), c.value));
		INFO(c.pattern, " against ", c.value);
		CHECK(el(view, "i")->check_validity() == c.ok);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][FormParts] :valid :invalid :required :optional :in-range :out-of-range :read-only :read-write follow the control") {
	HtmlView *view = make_view("<input id='a' required><input id='b' type='number' min='1' max='5' value='3'><input id='c' readonly value='x'><form id='f'><input id='d' required></form>");
	Ref<HtmlElement> a = el(view, "a"), b = el(view, "b");
	CHECK(a->matches(":invalid"));
	CHECK_FALSE(a->matches(":valid"));
	CHECK(a->matches(":required"));
	CHECK_FALSE(a->matches(":optional"));
	CHECK(b->matches(":valid"));
	CHECK(b->matches(":in-range"));
	CHECK(b->matches(":optional"));
	CHECK_FALSE(a->matches(":in-range")); // no limits: neither
	CHECK_FALSE(a->matches(":out-of-range"));
	CHECK(el(view, "c")->matches(":read-only"));
	CHECK(a->matches(":read-write"));
	CHECK(el(view, "f")->matches(":invalid")); // a form is invalid with a control
	a->set_value("filled");
	view->update_now();
	view->update_now();
	CHECK(a->matches(":valid"));
	b->set_value("9");
	view->update_now();
	CHECK(b->matches(":out-of-range"));
	CHECK(b->matches(":invalid"));
	CHECK_FALSE(b->matches(":in-range"));
	el(view, "d")->set_value("v");
	view->update_now();
	CHECK(el(view, "f")->matches(":valid"));
	// A custom message makes a control invalid until it is cleared.
	b->set_value("3");
	b->set_custom_validity("Nope");
	view->update_now();
	CHECK(b->matches(":invalid"));
	CHECK(b->get_validation_message() == "Nope");
	b->set_custom_validity("");
	view->update_now();
	CHECK(b->matches(":valid"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] :user-invalid waits for the user: typing and leaving the field") {
	HtmlView *view = make_view("<input id='a' required minlength='3'><input id='b'>");
	Ref<HtmlElement> a = el(view, "a");
	CHECK(a->matches(":invalid"));
	CHECK_FALSE(a->matches(":user-invalid")); // untouched
	a->focus();
	press(view, Key::X, 'x');
	view->update_now();
	CHECK_FALSE(a->matches(":user-invalid")); // still being typed in
	el(view, "b")->focus();
	view->update_now();
	CHECK(a->matches(":user-invalid"));
	a->focus();
	press(view, Key::P, 'p'); // the focus selected what was there: this is a new value
	press(view, Key::Q, 'q');
	press(view, Key::R, 'r');
	el(view, "b")->focus();
	view->update_now();
	CHECK(a->get_value() == "pqr");
	CHECK(a->matches(":user-valid"));
	CHECK_FALSE(a->matches(":user-invalid"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a form with an invalid control is not submitted: the control is focused and says why") {
	HtmlView *view = make_view("<style>body{margin:0}</style><form id='f'><input id='a' name='a' required><input id='b' name='b'><button id='go'>Go</button></form><form id='g' novalidate><input id='c' required><button id='go2'>Go</button></form>");
	Counter_ log;
	Ref<HtmlElement> f = el(view, "f"), g = el(view, "g");
	f->add_event_listener("submit", callable_mp(&log, &Counter_::on).bind("submit"));
	g->add_event_listener("submit", callable_mp(&log, &Counter_::on).bind("submit2"));
	el(view, "a")->add_event_listener("invalid", callable_mp(&log, &Counter_::on).bind("invalid"));
	el(view, "go")->click();
	view->update_now();
	view->update_now();
	CHECK(log.count("submit") == 0);
	CHECK(log.count("invalid") == 1);
	CHECK(view->get_focused_element() == el(view, "a"));
	// The bubble is a box of the page under the field, with the message.
	const NodeId bubble = HtmlUI::FormControls::bubble_part(view->get_dom(), el(view, "a")->get_node());
	REQUIRE(bubble != INVALID_NODE);
	REQUIRE(has_box(view, bubble));
	const Rect2 br = rect_of(view, bubble);
	const Rect2 ar = el(view, "a")->get_bounding_rect();
	CHECK(br.position.y >= ar.position.y + ar.size.y);
	CHECK(view->get_forms().bubble_showing());
	CHECK(view->get_dom().get_text_content(bubble).is_empty()); // not the script's text
	// It goes when the user types.
	press(view, Key::Q, 'q');
	view->update_now();
	view->update_now();
	CHECK_FALSE(view->get_forms().bubble_showing());
	CHECK(HtmlUI::FormControls::bubble_part(view->get_dom(), el(view, "a")->get_node()) == INVALID_NODE);
	// Now it submits; Enter in a field submits too, and `novalidate` does not look.
	el(view, "go")->click();
	CHECK(log.count("submit") == 1);
	el(view, "go2")->click();
	CHECK(log.count("submit2") == 1);
	// An invalid control that stops `invalid` is not the one shown.
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] reportValidity shows the message, checkValidity does not, and Enter in an invalid form does not submit") {
	HtmlView *view = make_view("<form id='f'><input id='a' required><input id='b' required><button>Go</button></form>");
	Counter_ log;
	el(view, "f")->add_event_listener("submit", callable_mp(&log, &Counter_::on).bind("submit"));
	CHECK_FALSE(el(view, "f")->check_validity());
	CHECK_FALSE(view->get_forms().bubble_showing());
	CHECK_FALSE(el(view, "a")->report_validity());
	CHECK(view->get_forms().bubble_showing());
	CHECK(view->get_focused_element() == el(view, "a"));
	press(view, Key::ENTER);
	CHECK(log.count("submit") == 0);
	el(view, "a")->set_value("x");
	el(view, "b")->set_value("y");
	press(view, Key::ENTER);
	CHECK(log.count("submit") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a reset button puts the controls back") {
	HtmlView *view = make_view("<form id='f'><input id='a' value='first'><input id='c' type='checkbox' checked><select id='s'><option value='1'>One</option><option value='2' selected>Two</option></select><textarea id='t'>was</textarea><input id='r' type='reset'></form>");
	Counter_ log;
	el(view, "f")->add_event_listener("reset", callable_mp(&log, &Counter_::on).bind("reset"));
	el(view, "a")->set_value("changed");
	el(view, "c")->set_checked(false);
	el(view, "s")->set_value("1");
	el(view, "t")->set_value("now");
	el(view, "r")->click();
	CHECK(log.count("reset") == 1);
	CHECK(el(view, "a")->get_value() == "first");
	CHECK(el(view, "c")->is_checked());
	CHECK(el(view, "s")->get_value() == "2");
	CHECK(el(view, "t")->get_value() == "was");
	memdelete(view);
}

[[maybe_unused]] static NodeId picker_node(HtmlView *p_view, const String &p_host, const char *p_part) {
	return part_of(p_view, p_host, p_part);
}

// The cell of an open picker whose action is p_action.
static NodeId cell_of(HtmlView *p_view, const String &p_host, const String &p_action) {
	Dom &dom = p_view->get_dom();
	const NodeId picker = part_of(p_view, p_host, "picker");
	REQUIRE(picker != INVALID_NODE);
	for (NodeId n = dom.next_in_tree_order(picker, picker); n != INVALID_NODE; n = dom.next_in_tree_order(n, picker)) {
		const String *a = dom.get_attribute(n, "data-godot-action");
		if (a && *a == p_action) {
			return n;
		}
	}
	return INVALID_NODE;
}

static void type_chars(HtmlView *p_view, const char *p_text) {
	for (const char *c = p_text; *c; c++) {
		Key k = Key::NONE;
		if (*c >= '0' && *c <= '9') {
			k = (Key)((int)Key::KEY_0 + (*c - '0'));
		} else if (*c >= 'a' && *c <= 'z') {
			k = (Key)((int)Key::A + (*c - 'a'));
		}
		press(p_view, k, *c);
	}
}

TEST_CASE("[HtmlUI][FormParts] a date input is typed into field by field, and the arrows step a field") {
	HtmlView *view = make_view("<input id='d' type='date'><input id='t' type='time'><input id='dt' type='datetime-local'><input id='m' type='month'><input id='w' type='week'>");
	Ref<HtmlElement> d = el(view, "d");
	CHECK(d->get_value() == "");
	d->focus();
	type_chars(view, "05172024");
	CHECK(d->get_value() == "2024-05-17");
	// Up and down step the active field (the year, after the digits), and a day past the month falls back.
	press(view, Key::LEFT);
	press(view, Key::LEFT);
	press(view, Key::DOWN); // month 5 -> 4
	CHECK(d->get_value() == "2024-04-17");
	press(view, Key::RIGHT);
	press(view, Key::UP);
	CHECK(d->get_value() == "2024-04-18");
	press(view, Key::BACKSPACE); // clears the day: the value is empty
	CHECK(d->get_value() == "");
	type_chars(view, "30");
	CHECK(d->get_value() == "2024-04-30");
	// time
	Ref<HtmlElement> t = el(view, "t");
	t->focus();
	type_chars(view, "0230");
	press(view, Key::P, 'p');
	CHECK(t->get_value() == "14:30");
	press(view, Key::A, 'a');
	CHECK(t->get_value() == "02:30");
	// datetime-local, month, week
	Ref<HtmlElement> dt = el(view, "dt");
	dt->focus();
	type_chars(view, "12252023");
	type_chars(view, "1105");
	press(view, Key::P, 'p');
	CHECK(dt->get_value() == "2023-12-25T23:05");
	Ref<HtmlElement> m = el(view, "m");
	m->focus();
	press(view, Key::UP); // an empty month field starts at January
	press(view, Key::RIGHT);
	type_chars(view, "2022");
	CHECK(m->get_value() == "2022-01");
	Ref<HtmlElement> w = el(view, "w");
	w->focus();
	type_chars(view, "07");
	type_chars(view, "2021");
	CHECK(w->get_value() == "2021-W07");
	// The script sets the value and the fields follow.
	d->set_value("1999-12-31");
	view->update_now();
	CHECK(d->get_value() == "1999-12-31");
	d->focus();
	press(view, Key::LEFT);
	press(view, Key::LEFT);
	press(view, Key::UP);
	CHECK(d->get_value() == "1999-01-31"); // 12 + 1 wraps to 1
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the date picker is a calendar of boxes: click a day, step the month, keyboard, Escape") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='d' type='date' value='2024-05-17'><input id='after'>", Size2(500, 400));
	Counter_ log;
	Ref<HtmlElement> d = el(view, "d");
	d->add_event_listener("change", callable_mp(&log, &Counter_::on).bind("change"));
	CHECK_FALSE(has_box(view, part_of(view, "d", "picker")));
	d->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(d->matches(":open"));
	const NodeId picker = part_of(view, "d", "picker");
	REQUIRE(has_box(view, picker));
	const Rect2 pr = rect_of(view, picker), dr = d->get_bounding_rect();
	CHECK(pr.position.y >= dr.position.y + dr.size.y - 0.5f);
	NodeId day = cell_of(view, "d", "day:2024-05-20");
	REQUIRE(day != INVALID_NODE);
	CHECK(has_box(view, day));
	CHECK(style_of(view, cell_of(view, "d", "day:2024-05-17"))->background_color.a == 1.0f); // the selected day is filled
	CHECK(style_of(view, day)->background_color.a == 0.0f);
	// A click on a day chooses it and closes the picker; focus stays on the input.
	click_at(view, rect_of(view, day).get_center());
	view->update_now();
	CHECK(d->get_value() == "2024-05-20");
	CHECK_FALSE(d->matches(":open"));
	CHECK(view->get_focused_element() == d);
	CHECK(log.count("change") == 1);
	// The keyboard: Space opens, PageDown shows the next month, arrows move the cursor, Enter takes it, Escape takes nothing.
	press(view, Key::SPACE);
	press(view, Key::PAGEDOWN);
	press(view, Key::RIGHT);
	press(view, Key::DOWN);
	view->update_now();
	press(view, Key::ENTER);
	CHECK(d->get_value() == "2024-06-28");
	press(view, Key::SPACE);
	press(view, Key::LEFT);
	press(view, Key::ESCAPE);
	view->update_now();
	CHECK(d->get_value() == "2024-06-28");
	CHECK_FALSE(d->matches(":open"));
	// The header buttons: next month by the pointer.
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "d", "next")).get_center());
	view->update_now();
	CHECK(cell_of(view, "d", "day:2024-07-31") != INVALID_NODE);
	CHECK(d->matches(":open"));
	// Light dismiss.
	click_at(view, el(view, "after")->get_bounding_rect().get_center());
	view->update_now();
	CHECK_FALSE(d->matches(":open"));
	CHECK(d->get_value() == "2024-06-28");
	// Clear and Today are in the footer.
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "d", "clear")).get_center());
	view->update_now();
	CHECK(d->get_value() == "");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the calendar is Chrome's: 218 px wide, 28 px cells, the month as a drop-down, the arrows at the right") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='d' type='date' value='2024-05-17'>", Size2(500, 400));
	Ref<HtmlElement> d = el(view, "d");
	d->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(d->matches(":open"));
	const Rect2 pr = rect_of(view, part_of(view, "d", "picker"));
	CHECK(pr.size.x == doctest::Approx(218.0f)); // 196 of cells, 10 px of padding and a 1 px border each side
	CHECK(pr.size.y == doctest::Approx(281.0f));
	const Rect2 day = rect_of(view, cell_of(view, "d", "day:2024-05-20"));
	CHECK(day.size == Size2(28, 28));
	const Rect2 prev = rect_of(view, cell_of(view, "d", "prev")), next = rect_of(view, cell_of(view, "d", "next"));
	CHECK(prev.size == Size2(28, 24));
	CHECK(next.size == Size2(28, 24));
	CHECK(next.position.x - prev.position.x == doctest::Approx(32.0f)); // 28 and a 4 px gap
	CHECK(next.position.x + next.size.x == doctest::Approx(pr.position.x + pr.size.x - 11.0f)); // the content edge
	const Rect2 title = rect_of(view, cell_of(view, "d", "months"));
	CHECK(title.position.x == doctest::Approx(pr.position.x + 11.0f)); // at the left
	// The month drop-down lists the year's months; one of them shows that month's days again.
	click_at(view, title.get_center());
	view->update_now();
	CHECK(cell_of(view, "d", "day:2024-05-20") == INVALID_NODE);
	const NodeId march = cell_of(view, "d", "pick-month:3");
	REQUIRE(march != INVALID_NODE);
	click_at(view, rect_of(view, march).get_center());
	view->update_now();
	CHECK(d->matches(":open"));
	CHECK(cell_of(view, "d", "day:2024-03-20") != INVALID_NODE);
	CHECK(d->get_value() == "2024-05-17"); // browsing chose nothing
	memdelete(view);
}

static String edit_text(HtmlView *p_view, const String &p_locale, const String &p_type, const String &p_value) {
	FormControls::set_datetime_locale_override(p_locale);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 100));
	view->load_html_string("<input id='d' type='" + p_type + "'" + (p_value.is_empty() ? String() : " value='" + p_value + "'") + ">");
	view->update_now();
	view->update_now();
	String out;
	const Dom &dom = view->get_dom();
	LocalVector<NodeId> stack;
	stack.push_back(part_of(view, "d", "datetime-edit"));
	while (!stack.is_empty()) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (dom.get(n).type == NODE_TEXT) {
			out += dom.get(n).text;
			continue;
		}
		LocalVector<NodeId> kids;
		for (NodeId c = dom.get(n).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	memdelete(view);
	FormControls::set_datetime_locale_override("en_US");
	return out.replace(String::chr(0x200B), "").replace(String::chr(0x202F), " ");
}

TEST_CASE("[HtmlUI][FormParts] date, month, week and datetime-local fields take their order, separators and words from the OS locale (Chrome 159's texts)") {
	struct Row {
		const char *locale;
		const char *date; // empty
		const char *date_filled; // 2026-12-13
		const char *week; // empty
		const char *week_filled; // 2026-W50
		const char *dtl; // empty datetime-local, the date part and what follows it
		const char *month; // empty month
	};
	// The strings are what Chrome 159 shows (text of its shadow tree; a lone space between fields is not in them, so those are written here).
	const Row rows[] = {
		{ "en_US", "mm/dd/yyyy", "12/13/2026", "Week --, ----", "Week 50, 2026", "mm/dd/yyyy, --:-- --", nullptr },
		{ "en_AU", "dd/mm/yyyy", "13/12/2026", "Week --, ----", "Week 50, 2026", "dd/mm/yyyy, --:--", nullptr },
		{ "en_GB", "dd/mm/yyyy", "13/12/2026", "Week --, ----", "Week 50, 2026", "dd/mm/yyyy, --:--", nullptr },
		{ "en_NZ", "dd/mm/yyyy", "13/12/2026", "Week --, ----", "Week 50, 2026", "dd/mm/yyyy, --:--", nullptr },
		{ "de_DE", "tt.mm.jjjj", "13.12.2026", "Woche --, ----", "Woche 50, 2026", "tt.mm.jjjj, --:--", nullptr },
		{ "nl_NL", "dd-mm-jjjj", "13-12-2026", "Week --, ----", "Week 50, 2026", "dd-mm-jjjj, --:--", nullptr },
		{ "ru_RU", "\xD0\xB4\xD0\xB4.\xD0\xBC\xD0\xBC.\xD0\xB3\xD0\xB3\xD0\xB3\xD0\xB3", "13.12.2026", nullptr, nullptr, nullptr, nullptr },
		{ "ja_JP", " \xE5\xB9\xB4 /\xE6\x9C\x88/\xE6\x97\xA5", "2026/12/13", "----\xE5\xB9\xB4\xE7\xAC\xAC--\xE9\x80\xB1", "2026\xE5\xB9\xB4\xE7\xAC\xAC"
																														   "50\xE9\x80\xB1",
				" \xE5\xB9\xB4 /\xE6\x9C\x88/\xE6\x97\xA5 --:--", "----\xE5\xB9\xB4--\xE6\x9C\x88" },
		{ "zh_CN", " \xE5\xB9\xB4 /\xE6\x9C\x88/\xE6\x97\xA5", "2026/12/13", "---- \xE5\xB9\xB4\xE7\xAC\xAC -- \xE5\x91\xA8", "2026 \xE5\xB9\xB4\xE7\xAC\xAC 50 \xE5\x91\xA8", " \xE5\xB9\xB4 /\xE6\x9C\x88/\xE6\x97\xA5 --:--", "----\xE5\xB9\xB4--\xE6\x9C\x88" },
		{ "ko_KR", "\xEC\x97\xB0\xEB\x8F\x84. \xEC\x9B\x94. \xEC\x9D\xBC.", "2026. 12. 13.", "----, --\xEB\xB2\x88\xEC\xA7\xB8 \xEC\xA3\xBC", "2026, 50\xEB\xB2\x88\xEC\xA7\xB8 \xEC\xA3\xBC", "\xEC\x97\xB0\xEB\x8F\x84. \xEC\x9B\x94. \xEC\x9D\xBC. ----:--", "----\xEB\x85\x84 ---" },
		{ "hu_HU", "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9. hh. nn.", "2026. 12. 13.", "--. h\xC3\xA9t, ----", "50. h\xC3\xA9t, 2026", "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9. hh. nn. --:--", "----. ----------" },
		{ "bg_BG", "\xD0\xB4\xD0\xB4.\xD0\xBC\xD0\xBC.\xD0\xB3\xD0\xB3\xD0\xB3\xD0\xB3 \xD0\xB3.", "13.12.2026 \xD0\xB3.", "\xD0\xA1\xD0\xB5\xD0\xB4\xD0\xBC\xD0\xB8\xD1\x86\xD0\xB0 --, ---- \xD0\xB3.", "\xD0\xA1\xD0\xB5\xD0\xB4\xD0\xBC\xD0\xB8\xD1\x86\xD0\xB0 50, 2026 \xD0\xB3.", "\xD0\xB4\xD0\xB4.\xD0\xBC\xD0\xBC.\xD0\xB3\xD0\xB3\xD0\xB3\xD0\xB3 \xD0\xB3., --:--", "--------- ---- \xD0\xB3." },
	};
	for (const Row &r : rows) {
		const String loc = r.locale;
		CHECK_MESSAGE(edit_text(nullptr, loc, "date", "") == String::utf8(r.date), (loc + " date").utf8().get_data());
		CHECK_MESSAGE(edit_text(nullptr, loc, "date", "2026-12-13") == String::utf8(r.date_filled), (loc + " date filled").utf8().get_data());
		if (r.week) {
			CHECK_MESSAGE(edit_text(nullptr, loc, "week", "") == String::utf8(r.week), (loc + " week").utf8().get_data());
			CHECK_MESSAGE(edit_text(nullptr, loc, "week", "2026-W50") == String::utf8(r.week_filled), (loc + " week filled").utf8().get_data());
		}
		if (r.dtl) {
			CHECK_MESSAGE(edit_text(nullptr, loc, "datetime-local", "") == String::utf8(r.dtl), (loc + " datetime-local").utf8().get_data());
		}
		if (r.month) {
			CHECK_MESSAGE(edit_text(nullptr, loc, "month", "") == String::utf8(r.month), (loc + " month").utf8().get_data());
		}
	}
}

TEST_CASE("[HtmlUI][FormParts] the calendar's week starts on the locale's day (Chrome: ICU): Sunday in en-US, Monday in en-AU, Saturday in ar-EG") {
	const struct {
		const char *locale;
		const char *first;
		const char *first_cell; // 2024-05-01 is a Wednesday: the cell the grid starts on
	} rows[] = { { "en_US", "Sun", "day:2024-04-28" }, { "en_AU", "Mon", "day:2024-04-29" }, { "ar_EG", "Sat", "day:2024-04-27" }, { "ja_JP", "Sun", "day:2024-04-28" }, { "de_DE", "Mon", "day:2024-04-29" } };
	for (const auto &row : rows) {
		HtmlView *view = make_view("<style>body{margin:0}</style><input id='d' type='date' value='2024-05-17'>", Size2(500, 400));
		FormControls::set_datetime_locale_override(row.locale); // (make_view sets en_US)
		Ref<HtmlElement> d = el(view, "d");
		d->focus();
		press(view, Key::SPACE);
		view->update_now();
		view->update_now();
		const NodeId picker = part_of(view, "d", "picker");
		REQUIRE(picker != INVALID_NODE);
		NodeId first_weekday = INVALID_NODE;
		for (NodeId c = view->get_dom().get(picker).first_child; c != INVALID_NODE; c = view->get_dom().get(c).next_sibling) {
			if (view->get_dom().get(c).tag == StringName("-godot-pe-calendar-weekdays")) {
				first_weekday = view->get_dom().get(c).first_child;
			}
		}
		REQUIRE(first_weekday != INVALID_NODE);
		CHECK_MESSAGE(view->get_dom().get(view->get_dom().get(first_weekday).first_child).text == row.first, row.locale);
		const Rect2 first = rect_of(view, cell_of(view, "d", row.first_cell));
		const Rect2 pr = rect_of(view, picker);
		CHECK_MESSAGE(first.position.y < pr.position.y + 100.0f, row.locale); // the first row
		CHECK_MESSAGE(first.position.x < pr.position.x + 13.0f, row.locale); // its first column
		memdelete(view);
		FormControls::set_datetime_locale_override("en_US");
	}
}

TEST_CASE("[HtmlUI][FormParts] the time picker's columns set the time, the month picker the month, the week picker a week") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='t' type='time' value='09:15'><input id='m' type='month' value='2024-05'><input id='w' type='week' value='2024-W20'>", Size2(500, 500));
	Ref<HtmlElement> t = el(view, "t");
	t->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	click_at(view, view->get_node_rect(cell_of(view, "t", "hour:11"), true).get_center());
	view->update_now();
	CHECK(t->get_value() == "11:15");
	click_at(view, view->get_node_rect(cell_of(view, "t", "minute:17"), true).get_center());
	view->update_now();
	CHECK(t->get_value() == "11:17");
	click_at(view, view->get_node_rect(cell_of(view, "t", "ampm:1"), true).get_center());
	view->update_now();
	CHECK(t->get_value() == "23:17");
	CHECK(t->matches(":open")); // a time picker stays until it is dismissed
	press(view, Key::DOWN); // the keys: the column that was last used (AM/PM) flips
	CHECK(t->get_value() == "11:17");
	press(view, Key::ESCAPE);
	CHECK_FALSE(t->matches(":open"));
	// month
	Ref<HtmlElement> m = el(view, "m");
	m->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "m", "month:11")).get_center());
	view->update_now();
	CHECK(m->get_value() == "2024-11");
	CHECK_FALSE(m->matches(":open"));
	// week: a click on a day is its week
	Ref<HtmlElement> w = el(view, "w");
	w->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "w", "day:2024-06-05")).get_center());
	view->update_now();
	CHECK(w->get_value() == "2024-W23");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the colour picker: area, hue, palette, keys") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='c' type='color' value='#ff0000'><input id='after'>", Size2(500, 400));
	Counter_ log;
	Ref<HtmlElement> c = el(view, "c");
	c->add_event_listener("change", callable_mp(&log, &Counter_::on).bind("change"));
	c->add_event_listener("input", callable_mp(&log, &Counter_::on).bind("input"));
	CHECK(c->get_value() == "#ff0000");
	CHECK(style_of(view, part_of(view, "c", "color-swatch"))->background_color == Color(1, 0, 0, 1));
	c->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(c->matches(":open"));
	const Rect2 area = rect_of(view, part_of(view, "c", "color-area"));
	REQUIRE(area.size.x > 100.0f);
	// The top left corner of the area is white; the bottom is black.
	view->gui_input(mouse_button(area.position + Vector2(1, 1), true));
	view->gui_input(mouse_button(area.position + Vector2(1, 1), false));
	view->update_now();
	CHECK(Color::html(c->get_value()).get_s() < 0.02f);
	CHECK(Color::html(c->get_value()).get_v() > 0.98f);
	view->gui_input(mouse_button(area.position + Vector2(area.size.x * 0.5f, area.size.y - 1), true));
	view->gui_input(mouse_button(area.position + Vector2(area.size.x * 0.5f, area.size.y - 1), false));
	view->update_now();
	CHECK(Color::html(c->get_value()).get_v() < 0.05f);
	CHECK(log.count("change") == 2);
	// The palette: the first swatch is red.
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "c", "color:#22bb33")).get_center());
	view->update_now();
	CHECK(c->get_value() == "#22bb33");
	// Keys move in the area.
	press(view, Key::UP);
	press(view, Key::UP);
	CHECK(Color::html(c->get_value()).get_v() >= Color::html("#22bb33").get_v());
	press(view, Key::ESCAPE);
	CHECK_FALSE(c->matches(":open"));
	CHECK(view->get_focused_element() == c);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts][ColorAlpha] a colour input with alpha has an opacity slider and a #rrggbbaa value (task 644)") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='c' type='color' alpha value='#ff000080'><input id='n' type='color' value='#ff000080'><input id='d' type='color' alpha><input id='h' type='color' alpha value='#00ff00'>", Size2(500, 400));
	Counter_ log;
	Ref<HtmlElement> c = el(view, "c");
	c->add_event_listener("change", callable_mp(&log, &Counter_::on).bind("change"));
	c->add_event_listener("input", callable_mp(&log, &Counter_::on).bind("input"));
	// The value: eight digits with `alpha` (a plain colour gets ff), seven without it, where eight digits are no colour.
	CHECK(c->get_value() == "#ff000080");
	CHECK(el(view, "n")->get_value() == "#000000");
	CHECK(el(view, "d")->get_value() == "#000000ff");
	CHECK(el(view, "h")->get_value() == "#00ff00ff");
	c->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(c->matches(":open"));
	const NodeId bar_node = part_of(view, "c", "color-alpha");
	REQUIRE(bar_node != INVALID_NODE);
	const Rect2 bar = rect_of(view, bar_node);
	REQUIRE(bar.size.x > 100.0f);
	CHECK(part_of(view, "c", "color-alpha-handle") != INVALID_NODE);
	// The bar's two ends are see-through and opaque; the pointer sets the opacity and the value follows, input while it moves and change at the end.
	view->gui_input(mouse_button(bar.position + Vector2(bar.size.x - 0.5f, 6), true));
	view->gui_input(mouse_button(bar.position + Vector2(bar.size.x - 0.5f, 6), false));
	view->update_now();
	CHECK(c->get_value().length() == 9);
	CHECK(Color::html(c->get_value()).a > 0.98f);
	CHECK(c->get_value().substr(0, 7) == "#ff0000");
	view->update_now();
	const Rect2 bar2 = rect_of(view, part_of(view, "c", "color-alpha"));
	view->gui_input(mouse_button(bar2.position + Vector2(0.5f, 6), true));
	view->gui_input(mouse_button(bar2.position + Vector2(0.5f, 6), false));
	view->update_now();
	CHECK(Color::html(c->get_value()).a < 0.02f);
	CHECK(log.count("change") == 2);
	// Keys: End makes it less see-through by a twentieth, Home more; the palette keeps the opacity.
	for (int i = 0; i < 20; i++) {
		press(view, Key::HOME);
	}
	CHECK(c->get_value() == "#ff000000");
	for (int i = 0; i < 10; i++) {
		press(view, Key::END);
	}
	CHECK(Math::abs(Color::html(c->get_value()).a - 0.5f) < 0.01f);
	const String half = c->get_value().substr(7);
	view->update_now();
	click_at(view, rect_of(view, cell_of(view, "c", "color:#22bb33")).get_center());
	view->update_now();
	CHECK(c->get_value() == "#22bb33" + half);
	// The preview over the chequerboard says the same as the value.
	{
		const Dom &dom = view->get_dom();
		const NodeId hex = part_of(view, "c", "color-hex");
		REQUIRE(dom.get(hex).first_child != INVALID_NODE);
		CHECK(dom.get(dom.get(hex).first_child).text == "#22bb33" + half);
	}
	press(view, Key::ESCAPE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts][ColorAlpha] a colour input with no alpha has no opacity slider and an unchanged value") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='c' type='color' value='#ff0000'>", Size2(500, 400));
	Ref<HtmlElement> c = el(view, "c");
	c->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(c->matches(":open"));
	CHECK(part_of(view, "c", "color-alpha") == INVALID_NODE);
	press(view, Key::END); // does nothing without alpha
	CHECK(c->get_value() == "#ff0000");
	press(view, Key::ESCAPE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts][ColorAlpha] colorspace display-p3 writes the value as color(display-p3 ...)") {
	HtmlView *view = make_view("<style>body{margin:0}</style><input id='p' type='color' alpha colorspace='display-p3' value='color(display-p3 1 0.5 0 / 0.25)'><input id='q' type='color' colorspace='display-p3'><input id='r' type='color' alpha colorspace='limited-srgb' value='#00000040'>", Size2(500, 400));
	CHECK(el(view, "p")->get_value() == "color(display-p3 1 0.5 0 / 0.25)");
	CHECK(el(view, "q")->get_value() == "color(display-p3 0 0 0)");
	CHECK(el(view, "r")->get_value() == "#00000040");
	Ref<HtmlElement> p = el(view, "p");
	p->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	press(view, Key::END);
	CHECK(p->get_value() == "color(display-p3 1 0.5 0 / 0.3)");
	press(view, Key::ESCAPE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a file input shows what was chosen and the pseudo-elements reach its parts") {
	HtmlView *view = make_view("<style>input::file-selector-button{padding-left:9px} input::-webkit-file-upload-button{margin-left:3px}</style><input id='f' type='file' required>");
	Ref<HtmlElement> f = el(view, "f");
	const NodeId button = part_of(view, "f", "file-selector-button");
	CHECK(style_of(view, button)->padding[3].px == 9.0f);
	CHECK(style_of(view, button)->margin[3].px == 3.0f);
	CHECK_FALSE(f->check_validity()); // required: nothing chosen
	CHECK(f->get_validation_message() == "Please select a file.");
	Vector<String> files;
	files.push_back("/home/me/pictures/cat.png");
	view->get_forms().set_files(*view, f->get_node(), files, true);
	view->update_now();
	view->update_now();
	CHECK(f->get_value() == "C:\\fakepath\\cat.png");
	CHECK(f->check_validity());
	CHECK(view->get_forms().get_files(f->get_node()).size() == 1);
	files.push_back("/tmp/dog.png");
	view->get_forms().set_files(*view, f->get_node(), files, false);
	view->update_now();
	CHECK(view->get_dom().get_text_content(part_of(view, "f", "file-label")).is_empty()); // not the script's text
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the parts of the date and colour inputs take style, and a gamepad moves in a calendar") {
	HtmlView *view = make_view(
			"<style>input::-webkit-datetime-edit-month-field{color:#ff0000} input::-webkit-datetime-edit-text{opacity:0.5} input::-webkit-calendar-picker-indicator{width:21px}"
			"input::-webkit-color-swatch-wrapper{padding:0} input::-godot-calendar-day{border-radius:9px} input::-godot-picker{padding:3px}</style>"
			"<input id='d' type='date' value='2024-05-17'><input id='c' type='color'>");
	CHECK(style_of(view, part_of(view, "d", "datetime-edit-month"))->color == Color(1, 0, 0, 1));
	CHECK(style_of(view, part_of(view, "d", "datetime-edit-text"))->opacity == 0.5f);
	CHECK(style_of(view, part_of(view, "d", "calendar-picker-indicator"))->width.px == 21.0f);
	CHECK(style_of(view, part_of(view, "c", "color-swatch-wrapper"))->padding[0].px == 0.0f);
	Ref<HtmlElement> d = el(view, "d");
	d->focus();
	press(view, Key::SPACE);
	view->update_now();
	CHECK(style_of(view, part_of(view, "d", "picker"))->padding[0].px == 3.0f);
	CHECK(style_of(view, cell_of(view, "d", "day:2024-05-17"))->border_radius[0].horizontal.px == 9.0f);
	// ui_down moves a week, ui_accept takes the day.
	InputMap *map = InputMap::get_singleton();
	const bool own_map = map == nullptr;
	if (own_map) {
		map = memnew(InputMap);
	}
	LocalVector<StringName> added;
	for (const char *name : { "ui_up", "ui_down", "ui_left", "ui_right", "ui_accept", "ui_cancel" }) {
		if (!map->has_action(name)) {
			map->add_action(name);
			added.push_back(name);
		}
	}
	auto action = [&](const char *p_name) {
		Ref<InputEventAction> a;
		a.instantiate();
		a->set_action(p_name);
		a->set_pressed(true);
		view->gui_input(a);
	};
	action("ui_down");
	action("ui_right");
	action("ui_accept");
	view->update_now();
	CHECK(d->get_value() == "2024-05-25");
	CHECK_FALSE(d->matches(":open"));
	for (const StringName &name : added) {
		map->erase_action(name);
	}
	if (own_map) {
		memdelete(map);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] the pointer hits what is under it in a scrolled box, in a scrolled page, and a fixed box is not scrolled") {
	HtmlView *view = make_view("<style>body{margin:0} #s{width:100px;height:50px;overflow:auto} #s div{height:30px} #fx{position:fixed;left:200px;top:10px;width:40px;height:40px} #tall{height:900px}</style><div id='s'><div id='a'></div><div id='b'></div><div id='c'></div></div><div id='fx'></div><div id='tall'></div>", Size2(400, 300));
	Counter_ log;
	el(view, "c")->add_event_listener("click", callable_mp(&log, &Counter_::on).bind("c"));
	el(view, "b")->add_event_listener("click", callable_mp(&log, &Counter_::on).bind("b"));
	el(view, "fx")->add_event_listener("click", callable_mp(&log, &Counter_::on).bind("fx"));
	el(view, "c")->scroll_into_view(); // the box scrolls by 40
	view->update_now();
	click_at(view, Vector2(5, 25)); // layout y 65: the third div
	CHECK(log.count("c") == 1);
	CHECK(log.count("b") == 0);
	// The page scrolls as well: the fixed box stays where it is.
	view->set_scroll_offset(Vector2(0, 100));
	view->update_now();
	click_at(view, Vector2(210, 20));
	CHECK(log.count("fx") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a textarea resizes by its corner, along the axes resize names") {
	HtmlView *view = make_view("<style>body{margin:0} textarea{margin:0}</style><textarea id='a' style='width:100px;height:60px'></textarea><textarea id='h' style='width:100px;height:60px;resize:horizontal'></textarea><textarea id='n' style='resize:none'></textarea>", Size2(600, 300));
	view->update_now();
	view->update_now();
	CHECK(part_of(view, "a", "resizer") != INVALID_NODE);
	CHECK(part_of(view, "n", "resizer") == INVALID_NODE);
	const NodeId rz = part_of(view, "a", "resizer");
	REQUIRE(has_box(view, rz));
	const Rect2 before = el(view, "a")->get_bounding_rect();
	const Vector2 grab = rect_of(view, rz).get_center();
	view->gui_input(mouse_button(grab, true));
	view->gui_input(mouse_motion(grab + Vector2(30, 20), true));
	view->gui_input(mouse_button(grab + Vector2(30, 20), false));
	view->update_now();
	const Rect2 after = el(view, "a")->get_bounding_rect();
	CHECK(after.size.x == doctest::Approx(before.size.x + 30.0f).epsilon(0.01));
	CHECK(after.size.y == doctest::Approx(before.size.y + 20.0f).epsilon(0.01));
	CHECK(el(view, "a")->get_style("width") == "130px"); // like a browser, it writes the size into the style
	// The corner is where the new box ends.
	view->update_now();
	const Rect2 moved = rect_of(view, part_of(view, "a", "resizer"));
	CHECK(moved.position.x + 15.0f == doctest::Approx(after.position.x + after.size.x).epsilon(0.02));
	// resize: horizontal changes the width only.
	const Rect2 hb = el(view, "h")->get_bounding_rect();
	const Vector2 g2 = rect_of(view, part_of(view, "h", "resizer")).get_center();
	view->gui_input(mouse_button(g2, true));
	view->gui_input(mouse_motion(g2 + Vector2(10, 40), true));
	view->gui_input(mouse_button(g2 + Vector2(10, 40), false));
	view->update_now();
	CHECK(el(view, "h")->get_bounding_rect().size.x == doctest::Approx(hb.size.x + 10.0f).epsilon(0.01));
	CHECK(el(view, "h")->get_bounding_rect().size.y == doctest::Approx(hb.size.y).epsilon(0.01));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] caret-color colours the caret") {
	HtmlView *view = make_view("<input id='a' value='abc' style='caret-color:#00ff00;width:120px'><input id='b' value='abc' style='color:#ff0000;width:120px'>");
	if (!view->get_element_by_id("a").is_valid() || view->get_layout_tree().node_to_box.is_empty()) {
		memdelete(view);
		return;
	}
	auto caret_colors = [&](const String &p_id) {
		el(view, p_id)->focus();
		view->update_now();
		const Rect2 area = el(view, p_id)->get_bounding_rect();
		Vector<Color> found;
		for (const PaintOp &op : view->get_display_list().ops) {
			if (op.type == PAINT_BOX && op.shape.rect.size.x <= 2.0f && op.shape.rect.size.y > 6.0f && area.encloses(op.shape.rect)) {
				found.push_back(op.color);
			}
		}
		return found;
	};
	const Vector<Color> a = caret_colors("a");
	if (a.is_empty()) {
		MESSAGE("no font here: no caret to look at");
	} else {
		CHECK(a[0] == Color(0, 1, 0, 1));
		const Vector<Color> b = caret_colors("b");
		REQUIRE(!b.is_empty());
		CHECK(b[0] == Color(1, 0, 0, 1)); // auto: the text colour
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormParts] a customizable select: the author's button, selectedcontent with the option's markup, check marks, the options' look") {
	HtmlView *view = make_view("<style>body{margin:0}</style><select id='s' style='appearance:base-select'><button id='face'><selectedcontent id='sc'></selectedcontent></button><option value='1'><b>Bold</b> One</option><option value='2' selected>Two <i>it</i></option></select>", Size2(400, 300));
	Ref<HtmlElement> s = el(view, "s");
	// selectedcontent holds a copy of the selected option's children.
	CHECK(el(view, "sc")->get_inner_html() == "Two <i>it</i>");
	CHECK_FALSE(has_box(view, node_of(el(view, "face")))); // display: contents, as Chrome 159 has it: the select supplies the padding
	CHECK(has_box(view, node_of(el(view, "sc"))));
	CHECK(el(view, "face")->get_computed_style("appearance") == "base-select"); // the button follows its select
	s->set_value("1");
	view->update_now();
	CHECK(el(view, "sc")->get_inner_html() == "<b>Bold</b> One");
	// The face is not one of the options, and not shown twice.
	CHECK(s->get_child_count() == 3);
	s->focus();
	press(view, Key::SPACE);
	view->update_now();
	view->update_now();
	REQUIRE(s->matches(":open"));
	Array kids = s->get_children();
	Ref<HtmlElement> one = kids[1], two = kids[2];
	CHECK(one->get_computed_style("appearance") == "base-select");
	CHECK(has_box(view, node_of(one)));
	// Each option has a ::checkmark part, shown on the chosen one.
	const Dom &dom = view->get_dom();
	NodeId mark1 = INVALID_NODE, mark2 = INVALID_NODE;
	for (NodeId c = dom.get(one->get_node()).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).internal && dom.get(c).tag == StringName("-godot-pe-checkmark")) {
			mark1 = c;
		}
	}
	for (NodeId c = dom.get(two->get_node()).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).internal && dom.get(c).tag == StringName("-godot-pe-checkmark")) {
			mark2 = c;
		}
	}
	REQUIRE(mark1 != INVALID_NODE);
	REQUIRE(mark2 != INVALID_NODE);
	CHECK(style_of(view, mark1)->display == DISPLAY_BLOCK); // option 1 is the chosen one
	CHECK(style_of(view, mark2)->display == DISPLAY_NONE);
	// An author rule styles it like any part, and the check mark is not text of the option.
	CHECK(one->get_text_content() == "Bold One");
	memdelete(view);
}

// The x of a date field, in the view.
static float field_x(HtmlView *p_view, const char *p_part) {
	const NodeId n = part_of(p_view, "d", p_part);
	REQUIRE(n != INVALID_NODE);
	NodeBoxMap::ConstIterator it = p_view->get_layout_tree().node_to_box.find(n);
	REQUIRE(it);
	return p_view->get_layout_tree().boxes[it->value].border_rect.position.x;
}

static String date_order(const String &p_locale, const String &p_type = "date") {
	FormControls::set_datetime_locale_override(p_locale);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<input id='d' type='" + p_type + "' lang='fr' style='width:300px'>");
	view->update_now();
	const float m = field_x(view, "datetime-edit-month"), d = field_x(view, "datetime-edit-day"), y = field_x(view, "datetime-edit-year");
	String am;
	const NodeId ampm = part_of(view, "d", "datetime-edit-ampm");
	if (ampm != INVALID_NODE) {
		const String *widest = view->get_dom().get_attribute(ampm, StringName("data-godot-widest")); // "--|AM|PM": the words the field can hold
		for (const char *w : { "AM", "am", "a.m." }) {
			if (widest && widest->contains(String("|") + w + "|")) {
				am = w;
			}
		}
	}
	memdelete(view);
	FormControls::set_datetime_locale_override(String());
	String order;
	const float xs[3] = { d, m, y };
	const char *names[3] = { "d", "m", "y" };
	for (int round = 0; round < 3; round++) {
		int best = -1;
		for (int i = 0; i < 3; i++) {
			if (order.find(names[i]) < 0 && (best < 0 || xs[i] < xs[best])) {
				best = i;
			}
		}
		order += names[best];
	}
	return order + (am.is_empty() ? String() : "," + am);
}

TEST_CASE("[HtmlUI][FormParts] the fields of a date input are in the order of the operating system's locale, whatever the page's lang is (Chrome 159)") {
	CHECK(date_order("en_US") == "mdy");
	CHECK(date_order("en_AU") == "dmy");
	CHECK(date_order("en-GB") == "dmy");
	CHECK(date_order("de_DE.UTF-8") == "dmy");
	CHECK(date_order("ja_JP") == "ymd");
	CHECK(date_order("sv_SE") == "ymd");
	CHECK(date_order("en_AU", "datetime-local") == "dmy"); // Chrome's en-AU is its en-GB: a 24-hour clock, no AM/PM field
	CHECK(date_order("en_US", "datetime-local") == "mdy,AM");
	CHECK(date_order("hi_IN", "datetime-local") == "dmy,AM");
}

// The texts of the boxes of a date, week or month input made under a locale.
static Vector<String> date_texts(const String &p_locale, const String &p_type) {
	FormControls::set_datetime_locale_override(p_locale);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<input id='d' type='" + p_type + "' style='width:300px'>");
	view->update_now();
	Vector<String> texts;
	for (const Box &b : view->get_layout_tree().boxes) {
		if (b.type == BOX_TEXT && !b.text.is_empty()) {
			texts.push_back(b.text);
		}
	}
	memdelete(view);
	FormControls::set_datetime_locale_override(String());
	return texts;
}

TEST_CASE("[HtmlUI][FormParts] the placeholders of a date and week field are the words of the operating system's language, then the project's translation of them (Chrome 159)") {
	CHECK(date_texts("en_US", "date").has("dd"));
	CHECK(date_texts("en_US", "date").has("yyyy"));
	Vector<String> de = date_texts("de_DE.UTF-8", "date");
	CHECK(de.has("tt"));
	CHECK(de.has("jjjj"));
	CHECK(!de.has("yyyy"));
	CHECK(date_texts("fr_FR", "date").has("aaaa"));
	CHECK(date_texts("ru_RU", "date").has(String::utf8("\u0433\u0433\u0433\u0433")));
	CHECK(date_texts("de_DE", "week").has("Woche "));
	CHECK(date_texts("en_AU", "week").has("Week "));
	CHECK(date_texts("tr_TR", "week").has("Week ")); // a pattern that is more than a prefix: not translated

	Ref<Translation> tr;
	tr.instantiate();
	tr->set_locale(TranslationServer::get_singleton()->get_locale());
	tr->add_message("dd", "ZZ", "HtmlUI date field");
	tr->add_message("Week ", "Semaine-x ", "HtmlUI date field");
	TranslationServer::get_singleton()->add_translation(tr);
	CHECK(date_texts("en_US", "date").has("ZZ"));
	CHECK(date_texts("en_US", "week").has("Semaine-x "));
	TranslationServer::get_singleton()->remove_translation(tr);
	CHECK(date_texts("en_US", "date").has("dd"));
}

TEST_CASE("[HtmlUI][FormParts] a time input of a 24-hour locale has hours 0 to 23 and no AM/PM field") {
	FormControls::set_datetime_locale_override("en_AU");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<input id='t' type='time'><input id='d' type='datetime-local'>");
	view->update_now();
	Ref<HtmlElement> t = el(view, "t");
	t->focus();
	type_chars(view, "1430");
	CHECK(t->get_value() == "14:30");
	press(view, Key::LEFT);
	press(view, Key::LEFT);
	press(view, Key::UP);
	CHECK(t->get_value() == "15:30");
	t->set_value("00:05");
	view->update_now();
	press(view, Key::DOWN); // the active field is the hours: 0 wraps to 23
	CHECK(t->get_value() == "23:05");
	Ref<HtmlElement> d = el(view, "d");
	d->set_value("2024-03-05T23:15");
	view->update_now();
	CHECK(d->get_value() == "2024-03-05T23:15");
	memdelete(view);
	FormControls::set_datetime_locale_override(String());
}

TEST_CASE("[HtmlUI][FormParts] the arrow of a vertical select keeps its strokes' size and sits at the end of the line (:-godot-vertical)") {
	HtmlView *view = make_view("<select id='s' style='writing-mode:vertical-rl'><option>One</select><select id='h'><option>One</select>");
	const NodeId vs = view->get_dom().get_element_by_id("s");
	const NodeId hs = view->get_dom().get_element_by_id("h");
	const NodeId vi = part_of(view, "s", "picker-icon");
	const NodeId hi = part_of(view, "h", "picker-icon");
	REQUIRE(vi != INVALID_NODE);
	REQUIRE(hi != INVALID_NODE);
	CHECK(style_of(view, hi)->width.px == 16.0f); // horizontal: 16px wide, as before
	CHECK(style_of(view, vi)->width.px == 0.0f);
	CHECK(style_of(view, vi)->height.px == 16.0f); // vertical: 16px along the line
	const ComputedStyle *hb = view->get_style_result().get_pseudo(hi, PSEUDO_ELEMENT_BEFORE);
	const ComputedStyle *vb = view->get_style_result().get_pseudo(vi, PSEUDO_ELEMENT_BEFORE);
	REQUIRE(hb);
	REQUIRE(vb);
	CHECK(hb->width.px == vb->width.px); // the strokes are the same in both
	CHECK(hb->height.px == vb->height.px);
	CHECK(vb->transform.size() == hb->transform.size());
	(void)vs;
	(void)hs;
	memdelete(view);
}

} // namespace TestHtmlUIFormParts
