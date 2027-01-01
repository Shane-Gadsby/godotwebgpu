/**************************************************************************/
/*  test_html_ui_field_parts.h                                            */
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

#include "core/io/dir_access.h"
#include "core/object/message_queue.h"
#include "core/variant/dictionary.h"
#include "scene/gui/file_dialog.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_formparts.h"
#include "modules/html_ui/view/html_accessibility.h"

// The parts inside a text field (task 221): the number field's spin button and the search field's cancel button, in Chrome 159's geometry.

namespace TestHtmlUIFieldParts {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

struct Log : public Object {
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

static const char *PAGE = "<style>body{margin:0}input{position:absolute;left:10px;top:10px;margin:0}</style>";

TEST_CASE("[HtmlUI][FieldParts] a number field's spin button is 15px wide at the end of its content box, one line tall, hidden until the field is hovered or focused") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5'>");
	const NodeId spin = part_of(view, "a", "inner-spin-button");
	REQUIRE(spin != INVALID_NODE);
	const Rect2 r = rect_of(view, spin);
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(r.size.x == 15.0f);
	CHECK(r.position.x + r.size.x == doctest::Approx(host.position.x + host.size.x - 4.0f)); // the 2px border and 2px padding
	CHECK(r.size.y == doctest::Approx(15.0f)); // the line of the text, centred in the 21px field
	CHECK(r.position.y == doctest::Approx(host.position.y + 3.0f));
	// Hidden at rest, drawn and clickable with the pointer over the field or the focus in it.
	CHECK(style_of(view, spin)->opacity == 0.0f);
	CHECK_FALSE(style_of(view, spin)->pointer_events);
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 1.0f);
	CHECK(style_of(view, spin)->pointer_events);
	view->gui_input(mouse_motion(Vector2(300, 250)));
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 0.0f);
	el(view, "a")->focus();
	view->update_now();
	CHECK(style_of(view, spin)->opacity == 1.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] only an enabled, writable number field shows the spin button; other types have none") {
	HtmlView *view = make_view(String(PAGE) + "<input id='d' type='number' disabled><input id='r' type='number' readonly style='top:40px'><input id='t' style='top:70px'><input id='s' type='search' style='top:100px'>");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, part_of(view, "d", "inner-spin-button"))->opacity == 0.0f);
	view->gui_input(mouse_motion(Vector2(30, 50)));
	view->update_now();
	CHECK(style_of(view, part_of(view, "r", "inner-spin-button"))->opacity == 0.0f);
	CHECK(part_of(view, "t", "inner-spin-button") == INVALID_NODE);
	CHECK(part_of(view, "t", "search-cancel-button") == INVALID_NODE);
	CHECK(part_of(view, "s", "inner-spin-button") == INVALID_NODE);
	CHECK(part_of(view, "s", "search-cancel-button") != INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a press on the upper half steps up, on the lower half down; `input` fires with each step and `change` on release") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5' min='0' max='6'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const NodeId spin = part_of(view, "a", "inner-spin-button");
	const Rect2 r = rect_of(view, spin);
	const Vector2 up = r.position + Vector2(7, 3);
	const Vector2 down = r.position + Vector2(7, 12);
	view->gui_input(mouse_motion(up));
	view->update_now();
	view->gui_input(mouse_button(up, true));
	CHECK(a->get_value() == "6");
	CHECK(log.count("input") == 1);
	CHECK(log.count("change") == 0); // not until the button is let go
	view->gui_input(mouse_button(up, false));
	CHECK(log.count("change") == 1);
	CHECK(view->get_focused_element() == a); // the press focused the field
	view->gui_input(mouse_button(up, true)); // at max already: the value stays
	view->gui_input(mouse_button(up, false));
	CHECK(a->get_value() == "6");
	view->gui_input(mouse_motion(down));
	view->update_now();
	view->gui_input(mouse_button(down, true));
	view->gui_input(mouse_button(down, false));
	CHECK(a->get_value() == "5");
	CHECK(log.count("input") >= 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a held spin button repeats after 250 ms, every 50 ms") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='0'>");
	Ref<HtmlElement> a = el(view, "a");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Rect2 r = rect_of(view, part_of(view, "a", "inner-spin-button"));
	const Vector2 up = r.position + Vector2(7, 3);
	view->gui_input(mouse_motion(up));
	view->update_now();
	view->gui_input(mouse_button(up, true));
	CHECK(a->get_value() == "1");
	view->get_forms().tick(*view, 0.2);
	CHECK(a->get_value() == "1");
	view->get_forms().tick(*view, 0.1); // 300 ms: the repeats at 250 and 300
	CHECK(a->get_value() == "3");
	view->get_forms().tick(*view, 0.25); // 550 ms: the repeats at 350, 400, ..., 550
	CHECK(a->get_value() == "8");
	view->gui_input(mouse_button(up, false));
	view->get_forms().tick(*view, 1.0);
	CHECK(a->get_value() == "8"); // let go: no more
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] a disabled or readonly field's spin button does not step") {
	HtmlView *view = make_view(String(PAGE) + "<input id='r' type='number' value='3' readonly>");
	const Rect2 r = rect_of(view, part_of(view, "r", "inner-spin-button"));
	// Hidden (pointer-events: none), so the press lands on the field itself; and the step guards stand even if it were reached.
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	view->gui_input(mouse_button(r.position + Vector2(7, 3), true));
	view->gui_input(mouse_button(r.position + Vector2(7, 3), false));
	CHECK(el(view, "r")->get_value() == "3");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the spin button is a styleable part: appearance none leaves no width, an author width and background are used") {
	HtmlView *view = make_view(String(PAGE) + "<style>#n::-webkit-inner-spin-button,#n::-webkit-outer-spin-button{-webkit-appearance:none;margin:0}#w::-webkit-inner-spin-button{appearance:none;width:20px;background:lime}#h::-webkit-inner-spin-button{display:none}</style>"
											  "<input id='n' type='number'><input id='w' type='number' style='top:40px'><input id='h' type='number' style='top:70px'><input id='p' type='number' style='top:100px'>");
	CHECK(rect_of(view, part_of(view, "n", "inner-spin-button")).size.x == 0.0f); // Chrome: 0 wide, the text gets the room
	CHECK(rect_of(view, part_of(view, "w", "inner-spin-button")).size.x == 20.0f);
	CHECK(style_of(view, part_of(view, "w", "inner-spin-button"))->background_color.g == doctest::Approx(1.0f));
	CHECK_FALSE(has_box(view, part_of(view, "h", "inner-spin-button")));
	CHECK(rect_of(view, part_of(view, "p", "inner-spin-button")).size.x == 15.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the spin button sits at the left of a right-to-left number field") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='5' dir='rtl'>");
	const Rect2 r = rect_of(view, part_of(view, "a", "inner-spin-button"));
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(r.position.x == doctest::Approx(host.position.x + 4.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] the search field's cancel button: 0.7em, inset 1px and 3px, shown over a field with text, and a click on it empties the field") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='search' value='abc'><input id='e' type='search' style='top:40px'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	const NodeId btn = part_of(view, "a", "search-cancel-button");
	const Rect2 r = rect_of(view, btn);
	const Rect2 host = a->get_bounding_rect();
	CHECK(r.size == Size2(9, 9));
	CHECK(r.position.x + r.size.x == doctest::Approx(host.position.x + host.size.x - 4.0f - 3.0f));
	CHECK(r.position.y == doctest::Approx(host.position.y + 6.0f)); // centred in the 15px line: (15 - 9) / 2, below the 3px of border and padding
	CHECK(style_of(view, btn)->opacity == 0.0f);
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, btn)->opacity == 1.0f);
	// An empty field shows none even under the pointer.
	view->gui_input(mouse_motion(Vector2(30, 50)));
	view->update_now();
	const NodeId ebtn = part_of(view, "e", "search-cancel-button");
	CHECK(style_of(view, ebtn)->opacity == 0.0f);
	// Press and release on the button: the field is emptied and keeps the focus; a press alone does nothing yet.
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Vector2 c = r.position + r.size / 2.0f;
	view->gui_input(mouse_motion(c));
	view->update_now();
	view->gui_input(mouse_button(c, true));
	CHECK(a->get_value() == "abc");
	view->gui_input(mouse_button(c, false));
	CHECK(a->get_value() == "");
	CHECK(log.count("input") == 1);
	CHECK(view->get_focused_element() == a);
	view->update_now();
	CHECK(style_of(view, btn)->opacity == 0.0f); // empty again: hidden
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] releasing away from the cancel button leaves the text") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='search' value='abc'>");
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	const Rect2 r = rect_of(view, part_of(view, "a", "search-cancel-button"));
	const Vector2 c = r.position + r.size / 2.0f;
	view->gui_input(mouse_motion(c));
	view->update_now();
	view->gui_input(mouse_button(c, true));
	view->gui_input(mouse_button(Vector2(30, 20), false));
	CHECK(el(view, "a")->get_value() == "abc");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FieldParts] ArrowUp and ArrowDown in a number field fire `change` after `input`, as the spin button does") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='number' value='1'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	a->focus();
	press(view, Key::UP);
	CHECK(a->get_value() == "2");
	CHECK(log.log == Vector<String>({ "input", "change" }));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// The switch: <input type=checkbox switch> (task 271). Chrome 159 draws it as a checkbox; the engine draws Safari's toggle.

// The rectangle with its transforms applied (a thumb slides by a translation).
static Rect2 trect(HtmlView *p_view, NodeId p_node) {
	return p_view->get_node_transformed_rect(p_node);
}

// A specified size is truncated to 1/64 px, as Chrome's LayoutUnit is (2.4em at 13.3333px is 31.984375 in Chrome 159, task 256).
static float lu(float p_px) {
	return Math::floor(p_px * 64.0f) / 64.0f;
}

static const char *SWITCH_PAGE = "<style>body{margin:0}input{position:absolute;left:10px;top:10px;margin:0}</style>";

TEST_CASE("[HtmlUI][Switch] a switch is 2.4em by 1.2em with a track and a thumb, a plain checkbox is not") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch><input id='c' type='checkbox' style='top:40px'>");
	const Rect2 host = el(view, "s")->get_bounding_rect();
	CHECK(host.size.x == doctest::Approx(lu(2.4f * 13.3333f)));
	CHECK(host.size.y == doctest::Approx(lu(1.2f * 13.3333f)));
	const NodeId track = part_of(view, "s", "switch-track");
	const NodeId thumb = part_of(view, "s", "switch-thumb");
	REQUIRE(track != INVALID_NODE);
	REQUIRE(thumb != INVALID_NODE);
	CHECK(rect_of(view, track).size == host.size);
	// 1px border, then 2px: the thumb is 1.2em - 6px across and sits at the start.
	const Rect2 t = trect(view, thumb);
	CHECK(t.size.x == doctest::Approx(lu(1.2f * 13.3333f) - 6.0f));
	CHECK(t.position.x == doctest::Approx(host.position.x + 3.0f));
	CHECK(t.position.y == doctest::Approx(host.position.y + 3.0f));
	CHECK(part_of(view, "c", "switch-track") == INVALID_NODE);
	CHECK(part_of(view, "c", "checkmark") != INVALID_NODE);
	CHECK(el(view, "c")->get_bounding_rect().size == Size2(13, 13));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] clicking, Space and a label toggle it, with input and change; the thumb slides to the other end") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch><label for='s' id='l' style='position:absolute;left:100px;top:10px'>Sound</label>");
	Log log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	s->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	const NodeId thumb = part_of(view, "s", "switch-thumb");
	const float x0 = trect(view, thumb).position.x;
	click_at(view, Vector2(20, 18));
	CHECK(s->is_checked());
	CHECK(log.log == Vector<String>({ "input", "change" }));
	// The slide is a transition: it is on its way, then at the end (1.2em along).
	view->process_frame_for_test(0.016); // the frame that starts it
	view->process_frame_for_test(0.05);
	const float mid = trect(view, thumb).position.x;
	CHECK(mid > x0);
	CHECK(mid < x0 + 1.2f * 13.3333f);
	view->process_frame_for_test(0.5);
	CHECK(trect(view, thumb).position.x == doctest::Approx(x0 + 1.2f * 13.3333f));
	s->focus();
	press(view, Key::SPACE, ' ');
	CHECK_FALSE(s->is_checked());
	click_at(view, Vector2(110, 18)); // the label
	CHECK(s->is_checked());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] a disabled switch does not toggle; the checked and disabled looks are the checkbox's colours") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch disabled checked>");
	click_at(view, Vector2(20, 18));
	CHECK(el(view, "s")->is_checked());
	const ComputedStyle *track = style_of(view, part_of(view, "s", "switch-track"));
	CHECK(track->background_color.to_html(false) == "d1d1d1");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] accent-color paints the checked track; appearance none leaves the parts for the author") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch checked style='accent-color:#e91e63'>"
													 "<input id='n' type='checkbox' switch checked style='appearance:none;top:40px'><style>#n::track{background:#123456;border-radius:2px}#n::thumb{background:#abcdef;width:5px;height:5px}</style>");
	CHECK(style_of(view, part_of(view, "s", "switch-track"))->background_color.to_html(false) == "e91e63");
	CHECK(style_of(view, part_of(view, "s", "switch-thumb"))->background_color.to_html(false) == "ffffff");
	// No native look: the author's track and thumb, and the size the control keeps.
	CHECK(style_of(view, part_of(view, "n", "switch-track"))->background_color.to_html(false) == "123456");
	CHECK(rect_of(view, part_of(view, "n", "switch-thumb")).size == Size2(5, 5));
	CHECK(el(view, "n")->get_bounding_rect().size.x == doctest::Approx(lu(2.4f * 13.3333f)));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] right to left: the thumb starts at the right and travels left") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch dir='rtl'>");
	const Rect2 host = el(view, "s")->get_bounding_rect();
	const NodeId thumb = part_of(view, "s", "switch-thumb");
	CHECK(trect(view, thumb).position.x + trect(view, thumb).size.x == doctest::Approx(host.position.x + host.size.x - 3.0f));
	click_at(view, Vector2(20, 18));
	view->process_frame_for_test(0.016);
	view->process_frame_for_test(1.0);
	CHECK(trect(view, thumb).position.x == doctest::Approx(host.position.x + 3.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] dragging the thumb past the middle turns it on, short of it leaves it off, and the click that ends a drag does not toggle it again") {
	HtmlView *view = make_view(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch>");
	Log log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	const NodeId thumb = part_of(view, "s", "switch-thumb");
	const Rect2 t = trect(view, thumb);
	const Vector2 from = t.position + t.size / 2.0f;
	// Along: the thumb follows the pointer while it is held.
	view->gui_input(mouse_motion(from));
	view->gui_input(mouse_button(from, true));
	view->gui_input(mouse_motion(from + Vector2(8, 0), true));
	view->update_now();
	CHECK(trect(view, thumb).position.x == doctest::Approx(t.position.x + 8.0f));
	view->gui_input(mouse_motion(from + Vector2(14, 0), true));
	view->gui_input(mouse_button(from + Vector2(14, 0), false));
	CHECK(s->is_checked());
	CHECK(log.count("change") == 1); // the click that followed did not toggle it back
	// Back, but short of the middle: stays on.
	const Vector2 on_from = trect(view, thumb).position + t.size / 2.0f;
	view->process_frame_for_test(1.0);
	const Vector2 start = trect(view, thumb).position + t.size / 2.0f;
	view->gui_input(mouse_motion(start));
	view->gui_input(mouse_button(start, true));
	view->gui_input(mouse_motion(start - Vector2(4, 0), true));
	view->gui_input(mouse_button(start - Vector2(4, 0), false));
	CHECK(s->is_checked());
	// Back past the middle: off.
	view->process_frame_for_test(1.0);
	const Vector2 s2 = trect(view, thumb).position + t.size / 2.0f;
	view->gui_input(mouse_motion(s2));
	view->gui_input(mouse_button(s2, true));
	view->gui_input(mouse_motion(s2 - Vector2(12, 0), true));
	view->gui_input(mouse_button(s2 - Vector2(12, 0), false));
	CHECK_FALSE(s->is_checked());
	(void)on_from;
	memdelete(view);
}

TEST_CASE("[HtmlUI][Switch] it is a `switch` for assistive technology, with its checked state, and bind:checked works") {
	Dictionary model;
	model["on"] = false;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	view->load_html_string(String(SWITCH_PAGE) + "<input id='s' type='checkbox' switch bind:checked='on' aria-label='Sound'><input id='c' type='checkbox' style='top:40px'>");
	view->update_now();
	const A11yTree &tree = view->get_accessibility().get_tree(true);
	const int i = tree.find(el(view, "s")->get_node());
	REQUIRE(i >= 0);
	CHECK(String(tree.nodes[i].aria_role) == "switch");
	const int c = tree.find(el(view, "c")->get_node());
	CHECK(String(tree.nodes[c].aria_role) == "checkbox");
	click_at(view, Vector2(20, 18));
	CHECK(bool(model["on"]));
	model["on"] = false;
	view->notify_changed("on");
	view->update_now();
	CHECK_FALSE(el(view, "s")->is_checked());
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// resize on scrollable boxes (task 221): the corner is not only a textarea's.

static const char *RESIZE_PAGE = "<style>body{margin:0}.b{position:absolute;left:10px;box-sizing:border-box;width:100px;height:60px;border:2px solid #888;padding:3px}</style>";

TEST_CASE("[HtmlUI][Resize] a box with resize and a scrollable overflow has a 15px corner at its padding box; visible, clip, none and replaced boxes have none") {
	HtmlView *view = make_view(String(RESIZE_PAGE) + "<div id='a' class='b' style='top:10px;overflow:auto;resize:both'></div><div id='v' class='b' style='top:80px;resize:both'></div>"
													 "<div id='c' class='b' style='top:150px;overflow:clip;resize:both'></div><div id='n' class='b' style='top:220px;overflow:auto'></div>"
													 "<img id='i' class='b' style='top:290px;overflow:auto;resize:both'><div id='h' class='b' style='left:130px;top:10px;overflow:hidden;resize:horizontal'></div>",
			Size2(600, 400));
	view->update_now();
	view->update_now();
	const NodeId rz = part_of(view, "a", "resizer");
	REQUIRE(rz != INVALID_NODE);
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(rect_of(view, rz).size == Size2(15, 15));
	CHECK(rect_of(view, rz).position.x == doctest::Approx(host.position.x + host.size.x - 2.0f - 15.0f)); // inside the 2px border
	CHECK(rect_of(view, rz).position.y == doctest::Approx(host.position.y + host.size.y - 2.0f - 15.0f));
	CHECK(part_of(view, "v", "resizer") == INVALID_NODE);
	CHECK(part_of(view, "c", "resizer") == INVALID_NODE);
	CHECK(part_of(view, "n", "resizer") == INVALID_NODE);
	CHECK(part_of(view, "i", "resizer") == INVALID_NODE);
	CHECK(part_of(view, "h", "resizer") != INVALID_NODE); // hidden clips, and resize: horizontal still has the corner
	// It comes and goes with the style.
	el(view, "a")->set_style("resize", "none");
	view->update_now();
	view->update_now();
	CHECK(part_of(view, "a", "resizer") == INVALID_NODE);
	el(view, "a")->set_style("resize", "vertical");
	view->update_now();
	view->update_now();
	CHECK(part_of(view, "a", "resizer") != INVALID_NODE);
	el(view, "a")->set_style("display", "none");
	view->update_now();
	view->update_now();
	CHECK(part_of(view, "a", "resizer") == INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Resize] dragging a scrollable box's corner resizes it along the axes resize names, content-box and border-box alike") {
	HtmlView *view = make_view(String(RESIZE_PAGE) + "<div id='a' class='b' style='top:10px;overflow:auto;resize:both'></div><div id='c' class='b' style='top:100px;box-sizing:content-box;overflow:auto;resize:both'></div>"
													 "<div id='v' class='b' style='top:200px;overflow:auto;resize:vertical'></div>",
			Size2(600, 400));
	view->update_now();
	view->update_now();
	const auto drag = [&](const String &p_id, const Vector2 &p_by) {
		const Vector2 grab = rect_of(view, part_of(view, p_id, "resizer")).get_center();
		view->gui_input(mouse_button(grab, true));
		view->gui_input(mouse_motion(grab + p_by, true));
		view->gui_input(mouse_button(grab + p_by, false));
		view->update_now();
		view->update_now();
	};
	Rect2 before = el(view, "a")->get_bounding_rect();
	drag("a", Vector2(30, 20));
	CHECK(el(view, "a")->get_bounding_rect().size.x == doctest::Approx(before.size.x + 30.0f));
	CHECK(el(view, "a")->get_bounding_rect().size.y == doctest::Approx(before.size.y + 20.0f));
	CHECK(el(view, "a")->get_style("width") == "130px"); // border-box: the box's own width
	before = el(view, "c")->get_bounding_rect();
	drag("c", Vector2(-20, 15));
	CHECK(el(view, "c")->get_bounding_rect().size.x == doctest::Approx(before.size.x - 20.0f));
	CHECK(el(view, "c")->get_bounding_rect().size.y == doctest::Approx(before.size.y + 15.0f));
	CHECK(el(view, "c")->get_style("width") == "80px"); // content-box: 90 across, less the 4px of border and 6px of padding
	before = el(view, "v")->get_bounding_rect();
	drag("v", Vector2(25, 25));
	CHECK(el(view, "v")->get_bounding_rect().size.x == doctest::Approx(before.size.x));
	CHECK(el(view, "v")->get_bounding_rect().size.y == doctest::Approx(before.size.y + 25.0f));
	// The corner follows the box.
	const Rect2 host = el(view, "a")->get_bounding_rect();
	CHECK(rect_of(view, part_of(view, "a", "resizer")).position.x == doctest::Approx(host.position.x + host.size.x - 17.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Resize] the corner stays where it is while the box scrolls") {
	HtmlView *view = make_view(String(RESIZE_PAGE) + "<div id='a' class='b' style='top:10px;overflow:auto;resize:both'><div style='width:400px;height:400px'></div></div>", Size2(600, 400));
	view->update_now();
	view->update_now();
	const NodeId rz = part_of(view, "a", "resizer");
	const Rect2 at = rect_of(view, rz);
	el(view, "a")->scroll_to(Vector2(0, 50), 1);
	view->update_now();
	CHECK(rect_of(view, rz) == at);
	// And a press on it is a resize, not a scroll bar click.
	const Vector2 grab = at.get_center();
	view->gui_input(mouse_button(grab, true));
	view->gui_input(mouse_motion(grab + Vector2(10, 0), true));
	view->gui_input(mouse_button(grab + Vector2(10, 0), false));
	view->update_now();
	CHECK(el(view, "a")->get_style("width") == "110px");
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Select pickers (task 221)

TEST_CASE("[HtmlUI][SelectPicker] the options of a customizable select inherit from its ::picker(select), a classic select's from the select") {
	HtmlView *view = make_view("<style>select,::picker(select){appearance:base-select}select::picker(select){color:rgb(255,0,0);font-size:20px;font-weight:700}#c{color:rgb(0,0,255)}#c::picker(select){color:rgb(0,128,0)}"
							   "#k{appearance:auto;color:rgb(0,0,255);font-size:13px}#k::picker(select){appearance:auto}</style>"
							   "<select id='a'><option id='o1'>One</option><optgroup id='g1' label='g'><option id='o2'>Two</option></optgroup></select>"
							   "<select id='c'><option id='o4'>Four</option></select>"
							   "<select id='k'><option id='o3'>Three</option></select>");
	CHECK(el(view, "o1")->get_computed_style("color") == "rgb(255, 0, 0)");
	CHECK(el(view, "o1")->get_computed_style("font-size") == "20px");
	CHECK(el(view, "o1")->get_computed_style("font-weight") == "700");
	CHECK(el(view, "g1")->get_computed_style("font-weight") == "900"); // bolder than the picker's 700
	CHECK(el(view, "o2")->get_computed_style("color") == "rgb(255, 0, 0)"); // through the group
	CHECK(el(view, "o4")->get_computed_style("color") == "rgb(0, 128, 0)"); // the id rule wins over the select's own colour
	CHECK(el(view, "c")->get_computed_style("color") == "rgb(0, 0, 255)"); // the select itself is not the picker
	// A classic select: the option has the select's colour and size.
	CHECK(el(view, "o3")->get_computed_style("color") == "rgb(0, 0, 255)");
	CHECK(el(view, "o3")->get_computed_style("font-size") == "13px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelectPicker] the checkmark of a customizable select follows the selection in the same update") {
	HtmlView *view = make_view("<style>body{margin:0}select{appearance:base-select;position:absolute;left:10px;top:10px}</style><select id='s'><option id='a' value='a'>A</option><option id='b' value='b'>B</option><option id='c' value='c'>C</option></select>");
	const auto shown = [&](const char *p_option) {
		const NodeId mark = part_of(view, p_option, "checkmark");
		return mark != INVALID_NODE && style_of(view, mark)->display != DISPLAY_NONE;
	};
	click_at(view, Vector2(30, 20)); // opens the picker, which makes the marks
	view->update_now();
	CHECK(view->get_forms().popup_open());
	CHECK(shown("a"));
	CHECK_FALSE(shown("b"));
	// Script changes the value with the picker open: one update shows it.
	el(view, "s")->set_value("b");
	view->update_now();
	CHECK_FALSE(shown("a"));
	CHECK(shown("b"));
	// A choice made by a click in it, and one by the keyboard.
	click_at(view, rect_of(view, el(view, "c")->get_node()).get_center());
	view->update_now();
	CHECK(el(view, "s")->get_value() == "c");
	click_at(view, Vector2(30, 20));
	view->update_now();
	CHECK(shown("c"));
	CHECK_FALSE(shown("b"));
	press(view, Key::UP);
	press(view, Key::ENTER);
	view->update_now();
	CHECK(el(view, "s")->get_value() == "b");
	CHECK(shown("b"));
	CHECK_FALSE(shown("c"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelectPicker] a picker opened inside a modal dialog is above the dialog and its backdrop, and its options can be chosen") {
	HtmlView *view = make_view("<style>body{margin:0}dialog{width:200px;height:60px;padding:10px;border:1px solid #888}select{margin:0}</style><p>behind</p><dialog id='d'><select id='s'><option id='a' value='a'>Apple</option><option id='b' value='b'>Banana</option><option id='c' value='c'>Cherry</option></select></dialog>");
	el(view, "d")->show_modal();
	view->update_now();
	const Rect2 sel = el(view, "s")->get_bounding_rect();
	const auto click_on = [&](const Vector2 &p_at) {
		view->gui_input(mouse_motion(p_at)); // the pointer comes from somewhere: what is under it decides who gets the press
		view->gui_input(mouse_button(p_at, true));
		view->gui_input(mouse_button(p_at, false));
		view->update_now();
	};
	click_on(sel.get_center());
	REQUIRE(view->get_forms().popup_open());
	const NodeId picker = part_of(view, "s", "picker");
	const NodeId dialog = el(view, "d")->get_node();
	// Both are in the top layer, the picker after the dialog: painted and hit later.
	const LocalVector<NodeId> &layer = view->get_dom().get_top_layer();
	int dialog_at = -1, picker_at = -1;
	for (uint32_t i = 0; i < layer.size(); i++) {
		dialog_at = layer[i] == dialog ? i : dialog_at;
		picker_at = layer[i] == picker ? i : picker_at;
	}
	CHECK(dialog_at >= 0);
	CHECK(picker_at > dialog_at);
	// An option that hangs below the dialog's own box is still the thing under the pointer.
	const Rect2 cherry = rect_of(view, el(view, "c")->get_node());
	CHECK(cherry.position.y + cherry.size.y > el(view, "d")->get_bounding_rect().position.y + el(view, "d")->get_bounding_rect().size.y - 1.0f);
	click_on(cherry.get_center());
	CHECK(el(view, "s")->get_value() == "c");
	CHECK_FALSE(view->get_forms().popup_open());
	// Escape with the picker open closes the picker, not the dialog.
	click_on(sel.get_center());
	REQUIRE(view->get_forms().popup_open());
	press(view, Key::ESCAPE);
	CHECK_FALSE(view->get_forms().popup_open());
	CHECK(el(view, "d")->matches(":modal"));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// <datalist> suggestions (task 221)

static const char *LIST_PAGE = "<style>body{margin:0}input{position:absolute;left:10px;top:10px;margin:0;width:150px}</style>"
							   "<datalist id='dl'><option value='Apple'><option value='Apricot' label='Fruit: apricot'><option value='Banana'><option value='Cherry' disabled><option value='Grape'><option value=''></datalist>";

// The values of the suggestion rows the field shows.
static Vector<String> suggestions(HtmlView *p_view, const String &p_id) {
	Vector<String> out;
	Dom &dom = p_view->get_dom();
	const NodeId picker = part_of(p_view, p_id, "picker");
	if (picker == INVALID_NODE) {
		return out;
	}
	for (NodeId c = dom.get(picker).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const String *v = dom.get_attribute(c, StringName("data-godot-value"));
		out.push_back(v ? *v : String());
	}
	return out;
}

static void type_text_in(HtmlView *p_view, const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		p_view->gui_input(make_key(Key::A, p_text[i]));
	}
}

TEST_CASE("[HtmlUI][DataList] a field whose list names a datalist has the arrow and the suggestions; others have neither") {
	HtmlView *view = make_view(String(LIST_PAGE) + "<input id='a' list='dl'><input id='n' list='nothing' style='top:40px'><input id='p' style='top:70px'>");
	CHECK(part_of(view, "a", "calendar-picker-indicator") != INVALID_NODE);
	CHECK(part_of(view, "a", "picker") != INVALID_NODE);
	CHECK(part_of(view, "n", "calendar-picker-indicator") == INVALID_NODE);
	CHECK(part_of(view, "p", "calendar-picker-indicator") == INVALID_NODE);
	// The arrow takes its room at the end of the field, 1.34em across, and shows with the pointer over the field.
	const Rect2 host = el(view, "a")->get_bounding_rect();
	const Rect2 arrow = rect_of(view, part_of(view, "a", "calendar-picker-indicator"));
	CHECK(arrow.size.x == doctest::Approx(1.3395f * 13.3333f).epsilon(0.01));
	CHECK(arrow.position.x + arrow.size.x == doctest::Approx(host.position.x + host.size.x - 4.0f));
	CHECK(style_of(view, part_of(view, "a", "calendar-picker-indicator"))->opacity == 0.0f);
	view->gui_input(mouse_motion(Vector2(30, 20)));
	view->update_now();
	CHECK(style_of(view, part_of(view, "a", "calendar-picker-indicator"))->opacity == 1.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][DataList] typing shows the options that contain the text in their value or label, not disabled or empty ones") {
	HtmlView *view = make_view(String(LIST_PAGE) + "<input id='a' list='dl'>");
	Ref<HtmlElement> a = el(view, "a");
	a->focus();
	type_text_in(view, "ap");
	view->update_now();
	CHECK(view->get_forms().popup_open());
	CHECK(suggestions(view, "a") == Vector<String>({ "Apple", "Apricot", "Grape" })); // Grape has "ap" in it too
	type_text_in(view, "r"); // "apr": Apricot only
	CHECK(suggestions(view, "a") == Vector<String>({ "Apricot" }));
	press(view, Key::BACKSPACE);
	press(view, Key::BACKSPACE);
	press(view, Key::BACKSPACE);
	CHECK_FALSE(view->get_forms().popup_open()); // nothing typed: closed
	type_text_in(view, "fruit"); // the label
	CHECK(suggestions(view, "a") == Vector<String>({ "Apricot" }));
	type_text_in(view, "x");
	CHECK_FALSE(view->get_forms().popup_open()); // nothing matches
	memdelete(view);
}

TEST_CASE("[HtmlUI][DataList] the arrows move in the list, Enter takes the highlighted suggestion with input and change, Escape closes it") {
	HtmlView *view = make_view(String(LIST_PAGE) + "<input id='a' list='dl'>");
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	a->focus();
	press(view, Key::DOWN);
	view->update_now();
	REQUIRE(view->get_forms().popup_open());
	CHECK(suggestions(view, "a") == Vector<String>({ "Apple", "Apricot", "Banana", "Grape" })); // all of them
	press(view, Key::DOWN); // the first Down highlighted Apple
	press(view, Key::ENTER);
	CHECK(a->get_value() == "Apricot");
	CHECK(log.log == Vector<String>({ "input", "change" }));
	CHECK_FALSE(view->get_forms().popup_open());
	// Escape closes it and leaves the text.
	press(view, Key::DOWN);
	REQUIRE(view->get_forms().popup_open());
	press(view, Key::ESCAPE);
	CHECK_FALSE(view->get_forms().popup_open());
	CHECK(a->get_value() == "Apricot");
	// Up wraps to the last; Enter with nothing highlighted is not a choice.
	a->set_value("");
	press(view, Key::DOWN);
	press(view, Key::UP);
	press(view, Key::ENTER);
	CHECK(a->get_value() == "Grape");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DataList] a click on a suggestion takes it, a click on the arrow opens the list and a second closes it") {
	HtmlView *view = make_view(String(LIST_PAGE) + "<input id='a' list='dl'>");
	Ref<HtmlElement> a = el(view, "a");
	const auto click_on = [&](const Vector2 &p_at) {
		view->gui_input(mouse_motion(p_at));
		view->update_now();
		view->gui_input(mouse_motion(p_at));
		view->gui_input(mouse_button(p_at, true));
		view->gui_input(mouse_button(p_at, false));
		view->update_now();
	};
	click_on(Vector2(30, 20)); // into the field: focus
	const Rect2 arrow = rect_of(view, part_of(view, "a", "calendar-picker-indicator"));
	click_on(arrow.get_center());
	REQUIRE(view->get_forms().popup_open());
	CHECK(suggestions(view, "a").size() == 4);
	click_on(arrow.get_center());
	CHECK_FALSE(view->get_forms().popup_open());
	click_on(arrow.get_center());
	REQUIRE(view->get_forms().popup_open());
	// The list is under the field, as wide as it.
	const NodeId picker = part_of(view, "a", "picker");
	const Rect2 list = rect_of(view, picker);
	const Rect2 host = a->get_bounding_rect();
	CHECK(list.position.y >= host.position.y + host.size.y - 1.0f);
	CHECK(list.size.x >= host.size.x);
	const NodeId banana = view->get_dom().get(picker).first_child;
	NodeId third = banana;
	for (int i = 0; i < 2; i++) {
		third = view->get_dom().get(third).next_sibling;
	}
	click_on(rect_of(view, third).get_center());
	CHECK(a->get_value() == "Banana");
	CHECK_FALSE(view->get_forms().popup_open());
	// Losing the focus closes an open list.
	click_on(arrow.get_center());
	REQUIRE(view->get_forms().popup_open());
	a->blur();
	CHECK_FALSE(view->get_forms().popup_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][DataList] right to left: the arrow is at the left end of the field") {
	HtmlView *view = make_view(String(LIST_PAGE) + "<input id='a' list='dl' dir='rtl'>");
	const Rect2 host = el(view, "a")->get_bounding_rect();
	const Rect2 arrow = rect_of(view, part_of(view, "a", "calendar-picker-indicator"));
	CHECK(arrow.position.x == doctest::Approx(host.position.x + 4.0f));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// File inputs (task 221): the page's own chooser, the FileDialog fallback, files dropped on the field

struct FileAsk : public Object {
	int asked = 0;
	bool multiple = false;
	String accept;
	Ref<HtmlElement> element;
	void on(const Ref<HtmlElement> &p_element, bool p_multiple, const String &p_accept) {
		asked++;
		element = p_element;
		multiple = p_multiple;
		accept = p_accept;
	}
};

static const char *FILE_PAGE = "<style>body{margin:0}input{position:absolute;left:0;top:0;margin:0}</style>";

TEST_CASE("[HtmlUI][FileInput] a page that connects file_dialog_requested gets the request and answers with set_files") {
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='f' type='file' multiple accept='.png,image/*'>");
	FileAsk ask;
	view->connect("file_dialog_requested", callable_mp(&ask, &FileAsk::on));
	Log log;
	Ref<HtmlElement> f = el(view, "f");
	f->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	f->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	click_at(view, Vector2(20, 8)); // the button
	CHECK(ask.asked == 1);
	CHECK(ask.element == f);
	CHECK(ask.multiple);
	CHECK(ask.accept == ".png,image/*");
	press(view, Key::ENTER); // not focused yet? the click focused it
	CHECK(ask.asked == 2);
	PackedStringArray paths;
	paths.push_back("/tmp/a.png");
	paths.push_back("/tmp/b.png");
	f->set_files(paths);
	view->update_now();
	CHECK(f->get_files() == paths);
	CHECK(log.log == Vector<String>({ "input", "change" }));
	// A disabled field asks for nothing.
	f->set_attribute("disabled", "");
	view->update_now();
	click_at(view, Vector2(20, 8));
	CHECK(ask.asked == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FileInput] files dropped on a file input: one file for a single field, any for `multiple`, none on a label or a disabled field") {
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='s' type='file'><input id='m' type='file' multiple accept='.png' style='top:40px'><input id='d' type='file' disabled style='top:80px'><label id='l' style='position:absolute;top:120px'>Pick <input id='h' type='file' hidden></label>");
	Log log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	s->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	const Vector<String> two = { "/tmp/a.txt", "/tmp/b.png" };
	const Vector<String> one = { "/tmp/a.txt" };
	FormControls &forms = view->get_forms();
	CHECK_FALSE(forms.drop_files(*view, s->get_node(), two)); // a single field refuses two
	CHECK(s->get_files().is_empty());
	CHECK(forms.drop_files(*view, s->get_node(), one));
	CHECK(s->get_files() == PackedStringArray({ "/tmp/a.txt" }));
	CHECK(log.log == Vector<String>({ "input", "change" }));
	// A drop on a part of the field (its button) counts as on the field.
	CHECK(forms.drop_files(*view, part_of(view, "s", "file-selector-button"), { "/tmp/other.txt" }));
	CHECK(s->get_files() == PackedStringArray({ "/tmp/other.txt" })); // it replaces what was there
	CHECK(forms.drop_files(*view, el(view, "m")->get_node(), two)); // `accept` does not filter a drop
	CHECK(el(view, "m")->get_files().size() == 2);
	CHECK_FALSE(forms.drop_files(*view, el(view, "d")->get_node(), one));
	CHECK_FALSE(forms.drop_files(*view, el(view, "l")->get_node(), one));
	CHECK(el(view, "h")->get_files().is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][FileInput][SaveFolder] file-mode and webkitdirectory make a save or a folder field, with their own words (task 644)") {
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='o' type='file'><input id='s' type='file' file-mode='save' style='top:40px'><input id='f' type='file' file-mode='folder' style='top:80px'><input id='w' type='file' webkitdirectory style='top:120px'><input id='x' type='file' file-mode='bogus' style='top:160px'>");
	// The text of an internal part is in its own text node, which get_text_content() leaves out.
	auto text = [&](const char *p_id, const char *p_part) {
		const Dom &dom = view->get_dom();
		String t;
		for (NodeId c = dom.get(part_of(view, p_id, p_part)).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_TEXT) {
				t += dom.get(c).text;
			}
		}
		return t;
	};
	CHECK(text("o", "file-selector-button") == "Choose File");
	CHECK(text("o", "file-label") == "No file chosen");
	CHECK(text("s", "file-selector-button") == "Save As");
	CHECK(text("s", "file-label") == "No file chosen");
	CHECK(text("f", "file-selector-button") == "Choose Folder");
	CHECK(text("f", "file-label") == "No folder chosen");
	CHECK(text("w", "file-selector-button") == "Choose Folder");
	CHECK(text("x", "file-selector-button") == "Choose File"); // an unknown mode is the default one
	// A folder is named by its last part, with or without the closing slash.
	view->get_forms().set_files(*view, el(view, "f")->get_node(), { "/home/me/saves/" }, true);
	view->get_forms().set_files(*view, el(view, "s")->get_node(), { "/home/me/saves/slot1.save" }, true);
	view->update_now();
	view->update_now();
	CHECK(text("f", "file-label") == "saves");
	CHECK(text("s", "file-label") == "slot1.save");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FileInput][SaveFolder] a sandboxed page is given no path outside its allowed roots, from a dialog, a drop or its own call (task 644)") {
	const String user_root = ProjectSettings::get_singleton()->globalize_path("user://w644_mods/a");
	const String page = String(FILE_PAGE) + "<input id='f' type='file' file-mode='folder'><input id='m' type='file' multiple style='top:40px'>";
	// The control: a page that is not sandboxed takes any path (so the refusals below are the sandbox's).
	{
		HtmlView *view = make_view(page);
		FormControls &forms = view->get_forms();
		CHECK(forms.drop_files(*view, el(view, "f")->get_node(), { "/etc/hosts" }));
		CHECK(el(view, "f")->get_files() == PackedStringArray({ "/etc/hosts" }));
		memdelete(view);
	}
	HtmlView *view = make_view(page);
	view->set_sandbox(true);
	view->set_allowed_roots(PackedStringArray({ "/tmp/w644_mod", "user://w644_mods/a" }));
	FormControls &forms = view->get_forms();
	Log log;
	Ref<HtmlElement> f = el(view, "f");
	Ref<HtmlElement> m = el(view, "m");
	f->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	// Outside every root: nothing is taken and nothing fires.
	forms.drop_files(*view, f->get_node(), { "/etc/hosts" });
	forms.files_chosen(view->get_instance_id(), f->get_node(), view->get_dom().get(f->get_node()).generation, { "/home/me/Documents" });
	f->set_files(PackedStringArray({ "/tmp/w644_other/x.png" }));
	m->set_files(PackedStringArray({ "/tmp/w644_mod/../secret.txt" })); // climbs out of the root
	m->set_files(PackedStringArray({ "relative.txt" })); // no base to say where it is
	m->set_files(PackedStringArray({ "/tmp/w644_mod_evil/x.txt" })); // a longer name is not inside the root
	CHECK(f->get_files().is_empty());
	CHECK(m->get_files().is_empty());
	CHECK(log.count("change") == 0);
	// Inside a root, as the file system names it or as the game wrote it: taken.
	f->set_files(PackedStringArray({ "/tmp/w644_mod/saves" }));
	CHECK(f->get_files() == PackedStringArray({ "/tmp/w644_mod/saves" }));
	CHECK(log.count("change") == 1);
	m->set_files(PackedStringArray({ user_root + "/one.txt", "/tmp/w644_mod/two.txt" }));
	CHECK(m->get_files().size() == 2);
	// One outside path among several is dropped, the others stay; the root's own folder is allowed.
	m->set_files(PackedStringArray({ "/tmp/w644_mod/ok.txt", "/etc/passwd" }));
	CHECK(m->get_files() == PackedStringArray({ "/tmp/w644_mod/ok.txt" }));
	f->set_files(PackedStringArray({ "/tmp/w644_mod" }));
	CHECK(f->get_files() == PackedStringArray({ "/tmp/w644_mod" }));
	// Clearing the field is always allowed.
	m->set_files(PackedStringArray());
	CHECK(m->get_files().is_empty());
	// A sandboxed page with no roots may be given no path at all.
	view->set_allowed_roots(PackedStringArray());
	f->set_files(PackedStringArray({ "/tmp/w644_mod/saves" }));
	CHECK(f->get_files() == PackedStringArray({ "/tmp/w644_mod" })); // unchanged
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][FileInput][SaveFolder] the dialog opens in the field's mode, in the first allowed root for a sandboxed page, and its answer is checked") {
	const String root_dir = OS::get_singleton()->get_temp_path(); // /tmp is no absolute path on Windows
	DirAccess::make_dir_recursive_absolute(root_dir + "/w644_mod");
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='o' type='file'><input id='s' type='file' file-mode='save' style='top:40px'><input id='f' type='file' webkitdirectory style='top:80px'>");
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(view);
	view->set_position(Vector2());
	view->set_size(Size2(400, 300));
	view->update_now();
	if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_NATIVE_DIALOG_FILE)) {
		// A native dialog answers to the display server: the scene's own dialog is the fallback this test looks at.
		root->remove_child(view);
		memdelete(view);
		return;
	}
	auto dialog_of = [&]() {
		FileDialog *found = nullptr;
		for (int i = 0; i < root->get_child_count(); i++) {
			FileDialog *d = Object::cast_to<FileDialog>(root->get_child(i));
			if (d && !d->is_queued_for_deletion()) {
				found = d;
			}
		}
		return found;
	};
	auto open_dialog = [&](const char *p_id, FileDialog::FileMode p_mode) {
		el(view, p_id)->get_files(); // (the element exists)
		const Rect2 r = el(view, p_id)->get_bounding_rect();
		click_at(view, r.position + Vector2(20, 8));
		FileDialog *d = dialog_of();
		REQUIRE(d != nullptr);
		CHECK(d->get_file_mode() == p_mode);
		return d;
	};
	FileDialog *d = open_dialog("o", FileDialog::FILE_MODE_OPEN_FILE);
	d->emit_signal("canceled");
	d->hide(); // one exclusive dialog at a time
	d = open_dialog("s", FileDialog::FILE_MODE_SAVE_FILE);
	d->emit_signal("file_selected", "/tmp/save_me.save");
	CHECK(el(view, "s")->get_files() == PackedStringArray({ "/tmp/save_me.save" }));
	d->hide();
	d = open_dialog("f", FileDialog::FILE_MODE_OPEN_DIR);
	d->emit_signal("dir_selected", "/tmp");
	CHECK(el(view, "f")->get_files() == PackedStringArray({ "/tmp" }));
	d->hide();
	// A sandboxed page: the dialog starts in the first root, and a path the player picks outside the roots is refused.
	view->set_sandbox(true);
	view->set_allowed_roots(PackedStringArray({ root_dir + "/w644_mod" }));
	d = open_dialog("s", FileDialog::FILE_MODE_SAVE_FILE);
	CHECK(d->get_current_dir() == root_dir + "/w644_mod");
	d->emit_signal("file_selected", "/tmp/elsewhere/x.save");
	d->hide();
	CHECK(el(view, "s")->get_files() == PackedStringArray({ "/tmp/save_me.save" })); // not replaced
	MessageQueue::get_singleton()->flush();
	root->remove_child(view);
	memdelete(view);
	DirAccess::remove_absolute(root_dir + "/w644_mod");
}

TEST_CASE("[SceneTree][HtmlUI][FileInput] files dropped on the window reach the field under the pointer") {
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='m' type='file' multiple>");
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(view);
	view->set_position(Vector2());
	view->set_size(Size2(400, 300));
	view->update_now();
	// The pointer is at the window's origin in a test, where the field is.
	PackedStringArray paths;
	paths.push_back("/tmp/x.txt");
	paths.push_back("/tmp/y.txt");
	view->gui_input(mouse_motion(Vector2(30, 10))); // the pointer is over the field (a test window has no pointer of its own)
	root->emit_signal("files_dropped", paths);
	CHECK(el(view, "m")->get_files() == paths);
	root->remove_child(view);
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Right to left (task 221): every new part sits at the end of the line, which is the left

TEST_CASE("[HtmlUI][Rtl] the search cancel button is at the left end of a right-to-left field, with the text pushed from it") {
	HtmlView *view = make_view(String(PAGE) + "<input id='a' type='search' value='abc' dir='rtl'>");
	const Rect2 host = el(view, "a")->get_bounding_rect();
	const Rect2 r = rect_of(view, part_of(view, "a", "search-cancel-button"));
	CHECK(r.position.x == doctest::Approx(host.position.x + 4.0f + 3.0f)); // border and padding, then the 3px of margin it has at the end
	memdelete(view);
}

TEST_CASE("[HtmlUI][Rtl] a resize corner is at the bottom left of a right-to-left box, mirrored, at the right of a left-to-right one") {
	HtmlView *view = make_view(String(RESIZE_PAGE) + "<div id='r' class='b' style='top:10px;overflow:auto;resize:both;direction:rtl'></div><div id='l' class='b' style='top:100px;overflow:auto;resize:both'></div>", Size2(600, 400));
	view->update_now();
	view->update_now();
	const Rect2 host = el(view, "r")->get_bounding_rect();
	const NodeId rz = part_of(view, "r", "resizer");
	CHECK(rect_of(view, rz).position.x == doctest::Approx(host.position.x + 2.0f)); // inside the 2px border, at the left
	CHECK(view->get_dom().has_attribute(rz, StringName("data-godot-rtl")));
	CHECK_FALSE(view->get_dom().has_attribute(part_of(view, "l", "resizer"), StringName("data-godot-rtl")));
	// Its drag still adds to the size as the pointer moves away from the opposite corner: to the left it grows a right-to-left box's width? No:
	// the box keeps its left edge in the page, so pulling the corner to the right makes it narrower.
	const Vector2 grab = rect_of(view, rz).get_center();
	view->gui_input(mouse_button(grab, true));
	view->gui_input(mouse_motion(grab + Vector2(-10, 15), true));
	view->gui_input(mouse_button(grab + Vector2(-10, 15), false));
	view->update_now();
	view->update_now();
	CHECK(el(view, "r")->get_bounding_rect().size.y == doctest::Approx(host.size.y + 15.0f));
	CHECK(el(view, "r")->get_bounding_rect().size.x == doctest::Approx(host.size.x + 10.0f)); // dragged left: wider
	memdelete(view);
}

TEST_CASE("[HtmlUI][Rtl] a right-to-left file input has its button at the right and the name before it") {
	HtmlView *view = make_view(String(FILE_PAGE) + "<input id='r' type='file' dir='rtl'><input id='l' type='file' style='top:40px'>");
	const NodeId rb = part_of(view, "r", "file-selector-button");
	const NodeId rl = part_of(view, "r", "file-label");
	CHECK(rect_of(view, rb).position.x > rect_of(view, rl).position.x);
	const NodeId lb = part_of(view, "l", "file-selector-button");
	const NodeId ll = part_of(view, "l", "file-label");
	CHECK(rect_of(view, lb).position.x < rect_of(view, ll).position.x);
	memdelete(view);
}

} // namespace TestHtmlUIFieldParts
