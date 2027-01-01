/**************************************************************************/
/*  test_html_ui_form_cost.h                                              */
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
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 726 (form controls: no whole-page rescan, no rebuild per caret blink). Each case counts the work the form layer does for one
// thing a user does or a script does, and says what it must come to: a caret blink touches no validity and no accessibility tree and
// rebuilds no text control, a change away from every control does not scan the page, the text of the control you type into is the
// only one worked out again, a `pattern` is compiled once and a radio group is looked up, not searched for.

namespace TestHtmlUIFormCost {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 600));
	view->get_forms().set_caret_blink_enabled(true);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventKey> key(Key p_key, char32_t p_unicode) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_unicode(p_unicode);
	k->set_pressed(true);
	return k;
}

// One lower case letter at a time, with an update after each, as a user types.
static void type_letters(HtmlView *p_view, int p_count) {
	for (int i = 0; i < p_count; i++) {
		const char32_t c = U'a' + (i % 26);
		p_view->gui_input(key((Key)((int)Key::A + (c - U'a')), c));
		p_view->update_now();
	}
}

static String text_inputs(int p_count) {
	String out;
	for (int i = 0; i < p_count; i++) {
		out += vformat("<input id='t%d' type='text' value='field %d' placeholder='p%d'>", i, i, i);
	}
	return out;
}

// How many boxes of colour p_color the display list holds (the caret of the field is one of them when it is drawn).
static int boxes_of_color(HtmlView *p_view, const Color &p_color) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += (op.type == PAINT_BOX && op.color == p_color) ? 1 : 0;
	}
	return n;
}

static bool has_text_server() {
	return TextServerManager::get_singleton() && TextServerManager::get_singleton()->get_primary_interface().is_valid();
}

TEST_CASE("[HtmlUI][FormCost] a blinking caret repaints and does no validity, accessibility or text work") {
	HtmlView *view = make_view("<style>#a{caret-color:rgb(255,0,0)}</style><form id='f'>" + text_inputs(20) + "<input id='a' type='text' required pattern='[a-z]+' value='abc'></form>");
	FormControls &forms = view->get_forms();
	view->get_element_by_id("a")->focus();
	view->get_accessibility(); // (made now, so the marks counted below are the ones a view with a screen reader gets: task 727 makes it on first use)
	view->process_frame_for_test(0.016);
	const Color red(1, 0, 0, 1);
	const bool shaped = has_text_server();

	const uint32_t validity = forms.get_validity_refresh_count();
	const uint32_t builds = forms.get_text_build_count();
	const uint32_t marks = view->get_a11y_dirty_marks_for_test();
	const uint64_t lists = view->get_display_list_serial_for_test();
	int on = 0, off = 0;
	const int blinks = 20;
	for (int i = 0; i < blinks; i++) {
		view->process_frame_for_test(0.54); // one half period of the caret
		(boxes_of_color(view, red) > 0 ? on : off)++;
	}
	MESSAGE("blinks ", blinks, ": validity refreshes ", forms.get_validity_refresh_count() - validity, ", text builds ", forms.get_text_build_count() - builds, ", accessibility marks ", view->get_a11y_dirty_marks_for_test() - marks, ", display lists ", view->get_display_list_serial_for_test() - lists, ", caret shown ", on, " hidden ", off);
	// It still blinks: both phases were drawn, and the same number of times.
	CHECK(on == blinks / 2);
	CHECK(off == blinks / 2);
	CHECK(view->get_display_list_serial_for_test() - lists >= (uint64_t)blinks);
	CHECK(forms.get_validity_refresh_count() == validity);
	CHECK(view->get_a11y_dirty_marks_for_test() == marks);
	if (shaped) {
		CHECK(forms.get_text_build_count() == builds);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormCost] a page with no control never scans for one, and a change away from them does not either") {
	String rows;
	for (int i = 0; i < 40; i++) {
		rows += vformat("<li>row %d</li>", i);
	}
	HtmlView *plain = make_view("<ul id='l'>" + rows + "</ul>");
	FormControls &pf = plain->get_forms();
	const uint32_t rescans = pf.get_rescan_count();
	const uint32_t full = pf.get_sync_full_count();
	for (int i = 0; i < 10; i++) {
		plain->get_element_by_id("l")->set_inner_html("<li>one</li>" + rows);
		plain->update_now();
	}
	MESSAGE("no controls, 10 list changes: rescans ", pf.get_rescan_count() - rescans, ", full syncs ", pf.get_sync_full_count() - full);
	CHECK(pf.get_rescan_count() == rescans);
	memdelete(plain);

	HtmlView *view = make_view("<ul id='l'>" + rows + "</ul><form id='f'>" + text_inputs(20) + "<input id='r' type='range' value='20'><select id='sel'><option>A<option selected>B</select></form><div id='far'></div>");
	FormControls &forms = view->get_forms();
	const uint32_t rescans2 = forms.get_rescan_count();
	const uint32_t full2 = forms.get_sync_full_count();
	const uint32_t hosts_before = forms.get_sync_hosts();
	(void)hosts_before;
	uint32_t hosts = 0;
	for (int i = 0; i < 10; i++) {
		view->get_element_by_id("l")->set_inner_html("<li>one</li>" + rows);
		view->update_now();
		hosts += forms.get_sync_hosts();
	}
	MESSAGE("22 controls, 10 list changes: rescans ", forms.get_rescan_count() - rescans2, ", full syncs ", forms.get_sync_full_count() - full2, ", hosts synced ", hosts);
	CHECK(forms.get_rescan_count() == rescans2);
	CHECK(forms.get_sync_full_count() == full2);
	CHECK(hosts == 0);

	// What does touch a control is still found. A control added far from the others gets its parts.
	view->get_element_by_id("far")->set_inner_html("<input id='n' type='range' value='50'>");
	view->update_now();
	CHECK(forms.get_sync_full_count() > full2);
	Dom &dom = view->get_dom();
	const NodeId n = dom.get_element_by_id("n");
	REQUIRE(n != INVALID_NODE);
	CHECK(dom.get(n).first_child != INVALID_NODE); // the slider's track, made by sync_parts()
	// An option added to a select is a change inside it.
	const uint32_t full3 = forms.get_sync_full_count();
	view->get_element_by_id("sel")->set_inner_html("<option>A<option>B<option selected>C");
	view->update_now();
	CHECK(forms.get_sync_full_count() > full3);
	// A control taken out and a form around controls put in.
	const uint32_t full4 = forms.get_sync_full_count();
	view->get_element_by_id("far")->set_inner_html("<form id='g'><input id='q' required></form>");
	view->update_now();
	CHECK(forms.get_sync_full_count() > full4);
	CHECK((dom.get(dom.get_element_by_id("q")).state & STATE_INVALID) != 0);
	CHECK((dom.get(dom.get_element_by_id("g")).state & STATE_INVALID) != 0);
	view->get_element_by_id("far")->set_inner_html("");
	view->update_now();
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormCost] typing works out the text of the control typed into, not of every control") {
	if (!has_text_server()) {
		return;
	}
	HtmlView *view = make_view(text_inputs(20));
	FormControls &forms = view->get_forms();
	Ref<HtmlElement> t3 = view->get_element_by_id("t3");
	t3->focus();
	view->update_now();
	const uint32_t builds = forms.get_text_build_count();
	const int chars = 10;
	type_letters(view, chars);
	MESSAGE("typing ", chars, " letters into 1 of 20 fields: text builds ", forms.get_text_build_count() - builds);
	CHECK(t3->get_value() == "field 3abcdefghij");
	CHECK(forms.get_text_build_count() - builds <= (uint32_t)(2 * chars));

	// What another control shows still follows its own attributes and its own state.
	Ref<HtmlElement> t7 = view->get_element_by_id("t7");
	t7->set_attribute("value", "");
	view->update_now();
	const LayoutTree &tree = view->get_layout_tree();
	const RID before = tree.boxes[tree.node_to_box[t7->get_node()]].paragraph;
	t7->set_attribute("placeholder", "something else");
	view->update_now();
	const LayoutTree &tree2 = view->get_layout_tree();
	const RID after = tree2.boxes[tree2.node_to_box[t7->get_node()]].paragraph;
	CHECK(before != after); // the placeholder was shaped again
	CHECK(tree2.boxes[tree2.node_to_box[t7->get_node()]].text_fragments.size() == 1);
	// A colour changed by a style rule reaches the caret and the text colours of a control that nothing else touched.
	const Rect2 wide = view->get_element_by_id("t5")->get_bounding_rect();
	view->get_element_by_id("t5")->set_style("width", "90px");
	view->update_now();
	const Rect2 narrow = view->get_element_by_id("t5")->get_bounding_rect();
	CHECK(narrow.size.x < wide.size.x);
	CHECK(view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("t5")->get_node()]].text_fragments.size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormCost] a pattern is compiled once and a radio group is looked up") {
	String radios;
	for (int i = 0; i < 20; i++) {
		radios += vformat("<input type='radio' name='g%d' value='%d'>", i % 5, i);
	}
	String filler;
	for (int i = 0; i < 100; i++) {
		filler += "<span>x</span>";
	}
	HtmlView *view = make_view("<form id='f'>" + radios + "<input id='p' type='text' pattern='[a-z]+[0-9]*' required>" + filler + "</form>");
	view->get_element_by_id("p")->focus();
	view->update_now();
	const uint64_t parses = FormControls::get_pattern_parse_count();
	const int chars = 20;
	type_letters(view, chars);
	MESSAGE("typing ", chars, " letters into a patterned field: pattern compiles ", FormControls::get_pattern_parse_count() - parses);
	CHECK(FormControls::get_pattern_parse_count() - parses <= 1);
	CHECK(view->get_element_by_id("p")->get_value().length() == chars);
	Dom &dom = view->get_dom();
	CHECK((dom.get(dom.get_element_by_id("p")).state & STATE_INVALID) == 0);

	// A change of a radio's name makes every control be looked at again: its group is found once, not once per unchecked radio.
	const uint64_t visits = FormControls::get_radio_visit_count();
	view->get_element_by_id("f")->set_inner_html(radios + "<input id='p' type='text'>" + filler);
	view->update_now();
	view->get_dom().get_element_by_id("f");
	const uint64_t visited = FormControls::get_radio_visit_count() - visits;
	MESSAGE("20 radios, ", dom.size(), " nodes, one scan of every control: nodes visited ", visited);
	CHECK(visited <= (uint64_t)dom.size() * 2);
	// The group still decides `required`: the second member of a group that has a required member counts as missing while none is checked.
	view->get_element_by_id("f")->set_inner_html("<input id='r1' type='radio' name='x' required><input id='r2' type='radio' name='x'><input id='r3' type='radio' name='y'>");
	view->update_now();
	CHECK((dom.get(dom.get_element_by_id("r1")).state & STATE_INVALID) != 0);
	CHECK((dom.get(dom.get_element_by_id("r2")).state & STATE_INVALID) != 0);
	CHECK((dom.get(dom.get_element_by_id("r3")).state & STATE_INVALID) == 0);
	view->get_element_by_id("r2")->set_attribute("checked", "");
	view->update_now();
	CHECK((dom.get(dom.get_element_by_id("r1")).state & STATE_INVALID) == 0);
	memdelete(view);
}

} // namespace TestHtmlUIFormCost
