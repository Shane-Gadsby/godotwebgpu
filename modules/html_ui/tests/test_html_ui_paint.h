/**************************************************************************/
/*  test_html_ui_paint.h                                                  */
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

#include "modules/html_ui/view/html_view.h"

namespace TestHtmlUIPaint {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint] text inside a stacking context, a transform or an overflow clip is still painted") {
	const char *wrappers[] = {
		"opacity:0.5",
		"transform:translateY(2px)",
		"position:relative;z-index:1",
		"overflow:hidden;border-radius:6px",
		"position:relative",
	};
	for (const char *w : wrappers) {
		HtmlView *view = make_view(String("<p><span style='") + w + "'>label</span></p><div style='" + w + "'>hello</div>");
		CHECK_MESSAGE(count_ops(view->get_display_list(), PAINT_TEXT) == 2, w);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] a border-only box has a transparent fill") {
	HtmlView *view = make_view("<div style='height:20px;border-bottom:1px solid red'></div>");
	int found = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.border_widths[2] > 0.0f) {
			found++;
			CHECK(op.color.a == doctest::Approx(0.0f));
		}
	}
	CHECK(found == 1);
	memdelete(view);
}

static String rows_html(int p_rows, const String &p_style) {
	String h;
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div style='height:20px;%s'>row %d</div>", p_style, i);
	}
	return h;
}

// The y of the top of every text fragment painted, sorted.
static Vector<int> text_tops(HtmlView *p_view, float p_from, float p_to) {
	Vector<int> tops;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_TEXT) {
			const float y = p_view->get_layout_tree().boxes[op.box].border_rect.position.y;
			if (y >= p_from && y < p_to) {
				tops.push_back((int)y);
			}
		}
	}
	tops.sort();
	return tops;
}

TEST_CASE("[HtmlUI][Paint] content-visibility: auto paints only what can be seen, and what it paints is what was painted without it") {
	HtmlView *plain = make_view(rows_html(300, ""));
	HtmlView *cv = make_view(rows_html(300, "content-visibility:auto"));
	CHECK(count_ops(plain->get_display_list(), PAINT_TEXT) == 300);
	CHECK(count_ops(cv->get_display_list(), PAINT_TEXT) < 40); // The 300 px view and a margin below it.
	for (float scroll : { 0.0f, 20.0f, 1000.0f, 3000.0f, 5700.0f }) {
		plain->set_scroll_offset(Vector2(0, scroll));
		cv->set_scroll_offset(Vector2(0, scroll));
		plain->update_now();
		cv->update_now();
		const Vector<int> want = text_tops(plain, scroll - 20.0f, scroll + 300.0f);
		const Vector<int> got = text_tops(cv, scroll - 20.0f, scroll + 300.0f);
		CHECK_MESSAGE(want.size() >= 15, "scroll ", scroll);
		CHECK_MESSAGE(got == want, "scroll ", scroll);
		CHECK_MESSAGE(count_ops(cv->get_display_list(), PAINT_TEXT) < 80, "scroll ", scroll);
	}
	memdelete(plain);
	memdelete(cv);
}

TEST_CASE("[HtmlUI][Paint] content-visibility: hidden paints the box and not its contents") {
	HtmlView *view = make_view("<div style='height:50px;background:red;content-visibility:hidden'>secret</div><p>shown</p>");
	CHECK(count_ops(view->get_display_list(), PAINT_TEXT) == 1);
	CHECK(count_ops(view->get_display_list(), PAINT_BOX) >= 1);
	CHECK(view->get_computed_style(view->query_selector("div"), "content-visibility") == "hidden");
	memdelete(view);
}

static HtmlView *make_digest_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->get_painter().set_record_digest(true); // Before the first paint: every node of the tree carries a digest.
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Paint] scrolling the document moves the layer and records no row item again") {
	// No text: the digest of a glyph holds the font's RID, which is not the same in two views.
	String html;
	for (int i = 0; i < 300; i++) {
		html += vformat("<div style='height:20px;border-bottom:1px solid #444;background:#%d%d%d'></div>", i % 10, (i / 3) % 10, (i / 7) % 10);
	}
	HtmlView *view = make_digest_view(html);
	view->set_scroll_offset(Vector2(0, 100));
	view->update_now();
	const int items = view->get_painter().count_items();
	CHECK(items > 0);
	view->set_scroll_offset(Vector2(0, 160));
	view->update_now();
	const CanvasPainter::Stats stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.created <= 2, "created ", stats.created); // At most the scroll bar thumb, which sits outside the layer.
	CHECK(stats.kept >= 1);
	CHECK(view->get_painter().count_items() == items);
	// Moved in place, it is what a fresh paint at that offset records.
	HtmlView *fresh = make_digest_view(html);
	fresh->set_scroll_offset(Vector2(0, 160));
	fresh->update_now();
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	memdelete(view);
}

// Index of the first PAINT_BOX op with this fill colour, or -1.
static int find_box_op(const DisplayList &p_list, const Color &p_color) {
	for (int i = 0; i < p_list.ops.size(); i++) {
		const PaintOp &op = p_list.ops[i];
		if (op.type == PAINT_BOX && op.color.is_equal_approx(p_color)) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][Paint] an absolutely positioned child of a relative parent without overflow or z-index is painted over it") {
	const char *parents[] = {
		"position:relative;width:60px;height:60px;background:#333",
		"position:relative;width:60px;height:60px;background:#333;overflow:hidden",
		"position:relative;z-index:1;width:60px;height:60px;background:#333",
		"position:absolute;width:60px;height:60px;background:#333",
	};
	for (const char *parent : parents) {
		HtmlView *view = make_view(String("<div style='") + parent + "'><div style='position:absolute;top:10px;left:10px;width:20px;height:20px;background:#00ff00'></div></div>");
		const DisplayList &list = view->get_display_list();
		const int parent_op = find_box_op(list, Color(0.2f, 0.2f, 0.2f));
		const int child_op = find_box_op(list, Color(0, 1, 0));
		CHECK_MESSAGE(parent_op >= 0, parent);
		CHECK_MESSAGE(child_op >= 0, parent);
		CHECK_MESSAGE(child_op > parent_op, parent);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] descendants of a positioned box without a stacking context paint once and in z order with their owner's list") {
	// c is positioned (auto z): its positioned child d (z-index 2) sorts against c's sibling e (z-index 1) in the root context.
	HtmlView *view = make_view(
			"<div style='position:relative;width:100px;height:100px;background:#111111'>"
			"<div style='position:absolute;z-index:2;top:0;width:10px;height:10px;background:#00ff00'></div></div>"
			"<div style='position:absolute;z-index:1;top:0;left:50px;width:10px;height:10px;background:#0000ff'></div>");
	const DisplayList &list = view->get_display_list();
	int greens = 0;
	for (const PaintOp &op : list.ops) {
		greens += (op.type == PAINT_BOX && op.color.is_equal_approx(Color(0, 1, 0))) ? 1 : 0;
	}
	CHECK(greens == 1);
	CHECK(find_box_op(list, Color(0, 1, 0)) > find_box_op(list, Color(0, 0, 1)));
	memdelete(view);
}

// ---- Positioned boxes inside positioned boxes (board task 220, from the 199 benchmarks) ----

static int count_box_ops(const DisplayList &p_list, const Color &p_color) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += (op.type == PAINT_BOX && op.color.is_equal_approx(p_color)) ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint] an absolute box inside an absolute or relative parent paints both backgrounds, in every nesting") {
	const char *wrappers[] = {
		"",
		"<div style='position:absolute;left:5px;top:5px;width:150px;height:120px;background:#222222'>%s</div>",
		"<div style='position:relative;width:150px;height:120px;background:#222222'>%s</div>",
		"<div style='overflow:auto;width:150px;height:120px;background:#222222'><div style='position:relative'>%s</div></div>",
	};
	const char *parents[] = { "position:absolute", "position:relative", "position:absolute;z-index:3", "position:relative;opacity:0.9" };
	for (const char *wrapper : wrappers) {
		for (const char *parent : parents) {
			const String inner = String("<div style='") + parent + ";left:10px;top:10px;width:80px;height:70px;background:#333333'>" +
					"<div style='position:absolute;left:5px;top:5px;width:20px;height:20px;background:#00ff00'></div></div>";
			const String html = String(wrapper).is_empty() ? inner : vformat(String(wrapper), inner);
			HtmlView *view = make_view(html);
			const DisplayList &list = view->get_display_list();
			const String what = String(wrapper) + " / " + parent;
			CHECK_MESSAGE(count_box_ops(list, Color(0.2f, 0.2f, 0.2f)) == 1, what.utf8().get_data());
			CHECK_MESSAGE(count_box_ops(list, Color(0, 1, 0)) == 1, what.utf8().get_data());
			CHECK_MESSAGE(find_box_op(list, Color(0, 1, 0)) > find_box_op(list, Color(0.2f, 0.2f, 0.2f)), what.utf8().get_data());
			memdelete(view);
		}
	}
}

TEST_CASE("[HtmlUI][Paint] position:relative grid items inside an absolute grid are painted") {
	HtmlView *view = make_view(
			"<div style='position:absolute;left:10px;top:10px;display:grid;grid-template-columns:30px 30px;grid-template-rows:25px 25px;gap:4px;background:#333333'>"
			"<div style='position:relative;background:#ff0000'></div>"
			"<div style='position:relative;left:2px;background:#00ff00'></div>"
			"<div style='position:relative;top:2px;background:#0000ff'></div>"
			"<div style='position:relative;z-index:2;background:#ffff00'></div></div>");
	const DisplayList &list = view->get_display_list();
	const int grid = find_box_op(list, Color(0.2f, 0.2f, 0.2f));
	CHECK(grid >= 0);
	const Color items[4] = { Color(1, 0, 0), Color(0, 1, 0), Color(0, 0, 1), Color(1, 1, 0) };
	for (const Color &c : items) {
		const int op = find_box_op(list, c);
		CHECK_MESSAGE(op > grid, "a relative grid item is painted over the grid");
		CHECK(count_box_ops(list, c) == 1);
	}
	memdelete(view);
}

// ---- Collapsed table borders (board task 247) ----

static Vector<const PaintOp *> bordered_ops(const DisplayList &p_list) {
	Vector<const PaintOp *> found;
	for (const PaintOp &op : p_list.ops) {
		if (op.type == PAINT_BOX && (op.border_widths[0] > 0.0f || op.border_widths[1] > 0.0f || op.border_widths[2] > 0.0f || op.border_widths[3] > 0.0f)) {
			found.push_back(&op);
		}
	}
	return found;
}

TEST_CASE("[HtmlUI][Paint] a collapsed table draws each grid line once at its full width, over the cell backgrounds") {
	HtmlView *view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'>"
			"<tr><td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000;background:#00ff00'></td>"
			"<td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000;background:#00ff00'></td></tr>"
			"<tr><td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000;background:#00ff00'></td>"
			"<td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000;background:#00ff00'></td></tr></table>");
	const DisplayList &list = view->get_display_list();
	const Vector<const PaintOp *> lines = bordered_ops(list);
	// One top line per cell: the half borders the cells hold are not drawn one by one (that is a 0.5 px line, anti-aliased over
	// two rows of pixels).
	CHECK(lines.size() == 4);
	int last_bg = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BOX && list.ops[i].color.is_equal_approx(Color(0, 1, 0))) {
			last_bg = i;
		}
	}
	for (const PaintOp *op : lines) {
		CHECK(op->border_widths[0] == doctest::Approx(1.0f));
		CHECK(op->border_widths[1] == 0.0f);
		CHECK(op->border_widths[2] == 0.0f);
		CHECK(op->border_widths[3] == 0.0f);
		CHECK(op->color.a == doctest::Approx(0.0f));
		CHECK((op - list.ops.ptr()) > last_bg);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a collapsed line is drawn by the border that wins it: the widest, then hidden removes it") {
	HtmlView *view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'><tr>"
			"<td style='width:20px;height:10px;padding:0;border-right:1px solid #ff0000'></td>"
			"<td style='width:20px;height:10px;padding:0;border-left:3px solid #0000ff'></td></tr></table>");
	Vector<const PaintOp *> lines = bordered_ops(view->get_display_list());
	REQUIRE(lines.size() == 1);
	CHECK(lines[0]->border_widths[3] == doctest::Approx(3.0f));
	CHECK(lines[0]->border_colors[3].is_equal_approx(Color(0, 0, 1)));
	CHECK(lines[0]->border_widths[1] == 0.0f);
	memdelete(view);

	view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'><tr>"
			"<td style='width:20px;height:10px;padding:0;border-right:1px solid #ff0000'></td>"
			"<td style='width:20px;height:10px;padding:0;border-left:3px hidden #0000ff'></td></tr></table>");
	CHECK(bordered_ops(view->get_display_list()).size() == 0);
	memdelete(view);

	// Same width and style: a cell wins over the table, and the cell nearer the top left over the other.
	view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px;border:2px solid #ff0000'><tr>"
			"<td style='width:20px;height:10px;padding:0;border:2px solid #00ff00'></td>"
			"<td style='width:20px;height:10px;padding:0;border:2px solid #0000ff'></td></tr></table>");
	lines = bordered_ops(view->get_display_list());
	for (const PaintOp *op : lines) {
		for (int i = 0; i < 4; i++) {
			const bool table_line = op->border_widths[i] > 0.0f && op->border_colors[i].is_equal_approx(Color(1, 0, 0));
			CHECK_MESSAGE(!table_line, "the table loses to a cell of the same width");
		}
	}
	// The vertical lines left to right (a vertical segment is painted as a left border, as Blink does, whichever cell's border wins it):
	// the table's left edge is the first cell's, the shared line is the first cell's too, and the right edge is the second cell's.
	Vector<const PaintOp *> vertical;
	for (const PaintOp *op : lines) {
		if (op->border_widths[3] > 0.0f) {
			vertical.push_back(op);
		}
	}
	REQUIRE(vertical.size() == 3);
	for (int i = 0; i < 3; i++) { // ordered by x
		for (int j = i + 1; j < 3; j++) {
			if (vertical[j]->shape.rect.position.x < vertical[i]->shape.rect.position.x) {
				SWAP(vertical.write[i], vertical.write[j]);
			}
		}
	}
	CHECK(vertical[0]->border_colors[3].is_equal_approx(Color(0, 1, 0)));
	CHECK_MESSAGE(vertical[1]->border_colors[3].is_equal_approx(Color(0, 1, 0)), "the shared line is the first cell's");
	CHECK(vertical[2]->border_colors[3].is_equal_approx(Color(0, 0, 1)));
	memdelete(view);
}

// An inline box's outline (the focus ring of a link) was never painted: emit_own() is not run for inline boxes (task 218).
TEST_CASE("[HtmlUI][Paint] an inline box has an outline round each line it is on") {
	HtmlView *view = make_view("<body style='margin:0;width:90px'><p style='margin:0'>aa <span id='s' style='outline:2px solid red'>bb cc dd ee ff gg</span></p><a id='l' href='#'>x</a></body>");
	Vector<Rect2> rings;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_OUTLINE && view->get_layout_tree().boxes[op.box].node == view->get_element_by_id("s")->get_node()) {
			rings.push_back(op.shape.rect);
		}
	}
	CHECK(rings.size() >= 2); // the span wraps, a ring on each line
	for (const Rect2 &r : rings) {
		CHECK(r.size.x > 4.0f);
		CHECK(r.size.y > 4.0f);
	}
	// A link that has the keyboard focus gets the engine's ring, which is an outline of the UA stylesheet's.
	view->navigate_tab(false);
	view->update_now();
	CHECK((view->get_dom().get(view->get_element_by_id("l")->get_node()).state & STATE_FOCUS_VISIBLE) != 0);
	int ring_on_link = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if ((op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING) && view->get_layout_tree().boxes[op.box].node == view->get_element_by_id("l")->get_node()) {
			ring_on_link++;
		}
	}
	CHECK(ring_on_link >= 1);
	memdelete(view);
}

// The outer edge of the outline of `p_id`, as pixels outside its border box, and its width.
static Vector2 outline_reach_of(HtmlView *p_view, const String &p_id) {
	const NodeId node = p_view->get_element_by_id(p_id)->get_node();
	Vector2 reach(-1000, -1000);
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_OUTLINE && p_view->get_layout_tree().boxes[op.box].node == node) {
			const Rect2 border = p_view->get_layout_tree().boxes[op.box].border_rect;
			reach = Vector2((op.shape.rect.size.x - border.size.x) * 0.5f, op.border_widths[0]); // the last: the ring's contrast stroke is under it
		}
	}
	return reach;
}

// Chrome's ring (outline: auto) is 2px of colour whatever outline-width says, its outer edge at outline-offset + 1 less up to 1px of the
// box's thinnest border. The offsets are Chrome's: 0, 1 on a link, 2 on a check box. An author's outline sits at those (task 1024).
TEST_CASE("[HtmlUI][Paint] the focus ring and an author's focus outline lie where Chrome's do") {
	struct Case {
		const char *element;
		const char *css;
		const char *offset;
		float reach;
		float width;
	};
	const Case cases[] = {
		{ "<div id='a' tabindex='0'>d</div>", "", "0px", 1, 2 },
		{ "<div id='a' tabindex='0' style='border: 4px solid'>d</div>", "", "0px", 0, 2 },
		{ "<a id='a' href='#'>a</a>", "", "1px", 2, 2 },
		{ "<button id='a'>b</button>", "", "0px", 0, 2 },
		{ "<input id='a'>", "", "0px", 0, 2 },
		{ "<input id='a' type='checkbox'>", "", "2px", 3, 2 },
		{ "<button id='a'>b</button>", "#a:focus-visible { outline: 8px solid red }", "0px", 8, 8 },
		{ "<input id='a'>", "#a:focus { outline: 8px solid red }", "0px", 8, 8 },
		{ "<a id='a' href='#'>a</a>", "#a:focus-visible { outline: 8px solid red }", "1px", 9, 8 },
		{ "<input id='a' type='checkbox'>", "#a:focus-visible { outline: 8px solid red }", "2px", 10, 8 },
		{ "<button id='a'>b</button>", "#a:focus-visible { outline: 3px solid red; outline-offset: 5px }", "5px", 8, 3 },
		{ "<button id='a'>b</button>", "#a:focus-visible { outline-offset: 5px }", "5px", 5, 2 },
		{ "<div id='a' tabindex='0'>d</div>", "#a:focus-visible { outline-width: 12px }", "0px", 1, 2 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.element);
		CAPTURE(c.css);
		HtmlView *view = make_view(String("<style>") + c.css + "</style><body>" + c.element + "</body>");
		view->navigate_tab(false);
		view->update_now();
		CHECK(view->get_element_by_id("a")->get_computed_style("outline-offset") == c.offset);
		const Vector2 reach = outline_reach_of(view, "a");
		CHECK(reach.x == doctest::Approx(c.reach));
		CHECK(reach.y == doctest::Approx(c.width));
		memdelete(view);
	}
}
// Task 1029: the ring is two strokes, a contrast one 1px further out under the colour, rounded as Chrome rounds it; an author's solid
// outline round an unstyled native control has square corners, whatever the UA sheet rounds what the control draws with.
TEST_CASE("[HtmlUI][Paint] the focus ring's contrast stroke and the corners of outlines") {
	struct Case {
		const char *element;
		const char *css;
		int strokes;
		float radius; // of the outer edge of the colour stroke
	};
	const Case cases[] = {
		{ "<div id='a' tabindex='0'>d</div>", "", 2, 4 },
		{ "<a id='a' href='#'>a</a>", "", 2, 4 },
		{ "<button id='a'>b</button>", "", 2, 3 },
		{ "<input id='a'>", "", 2, 3 },
		{ "<textarea id='a'></textarea>", "", 2, 3 },
		{ "<input id='a' type='checkbox'>", "", 2, 3 },
		{ "<input id='a' type='checkbox' style='appearance: none; width: 20px; height: 20px'>", "", 2, 4 },
		{ "<input id='a' type='radio'>", "", 2, 7.5 },
		{ "<input id='a' type='range'>", "", 2, 4 },
		{ "<input id='a' type='checkbox' switch>", "", 2, 11 },
		{ "<select id='a'></select>", "", 2, 4 },
		{ "<button id='a' style='width: 60px; height: 40px; border-radius: 10px'>b</button>", "", 2, 11 },
		{ "<button id='a' style='width: 60px; height: 40px; border-radius: 10px'>b</button>", "#a:focus-visible { outline-offset: 4px }", 2, 15 },
		{ "<input id='a' style='border-radius: 1px'>", "", 2, 4 },
		{ "<button id='a'>b</button>", "#a:focus-visible { outline: 3px solid red }", 1, 0 },
		{ "<input id='a'>", "#a:focus-visible { outline: 3px solid red }", 1, 0 },
		{ "<input id='a' type='checkbox'>", "#a:focus-visible { outline: 3px solid red }", 1, 0 },
		{ "<input id='a' type='radio'>", "#a:focus-visible { outline: 3px solid red }", 1, 11.5 },
		{ "<button id='a' style='width: 60px; height: 40px; border-radius: 10px'>b</button>", "#a:focus-visible { outline: 3px solid red }", 1, 13 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.element);
		CAPTURE(c.css);
		HtmlView *view = make_view(String("<style>") + c.css + "</style><body>" + c.element + "</body>");
		view->navigate_tab(false);
		view->update_now();
		const NodeId node = view->get_element_by_id("a")->get_node();
		Vector<const PaintOp *> ops;
		for (const PaintOp &op : view->get_display_list().ops) {
			if (op.type == PAINT_OUTLINE && view->get_layout_tree().boxes[op.box].node == node) {
				ops.push_back(&op);
			}
		}
		REQUIRE(ops.size() == c.strokes);
		const PaintOp &colour = *ops[ops.size() - 1];
		CHECK(colour.shape.radii[0].x == doctest::Approx(c.radius));
		if (c.strokes == 2) {
			CHECK(ops[0]->border_colors[0] == Color(1, 1, 1));
			CHECK(ops[0]->shape.rect == colour.shape.rect.grow(1));
			CHECK(ops[0]->shape.radii[0] == colour.shape.radii[0]);
		}
		memdelete(view);
	}
	HtmlView *dark = make_view("<style>:root { color-scheme: dark }</style><body><div id='a' tabindex='0'>d</div></body>");
	dark->navigate_tab(false);
	dark->update_now();
	for (const PaintOp &op : dark->get_display_list().ops) {
		if (op.type == PAINT_OUTLINE) {
			CHECK(op.border_colors[0] == Color::from_rgba8(16, 16, 16));
			break;
		}
	}
	memdelete(dark);
}

// Task 586: `outline: none` (or 0) on a focused control removes the default focus ring, as in a browser: the ring is the UA stylesheet's own
// outline, and the painter added a second one whenever the outline was none.
static int outline_ops_of(HtmlView *p_view, const String &p_id) {
	int count = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if ((op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING) && p_view->get_layout_tree().boxes[op.box].node == p_view->get_element_by_id(p_id)->get_node()) {
			count++;
		}
	}
	return count;
}

TEST_CASE("[HtmlUI][Paint] outline: none and outline: 0 draw no focus ring; an unstyled control still gets the default one") {
	const char *rules[] = { "", "button:focus { outline: none }", "button:focus-visible { outline: 0 }", "button { outline: none }" };
	for (int i = 0; i < 4; i++) {
		HtmlView *view = make_view(String("<style>") + rules[i] + "</style><button id='b'>b</button>");
		view->navigate_tab(false);
		view->update_now();
		CHECK((view->get_dom().get(view->get_element_by_id("b")->get_node()).state & STATE_FOCUS_VISIBLE) != 0);
		if (i == 0) {
			CHECK(view->get_element_by_id("b")->get_computed_style("outline-style") == "auto");
			CHECK(outline_ops_of(view, "b") >= 1);
		} else {
			CHECK_MESSAGE(outline_ops_of(view, "b") == 0, rules[i]);
		}
		memdelete(view);
	}
}

// ---- Collapsed table borders per segment (board task 256) ----

TEST_CASE("[HtmlUI][Paint] a rowspan cell paints only the segments of its side that it wins") {
	// The cell on the left spans two rows with a 2 px right border; the cell beside its first row has a wider left border (4 px) and
	// wins that segment, the one beside the second row has a narrower one (1 px) and loses.
	HtmlView *view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'>"
			"<tr><td rowspan=2 style='width:20px;height:10px;padding:0;border-right:2px solid #ff0000'></td>"
			"<td style='width:20px;height:10px;padding:0;border-left:4px solid #0000ff'></td></tr>"
			"<tr><td style='width:20px;height:10px;padding:0;border-left:1px solid #00ff00'></td></tr></table>");
	Vector<const PaintOp *> lines = bordered_ops(view->get_display_list());
	const PaintOp *blue = nullptr;
	const PaintOp *red = nullptr;
	for (const PaintOp *op : lines) {
		REQUIRE(op->border_widths[3] > 0.0f); // every line here is vertical
		if (op->border_colors[3].is_equal_approx(Color(0, 0, 1))) {
			blue = op;
		} else if (op->border_colors[3].is_equal_approx(Color(1, 0, 0))) {
			red = op;
		} else {
			FAIL("the narrower border beside the second row must lose the segment");
		}
	}
	REQUIRE(lines.size() == 2);
	REQUIRE(blue != nullptr);
	REQUIRE(red != nullptr);
	CHECK(blue->border_widths[3] == doctest::Approx(4.0f));
	CHECK(red->border_widths[3] == doctest::Approx(2.0f));
	// The red line is the second row's segment alone, not the cell's whole two-row side.
	CHECK(red->shape.rect.position.y > blue->shape.rect.position.y);
	CHECK(red->shape.rect.size.y < 14.0f);
	CHECK(blue->shape.rect.size.y < 14.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a collapsed line is drawn in one piece to each column or row it runs along") {
	// A dashed top border on a cell spanning two columns: Blink fits the dashes to each column's segment, so there are two lines.
	HtmlView *view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'>"
			"<tr><td colspan=2 style='height:10px;padding:0;border-top:2px dashed #000000'></td></tr>"
			"<tr><td style='width:30px;height:10px;padding:0'></td><td style='width:40px;height:10px;padding:0'></td></tr></table>");
	Vector<const PaintOp *> lines = bordered_ops(view->get_display_list());
	REQUIRE(lines.size() == 2);
	for (const PaintOp *op : lines) {
		CHECK(op->border_styles[0] == BORDER_DASHED);
		CHECK(op->border_widths[0] == doctest::Approx(2.0f));
	}
	const PaintOp *a = lines[0]->shape.rect.position.x < lines[1]->shape.rect.position.x ? lines[0] : lines[1];
	const PaintOp *b = a == lines[0] ? lines[1] : lines[0];
	CHECK(a->shape.rect.size.x == doctest::Approx(30.0f));
	CHECK(b->shape.rect.size.x == doctest::Approx(40.0f));
	CHECK(a->shape.rect.position.x + a->shape.rect.size.x == doctest::Approx(b->shape.rect.position.x));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] where collapsed lines cross, the one that wins the joint runs through it") {
	// A 4 px vertical line meets a 1 px horizontal one: the vertical line is complete and the horizontal stops where it begins.
	HtmlView *view = make_view(
			"<table style='border-collapse:collapse;position:absolute;left:10px;top:10px'>"
			"<tr><td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000;border-right:4px solid #0000ff'></td>"
			"<td style='width:20px;height:10px;padding:0;border-top:1px solid #ff0000'></td></tr></table>");
	Vector<const PaintOp *> lines = bordered_ops(view->get_display_list());
	const PaintOp *vertical = nullptr;
	const PaintOp *first_top = nullptr;
	const PaintOp *second_top = nullptr;
	for (const PaintOp *op : lines) {
		if (op->border_widths[3] > 0.0f) {
			vertical = op;
		} else if (!first_top || op->shape.rect.position.x < first_top->shape.rect.position.x) {
			second_top = first_top;
			first_top = op;
		} else {
			second_top = op;
		}
	}
	REQUIRE(vertical != nullptr);
	REQUIRE(first_top != nullptr);
	REQUIRE(second_top != nullptr);
	const float vertical_left = vertical->shape.rect.position.x;
	const float vertical_right = vertical_left + vertical->shape.rect.size.x;
	CHECK(first_top->shape.rect.position.x + first_top->shape.rect.size.x == doctest::Approx(vertical_left));
	CHECK(second_top->shape.rect.position.x == doctest::Approx(vertical_right));
	// And the vertical line reaches the top of the table's own outer line.
	CHECK(vertical->shape.rect.position.y <= first_top->shape.rect.position.y);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] pixel snapping works in 1/64 px like Blink's LayoutUnit") {
	CHECK(layout_unit_floor(7.3f) == 7.296875f);
	CHECK(layout_unit_floor(389.2f) == 389.1875f);
	CHECK(layout_unit_floor(486.5f) == 486.5f);
	// Exactly a multiple of 1/64 in arithmetic, a hair under in float: it keeps its step.
	CHECK(layout_unit_floor(7.296875f - 0.00001f) == 7.296875f);
	// 7.3 + 97.3% of 400 is 396.5 in float but 396.484375 in LayoutUnits: the right edge rounds down.
	CHECK(Math::round(layout_unit_floor(7.3f) + layout_unit_floor(389.2f)) == 396.0f);
}

// A plain rectangle that covers a good part of the screen is drawn by the engine's rectangle, not the painter's shader (task 203).
static int fill_runs_of(const String &p_html) {
	HtmlView *view = make_digest_view(p_html);
	const int runs = view->get_painter().get_stats().fill_runs;
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
	return runs;
}

TEST_CASE("[HtmlUI][Paint] big plain rectangles are drawn without the painter's shader, anything else is not") {
	CHECK(fill_runs_of("<div style='height:200px;background:#246'></div>") == 1);
	CHECK(fill_runs_of("<div style='height:200px;background:#246'></div><p>text</p><div style='height:150px;background:#642'></div>") >= 1);
	CHECK(fill_runs_of("<div style='height:20px;background:#246'></div>") == 0); // too small to matter
	CHECK(fill_runs_of("<div style='height:200px;background:#246;border-radius:8px'></div>") == 0); // a corner
	CHECK(fill_runs_of("<div style='height:200px;background:#246;border:1px solid #fff'></div>") == 0); // a border
	CHECK(fill_runs_of("<div style='height:200px;background:#246;opacity:.5'></div>") == 0); // inside a layer
	CHECK(fill_runs_of("<div style='height:200px;background:#246;transform:translateX(0.5px)'></div>") == 0);
	// A scrolled page only moves what it holds by whole pixels: its rows are plain rectangles too (and a fractional scroll position is not).
	for (const float scroll : { 100.0f, 100.5f }) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->get_painter().set_record_digest(true);
		view->load_html_string("<div style='height:150px;background:#246'></div><div style='height:150px;background:#642'></div><div style='height:150px;background:#246'></div><div style='height:150px;background:#642'></div>");
		view->set_scroll_offset(Vector2(0, scroll));
		view->update_now();
		CHECK_MESSAGE((view->get_painter().get_stats().fill_runs >= 1) == (scroll == 100.0f), "scroll ", scroll);
		memdelete(view);
	}
}

// The interior of a box that is not a plain rectangle (a corner, a border, a fractional edge) is drawn as a rectangle of the default
// canvas shader and the painter's shader only draws the ring around it (task 203, synthesis H).
static int interior_runs_of(const String &p_html, bool p_split = true, const Size2 &p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->get_painter().set_split_boxes(p_split);
	view->get_painter().set_record_digest(true);
	view->load_html_string(p_html);
	view->update_now();
	const int runs = view->get_painter().get_stats().interior_runs;
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
	return runs;
}

TEST_CASE("[HtmlUI][Paint] the interior of a rounded or bordered box is drawn apart from its ring, only where nothing earlier reaches it") {
	CHECK(interior_runs_of("<div style='height:100px;background:#246;border-radius:12px'></div>") == 1);
	CHECK(interior_runs_of("<div style='height:100px;background:#246;border:2px solid #fff'></div>") == 1);
	CHECK(interior_runs_of("<div style='height:100px;background:#246;border:2px solid #fff;border-radius:12px'>text</div>") == 1);
	// Off: the same pages draw every box whole.
	CHECK(interior_runs_of("<div style='height:100px;background:#246;border-radius:12px'></div>", false) == 0);
	// Nothing to fill, or too small to be worth it.
	CHECK(interior_runs_of("<div style='height:100px;border-radius:12px'></div>") == 0);
	CHECK(interior_runs_of("<div style='width:20px;height:20px;background:#246;border-radius:6px'></div>") == 0);
	CHECK(interior_runs_of("<div style='box-sizing:border-box;height:20px;background:#246;border:12px solid #fff'></div>") == 0); // the border leaves no interior
	// Inside a layer (an opacity group): its transform could move the edges, so the box stays whole.
	CHECK(interior_runs_of("<div style='height:100px;background:#246;border-radius:12px;opacity:.5'></div>") == 0);
	// A box drawn after text that reaches its interior cannot move before the text; one that the text does not reach can.
	CHECK(interior_runs_of("<p style='margin:0'>some text some text</p><div style='position:absolute;left:0;top:0;width:300px;height:100px;background:#468;border-radius:10px'></div>") == 0);
	CHECK(interior_runs_of("<p style='margin:0'>some text some text</p><div style='position:absolute;left:0;top:100px;width:300px;height:100px;background:#468;border-radius:10px'></div>") == 1);
	// A long span ends its run of interiors, so that a box is never tested against thousands of earlier rings.
	String many;
	for (int i = 0; i < 400; i++) {
		many += "<div style='height:50px;margin:2px;background:#246;border-radius:6px'></div>";
	}
	CHECK(interior_runs_of(many, true, Size2(400, 21000)) > 1);
	// One that is not large stays in the run of its ring, which it is one draw with.
	CHECK(interior_runs_of("<div style='width:120px;height:100px;background:#246;border-radius:12px'>text</div>") == 0);
	// Boxes inside boxes: each interior is drawn before the rings, in order.
	CHECK(interior_runs_of("<div style='height:200px;background:#246;border-radius:12px;padding:20px'><div style='height:100px;background:#468;border:2px solid #fff;border-radius:8px'></div></div>") == 1);
}

// Boxes draw with the texture of the text beside them (CanvasPainter::_draw_quad()), so the engine batches the two (task 1008).
static int run_batches_of(const String &p_html, bool p_on_text) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->get_painter().set_quads_on_text(p_on_text);
	view->get_painter().set_record_digest(true);
	view->load_html_string(p_html);
	view->update_now();
	const int batches = view->get_painter().get_stats().run_batches;
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
	return batches;
}

TEST_CASE("[HtmlUI][Paint] boxes and the text over them are one texture, unless the text has more than one or is drawn from a distance field") {
	const String card = "<div style='width:120px;height:80px;background:#246;border:1px solid #fff;border-radius:8px'>one<div style='height:20px;background:#a31;border-radius:4px'>two</div>three</div>";
	CHECK(run_batches_of(card, true) == 1);
	CHECK(run_batches_of(card, false) > 1);
	// A second size of text has a texture of its own: what is under it does not.
	CHECK(run_batches_of("<div style='width:120px;height:80px;background:#246;border-radius:8px'>one<div style='font-size:30px'>two</div></div>", true) == 2);
	// No text: the boxes are one texture either way.
	CHECK(run_batches_of("<div style='width:120px;height:80px;background:#246;border-radius:8px'><div style='height:20px;background:#a31;border-radius:4px'></div></div>", true) == 1);
}

TEST_CASE("[HtmlUI][Paint] a run of box interiors is recorded as a fresh paint records it, and follows a change") {
	const String a = "<div id='b' style='height:100px;background:#246;border-radius:12px'>x</div><p>y</p>";
	HtmlView *view = make_digest_view(a);
	CHECK(view->get_painter().get_stats().interior_runs == 1);
	Ref<HtmlElement> b = view->get_element_by_id("b");
	REQUIRE(b.is_valid());
	b->set_style("background", "#a31");
	view->update_now();
	HtmlView *fresh = make_digest_view("<div id='b' style='height:100px;background:#a31;border-radius:12px'>x</div><p>y</p>");
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	CHECK(view->get_painter().get_stats().interior_runs == 1);
	// Taking the radius away leaves a plain rectangle: a fill run, no interior run, and the same pixels as a fresh paint.
	b->set_style("border-radius", "0");
	view->update_now();
	memdelete(fresh);
	fresh = make_digest_view("<div id='b' style='height:100px;background:#a31;border-radius:0'>x</div><p>y</p>");
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a fill run is recorded as a fresh paint records it, and follows a change of colour") {
	const String a = "<div id='b' style='height:200px;background:#246'></div><p>x</p>";
	HtmlView *view = make_digest_view(a);
	CHECK(view->get_painter().get_stats().fill_runs == 1);
	Ref<HtmlElement> b = view->get_element_by_id("b");
	REQUIRE(b.is_valid());
	b->set_style("background", "#a31");
	view->update_now();
	HtmlView *fresh = make_digest_view("<div id='b' style='height:200px;background:#a31'></div><p>x</p>");
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	CHECK(view->get_painter().get_stats().fill_runs == 1);
	memdelete(fresh);
	memdelete(view);
}

// The culling data of a display list is kept for the next build, which reuses it when only a scroll came in between (task 203).
static String cull_list_html() {
	String html = "<div id='sc' style='position:absolute;left:0;top:0;width:300px;height:200px;overflow-y:auto'>";
	for (int i = 0; i < 1000; i++) {
		html += vformat("<div style='height:20px;background:#%d%d%d'>row %d</div>", i % 10, (i / 3) % 10, (i / 7) % 10, i);
	}
	return html + "</div>";
}

static String list_signature(const DisplayList &p_list) {
	String sig;
	for (const PaintOp &op : p_list.ops) {
		sig += vformat("%d:%.1f,%.1f,%.1f,%.1f;", (int)op.type, op.shape.rect.position.x, op.shape.rect.position.y, op.shape.rect.size.x, op.shape.rect.size.y);
	}
	return sig;
}

TEST_CASE("[HtmlUI][Paint] a scroll reuses the culling data of the last build and paints what a fresh view paints") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_update_budget_ms(0); // a sanitizer build takes over a second to lay out these 2,000 boxes, which is what the budget is for
	view->load_html_string(cull_list_html());
	view->update_now();
	REQUIRE(view->get_layout_tree().boxes.size() >= 1500);
	CHECK_FALSE(view->get_cull_cache().reused);
	Ref<HtmlElement> sc = view->get_element_by_id("sc");
	REQUIRE(sc.is_valid());
	sc->scroll_to(Vector2(0, 6000));
	view->update_now();
	CHECK(view->get_cull_cache().reused);
	sc->scroll_to(Vector2(0, 11000));
	view->update_now();
	CHECK(view->get_cull_cache().reused);
	HtmlView *fresh = make_view(cull_list_html());
	fresh->get_element_by_id("sc")->scroll_to(Vector2(0, 11000));
	fresh->update_now();
	CHECK(list_signature(view->get_display_list()) == list_signature(fresh->get_display_list()));
	memdelete(fresh);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a style change drops the culling data: a far row moved into view is painted") {
	HtmlView *view = make_view(cull_list_html());
	Ref<HtmlElement> sc = view->get_element_by_id("sc");
	sc->scroll_to(Vector2(0, 100));
	view->update_now();
	CHECK(view->get_cull_cache().reused);
	// A row far below (it was plain and culled) is moved up into the visible part by a transform: it has to be painted.
	Ref<HtmlElement> far_row = view->query_selector("#sc > div:nth-child(900)");
	REQUIRE(far_row.is_valid());
	far_row->set_style("translate", "0 -17800px");
	view->update_now();
	CHECK_FALSE(view->get_cull_cache().reused);
	HtmlView *fresh = make_view(cull_list_html());
	fresh->get_element_by_id("sc")->scroll_to(Vector2(0, 100));
	fresh->update_now();
	fresh->query_selector("#sc > div:nth-child(900)")->set_style("translate", "0 -17800px");
	fresh->update_now();
	CHECK(list_signature(view->get_display_list()) == list_signature(fresh->get_display_list()));
	memdelete(fresh);
	memdelete(view);
}

// Runs of plain boxes, text and images take the simple variant of the painter's shader, anything with a shadow, a gradient or a dashed
// side the full one (task 203). The pixels of both are the pixel suite's business; this checks which one a run gets.
struct SimpleRuns {
	int simple = 0;
	int created = 0; // without the runs of box interiors, which draw no op rows and take no shader
};

static SimpleRuns simple_runs_of(const String &p_html) {
	HtmlView *view = make_digest_view(p_html);
	SimpleRuns r;
	r.simple = view->get_painter().get_stats().simple_runs;
	r.created = view->get_painter().get_stats().created - view->get_painter().get_stats().interior_runs;
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
	return r;
}

TEST_CASE("[HtmlUI][Paint] runs of plain boxes and text take the simple shader, shadows, gradients and dashes the full one") {
	CHECK(simple_runs_of("<div style='width:60px;height:20px;background:#246'></div><p>text</p>").simple >= 1);
	CHECK(simple_runs_of("<div style='width:60px;height:20px;background:#246;border:2px solid #fff;border-radius:6px'>x</div>").simple >= 1);
	// Every op of the page is one of those: no run is left to the full shader.
	const SimpleRuns plain = simple_runs_of("<div style='width:60px;height:20px;background:#246;border:1px solid #fff'>x</div>");
	CHECK(plain.simple == plain.created - 1); // the root item is no run
	const SimpleRuns shadow = simple_runs_of("<div style='width:60px;height:20px;box-shadow:2px 2px 4px #000'></div>");
	CHECK(shadow.simple < shadow.created - 1);
	const SimpleRuns grad = simple_runs_of("<div style='width:60px;height:20px;background:linear-gradient(#fff,#000)'></div>");
	CHECK(grad.simple < grad.created - 1);
	const SimpleRuns dashed = simple_runs_of("<div style='width:60px;height:20px;border:2px dashed #fff'></div>");
	CHECK(dashed.simple < dashed.created - 1);
	const SimpleRuns dotted_none = simple_runs_of("<div style='width:60px;height:20px;border:0 dashed #fff;background:#246'></div>"); // no width: nothing dashed is drawn
	CHECK(dotted_none.simple == dotted_none.created - 1);
}

// The full shader is six canvas variants of a long fragment program, about 11 MB of the driver's heap, and a page of plain boxes and text never
// draws with it: it is made with the first run that needs it, not with the first painter (task 526).
TEST_CASE("[HtmlUI][Paint] the full shader is made when a run first needs it") {
	CanvasPainter::free_shared_shader();
	HtmlView *plain = make_digest_view("<div style='width:60px;height:20px;background:#246;border:1px solid #fff'>x</div><p>text</p>");
	CHECK(CanvasPainter::is_simple_shader_made());
	CHECK_FALSE(CanvasPainter::is_full_shader_made());
	HtmlView *shadow = make_digest_view("<div style='width:60px;height:20px;box-shadow:2px 2px 4px #000'></div>");
	CHECK(CanvasPainter::is_full_shader_made());
	String error;
	CHECK_MESSAGE(plain->get_painter().check_integrity(error), error);
	CHECK_MESSAGE(shadow->get_painter().check_integrity(error), error);
	memdelete(shadow);
	memdelete(plain);
}

TEST_CASE("[HtmlUI][Paint] a run follows its element from the simple shader to the full one and back") {
	const String a = "<div id='b' style='width:60px;height:20px;background:#246'></div><p>x</p>";
	HtmlView *view = make_digest_view(a);
	const int before = view->get_painter().get_stats().simple_runs;
	CHECK(before >= 1);
	Ref<HtmlElement> b = view->get_element_by_id("b");
	REQUIRE(b.is_valid());
	b->set_style("box-shadow", "2px 2px 4px #000");
	view->update_now();
	CHECK(view->get_painter().get_stats().simple_runs < view->get_painter().get_stats().created);
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	b->set_style("box-shadow", "none");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	HtmlView *fresh = make_digest_view(a);
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	memdelete(view);
}

// A rounded overflow clip whose content stays out of its corners is a scissor, not a clip-mode canvas group (task 203).
static int square_clips_of(const String &p_html) {
	HtmlView *view = make_digest_view(p_html);
	// One that also cuts nothing on any side is left out altogether (task 1011), so it is counted there.
	const int n = view->get_painter().get_stats().square_clips + int(view->get_paint_stats()["idle_scissor_clips"]);
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
	return n;
}

TEST_CASE("[HtmlUI][Paint] a rounded clip is a scissor when its content stays out of the corners, a mask when it does not") {
	const String clip = "width:120px;height:24px;border-radius:4px;overflow:hidden;background:#123;";
	CHECK(square_clips_of("<div style='" + clip + "'><span style='margin-left:12px'>text</span></div>") == 1);
	CHECK(square_clips_of("<div style='" + clip + "'><div style='width:50px;height:24px;margin-left:10px;background:#246'></div></div>") == 1);
	CHECK(square_clips_of("<div style='" + clip + "'><div style='height:24px;background:#246'></div></div>") == 0); // reaches the corners
	CHECK(square_clips_of("<div style='" + clip + "'>text</div>") == 0); // the text starts in the top left corner
	CHECK(square_clips_of("<div style='" + clip + "'><span style='margin-left:12px;text-shadow:1px 1px #000'>text</span></div>") == 0); // a shadow is unbounded
	CHECK(square_clips_of("<div style='" + clip + "'><div style='margin-left:12px;width:40px;height:24px;opacity:.5;background:#246'></div></div>") == 0); // a layer
	CHECK(square_clips_of("<div style='" + clip + "'><div style='margin-left:6px;width:40px;height:24px;box-shadow:0 0 8px #000'></div></div>") == 0); // a shadow spreads
	CHECK(square_clips_of("<div style='width:120px;height:24px;overflow:hidden'><span style='text-shadow:1px 1px #000'>text</span></div>") == 0); // no corner: a scissor already, not counted
}

// A build takes a small box that nothing flagged, moved or changed around from the last list (task 203): an inventory that changes a few
// counts a frame builds only those slots. The lists it makes are what a fresh view makes of the same page.
static String cache_page(int p_items) {
	String html = "<style>#g{display:flex;flex-wrap:wrap;width:380px;gap:4px;font-size:11px}.c{width:36px;height:24px;background:#334;border:1px solid #889;border-radius:4px}.c.on{background:#a43;border-color:#fff}.c.lo{opacity:.5}</style><div id='g'>";
	for (int i = 0; i < p_items; i++) {
		html += vformat("<div class='c%s' id='c%d'><span id='t%d'>%d</span></div>", i % 7 == 3 ? " lo" : "", i, i, i);
	}
	return html + "</div>";
}

static String full_signature(const DisplayList &p_list) {
	String sig;
	for (const PaintOp &op : p_list.ops) {
		sig += vformat("%d:%.2f,%.2f,%.2f,%.2f:%s:%s:%.2f:%d;", (int)op.type, op.shape.rect.position.x, op.shape.rect.position.y, op.shape.rect.size.x, op.shape.rect.size.y, String(op.color), String(op.border_colors[0]), op.x().opacity, op.text_fragment);
	}
	return sig;
}

// What the test changes between two builds of both views, by name.
static void cache_change(HtmlView *p_view, const String &p_what) {
	if (p_what == "text") {
		p_view->get_element_by_id("t5")->set_text_content("77");
		p_view->get_element_by_id("t41")->set_text_content("8");
	} else if (p_what == "class") {
		p_view->get_element_by_id("c9")->add_class("on");
		p_view->get_element_by_id("c10")->add_class("lo");
	} else if (p_what == "width") {
		p_view->get_element_by_id("c12")->set_style("width", "60px"); // the ones after it move
	} else if (p_what == "inherited") {
		p_view->get_element_by_id("g")->set_style("color", "#f80"); // every text changes colour, nothing under it is flagged by its own change
	} else if (p_what == "focus") {
		p_view->get_element_by_id("c20")->set_attribute("tabindex", "0");
		p_view->get_element_by_id("c20")->focus();
	}
}

TEST_CASE("[HtmlUI][Paint] a build takes the boxes nothing changed around from the last list and paints what a fresh view paints") {
	const char *changes[] = { "text", "class", "width", "inherited", "focus" };
	for (const char *what : changes) {
		HtmlView *view = make_view(cache_page(120));
		const PaintCache &pc = view->get_paint_cache();
		CHECK_MESSAGE(pc.recorded > 100, what, " recorded ", pc.recorded);
		HtmlView *fresh = make_view(cache_page(120));
		cache_change(view, what);
		view->update_now();
		cache_change(fresh, what);
		fresh->update_now();
		CHECK_MESSAGE(full_signature(view->get_display_list()) == full_signature(fresh->get_display_list()), "after a change of ", what);
		if (String(what) == "text" || String(what) == "class") {
			CHECK_MESSAGE(pc.reused > 100, what, " reused ", pc.reused);
		}
		memdelete(fresh);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] the checks of the paint cache can fail: a build that ignores the dirty bits or the geometry keeps what changed") {
	HtmlView *view = make_view(cache_page(120));
	view->get_paint_cache_mut().test_ignore_dirty = true;
	HtmlView *fresh = make_view(cache_page(120));
	cache_change(view, "class");
	view->update_now();
	cache_change(fresh, "class");
	fresh->update_now();
	CHECK(full_signature(view->get_display_list()) != full_signature(fresh->get_display_list()));
	memdelete(fresh);
	memdelete(view);
	// ... and one that does not compare the geometry keeps a box where it was when another box grew before it.
	view = make_view(cache_page(120));
	view->get_paint_cache_mut().test_ignore_sig = true;
	fresh = make_view(cache_page(120));
	cache_change(view, "width");
	view->update_now();
	cache_change(fresh, "width");
	fresh->update_now();
	CHECK(full_signature(view->get_display_list()) != full_signature(fresh->get_display_list()));
	memdelete(fresh);
	memdelete(view);
}

// A page of many boxes that is no more than the margin taller than the window and has nothing that scrolls has no box that culling could
// leave out: the build does not work out what it would cull (task 203).
TEST_CASE("[HtmlUI][Paint] a page that fits the window works out no culling data, a taller one does") {
	String tiles = "<div style='display:flex;flex-wrap:wrap;width:380px'>";
	for (int i = 0; i < 1600; i++) {
		tiles += "<i style='display:block;width:4px;height:4px;background:#468'></i>";
	}
	tiles += "</div>";
	// No update budget: a sanitizer build takes over a second to lay out 1,600 boxes, which is what the budget is for.
	auto unbudgeted = [](const String &p_html) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->set_update_budget_ms(0);
		view->load_html_string(p_html);
		view->update_now();
		return view;
	};
	HtmlView *fits = unbudgeted(tiles);
	REQUIRE(fits->get_layout_tree().boxes.size() >= 1500);
	CHECK_FALSE(fits->get_cull_cache().valid);
	HtmlView *tall = unbudgeted(tiles + "<div style='height:2000px'></div>");
	CHECK(tall->get_cull_cache().valid);
	memdelete(tall);
	memdelete(fits);
}

TEST_CASE("[HtmlUI][Paint] a rounded clip follows its content from a scissor to a mask and back") {
	const String a = "<div id='c' style='width:120px;height:24px;border-radius:4px;overflow:hidden'><span style='margin-left:12px'>text</span><div id='k' style='width:0;height:24px;background:#246'></div></div>";
	HtmlView *view = make_digest_view(a);
	// No mask, and no scissor either: the text is inside the box.
	CHECK(int(view->get_paint_stats()["clip_groups"]) == 0);
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 1);
	Ref<HtmlElement> k = view->get_element_by_id("k");
	REQUIRE(k.is_valid());
	k->set_style("width", "120px");
	view->update_now();
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	CHECK(view->get_painter().get_stats().square_clips == 0);
	HtmlView *fresh = make_digest_view("<div id='c' style='width:120px;height:24px;border-radius:4px;overflow:hidden'><span style='margin-left:12px'>text</span><div id='k' style='width:120px;height:24px;background:#246'></div></div>");
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	k->set_style("width", "0");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	CHECK(int(view->get_paint_stats()["clip_groups"]) == 0);
	memdelete(view);
}

// ---- Row-only updates and cuts around changing ops (task 203, synthesis F)

static HtmlView *make_row_view(const String &p_html, bool p_split_boxes, bool p_hot_cuts = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_split_boxes(p_split_boxes);
	view->get_painter().set_hot_cuts(p_hot_cuts);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Paint] a box that is only a border draws its ring and not the empty middle") {
	// Frames over a picture (guides, a selection, a focus frame): the middle ran the painter's shader for nothing (task 1214).
	const String frame = "<div id='b' style='width:300px;height:200px;border:2px solid #fff;border-radius:8px'></div>";
	HtmlView *whole = make_row_view(frame, false);
	HtmlView *ring = make_row_view(frame, true);
	const float whole_area = whole->get_painter().get_stats().box_quad_area;
	const float ring_area = ring->get_painter().get_stats().box_quad_area;
	CHECK_MESSAGE(whole_area > 60000.0f, whole_area);
	CHECK_MESSAGE(ring_area < whole_area * 0.12f, ring_area);
	memdelete(whole);
	memdelete(ring);

	// Every change of what the ring is made of ends as a fresh page of it draws.
	struct Step {
		const char *property;
		const char *value;
	};
	static const Step STEPS[] = {
		{ "border-width", "9px" },
		{ "border-color", "#f80" },
		{ "background-color", "#246" },
		{ "border-width", "3px" },
		{ "background-color", "transparent" },
		{ "border-radius", "40px" },
		{ "border-style", "none" },
		{ "border-style", "dashed" },
		{ "opacity", "0.5" },
		{ "border-width", "12px" },
	};
	HtmlView *view = make_row_view(frame, true);
	Ref<HtmlElement> box = view->get_element_by_id("b");
	REQUIRE(box.is_valid());
	HashMap<String, String> now;
	now["width"] = "300px";
	now["height"] = "200px";
	now["border-width"] = "2px";
	now["border-style"] = "solid";
	now["border-color"] = "#fff";
	now["border-radius"] = "8px";
	for (const Step &step : STEPS) {
		now[step.property] = step.value;
		box->set_style(step.property, step.value);
		view->update_now();
		String style;
		for (const KeyValue<String, String> &E : now) {
			style += E.key + ":" + E.value + ";";
		}
		HtmlView *fresh = make_row_view("<div id='b' style='" + style + "'></div>", true);
		CHECK_MESSAGE(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest(), step.property, " ", step.value);
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		memdelete(fresh);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a box that only changes colour has its op row rewritten and no canvas item recorded again") {
	const String a = "<div id='b' style='width:80px;height:30px;border:2px solid #fff;border-radius:6px;background:#246'>x</div><p>text</p>";
	const String b = "<div id='b' style='width:80px;height:30px;border:2px solid #fff;border-radius:6px;background:#a46'>x</div><p>text</p>";
	for (int split = 0; split < 2; split++) {
		// A split box draws its interior as a plain rectangle of the same colour: only the border's colour is then row-only.
		HtmlView *view = make_row_view(a, split == 1);
		Ref<HtmlElement> box = view->get_element_by_id("b");
		REQUIRE(box.is_valid());
		box->set_style(split ? "border-color" : "background-color", split ? "#f80" : "#a46");
		view->update_now();
		const CanvasPainter::Stats stats = view->get_painter().get_stats();
		CHECK_MESSAGE(stats.rows_rewritten >= 1, "split ", split, " rewritten ", stats.rows_rewritten);
		CHECK_MESSAGE(stats.created == 0, "split ", split, " created ", stats.created);
		CHECK_MESSAGE(stats.freed == 0, "split ", split, " freed ", stats.freed);
		CHECK(stats.uploaded);
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		// What is drawn is what a fresh page of the new colour draws, rows included.
		HtmlView *fresh = make_row_view(split ? "<div id='b' style='width:80px;height:30px;border:2px solid #f80;border-radius:6px;background:#246'>x</div><p>text</p>" : b, split == 1);
		CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
		memdelete(fresh);
		// And back again.
		box->set_style(split ? "border-color" : "background-color", split ? "#fff" : "#246");
		view->update_now();
		CHECK(view->get_painter().get_stats().created == 0);
		HtmlView *first = make_row_view(a, split == 1);
		CHECK(view->get_painter().get_recorded_digest() == first->get_painter().get_recorded_digest());
		memdelete(first);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] a box that changes shape is recorded again, not rewritten") {
	HtmlView *view = make_row_view("<div id='b' style='width:80px;height:30px;border:2px solid #fff;border-radius:6px;background:#246'></div><p>text</p>", false);
	view->get_element_by_id("b")->set_style("width", "120px");
	view->update_now();
	const CanvasPainter::Stats stats = view->get_painter().get_stats();
	CHECK(stats.created >= 1);
	CHECK(stats.rows_rewritten == 0);
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
}

static String hud_like_html() {
	String html;
	for (int i = 0; i < 40; i++) {
		html += vformat("<div style='width:120px;height:20px;border:1px solid #fff;border-radius:3px;background:#246'><span id='t%d'>value %d</span></div>", i, i);
	}
	return html;
}

// The number of ops the last replay recorded again.
static int ops_recorded(HtmlView *p_view) {
	return p_view->get_painter().get_stats().repainted_ops.size();
}

TEST_CASE("[HtmlUI][Paint] a text that changes every frame is cut out of its neighbours and records alone") {
	for (int cuts = 0; cuts < 2; cuts++) {
		HtmlView *view = make_row_view(hud_like_html(), false, cuts == 1);
		view->get_painter().set_track_repaints(true);
		Ref<HtmlElement> t = view->get_element_by_id("t20");
		REQUIRE(t.is_valid());
		int last_ops = 0;
		int last_created = 0;
		for (int frame = 0; frame < 5; frame++) {
			t->set_text_content(vformat("v%d", 100 + frame));
			view->update_now();
			last_ops = ops_recorded(view);
			last_created = view->get_painter().get_stats().created;
		}
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		if (cuts == 1) {
			CHECK_MESSAGE(last_ops <= 2, "ops recorded ", last_ops);
			CHECK_MESSAGE(last_created == 1, "created ", last_created);
			CHECK(view->get_painter().get_stats().kept >= 1);
		} else {
			CHECK_MESSAGE(last_ops >= 8, "without cuts the whole run: ", last_ops);
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] a run recorded again reuses the canvas item of the run it replaces") {
	HtmlView *view = make_row_view(hud_like_html(), false, false);
	const int items = view->get_painter().count_items();
	view->get_element_by_id("t20")->set_text_content("changed");
	view->update_now();
	const CanvasPainter::Stats stats = view->get_painter().get_stats();
	CHECK(stats.created >= 1);
	// Runs are cut where a hash of their commands says so, and that holds the font's RID: after other tests the new text may make one
	// cut more or less. Only a run there was none for takes a new item, and only one that is gone gives its item up.
	const int grown = view->get_painter().count_items() - items;
	CHECK_MESSAGE(int(stats.created) - int(stats.recycled) == MAX(0, grown), "recycled ", stats.recycled, " of ", stats.created, ", items ", items, " + ", grown);
	CHECK(int(stats.freed) == MAX(0, -grown));
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	HtmlView *fresh = make_row_view(hud_like_html().replace(">value 20<", ">changed<"), false, false);
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	CHECK(view->get_painter().count_items() == fresh->get_painter().count_items());
	memdelete(fresh);
	memdelete(view);
}

// The benchmark's HUD (tests/bench_vs_control/project/screens/hud.gd): three bars, about fifteen values rewritten every frame, a few
// more that rotate. Once the painter has seen which ops change, a frame records those runs and not the page.
TEST_CASE("[HtmlUI][Paint] a HUD that rewrites its values every frame records only the runs of those values") {
	const String css = "<style>.a{position:absolute}.bar{position:absolute;left:40px;background:#151a24;border:1px solid #333c52;border-radius:4px;width:420px}"
					   ".fill{height:100%;border-radius:3px;white-space:nowrap;overflow:hidden;padding-left:11px}.score{right:40px;width:380px;text-align:right;font-size:28px;top:32px}"
					   ".timer{right:40px;width:380px;text-align:right;font-size:20px;top:76px}.fps{left:40px;top:1030px;font-size:14px}"
					   ".st{top:120px;width:36px;height:36px;background:#2b3243;border:1px solid #333c52;border-radius:6px;font-size:14px;padding:6px 0 0 8px}"
					   ".quests{left:40px;top:420px;width:420px;height:200px;background:#1d2330;border:1px solid #333c52;border-radius:8px;padding:8px 12px}"
					   ".quests p{margin:0 0 6px 0;height:24px}.chat{left:40px;top:760px;width:520px;height:200px;background:rgba(20,26,36,0.8);border-radius:6px;padding:8px 10px}"
					   ".chat p{margin:0 0 4px 0;font-size:14px;height:24px}</style>";
	String h = "<div class='bar' style='top:32px;height:28px'><div class='fill' id='hp' style='background:#d03a3a;width:100%'><span id='hptxt'>HP 100</span></div></div>";
	h += "<div class='bar' style='top:68px;height:20px'><div class='fill' id='mana' style='background:#3a6fd0;width:100%'><span id='mptxt'>MP 100</span></div></div>";
	h += "<div class='a score' id='score'>SCORE 000000</div><div class='a timer' id='timer'>TIME 00:00.0</div><div class='a fps' id='fps'>FPS 144</div>";
	for (int k = 0; k < 8; k++) {
		h += vformat("<div class='a st' style='left:%dpx' id='st%d'>%d</div>", 40 + k * 44, k, k * 3 + 1);
	}
	h += "<div class='a quests'>";
	for (int k = 0; k < 4; k++) {
		h += vformat("<p id='q%d'>Quest %d  0/10</p>", k, k);
	}
	h += "</div><div class='a chat'>";
	for (int k = 0; k < 6; k++) {
		h += vformat("<p id='c%d'>chat %d</p>", k, k);
	}
	h += "</div>";
	HtmlView *view = make_row_view(css + h, true);
	view->get_painter().set_track_repaints(true);
	const int total_ops = view->get_display_list().ops.size();
	int worst_ops = 0;
	int worst_created = 0;
	for (int frame = 1; frame <= 40; frame++) {
		view->get_element_by_id("hp")->set_style("width", vformat("%d%%", 100 - frame));
		view->get_element_by_id("mana")->set_style("width", vformat("%d%%", 50 + frame));
		view->get_element_by_id("hptxt")->set_text_content(vformat("HP %d", 100 - frame));
		view->get_element_by_id("mptxt")->set_text_content(vformat("MP %d", 50 + frame));
		view->get_element_by_id("score")->set_text_content(vformat("SCORE %06d", frame * 37));
		view->get_element_by_id("timer")->set_text_content(vformat("TIME 00:%02d.%d", frame / 10, frame % 10));
		view->get_element_by_id("fps")->set_text_content(vformat("FPS %d", 140 + frame % 7));
		view->get_element_by_id("st" + itos(frame % 8))->set_text_content(itos(frame % 97));
		view->get_element_by_id("q" + itos(frame % 4))->set_text_content(vformat("Quest %d  %d/10", frame % 4, frame % 11));
		view->get_element_by_id("c" + itos(frame % 6))->set_text_content(vformat("chat %d %d", frame % 6, frame % 100));
		view->update_now();
		if (frame > 30) {
			worst_ops = MAX(worst_ops, ops_recorded(view));
			worst_created = MAX(worst_created, (int)view->get_painter().get_stats().created);
		}
	}
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	CHECK_MESSAGE(view->get_painter().get_stats().hot_cuts >= 3, "hot runs ", view->get_painter().get_stats().hot_cuts);
	CHECK_MESSAGE(worst_ops * 5 <= total_ops * 2, "ops recorded per frame ", worst_ops, " of ", total_ops);
	print_line(vformat("HUD: %d ops, worst frame records %d ops in %d items", total_ops, worst_ops, worst_created));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a scissor clip that is resized keeps its item and what is inside it") {
	const String a = "<div id='c' style='width:100px;height:30px;overflow:hidden;background:#123'><div style='width:300px;height:30px;background:#246;border:2px solid #fff;border-radius:4px'>filling text</div></div><p>after</p>";
	HtmlView *view = make_row_view(a, true, false);
	view->get_element_by_id("c")->set_style("width", "160px");
	view->update_now();
	const CanvasPainter::Stats stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.freed == 0, "freed ", stats.freed);
	CHECK_MESSAGE(stats.created <= 2, "created ", stats.created); // the clip's own background run, which is wider: not the content inside it
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	HtmlView *fresh = make_row_view(a.replace("width:100px", "width:160px"), true, false);
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	memdelete(view);
}

} // namespace TestHtmlUIPaint
