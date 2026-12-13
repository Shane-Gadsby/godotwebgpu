/**************************************************************************/
/*  test_html_ui_vertical_forms.h                                         */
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

#include "modules/html_ui/tests/test_html_ui_formparts.h"

// Form controls with a vertical writing mode (board task 360): the control is worked out in its own frame, as a horizontal one, and turned into the page's where it is
// drawn, hit and measured. Chrome 159 is the reference (parity fixtures form_vertical_*, the pixel look forms_vertical).

namespace TestHtmlUIVerticalForms {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

static BoxId box_of(HtmlView *p_view, const String &p_id) {
	const NodeId n = p_view->get_dom().get_element_by_id(StringName(p_id));
	REQUIRE(n != INVALID_NODE);
	HashMap<NodeId, BoxId>::ConstIterator it = p_view->get_layout_tree().node_to_box.find(n);
	REQUIRE(it);
	return it->value;
}

static HtmlView *vertical_view(const String &p_mode, const String &p_inner) {
	return make_view("<style>body{margin:0}.w{writing-mode:" + p_mode + ";width:300px;height:300px}.w input,.w textarea{inline-size:150px;margin:0}</style><div class='w'>" + p_inner + "</div>");
}

static int caret_of(HtmlView *p_view, const String &p_id) {
	return el(p_view, p_id)->get_selection_range().x;
}

TEST_CASE("[HtmlUI][VerticalForms] the arrow keys follow the page: along the line is up and down, across the lines left and right (Chrome 159)") {
	for (int round = 0; round < 2; round++) {
		const bool lr = round == 1;
		HtmlView *view = vertical_view(lr ? "vertical-lr" : "vertical-rl", "<input id='i' value='abcdef'>");
		Ref<HtmlElement> i = el(view, "i");
		i->focus();
		i->set_selection_range(3, 3);
		press(view, Key::DOWN);
		CHECK(caret_of(view, "i") == 4);
		press(view, Key::DOWN);
		CHECK(caret_of(view, "i") == 5);
		press(view, Key::UP);
		CHECK(caret_of(view, "i") == 4);
		// Across the lines: the next line is to the left in vertical-rl and to the right in vertical-lr; a one-line field goes to its end or start.
		press(view, lr ? Key::RIGHT : Key::LEFT);
		CHECK(caret_of(view, "i") == 6);
		press(view, lr ? Key::LEFT : Key::RIGHT);
		CHECK(caret_of(view, "i") == 0);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][VerticalForms] a click puts the caret where it landed along the line, which runs down the page") {
	HtmlView *view = vertical_view("vertical-rl", "<input id='i' value='abcdefghij'>");
	const Rect2 r = rect_of(view, el(view, "i")->get_node());
	CHECK(r.size.y > r.size.x); // the field is as long as it is wide in a horizontal page, turned
	el(view, "i")->focus();
	click_at(view, Vector2(r.position.x + r.size.x * 0.5f, r.position.y + 2.0f));
	CHECK(caret_of(view, "i") == 0);
	click_at(view, Vector2(r.position.x + r.size.x * 0.5f, r.position.y + r.size.y - 2.0f));
	CHECK(caret_of(view, "i") == 10);
	click_at(view, Vector2(r.position.x + r.size.x * 0.5f, r.position.y + 30.0f));
	CHECK(caret_of(view, "i") > 0);
	CHECK(caret_of(view, "i") < 10);
	// The text is on its side, a column down the page, from the top.
	const Box &b = view->get_layout_tree().boxes[box_of(view, "i")];
	REQUIRE(b.text_fragments.size() == 1);
	CHECK(b.text_fragments[0].flow == FRAME_RL);
	CHECK(b.text_fragments[0].baseline_x);
	CHECK(b.text_fragments[0].rect.size.y > b.text_fragments[0].rect.size.x);
	CHECK(b.text_fragments[0].rect.position.y <= r.position.y + 5.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] the caret is a bar across the line, and a selection a band across it, in the page's axes") {
	HtmlView *view = vertical_view("vertical-rl", "<input id='i' value='abcdef' style='caret-color:rgb(255,0,0)'>");
	Ref<HtmlElement> i = el(view, "i");
	i->focus();
	i->set_selection_range(3, 3);
	view->update_now();
	int caret_ops = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.color == Color(1, 0, 0, 1)) {
			caret_ops++;
			CHECK(op.shape.rect.size.y == 1.0f); // one pixel along the line
			CHECK(op.shape.rect.size.x > 10.0f); // a line's height across it
		}
	}
	CHECK(caret_ops == 1);
	i->set_selection_range(1, 4);
	view->update_now();
	int bands = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.color.b > 0.9f && op.color.r < 0.8f && op.color.g > 0.8f && op.color.a > 0.99f && op.shape.rect.size.y > 10.0f) {
			bands++; // the selection's colour
			CHECK(op.shape.rect.size.x > 10.0f); // a line's height
		}
	}
	CHECK(bands == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] typing, backspace and a textarea's lines work down the page") {
	HtmlView *view = vertical_view("vertical-lr", "<input id='i' value='ab'><textarea id='t' rows='3' style='inline-size:60px'>one two three four</textarea>");
	Ref<HtmlElement> i = el(view, "i");
	i->focus();
	i->set_selection_range(1, 1);
	type_chars(view, "xy");
	CHECK(i->get_value() == "axyb");
	press(view, Key::BACKSPACE);
	CHECK(i->get_value() == "axb");
	// The lines of a textarea stack across the page (to the right in vertical-lr) and wrap along it, at words.
	view->update_now();
	const Box &tb = view->get_layout_tree().boxes[box_of(view, "t")];
	REQUIRE(tb.text_fragments.size() >= 2);
	CHECK(tb.text_fragments[1].rect.position.x > tb.text_fragments[0].rect.position.x);
	CHECK(Math::abs(tb.text_fragments[1].rect.position.y - tb.text_fragments[0].rect.position.y) < 1.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] a vertical control is as long as a horizontal one is wide, and as wide as it is long") {
	HtmlView *hview = make_view("<style>body{margin:0}</style><input id='h'>");
	const Rect2 h = rect_of(hview, el(hview, "h")->get_node());
	HtmlView *vview = vertical_view("vertical-rl", "<input id='v' style='inline-size:auto'>");
	const Rect2 v = rect_of(vview, el(vview, "v")->get_node());
	CHECK(h.size.x == v.size.y);
	CHECK(h.size.y == v.size.x);
	memdelete(hview);
	memdelete(vview);
}

} // namespace TestHtmlUIVerticalForms
