/**************************************************************************/
/*  test_html_ui_form_sync.h                                              */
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

#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// FormControls::sync_parts() looks at the controls whose attribute, text or state the DOM logged since it last ran, not at every
// control on the page, and starts over (scans them all) when a change can reach other controls or the tree changed.

namespace TestHtmlUIFormSync {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String sliders(int p_count) {
	String out;
	for (int i = 0; i < p_count; i++) {
		out += vformat("<input id='s%d' type='range' min='0' max='100' value='%d'>", i, i);
	}
	return out;
}

// The text of the part of p_host whose tag is -godot-pe-<p_name>, its style attribute when p_style, or null.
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

static String attr(HtmlView *p_view, NodeId p_node, const char *p_name) {
	const String *v = p_view->get_dom().get_attribute(p_node, StringName(p_name));
	return v ? *v : String();
}

static bool is_invalid(HtmlView *p_view, const String &p_id) {
	return (p_view->get_dom().get(p_view->get_dom().get_element_by_id(StringName(p_id))).state & STATE_INVALID) != 0;
}

TEST_CASE("[HtmlUI][Forms][Sync] a slider that moves is the only control looked at") {
	HtmlView *view = make_view("<div id='d'>x</div><form id='f'>" + sliders(20) + "<input id='t' type='text' required><select id='sel'><option>One<option selected>Two</select></form>");
	FormControls &forms = view->get_forms();
	const uint32_t incremental = forms.get_sync_incremental_count();

	view->get_element_by_id("s7")->set_attribute("value", "80");
	view->update_now();
	CHECK(forms.get_sync_incremental_count() == incremental + 1);
	CHECK(forms.get_sync_hosts() == 1);
	CHECK(attr(view, part_of(view, "s7", "slider-progress"), "style") == "flex-grow:0.8");
	CHECK(attr(view, part_of(view, "s8", "slider-progress"), "style") == "flex-grow:0.08");

	// Something outside every control: none of them is looked at.
	view->get_element_by_id("d")->set_attribute("class", "a");
	view->update_now();
	CHECK(forms.get_sync_incremental_count() == incremental + 2);
	CHECK(forms.get_sync_hosts() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms][Sync] a change that can reach other controls scans them all") {
	HtmlView *view = make_view("<form id='f'>" + sliders(5) + "<input id='t' type='text' required></form>");
	FormControls &forms = view->get_forms();
	const uint32_t full = forms.get_sync_full_count();

	// Insertion: the new slider has its parts after the update.
	view->get_element_by_id("f")->set_inner_html(sliders(5) + "<input id='n' type='range' value='50'><input id='t' type='text' required>");
	view->update_now();
	CHECK(forms.get_sync_full_count() > full);
	CHECK(part_of(view, "n", "slider-thumb") != INVALID_NODE);
	CHECK(attr(view, part_of(view, "n", "slider-progress"), "style") == "flex-grow:0.5");

	// An attribute that decides owner, group and kind.
	const uint32_t full2 = forms.get_sync_full_count();
	view->get_element_by_id("n")->set_attribute("type", "checkbox");
	view->update_now();
	CHECK(forms.get_sync_full_count() == full2 + 1);
	CHECK(part_of(view, "n", "slider-thumb") == INVALID_NODE);
	CHECK(part_of(view, "n", "checkmark") != INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms][Sync] option text and validity follow an incremental pass") {
	HtmlView *view = make_view("<input id='a' type='range'><form id='f'><input id='t' type='text' required><select id='sel'><option value='1'>One<option value='2' selected>Two</select></form>");
	FormControls &forms = view->get_forms();
	CHECK(is_invalid(view, "t"));
	CHECK((view->get_dom().get(view->get_dom().get_element_by_id("f")).state & STATE_INVALID) != 0);

	// A required text field filled in: it and the form turn valid, with one control looked at.
	view->get_element_by_id("t")->set_attribute("value", "hello");
	view->update_now();
	CHECK(!is_invalid(view, "t"));
	CHECK(!is_invalid(view, "f"));
	CHECK(forms.get_sync_hosts() == 1);

	// And empty again.
	view->get_element_by_id("t")->set_attribute("value", "");
	view->update_now();
	CHECK(is_invalid(view, "t"));
	CHECK(is_invalid(view, "f"));

	// The text of the selected option shows in the select.
	const NodeId text = view->get_dom().get_element_by_id("sel");
	NodeId option = view->get_dom().get(text).first_child;
	option = view->get_dom().get(option).next_sibling; // the second option
	REQUIRE(option != INVALID_NODE);
	const NodeId option_text = view->get_dom().get(option).first_child;
	view->get_dom().set_text(option_text, "Second");
	view->update_now();
	CHECK(forms.get_sync_hosts() == 1);
	const NodeId line = part_of(view, "sel", "select-line");
	REQUIRE(line != INVALID_NODE);
	const NodeId line_text = view->get_dom().get(line).first_child;
	REQUIRE(line_text != INVALID_NODE);
	CHECK(view->get_dom().get(line_text).text == "Second");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Forms][Sync] a radio changes what the other radios of its group are") {
	HtmlView *view = make_view("<form><input id='r1' type='radio' name='g' required><input id='r2' type='radio' name='g'></form>");
	CHECK(is_invalid(view, "r1"));
	CHECK(is_invalid(view, "r2"));

	// Checking one radio makes the whole group valid.
	view->get_element_by_id("r2")->set_checked(true);
	view->update_now();
	CHECK(!is_invalid(view, "r1"));
	CHECK(!is_invalid(view, "r2"));

	memdelete(view);
}

} // namespace TestHtmlUIFormSync
