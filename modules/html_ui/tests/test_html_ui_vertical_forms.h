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

#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/tests/test_html_ui_formparts.h"

// Form controls with a vertical writing mode (board task 360): the control is worked out in its own frame, as a horizontal one, and turned into the page's where it is
// drawn, hit and measured. Chrome 159 is the reference (parity fixtures form_vertical_*, the pixel look forms_vertical).

namespace TestHtmlUIVerticalForms {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

static BoxId box_of(HtmlView *p_view, const String &p_id) {
	const NodeId n = p_view->get_dom().get_element_by_id(StringName(p_id));
	REQUIRE(n != INVALID_NODE);
	NodeBoxMap::ConstIterator it = p_view->get_layout_tree().node_to_box.find(n);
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
		if (op.type == PAINT_BOX && op.color.b > 0.8f && op.color.r < 0.3f && op.color.g > 0.3f && op.color.g < 0.5f && op.color.a > 0.99f && op.shape.rect.size.y > 10.0f) {
			bands++; // the selection's colour (#3367d1 in a focused field)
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

TEST_CASE("[HtmlUI][VerticalForms] progress, meter, range and colour run down the page in a vertical page (Chrome 159 sizes them in logical terms)") {
	HtmlView *view = make_view("<style>body{margin:0}.w{writing-mode:vertical-rl;width:300px;height:300px}.w>*{margin:0}</style><div class='w'><input id='r' type='range'><progress id='p' value='3' max='10'></progress><meter id='m' value='0.5'></meter><input id='c' type='color'></div>");
	// Horizontal, a slider is 129 x 16, a progress bar 160 x 16, a meter 80 x 16 and a colour swatch 50 x 27: turned, each swaps.
	CHECK(rect_of(view, el(view, "r")->get_node()).size == Size2(16, 129));
	CHECK(rect_of(view, el(view, "p")->get_node()).size == Size2(16, 160));
	CHECK(rect_of(view, el(view, "m")->get_node()).size == Size2(16, 80));
	CHECK(rect_of(view, el(view, "c")->get_node()).size == Size2(27, 50));
	// The bar fills from the top: 30 % of the track's length, one pixel past the track at each end.
	const Rect2 bar = rect_of(view, part_of(view, "p", "progress-bar"));
	const Rect2 value = rect_of(view, part_of(view, "p", "progress-value"));
	CHECK(bar.size == Size2(8, 160));
	CHECK(value.size.y == doctest::Approx((bar.size.y - 2.0f) * 0.3f).epsilon(0.02));
	CHECK(value.position.y == doctest::Approx(bar.position.y).epsilon(0.5));
	// The bar is centred across the control: 4 px of the 16 on each side.
	const Rect2 pr = rect_of(view, el(view, "p")->get_node());
	CHECK(bar.position.x + bar.size.x * 0.5f + 1.0f == doctest::Approx(pr.position.x + pr.size.x * 0.5f + 1.0f).epsilon(0.5));
	memdelete(view);
	// vertical-lr: the same, from the same side
	HtmlView *lr = make_view("<style>body{margin:0}.w{writing-mode:vertical-lr;width:300px;height:300px}</style><div class='w'><progress id='p' value='3' max='10'></progress></div>");
	const Rect2 lbar = rect_of(lr, part_of(lr, "p", "progress-bar"));
	const Rect2 lpr = rect_of(lr, el(lr, "p")->get_node());
	CHECK(lbar.position.x + lbar.size.x * 0.5f == doctest::Approx(lpr.position.x + lpr.size.x * 0.5f).epsilon(0.5));
	memdelete(lr);
}

TEST_CASE("[HtmlUI][VerticalForms] a vertical slider moves along its track: the pointer by y, the arrow keys as Chrome 159 does") {
	struct Mode {
		const char *css;
		bool down; // the minimum is at the top
		int right; // what Right adds
	};
	const Mode modes[] = {
		{ "writing-mode:vertical-rl", true, 1 },
		{ "writing-mode:vertical-lr", true, 1 },
		{ "writing-mode:sideways-lr", false, -1 },
		{ "writing-mode:vertical-rl;direction:rtl", false, 1 },
	};
	for (const Mode &m : modes) {
		HtmlView *view = make_view(String("<style>body{margin:0}.w{width:300px;height:300px;") + m.css + "}.w input{margin:0}</style><div class='w'><input id='r' type='range' min='0' max='100' value='50'></div>");
		Ref<HtmlElement> r = el(view, "r");
		r->focus();
		auto key = [&](Key p_key) {
			r->set_value("50");
			press(view, p_key);
			return r->get_value().to_int() - 50;
		};
		CHECK_MESSAGE(key(Key::RIGHT) == m.right, m.css);
		CHECK_MESSAGE(key(Key::LEFT) == -m.right, m.css);
		CHECK_MESSAGE(key(Key::DOWN) == (m.down ? 1 : -1), m.css);
		CHECK_MESSAGE(key(Key::UP) == (m.down ? -1 : 1), m.css);
		// A press 20 % along the track, from its start, puts the thumb there.
		view->update_now();
		const Rect2 t = rect_of(view, part_of(view, "r", "slider-track"));
		const float along = t.position.y + t.size.y * (m.down ? 0.0f : 1.0f);
		const float sign = m.down ? 1.0f : -1.0f;
		click_at(view, Vector2(t.position.x + t.size.x * 0.5f, along + sign * (8.0f + 0.2f * (t.size.y - 16.0f))));
		CHECK_MESSAGE(r->get_value().to_int() == 20, m.css);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][VerticalForms] a vertical list box is sized in rows along the block axis, as Chrome's is") {
	HtmlView *view = make_view("<style>body{margin:0}.w{writing-mode:vertical-rl;width:300px;height:300px}select,option{line-height:20px}</style><div class='w'><select id='s' size='3'><option>One<option>Two<option>Three</select></div>");
	const Rect2 s = rect_of(view, el(view, "s")->get_node());
	// A row is as thick as a line and the 1 px under it (the padding at the block end; 2 px at each end of the line are the inline padding
	// and do not thicken it): 21 px, three of them and the list's border (Chrome 159: 53 px).
	const Rect2 o1 = rect_of(view, el(view, "s")->query_selector("option")->get_node());
	CHECK(o1.size.x == 21.0f);
	CHECK(s.size.x == doctest::Approx(3.0f * 21.0f + 2.0f).epsilon(0.01));
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] the spin buttons and the clear button are not drawn in a vertical field (Chrome 159 hides them, hovered or not)") {
	HtmlView *view = vertical_view("vertical-rl", "<input id='n' type='number' value='4'><input id='s' type='search' value='x'>");
	for (const char *id : { "n", "s" }) {
		Ref<HtmlElement> e = el(view, id);
		const Rect2 field = rect_of(view, e->get_node());
		// The one line of the field is all text: no part sits at its end.
		const NodeId host = e->get_node();
		for (NodeId c = view->get_dom().get(host).first_child; c != INVALID_NODE; c = view->get_dom().get(c).next_sibling) {
			const auto &cn = view->get_dom().get(c);
			if (cn.internal && cn.type == NODE_ELEMENT) {
				const Rect2 r = rect_of(view, c);
				CHECK_MESSAGE(r.size.x * r.size.y == 0.0f, String(cn.tag));
			}
		}
		CHECK(field.size.y > 0.0f);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] a vertical select's picker opens beside it, on the side its blocks stack towards") {
	for (int round = 0; round < 3; round++) {
		const char *mode = round == 0 ? "vertical-rl" : (round == 1 ? "vertical-lr" : "sideways-lr");
		HtmlView *view = make_view(String("<style>body{margin:0}.w{position:absolute;left:100px;top:100px;width:100px;height:150px;writing-mode:") + mode + "}select,::picker(select){appearance:base-select}</style><div class='w'><select id='s'><option>Apple<option>Banana<option>Cherry</select></div>");
		Ref<HtmlElement> s = el(view, "s");
		const Rect2 host = rect_of(view, s->get_node());
		click_at(view, host.position + host.size * 0.5f);
		view->update_now();
		view->update_now();
		const NodeId picker = part_of(view, "s", "picker");
		REQUIRE(picker != INVALID_NODE);
		const Rect2 pr = rect_of(view, picker);
		CHECK_MESSAGE(pr.size.x > 0.0f, mode);
		if (round == 0) {
			CHECK_MESSAGE(pr.position.x + pr.size.x == doctest::Approx(host.position.x).epsilon(0.01), mode); // the left of the select
		} else {
			CHECK_MESSAGE(pr.position.x == doctest::Approx(host.position.x + host.size.x).epsilon(0.01), mode); // its right
		}
		if (round == 2) {
			CHECK_MESSAGE(pr.position.y + pr.size.y == doctest::Approx(host.position.y + host.size.y).epsilon(0.01), mode); // the line starts at the bottom
		} else {
			CHECK_MESSAGE(pr.position.y == doctest::Approx(host.position.y).epsilon(0.01), mode);
		}
		CHECK_MESSAGE(pr.size.y >= host.size.y - 0.01f, mode);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][VerticalForms] a classic select's menu is horizontal and opens below the select, whatever the writing mode (Chrome's is a native menu)") {
	HtmlView *view = make_view("<style>body{margin:0}.w{position:absolute;left:100px;top:100px;width:100px;height:150px;writing-mode:vertical-rl}</style><div class='w'><select id='s'><option>Apple<option>Banana<option>Cherry</select></div>");
	Ref<HtmlElement> s = el(view, "s");
	const Rect2 host = rect_of(view, s->get_node());
	click_at(view, host.position + host.size * 0.5f);
	view->update_now();
	view->update_now();
	const NodeId picker = part_of(view, "s", "picker");
	REQUIRE(picker != INVALID_NODE);
	const Rect2 pr = rect_of(view, picker);
	CHECK(pr.position.y == doctest::Approx(host.position.y + host.size.y).epsilon(0.01)); // below the select
	CHECK(pr.size.x > pr.size.y * 0.9f); // wider than tall: three horizontal rows are not a column of them
	CHECK(view->get_dom().get(picker).type == NODE_ELEMENT);
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] a vertical field's upright characters use the font's vertical forms") {
	// A fallback face of this machine may have no `vert` forms: then both shapings are the same and there is nothing to tell apart.
	HtmlView *plain = make_view("<style>body{margin:0}input{font:20px 'Noto Sans CJK JP','Noto Sans CJK TC','Noto Sans JP',sans-serif;inline-size:150px}</style><div style='writing-mode:vertical-rl'><input id='i' value='&#x300c;&#x3042;&#x300d;' style='text-orientation:sideways'></div>");
	HtmlView *upright = make_view("<style>body{margin:0}input{font:20px 'Noto Sans CJK JP','Noto Sans CJK TC','Noto Sans JP',sans-serif;inline-size:150px}</style><div style='writing-mode:vertical-rl'><input id='i' value='&#x300c;&#x3042;&#x300d;'></div>");
	auto glyph_of = [](HtmlView *p_view, int p_which) {
		const BoxId b = box_of(p_view, "i");
		const Box &box = p_view->get_layout_tree().boxes[b];
		REQUIRE(box.text_fragments.size() >= 1);
		const Glyph *g = TS->shaped_text_get_glyphs(box.text_fragments[0].shaped);
		REQUIRE(TS->shaped_text_get_glyph_count(box.text_fragments[0].shaped) > p_which);
		return g[p_which].index;
	};
	// The bracket is the first glyph; the vertical form is a different glyph in a font that has one.
	RID shaped = TS->create_shaped_text();
	Ref<Font> f = FontResolver::resolve(*plain->get_layout_tree().boxes[box_of(plain, "i")].style);
	REQUIRE(f.is_valid());
	Dictionary vert;
	vert["vert"] = 1;
	TS->shaped_text_add_string(shaped, String::chr(0x300c), f->get_rids(), 20, vert, String());
	RID shaped_h = TS->create_shaped_text();
	TS->shaped_text_add_string(shaped_h, String::chr(0x300c), f->get_rids(), 20, Dictionary(), String());
	const bool font_has_vert = TS->shaped_text_get_glyph_count(shaped) > 0 && TS->shaped_text_get_glyph_count(shaped_h) > 0 && TS->shaped_text_get_glyphs(shaped)[0].index != TS->shaped_text_get_glyphs(shaped_h)[0].index;
	TS->free_rid(shaped);
	TS->free_rid(shaped_h);
	if (font_has_vert) {
		CHECK(glyph_of(upright, 0) != glyph_of(plain, 0));
	} else {
		WARN_MESSAGE(false, "no face with vertical forms for U+300C on this machine");
	}
	memdelete(plain);
	memdelete(upright);
}

TEST_CASE("[HtmlUI][VerticalForms] a control in a vertical div the page does not size is as long as a horizontal one is wide (the div is an orthogonal flow, laid out in its own frame)") {
	// Chrome 159 at 400 x 300: the div is 21 x 158 and the field in it the same; the field's own frame holds 158 x 21 until the page's maps are made,
	// and the maps are made before layout() returns, so a test reads the page's.
	HtmlView *view = make_view("<style>body{margin:0}</style><div id='d' style='writing-mode:vertical-rl'><input id='i' value='abc' style='font:inherit'></div>");
	view->update_now();
	const Rect2 d = rect_of(view, el(view, "d")->get_node());
	const Rect2 i = rect_of(view, el(view, "i")->get_node());
	CHECK(i.size.x == d.size.x);
	CHECK(i.size.y == d.size.y);
	CHECK(i.size.y > i.size.x);
	memdelete(view);
}

TEST_CASE("[HtmlUI][VerticalForms] CJK text in a vertical field stands upright on the central baseline; sideways modes and text-orientation: sideways keep it on its side") {
	struct Mode {
		const char *css;
		bool upright;
	};
	const Mode modes[] = {
		{ "writing-mode:vertical-rl", true },
		{ "writing-mode:vertical-lr", true },
		{ "writing-mode:vertical-rl;text-orientation:sideways", false },
		{ "writing-mode:sideways-rl", false },
		{ "writing-mode:sideways-lr", false },
	};
	for (const Mode &m : modes) {
		HtmlView *view = make_view(String("<style>body{margin:0}.w{width:300px;height:300px;") + m.css + "}.w input,.w textarea{margin:0;inline-size:150px}</style><div class='w'><input id='i' value='" + String::utf8("日本語abc") + "'><textarea id='t' rows='2' cols='6'>" + String::utf8("日本語の縦") + "</textarea></div>");
		for (const char *id : { "i", "t" }) {
			view->update_now();
			const Box &bx = view->get_layout_tree().boxes[box_of(view, id)];
			REQUIRE_MESSAGE(!bx.text_fragments.is_empty(), m.css);
			const TextFragment &f = bx.text_fragments[0];
			CHECK_MESSAGE(f.central == m.upright, m.css);
			CHECK_MESSAGE(f.flow != 0, m.css);
			if (m.upright) {
				// the central baseline is the middle of the line, the alphabetic one the half of ascent minus descent away from it
				CHECK_MESSAGE(f.baseline != f.alpha_baseline(), m.css);
				CHECK_MESSAGE(f.orientation == TEXT_ORIENTATION_MIXED, m.css);
				CHECK_MESSAGE(bx.text.begins_with(String::utf8("日本語")), m.css); // (the paint reads the characters from the box)
			}
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][VerticalForms] a date field in a vertical page is as long as a horizontal one is wide, and as wide as a line (Chrome 159)") {
	HtmlView *hview = make_view("<style>body{margin:0}</style><input id='h' type='date'>");
	const Rect2 h = rect_of(hview, el(hview, "h")->get_node());
	HtmlView *vview = make_view("<style>body{margin:0}.w{writing-mode:vertical-rl;width:300px;height:300px}</style><div class='w'><input id='v' type='date'></div>");
	const Rect2 v = rect_of(vview, el(vview, "v")->get_node());
	CHECK(v.size.y == doctest::Approx(h.size.x).epsilon(0.002));
	CHECK(Math::abs(v.size.x - h.size.y) < 1.0f); // (a font's line is rounded to whole pixels across the page only)
	// The fields run down the line, one after another: none stands beside another (that would make the field twice as wide).
	const NodeId first = part_of(vview, "v", "datetime-edit-month");
	const NodeId last = part_of(vview, "v", "datetime-edit-year");
	REQUIRE(first != INVALID_NODE);
	REQUIRE(last != INVALID_NODE);
	CHECK(rect_of(vview, first).position.x == doctest::Approx(rect_of(vview, last).position.x).epsilon(0.01));
	CHECK(rect_of(vview, last).position.y > rect_of(vview, first).position.y);
	memdelete(hview);
	memdelete(vview);
}

TEST_CASE("[HtmlUI][VerticalForms] a line breaks around an atomic inline by its parent's white-space, not the atomic's own (two time fields do not share a line that is too short)") {
	for (int round = 0; round < 2; round++) {
		const String css = round == 0 ? "width:100px" : "writing-mode:vertical-rl;height:100px;width:200px";
		HtmlView *view = make_view("<style>body{margin:0}</style><div style='" + css + "'><input id='a' type='time'><input id='b' type='time'></div>");
		const Rect2 a = rect_of(view, el(view, "a")->get_node());
		const Rect2 b = rect_of(view, el(view, "b")->get_node());
		if (round == 0) {
			CHECK(b.position.y >= a.position.y + a.size.y - 0.01f);
		} else {
			CHECK(b.position.x <= a.position.x - b.size.x + 0.01f); // the next line, to the left in vertical-rl
		}
		memdelete(view);
	}
}

} // namespace TestHtmlUIVerticalForms
