/**************************************************************************/
/*  test_html_ui_forms.h                                                  */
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
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_view.h"

// Form controls (modules/html_ui/view/form_controls.cpp): text entry, checkboxes, radios, range, select, labels, forms.
// Driven through HtmlView::gui_input() the way a real keyboard and mouse reach it.

namespace TestHtmlUIForms {

using namespace HtmlUI;

struct Counter : public Object {
	Vector<String> log;
	int count(const String &p_type) const {
		int n = 0;
		for (const String &s : log) {
			n += s == p_type ? 1 : 0;
		}
		return n;
	}
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
	void on_prevent(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->prevent_default();
	}
};

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventKey> make_key(Key p_key, char32_t p_unicode = 0, bool p_shift = false, bool p_ctrl = false) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_unicode(p_unicode);
	k->set_pressed(true);
	k->set_shift_pressed(p_shift);
	k->set_command_or_control_autoremap(p_ctrl); // Cmd on macOS, as the text controls read their shortcuts
	return k;
}

static void press(HtmlView *p_view, Key p_key, bool p_shift = false, bool p_ctrl = false) {
	p_view->gui_input(make_key(p_key, 0, p_shift, p_ctrl));
}

static void type_text(HtmlView *p_view, const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		Key k = Key::NONE;
		if (c >= 'a' && c <= 'z') {
			k = (Key)((int)Key::A + (c - 'a'));
		} else if (c >= 'A' && c <= 'Z') {
			k = (Key)((int)Key::A + (c - 'A'));
		} else if (c >= '0' && c <= '9') {
			k = (Key)((int)Key::KEY_0 + (c - '0'));
		} else if (c == ' ') {
			k = Key::SPACE;
		}
		p_view->gui_input(make_key(k, c));
	}
}

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, bool p_pressed, bool p_double = false) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	mb->set_double_click(p_double);
	if (p_pressed) {
		mb->set_button_mask(MouseButtonMask::LEFT);
	}
	return mb;
}

static Ref<InputEventMouseMotion> mouse_motion(const Vector2 &p_pos, bool p_held) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	if (p_held) {
		mm->set_button_mask(MouseButtonMask::LEFT);
	}
	return mm;
}

static void click_at(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(mouse_button(p_pos, true));
	p_view->gui_input(mouse_button(p_pos, false));
}

static Ref<HtmlElement> el(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e;
}

// Whether a font was found to shape with: without one (a bare CI machine) the pointer tests have nothing to hit.
static bool has_shaped_text(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	const LayoutTree &tree = p_view->get_layout_tree();
	HashMap<NodeId, BoxId>::ConstIterator it = tree.node_to_box.find(e->get_node());
	return it && tree.boxes[it->value].paragraph.is_valid();
}

TEST_CASE("[HtmlUI][Forms] typing into a text input") {
	HtmlView *view = make_view("<input id='a' type='text'>");
	Counter log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("input", callable_mp(&log, &Counter::on).bind("input"));
	a->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	a->focus();
	type_text(view, "Hello");
	CHECK(a->get_value() == "Hello");
	CHECK(a->get_attribute("value") == "Hello"); // the DOM stays the source of truth
	CHECK(log.count("input") == 5);
	press(view, Key::BACKSPACE);
	CHECK(a->get_value() == "Hell");
	press(view, Key::HOME);
	press(view, Key::KEY_DELETE);
	CHECK(a->get_value() == "ell");
	// Typing goes in at the caret.
	press(view, Key::RIGHT);
	type_text(view, "X");
	CHECK(a->get_value() == "eXll");
	CHECK(a->get_selection_range() == Vector2i(2, 2));
	// `change` fires when the field loses focus with a changed value, not before.
	CHECK(log.count("change") == 0);
	a->blur();
	CHECK(log.count("change") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] caret movement, word jumps, Home and End") {
	HtmlView *view = make_view("<input id='a' value='one two  three'>");
	Ref<HtmlElement> a = el(view, "a");
	a->focus();
	press(view, Key::HOME);
	CHECK(a->get_selection_range() == Vector2i(0, 0));
	press(view, Key::RIGHT, false, true);
	CHECK(a->get_selection_range().y == 3); // the end of "one"
	press(view, Key::RIGHT, false, true);
	CHECK(a->get_selection_range().y == 7); // the end of "two", skipping the spaces
	press(view, Key::LEFT, false, true);
	CHECK(a->get_selection_range().y == 4); // the start of "two"
	press(view, Key::END);
	CHECK(a->get_selection_range().y == 14);
	press(view, Key::LEFT);
	CHECK(a->get_selection_range().y == 13);
	press(view, Key::HOME);
	press(view, Key::LEFT); // at the start: stays
	CHECK(a->get_selection_range().y == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] selection with shift, replacing it, select all and the clipboard") {
	HtmlView *view = make_view("<input id='a' value='abcdef'><input id='b' value=''>");
	Ref<HtmlElement> a = el(view, "a");
	Ref<HtmlElement> b = el(view, "b");
	a->focus();
	press(view, Key::HOME);
	press(view, Key::RIGHT, true);
	press(view, Key::RIGHT, true);
	CHECK(a->get_selection_range() == Vector2i(0, 2));
	CHECK(a->get_selected_text() == "ab");
	press(view, Key::RIGHT, true, true); // shift + ctrl: to the end of the word
	CHECK(a->get_selected_text() == "abcdef");
	// Typing replaces the selection.
	type_text(view, "Z");
	CHECK(a->get_value() == "Z");

	a->set_value("copy me");
	a->focus();
	press(view, Key::A, false, true);
	CHECK(a->get_selected_text() == "copy me");
	press(view, Key::C, false, true);
	press(view, Key::X, false, true);
	CHECK(a->get_value() == "");
	b->focus();
	press(view, Key::V, false, true);
	CHECK(b->get_value() == "copy me");
	press(view, Key::V, false, true);
	CHECK(b->get_value() == "copy mecopy me");
	// A selection is replaced by the paste.
	press(view, Key::HOME);
	press(view, Key::RIGHT, true);
	press(view, Key::RIGHT, true);
	press(view, Key::RIGHT, true);
	press(view, Key::RIGHT, true);
	press(view, Key::V, false, true);
	CHECK(b->get_value() == "copy me mecopy me");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] maxlength, readonly and disabled") {
	HtmlView *view = make_view("<input id='m' maxlength='4'><input id='r' readonly value='fixed'><input id='d' disabled value='off'><textarea id='t' maxlength='3'></textarea>");
	Ref<HtmlElement> m = el(view, "m");
	m->focus();
	type_text(view, "abcdefg");
	CHECK(m->get_value() == "abcd");
	// A paste is cut to the room that is left.
	press(view, Key::A, false, true);
	press(view, Key::C, false, true);
	press(view, Key::END);
	press(view, Key::BACKSPACE);
	press(view, Key::V, false, true);
	CHECK(m->get_value() == "abca"); // "abc" plus the one character that fits of the pasted "abcd"

	Ref<HtmlElement> r = el(view, "r");
	r->focus();
	type_text(view, "xyz");
	press(view, Key::BACKSPACE);
	CHECK(r->get_value() == "fixed");
	press(view, Key::A, false, true);
	CHECK(r->get_selected_text() == "fixed"); // selection and copy still work

	Ref<HtmlElement> d = el(view, "d");
	d->focus(); // disabled controls are not focusable
	CHECK(view->get_focused_element() != d);
	CHECK(view->get_focused_element() == r);

	Ref<HtmlElement> t = el(view, "t");
	t->focus();
	type_text(view, "abcdef");
	CHECK(t->get_value() == "abc");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] undo and redo") {
	HtmlView *view = make_view("<input id='a' value='base'>");
	Ref<HtmlElement> a = el(view, "a");
	a->focus();
	press(view, Key::END);
	type_text(view, "abc"); // one run of typing is one step
	CHECK(a->get_value() == "baseabc");
	press(view, Key::Z, false, true);
	CHECK(a->get_value() == "base");
	press(view, Key::Z, false, true); // nothing older
	CHECK(a->get_value() == "base");
	press(view, Key::Y, false, true);
	CHECK(a->get_value() == "baseabc");
	press(view, Key::BACKSPACE);
	press(view, Key::Z, false, true);
	CHECK(a->get_value() == "baseabc");
	press(view, Key::Z, true, true); // ctrl+shift+Z redoes too
	CHECK(a->get_value() == "baseab");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] textarea: newlines, caret lines and the value") {
	HtmlView *view = make_view("<textarea id='t' rows='4' cols='20'></textarea>");
	Ref<HtmlElement> t = el(view, "t");
	t->focus();
	type_text(view, "ab");
	press(view, Key::ENTER);
	type_text(view, "cd");
	CHECK(t->get_value() == "ab\ncd");
	press(view, Key::HOME);
	CHECK(t->get_selection_range() == Vector2i(3, 3)); // Home goes to the start of the line
	press(view, Key::END);
	CHECK(t->get_selection_range().y == 5);
	if (has_shaped_text(view, "t")) {
		press(view, Key::UP);
		CHECK(t->get_selection_range().y <= 2); // the first line
		press(view, Key::DOWN);
		CHECK(t->get_selection_range().y >= 3);
	}
	press(view, Key::HOME, false, true);
	CHECK(t->get_selection_range() == Vector2i(0, 0));
	press(view, Key::END, false, true);
	CHECK(t->get_selection_range().y == 5);
	// The value is its text content, and set_value replaces it.
	CHECK(t->get_text_content() == "ab\ncd");
	t->set_value("x\ny\nz");
	CHECK(t->get_value() == "x\ny\nz");
	memdelete(view);
}

// Task 257: a textarea does not wrap with white-space: pre or nowrap (as with wrap=off), and with text-overflow: ellipsis each line wider
// than the box is cut and followed by an ellipsis (a fragment of no text after the lines).
static int textarea_lines(const String &p_attrs, const String &p_style) {
	HtmlView *view = make_view("<style>body{margin:0} textarea{font:16px/20px sans-serif;width:150px;height:80px;padding:0;border:0;" + p_style + "}</style><textarea id='t' " + p_attrs + ">one two three four five six seven eight nine ten\nshort\nsecond long long long long line here</textarea>");
	int fragments = 0;
	for (const Box &b : view->get_layout_tree().boxes) {
		if (b.node == view->get_element_by_id("t")->get_node()) {
			fragments = b.text_fragments.size();
		}
	}
	memdelete(view);
	return fragments;
}

TEST_CASE("[HtmlUI][Forms] a textarea with white-space: pre does not wrap, and text-overflow cuts its long lines") {
	CHECK(textarea_lines("", "white-space:pre-wrap") > 3); // the default: the long lines wrap
	CHECK(textarea_lines("", "white-space:pre") == 3); // one fragment for each line of the value
	CHECK(textarea_lines("", "white-space:nowrap") == 3);
	CHECK(textarea_lines("wrap='off'", "") == 3);
	CHECK(textarea_lines("", "white-space:pre;text-overflow:ellipsis;overflow:hidden") == 5); // the lines, and an ellipsis for each of the two wider than the box
}

TEST_CASE("[HtmlUI][Forms] placeholder state follows the value") {
	HtmlView *view = make_view("<input id='a' placeholder='Name'><textarea id='t' placeholder='Notes'></textarea>");
	Ref<HtmlElement> a = el(view, "a");
	Ref<HtmlElement> t = el(view, "t");
	CHECK(a->matches(":placeholder-shown"));
	a->focus();
	type_text(view, "x");
	CHECK_FALSE(a->matches(":placeholder-shown"));
	press(view, Key::BACKSPACE);
	CHECK(a->matches(":placeholder-shown"));
	CHECK(t->matches(":placeholder-shown"));
	t->focus();
	type_text(view, "n");
	CHECK_FALSE(t->matches(":placeholder-shown"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] password and number fields") {
	HtmlView *view = make_view("<input id='p' type='password' value='secret'><input id='n' type='number' value='5' min='0' max='7' step='2'>");
	Ref<HtmlElement> p = el(view, "p");
	p->focus();
	press(view, Key::A, false, true);
	press(view, Key::C, false, true);
	press(view, Key::END);
	type_text(view, "!");
	CHECK(p->get_value() == "secret!");
	Ref<HtmlElement> n = el(view, "n");
	n->focus();
	press(view, Key::END);
	type_text(view, "ab9");
	CHECK(n->get_value() == "59"); // letters are not numbers
	n->set_value("5");
	press(view, Key::UP);
	CHECK(n->get_value() == "6"); // the next step above 5 (min 0, step 2)
	press(view, Key::UP);
	CHECK(n->get_value() == "6"); // 8 is above max: the largest valid step value, 6
	press(view, Key::DOWN);
	CHECK(n->get_value() == "4");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] checkbox toggling and the checked property") {
	HtmlView *view = make_view("<input id='c' type='checkbox'><input id='d' type='checkbox' checked>");
	Counter log;
	Ref<HtmlElement> c = el(view, "c");
	Ref<HtmlElement> d = el(view, "d");
	c->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	c->add_event_listener("input", callable_mp(&log, &Counter::on).bind("input"));
	CHECK_FALSE(c->is_checked());
	CHECK(d->is_checked());
	c->click();
	CHECK(c->is_checked());
	CHECK(c->matches(":checked"));
	c->focus();
	view->gui_input(make_key(Key::SPACE, ' '));
	CHECK_FALSE(c->is_checked());
	CHECK(log.count("change") == 2);
	CHECK(log.count("input") == 2);
	// By script: no events.
	c->set_checked(true);
	CHECK(c->is_checked());
	CHECK(c->has_attribute("checked"));
	c->set_checked(false);
	CHECK_FALSE(c->has_attribute("checked"));
	CHECK(log.count("change") == 2);
	CHECK(c->get_value() == "on");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] radio groups by name and form") {
	HtmlView *view = make_view(
			"<form id='f1'><input id='a1' type='radio' name='g' checked><input id='a2' type='radio' name='g'></form>"
			"<form id='f2'><input id='b1' type='radio' name='g' checked><input id='b2' type='radio' name='g'></form>"
			"<input id='c1' type='radio' name='h'><input id='c2' type='radio' name='h'>");
	Counter log;
	Ref<HtmlElement> a1 = el(view, "a1"), a2 = el(view, "a2"), b1 = el(view, "b1"), b2 = el(view, "b2"), c1 = el(view, "c1"), c2 = el(view, "c2");
	a2->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	a2->click();
	CHECK(a2->is_checked());
	CHECK_FALSE(a1->is_checked());
	CHECK(b1->is_checked()); // another form: another group
	CHECK(log.count("change") == 1);
	a2->click(); // already checked: nothing
	CHECK(log.count("change") == 1);
	c1->click();
	c2->click();
	CHECK_FALSE(c1->is_checked());
	CHECK(c2->is_checked());
	// Setting `checked` unchecks the rest of the group too.
	b2->set_checked(true);
	CHECK_FALSE(b1->is_checked());
	CHECK(a2->is_checked());
	// Arrow keys walk the group.
	a2->focus();
	press(view, Key::LEFT);
	CHECK(a1->is_checked());
	CHECK_FALSE(a2->is_checked());
	CHECK(view->get_focused_element() == a1);
	press(view, Key::DOWN);
	CHECK(a2->is_checked());
	press(view, Key::RIGHT); // wraps
	CHECK(a1->is_checked());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] range stepping, clamping and events") {
	HtmlView *view = make_view("<input id='r' type='range' min='10' max='20' step='2' value='14'><input id='d' type='range'>");
	Counter log;
	Ref<HtmlElement> r = el(view, "r");
	r->add_event_listener("input", callable_mp(&log, &Counter::on).bind("input"));
	r->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	CHECK(r->get_value() == "14");
	r->focus();
	press(view, Key::RIGHT);
	CHECK(r->get_value() == "16");
	press(view, Key::UP);
	CHECK(r->get_value() == "18");
	press(view, Key::DOWN);
	press(view, Key::LEFT);
	CHECK(r->get_value() == "14");
	press(view, Key::END);
	CHECK(r->get_value() == "20");
	press(view, Key::RIGHT); // already at max: no event
	CHECK(r->get_value() == "20");
	press(view, Key::HOME);
	CHECK(r->get_value() == "10");
	CHECK(log.count("input") == 6);
	CHECK(log.count("change") == 6);
	// A scripted value snaps to the step and stays inside the range.
	r->set_value("17");
	CHECK(r->get_value() == "18"); // nearest step from min
	r->set_value("99");
	CHECK(r->get_value() == "20");
	r->set_value("-5");
	CHECK(r->get_value() == "10");
	// The default value is the midpoint.
	Ref<HtmlElement> d = el(view, "d");
	CHECK(d->get_value() == "50");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] range with the mouse") {
	HtmlView *view = make_view("<input id='r' type='range' min='0' max='100' step='1' value='0' style='margin:0;width:116px'>");
	Counter log;
	Ref<HtmlElement> r = el(view, "r");
	r->add_event_listener("input", callable_mp(&log, &Counter::on).bind("input"));
	r->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	const Rect2 box = r->get_bounding_rect();
	// The thumb is 16 px wide: its centre runs from 8 px to width - 8 px.
	const float y = box.position.y + box.size.y * 0.5f;
	view->gui_input(mouse_button(Vector2(box.position.x + 58.0f, y), true));
	CHECK(r->get_value() == "50");
	view->gui_input(mouse_motion(Vector2(box.position.x + 58.0f + 25.0f, y), true));
	CHECK(r->get_value() == "75");
	view->gui_input(mouse_button(Vector2(box.position.x + 83.0f, y), false));
	CHECK(log.count("input") == 2);
	CHECK(log.count("change") == 1);
	view->gui_input(mouse_motion(Vector2(box.position.x + 20.0f, y), true)); // button already up: no drag
	CHECK(r->get_value() == "75");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] select value, options and events") {
	HtmlView *view = make_view("<select id='s'><option value='a'>Apple</option><option value='b' selected>Banana</option><option>Cherry</option></select>");
	Counter log;
	Ref<HtmlElement> s = el(view, "s");
	s->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	s->add_event_listener("input", callable_mp(&log, &Counter::on).bind("input"));
	CHECK(s->get_value() == "b");
	s->set_value("a");
	CHECK(s->get_value() == "a");
	CHECK(log.count("change") == 0); // by script: no events
	s->set_value("Cherry"); // an option without a value attribute has its text as the value
	CHECK(s->get_value() == "Cherry");
	s->set_value("nothing like it");
	CHECK(s->get_value() == "Cherry");
	// The keyboard changes it and tells the page.
	s->focus();
	press(view, Key::UP);
	CHECK(s->get_value() == "b");
	press(view, Key::HOME);
	CHECK(s->get_value() == "a");
	press(view, Key::DOWN);
	press(view, Key::DOWN);
	press(view, Key::DOWN); // at the last option: stays
	CHECK(s->get_value() == "Cherry");
	CHECK(log.count("change") == 4);
	CHECK(log.count("input") == 4);
	// Type-ahead.
	type_text(view, "a");
	CHECK(s->get_value() == "a");
	// Exactly one option carries `selected`.
	int selected = 0;
	for (Variant v : s->query_selector_all("option")) {
		Ref<HtmlElement> o = v;
		selected += o->has_attribute("selected") ? 1 : 0;
	}
	CHECK(selected == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] select skips disabled options, and the native API picks one") {
	HtmlView *view = make_view("<select id='s'><option value='1'>One</option><option value='2' disabled>Two</option><option value='3'>Three</option></select>");
	Ref<HtmlElement> s = el(view, "s");
	s->focus();
	press(view, Key::DOWN);
	CHECK(s->get_value() == "3");
	LocalVector<NodeId> options;
	FormControls::collect_options(view->get_dom(), s->get_node(), options);
	REQUIRE(options.size() == 3);
	CHECK(FormControls::option_label(view->get_dom(), options[1]) == "Two");
	CHECK(FormControls::selected_option(view->get_dom(), s->get_node()) == options[2]);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] label activation") {
	HtmlView *view = make_view(
			"<label id='l1' for='c'>Check <span id='in'>me</span></label><input id='c' type='checkbox'>"
			"<label id='l2'><input id='r' type='radio' name='x'> Radio</label>"
			"<label id='l3' for='t'>Text</label><input id='t'>"
			"<label id='l4'>Wrapped <textarea id='ta'></textarea></label>"
			"<label id='l5' for='off'>Disabled</label><input id='off' type='checkbox' disabled>");
	Ref<HtmlElement> c = el(view, "c");
	el(view, "l1")->click();
	CHECK(c->is_checked());
	el(view, "in")->click(); // a click inside the label counts
	CHECK_FALSE(c->is_checked());
	el(view, "l2")->click();
	CHECK(el(view, "r")->is_checked());
	el(view, "l3")->click();
	CHECK(view->get_focused_element() == el(view, "t"));
	el(view, "l4")->click();
	CHECK(view->get_focused_element() == el(view, "ta"));
	el(view, "l5")->click();
	CHECK_FALSE(el(view, "off")->is_checked());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] Enter submits the form and preventDefault is honoured") {
	HtmlView *view = make_view("<form id='f'><input id='a' name='a'><button id='go'>Go</button></form><form id='g'><input id='x'><input id='y'></form>");
	Counter log;
	Ref<HtmlElement> f = el(view, "f");
	f->add_event_listener("submit", callable_mp(&log, &Counter::on).bind("submit"));
	Ref<HtmlElement> a = el(view, "a");
	a->focus();
	type_text(view, "hi");
	press(view, Key::ENTER);
	CHECK(log.count("submit") == 1); // the default button was clicked, which submits
	// A listener can cancel it; the page decides what submitting means.
	Counter cancel;
	f->add_event_listener("submit", callable_mp(&cancel, &Counter::on_prevent).bind("submit"));
	press(view, Key::ENTER);
	CHECK(cancel.count("submit") == 1);
	CHECK(log.count("submit") == 2);
	// No submit button and two text fields: Enter does nothing (implicit submission is blocked).
	Counter other;
	el(view, "g")->add_event_listener("submit", callable_mp(&other, &Counter::on).bind("submit"));
	el(view, "x")->focus();
	press(view, Key::ENTER);
	CHECK(other.count("submit") == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] a form with one text field submits on Enter without a button") {
	HtmlView *view = make_view("<form id='f'><input id='a'></form>");
	Counter log;
	el(view, "f")->add_event_listener("submit", callable_mp(&log, &Counter::on).bind("submit"));
	el(view, "a")->focus();
	type_text(view, "q");
	press(view, Key::ENTER);
	CHECK(log.count("submit") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] Enter commits a changed value once") {
	HtmlView *view = make_view("<input id='a'>");
	Counter log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("change", callable_mp(&log, &Counter::on).bind("change"));
	a->focus();
	type_text(view, "x");
	press(view, Key::ENTER);
	press(view, Key::ENTER);
	CHECK(log.count("change") == 1);
	a->blur();
	CHECK(log.count("change") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] shaping: fragments, caret and scroll in a narrow field") {
	HtmlView *view = make_view("<input id='a' style='width:60px' value='a long value that does not fit'>");
	if (!has_shaped_text(view, "a")) {
		MESSAGE("no font available here: skipping the shaping checks");
		memdelete(view);
		return;
	}
	Ref<HtmlElement> a = el(view, "a");
	const Rect2 box = a->get_bounding_rect();
	a->focus();
	press(view, Key::END);
	view->update_now();
	const LayoutTree &tree = view->get_layout_tree();
	const Box &b = tree.boxes[tree.node_to_box[a->get_node()]];
	REQUIRE(b.text_fragments.size() == 1);
	// With the caret at the end the text has scrolled left so the caret is inside the box.
	const Rect2 frag = b.text_fragments[0].rect;
	CHECK(frag.position.x < b.content_rect().position.x);
	CHECK(frag.position.x + frag.size.x >= b.content_rect().position.x + b.content_rect().size.x - 2.0f);
	press(view, Key::HOME);
	view->update_now();
	const Box &b2 = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[a->get_node()]];
	CHECK(Math::is_equal_approx(b2.text_fragments[0].rect.position.x, b2.content_rect().position.x));
	// The display list draws the text, clipped to the content box.
	int clips = 0, texts = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		clips += (op.type == PAINT_PUSH_CLIP && op.box == view->get_layout_tree().node_to_box[a->get_node()]) ? 1 : 0;
		texts += (op.type == PAINT_TEXT && op.box == view->get_layout_tree().node_to_box[a->get_node()]) ? 1 : 0;
	}
	CHECK(clips >= 1);
	CHECK(texts == 1);
	(void)box;
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] clicking places the caret and dragging selects") {
	HtmlView *view = make_view("<input id='a' style='width:200px;margin:0' value='abcdefghij'>");
	if (!has_shaped_text(view, "a")) {
		MESSAGE("no font available here: skipping the pointer checks");
		memdelete(view);
		return;
	}
	Ref<HtmlElement> a = el(view, "a");
	const Rect2 box = a->get_bounding_rect();
	const float y = box.position.y + box.size.y * 0.5f;
	// Far left: before the first character. Far right of the text: after the last.
	click_at(view, Vector2(box.position.x + 1.0f, y));
	CHECK(view->get_focused_element() == a);
	CHECK(a->get_selection_range() == Vector2i(0, 0));
	click_at(view, Vector2(box.position.x + box.size.x - 2.0f, y));
	CHECK(a->get_selection_range() == Vector2i(10, 10));
	// Drag from the start to the middle.
	view->gui_input(mouse_button(Vector2(box.position.x + 4.0f, y), true));
	view->gui_input(mouse_motion(Vector2(box.position.x + 40.0f, y), true));
	view->gui_input(mouse_button(Vector2(box.position.x + 40.0f, y), false));
	const Vector2i sel = a->get_selection_range();
	CHECK(sel.x == 0);
	CHECK(sel.y > 0);
	CHECK(sel.y < 10);
	CHECK(a->get_selected_text() == a->get_value().substr(0, sel.y));
	// A double click selects the word.
	a->set_value("one two");
	view->update_now();
	view->gui_input(mouse_button(Vector2(box.position.x + 4.0f, y), true, true));
	view->gui_input(mouse_button(Vector2(box.position.x + 4.0f, y), false));
	CHECK(a->get_selected_text() == "one");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] painting: checked boxes, range thumb, progress and select arrow produce ops") {
	HtmlView *view = make_view("<input id='c' type='checkbox' checked><input id='r' type='range'><progress id='p' value='3' max='4'></progress><select id='s'><option>One</option></select><input id='b' type='submit' value='Go'>");
	// The controls are drawn from parts (view/form_parts.cpp), which are boxes of their own: the ops of a control are the boxes
	// painted inside its border box (a background op carries no box id, so they are found by where they are).
	auto ops_for = [&](const String &p_id) {
		const Rect2 area = el(view, p_id)->get_bounding_rect().grow(1.0f);
		int n = 0;
		for (const PaintOp &op : view->get_display_list().ops) {
			n += op.type == PAINT_BOX && area.encloses(op.shape.rect) ? 1 : 0;
		}
		return n;
	};
	CHECK(ops_for("c") >= 2); // the frame and the check mark
	CHECK(ops_for("r") >= 3); // track, filled part, thumb
	CHECK(ops_for("p") >= 2); // track and bar
	CHECK(ops_for("s") >= 1); // the arrow
	// Changing the checked state repaints with fewer ops.
	const int before = ops_for("c");
	el(view, "c")->set_checked(false);
	view->update_now();
	CHECK(ops_for("c") < before);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] ::placeholder and ::selection styles reach the painted ops") {
	HtmlView *view = make_view("<input id='p' placeholder='hint' style='width:120px'><input id='s' value='select me' style='width:120px'>");
	if (!has_shaped_text(view, "p")) {
		MESSAGE("no font available here: skipping");
		memdelete(view);
		return;
	}
	view->add_stylesheet_string("input::placeholder { color: #ff0000 } input::selection { background-color: #00ff00 }");
	view->update_now();
	Ref<HtmlElement> p = el(view, "p"), s = el(view, "s");
	const LayoutTree &tree = view->get_layout_tree();
	const BoxId pb = tree.node_to_box[p->get_node()], sb = tree.node_to_box[s->get_node()];
	bool placeholder_red = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_TEXT && op.box == pb && op.color == Color(1, 0, 0)) {
			placeholder_red = true;
		}
	}
	CHECK(placeholder_red);
	s->focus();
	s->set_selection_range(0, 6);
	view->update_now();
	bool selection_green = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.box == sb && op.color == Color(0, 1, 0)) {
			selection_green = true;
		}
	}
	CHECK(selection_green);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] button states: disabled and active come from the style sheet") {
	// A bare :active matches links only in quirks mode, so this page has a doctype.
	HtmlView *view = make_view("<!DOCTYPE html><button id='b'>Go</button><button id='d' disabled>No</button><input id='s' type='submit' value='Send'>");
	Counter log;
	Ref<HtmlElement> b = el(view, "b"), d = el(view, "d");
	b->add_event_listener("click", callable_mp(&log, &Counter::on).bind("b"));
	d->add_event_listener("click", callable_mp(&log, &Counter::on).bind("d"));
	CHECK(b->get_computed_style("background-color") == "rgb(239, 239, 239)");
	// The native look's fill of a disabled button (Chrome's theme paints #eee under the wash-out); the text colour is the UA rule's.
	CHECK(d->get_computed_style("background-color") == "rgb(238, 238, 238)");
	CHECK(d->get_computed_style("color") == "rgba(16, 16, 16, 0.3)");
	d->click(); // a disabled button gets no click
	CHECK(log.count("d") == 0);
	// :active while the button is held.
	const Rect2 r = b->get_bounding_rect();
	view->gui_input(mouse_button(r.get_center(), true));
	CHECK(b->matches(":active"));
	CHECK(b->get_computed_style("background-color") == "rgb(245, 245, 245)"); // the native fill of a pressed button
	view->gui_input(mouse_button(r.get_center(), false));
	CHECK_FALSE(b->matches(":active"));
	CHECK(log.count("b") == 1);
	CHECK(b->get_computed_style("background-color") == "rgb(229, 229, 229)"); // released with the pointer still over it: hovered
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms] value survives layout and is exposed on the handle") {
	HtmlView *view = make_view("<input id='a' value='start'><div id='d' style='width:10px'></div>");
	Ref<HtmlElement> a = el(view, "a");
	CHECK(a->get_value() == "start");
	a->set_value("changed");
	view->get_element_by_id("d")->set_style("width", "50px"); // forces a new layout
	view->update_now();
	CHECK(a->get_value() == "changed");
	CHECK(a->get_attribute("value") == "changed");
	// Removing a focused field forgets its editing state without crashing.
	a->focus();
	type_text(view, "!");
	a->remove();
	view->update_now();
	memdelete(view);
}

static RID paragraph_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	const LayoutTree &tree = p_view->get_layout_tree();
	HashMap<NodeId, BoxId>::ConstIterator it = tree.node_to_box.find(e->get_node());
	return it ? tree.boxes[it->value].paragraph : RID();
}

TEST_CASE("[HtmlUI][Forms] a layout that moves a text control does not shape it again, one that changes its font does") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0} input{font-size:16px}</style><div id='pad' style='height:10px'></div><input id='i' value='hello'><button id='b'>Go</button>");
	view->update_now();
	view->process_frame_for_test(0.0);
	if (!has_shaped_text(view, "i")) {
		memdelete(view);
		return; // no font to shape with
	}
	const RID input_before = paragraph_of(view, "i");
	const RID button_before = paragraph_of(view, "b");
	const uint32_t layouts = view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts;
	// Both controls move (a layout runs); neither is shaped again.
	view->get_element_by_id("pad")->set_style("height", "40px");
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK(view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts > layouts);
	CHECK(paragraph_of(view, "i") == input_before);
	CHECK(paragraph_of(view, "b") == button_before);
	// A bigger font is shaped again, and the text is wider.
	const float width_before = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("i")->get_node()]].text_fragments[0].rect.size.x;
	view->get_element_by_id("i")->set_style("font-size", "32px");
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK(paragraph_of(view, "i") != input_before);
	const float width_after = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("i")->get_node()]].text_fragments[0].rect.size.x;
	CHECK(width_after > width_before * 1.5f);
	// The text typed into it is shaped again too.
	const RID before_typing = paragraph_of(view, "i");
	view->get_element_by_id("i")->set_value("hello world");
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK(paragraph_of(view, "i") != before_typing);
	memdelete(view);
}

} // namespace TestHtmlUIForms
