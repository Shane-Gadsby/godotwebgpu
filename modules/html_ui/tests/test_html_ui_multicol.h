/**************************************************************************/
/*  test_html_ui_multicol.h                                               */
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

#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Multi-column layout (layout/multicol_layout.cpp). The numbers that matter against Chrome are the parity fixtures
// (multicol_*); these pin what the fixtures cannot see: the pieces of a cut block, the rules, the style values, hit testing,
// painting, and that an incremental layout of a page with columns equals one from scratch.

namespace TestHtmlUIMulticol {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static const Box &box_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]];
}

// A literal id: no String is made at the call, so a reference kept from it does not look dangling to GCC (-Wdangling-reference).
static const Box &box_of(HtmlView *p_view, const char *p_id) {
	return box_of(p_view, String(p_id));
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	return box_of(p_view, p_id).border_rect;
}

// Six blocks of 30px in a container, so every position is a whole number whatever the font.
static String blocks(int p_count, const String &p_extra = String()) {
	String s;
	for (int i = 1; i <= p_count; i++) {
		s += vformat("<div id='b%d' class='b' %s></div>", i, p_extra);
	}
	return s;
}

static const char *BASE = "<style>body{margin:0}.b{height:30px}#mc{width:600px;column-gap:20px;columns:3}</style>";
static const float COL = 600.0f / 3.0f + 20.0f / 3.0f; // the distance between two columns' left edges: (600 + 20) / 3

TEST_CASE("[HtmlUI][Multicol] balanced columns hold equal runs of blocks") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc'>" + blocks(6) + "</div><div id='after'>x</div>");
	for (int i = 0; i < 6; i++) {
		const Rect2 r = rect_of(view, vformat("b%d", i + 1));
		CHECK(r.position.x == doctest::Approx((i / 2) * COL).epsilon(0.002));
		CHECK(r.position.y == doctest::Approx((i % 2) * 30.0f));
		CHECK(r.size.x == doctest::Approx(186.65625f));
	}
	CHECK(rect_of(view, "mc").size.y == 60.0f);
	CHECK(rect_of(view, "after").position.y == 60.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column-fill: auto fills the height, then the next column") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:90px;column-fill:auto'>" + blocks(7) + "</div>");
	// 90px holds three 30px blocks; the seventh goes to the third column.
	CHECK(rect_of(view, "b3").position.y == 60.0f);
	CHECK(rect_of(view, "b4").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "b4").position.y == 0.0f);
	CHECK(rect_of(view, "b7").position.x == doctest::Approx(2.0f * COL).epsilon(0.002));
	CHECK(rect_of(view, "mc").size.y == 90.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a fixed height still balances, and extra content overflows to more columns") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:200px'>" + blocks(6) + "</div>");
	CHECK(rect_of(view, "b2").position.y == 30.0f);
	CHECK(rect_of(view, "b3").position.x == doctest::Approx(COL).epsilon(0.002)); // two per column, not six in the first
	memdelete(view);
	// Ten blocks in a 60px container: three columns of two, the rest in a fourth and fifth outside the container.
	view = make_view(String(BASE) + "<div id='mc' style='height:60px'>" + blocks(10) + "</div>");
	CHECK(rect_of(view, "b7").position.x == doctest::Approx(3.0f * COL).epsilon(0.002));
	CHECK(rect_of(view, "b10").position.x == doctest::Approx(4.0f * COL).epsilon(0.002));
	CHECK(rect_of(view, "b10").position.y == 30.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column-span: all runs across the columns and starts a new set under it") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc'>" + blocks(3) + "<h2 id='h' style='column-span:all;margin:0;height:40px'>head</h2>" + "<div id='c1' class='b' style='overflow:hidden'></div><div id='c2' class='b' style='overflow:hidden'></div></div>");
	CHECK(rect_of(view, "h").size.x == 600.0f);
	// First set: three blocks over three columns, one each (30px high); the heading under it; then two blocks in two columns.
	CHECK(rect_of(view, "b3").position.x == doctest::Approx(2.0f * COL).epsilon(0.002));
	CHECK(rect_of(view, "b3").position.y == 0.0f);
	CHECK(rect_of(view, "h").position.y == 30.0f);
	CHECK(rect_of(view, "c1").position.y == 70.0f);
	CHECK(rect_of(view, "c2").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "c2").position.y == 70.0f);
	CHECK(rect_of(view, "mc").size.y == 100.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] forced and avoided breaks") {
	// break-before: column starts a column; break-inside: avoid moves a block that does not fit whole; break-after: avoid keeps two together.
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:100px;column-fill:auto'><div id='a' class='b'>a</div><div id='b' class='b' style='break-before:column'>b</div>"
											  "<div id='c' class='b'>c</div><div id='d' class='b'>d</div><div id='e' style='height:50px;break-inside:avoid'>e</div></div>");
	CHECK(rect_of(view, "a").position.x == 0.0f);
	CHECK(rect_of(view, "b").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "b").position.y == 0.0f);
	CHECK(rect_of(view, "d").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "e").position.x == doctest::Approx(2.0f * COL).epsilon(0.002)); // 50px does not fit under three 30px blocks
	CHECK(rect_of(view, "e").position.y == 0.0f);
	memdelete(view);

	view = make_view(String(BASE) + "<div id='mc' style='height:70px;column-fill:auto'><div id='a' class='b'>a</div><div id='b' class='b' style='break-after:avoid'>b</div><div id='c' class='b'>c</div></div>");
	// Two blocks fit, but b must stay with c, so the break goes before b.
	CHECK(rect_of(view, "b").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "c").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "c").position.y == 30.0f);
	memdelete(view);

	view = make_view(String(BASE) + "<div id='mc' style='height:70px;column-fill:auto'><div id='a' class='b'>a</div><div id='b' class='b' style='break-after:column'>b</div><div id='c' class='b'>c</div></div>");
	CHECK(rect_of(view, "c").position.x == doctest::Approx(COL).epsilon(0.002)); // the page-only values do nothing here: tested below
	memdelete(view);
	view = make_view(String(BASE) + "<div id='mc' style='height:200px;column-fill:auto'><div id='a' class='b' style='break-after:page'>a</div><div id='b' class='b' style='break-before:always'>b</div></div>");
	CHECK(rect_of(view, "b").position.x == 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a block over a break has a piece in each column, and what it holds goes where it starts") {
	HtmlView *view = make_view(String(BASE) + "<style>#card{border:2px solid #000;padding:3px;margin:0}</style><div id='mc' style='height:100px;column-fill:auto'><div id='p' class='b'>p</div>"
											  "<div id='card'><div id='x1' class='b'>1</div><div id='x2' class='b'>2</div><div id='x3' class='b'>3</div></div></div>");
	const Box &card = box_of(view, "card");
	REQUIRE(card.block_fragments.size() == 2);
	// The first column has 70px under the 30px block: the card's top border and padding (5) and two 30px blocks.
	CHECK(rect_of(view, "x1").position.y == 35.0f);
	CHECK(rect_of(view, "x2").position.y == 65.0f);
	CHECK(rect_of(view, "x3").position.x == doctest::Approx(COL + 2.0f + 3.0f).epsilon(0.002));
	CHECK(rect_of(view, "x3").position.y == 0.0f);
	CHECK(card.block_fragments[0].first);
	CHECK(!card.block_fragments[0].last);
	CHECK(!card.block_fragments[1].first);
	CHECK(card.block_fragments[1].last);
	// The first piece runs to the bottom of the column (100), the second starts at the top of the next and ends with the last block and the padding and border under it.
	CHECK(card.block_fragments[0].border_rect.position.y == 30.0f);
	CHECK(card.block_fragments[0].border_rect.size.y == 70.0f);
	CHECK(card.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(card.block_fragments[1].border_rect.size.y == 35.0f);
	// getBoundingClientRect() is the union.
	CHECK(card.border_rect.position.x == 0.0f);
	CHECK(card.border_rect.size.x == doctest::Approx(COL + 186.65625f).epsilon(0.002));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] box-decoration-break: clone repeats the edges in every column, and the content makes room for them") {
	// Column height 100: p takes 30, the card's top edges (2 + 3) 5, so x1 and x2 end at 95, which is where the 5 of its bottom edges begin.
	HtmlView *view = make_view(String(BASE) + "<style>#card{border:2px solid #000;padding:3px;margin:0;box-decoration-break:clone}</style><div id='mc' style='height:100px;column-fill:auto'><div id='p' class='b'>p</div>"
											  "<div id='card'><div id='x1' class='b'>1</div><div id='x2' class='b'>2</div><div id='x3' class='b'>3</div></div></div>");
	const Box &card = box_of(view, "card");
	REQUIRE(card.block_fragments.size() == 2);
	CHECK(rect_of(view, "x1").position.y == 35.0f);
	CHECK(rect_of(view, "x2").position.y == 65.0f);
	// The next column opens with the top edges again: x3 sits 5 under its top, and the last piece is 5 + 30 + 5 tall.
	CHECK(rect_of(view, "x3").position.y == 5.0f);
	CHECK(card.block_fragments[0].border_rect.position.y == 30.0f);
	CHECK(card.block_fragments[0].border_rect.size.y == 70.0f);
	CHECK(card.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(card.block_fragments[1].border_rect.size.y == 40.0f);
	memdelete(view);

	// Slice (the default) makes no room: x3 is at the top of its column.
	view = make_view(String(BASE) + "<style>#card{border:2px solid #000;padding:3px;margin:0}</style><div id='mc' style='height:100px;column-fill:auto'><div id='p' class='b'>p</div>"
									"<div id='card'><div id='x1' class='b'>1</div><div id='x2' class='b'>2</div><div id='x3' class='b'>3</div></div></div>");
	CHECK(rect_of(view, "x3").position.y == 0.0f);
	memdelete(view);

	// Nested clones: the inner box's pieces start under the outer's edges, and the content under both.
	view = make_view(String(BASE) + "<style>#o{border:2px solid #000;padding:3px;margin:0;box-decoration-break:clone}#i{border:1px solid #f00;padding:1px;box-decoration-break:clone}</style>"
									"<div id='mc' style='height:100px;column-fill:auto'><div id='p' class='b'>p</div>"
									"<div id='o'><div id='i'><div id='x1' class='b'>1</div><div id='x2' class='b'>2</div><div id='x3' class='b'>3</div></div></div></div>");
	const Box &outer = box_of(view, "o");
	const Box &inner = box_of(view, "i");
	REQUIRE(outer.block_fragments.size() == 2);
	REQUIRE(inner.block_fragments.size() == 2);
	// 30 + 5 + 2 above x1, and 2 + 5 under the content that stays: x1 ends at 67, x2 would end at 97 > 100 - 7.
	CHECK(rect_of(view, "x1").position.y == 37.0f);
	CHECK(rect_of(view, "x2").position.y == 7.0f);
	CHECK(outer.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(inner.block_fragments[1].border_rect.position.y == 5.0f);
	CHECK(outer.block_fragments[0].border_rect.size.y == 70.0f);
	CHECK(inner.block_fragments[0].border_rect.size.y == 60.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] box-decoration-break: clone paints every edge on every piece") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:100px;column-fill:auto'><div id='p' class='b'>p</div>"
											  "<div id='card' style='border:2px solid #000;background:#cde;padding:3px;box-decoration-break:clone;border-radius:8px'><div class='b'>1</div><div class='b'>2</div><div class='b'>3</div></div></div>");
	REQUIRE(box_of(view, "card").block_fragments.size() == 2);
	int card_ops = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.color.is_equal_approx(Color(0xcc / 255.0f, 0xdd / 255.0f, 0xee / 255.0f))) {
			card_ops++;
			for (int i = 0; i < 4; i++) {
				CHECK(op.border_widths[i] == 2.0f);
			}
			CHECK(op.shape.radii[0].x > 0.0f);
			CHECK(op.shape.radii[2].x > 0.0f);
		}
	}
	CHECK(card_ops == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column rules sit in the middle of the gaps") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='column-rule:4px solid red'>" + blocks(6) + "</div>");
	const Box &mc = box_of(view, "mc");
	REQUIRE(mc.column_rules.size() == 2);
	CHECK(mc.column_rules[0].size == Size2(4, 60));
	CHECK(mc.column_rules[0].position.x == doctest::Approx(186.65625f + 10.0f - 2.0f).epsilon(0.002));
	CHECK(mc.column_rules[1].position.x == doctest::Approx(COL + 186.65625f + 10.0f - 2.0f).epsilon(0.002));
	memdelete(view);
	// No rule without a style, and none beside an empty column.
	view = make_view(String(BASE) + "<div id='mc' style='column-rule:4px none red'>" + blocks(6) + "</div><div id='one' style='columns:3;column-rule:2px solid'><div class='b' style='overflow:hidden'></div></div>");
	CHECK(box_of(view, "mc").column_rules.is_empty());
	CHECK(box_of(view, "one").column_rules.is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column width, count and gap") {
	HtmlView *view = make_view("<style>body{margin:0}.b{height:10px;overflow:hidden}#a,#b,#c,#d{width:600px}</style><div id='a' style='column-width:150px'><div id='a1' class='b'></div></div>"
							   "<div id='b' style='column-width:200px;column-count:2;column-gap:40px'><div id='b1' class='b'></div></div>"
							   "<div id='c' style='columns:4 100px;column-gap:0'><div id='c1' class='b'></div></div>"
							   "<div id='d' style='column-count:3;column-gap:2em;font-size:10px'><div id='d1' class='b'></div></div>");
	// 150px columns in 600px with a 1em (16px) gap: 3 fit (3*150+2*16 = 482 < 600; 4 would need 664): the width grows to fill.
	CHECK(rect_of(view, "a1").size.x == doctest::Approx((600.0f - 2.0f * 16.0f) / 3.0f).epsilon(0.002));
	// A count and a width: the count wins when it is lower (2 columns, 40px gap: 280px each).
	CHECK(rect_of(view, "b1").size.x == doctest::Approx(280.0f));
	CHECK(rect_of(view, "c1").size.x == 150.0f); // 4 columns of 100px, no gap: 4 fit in 600, so they grow to 150
	CHECK(rect_of(view, "d1").size.x == doctest::Approx((600.0f - 40.0f) / 3.0f).epsilon(0.002));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] style values: shorthands, keywords, legacy names, inheritance") {
	HtmlView *view = make_view("<style>#a{columns:3 200px;column-rule:2px dotted rgb(255, 0, 0);column-fill:auto;column-span:all;break-before:column;break-inside:avoid;page-break-after:avoid}"
							   "#o{orphans:4;widows:3}#o p{margin:0}#bad{column-count:0;columns:auto auto auto}</style>"
							   "<div id='a'></div><div id='o'><p id='c'>x</p></div><div id='bad'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_computed_style("column-count") == "3");
	CHECK(a->get_computed_style("column-width") == "200px");
	CHECK(a->get_computed_style("column-rule-width") == "2px");
	CHECK(a->get_computed_style("column-rule-style") == "dotted");
	CHECK(a->get_computed_style("column-rule-color") == "rgb(255, 0, 0)");
	CHECK(a->get_computed_style("column-fill") == "auto");
	CHECK(a->get_computed_style("column-span") == "all");
	CHECK(a->get_computed_style("break-before") == "column");
	CHECK(a->get_computed_style("break-inside") == "avoid");
	CHECK(a->get_computed_style("break-after") == "avoid");
	// orphans and widows inherit; the rest do not.
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(c->get_computed_style("orphans") == "4");
	CHECK(c->get_computed_style("widows") == "3");
	CHECK(c->get_computed_style("column-count") == "auto");
	// Invalid values are dropped; initial values.
	Ref<HtmlElement> bad = view->get_element_by_id("bad");
	CHECK(bad->get_computed_style("column-count") == "auto");
	CHECK(bad->get_computed_style("column-width") == "auto");
	CHECK(bad->get_computed_style("column-rule-width") == "3px"); // style none: Chrome still answers the width (medium, 3px)
	CHECK(bad->get_computed_style("orphans") == "2");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] atomic boxes are not cut: a scroll container and an inline-block move whole") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:70px;column-fill:auto'><div id='a' class='b'>a</div><div id='s' style='overflow:hidden;height:60px'>s</div><div id='z' class='b'>z</div></div>");
	// 30 + 60 does not fit in 70: the scroll container goes to the second column whole.
	CHECK(box_of(view, "s").block_fragments.is_empty());
	CHECK(rect_of(view, "s").position.x == doctest::Approx(COL).epsilon(0.002));
	CHECK(rect_of(view, "s").size.y == 60.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] hit testing finds the pieces of a cut block, not the gap between them") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:60px;column-fill:auto'><div id='big' style='height:100px;background:#ccc'></div></div><div id='below' style='height:50px'></div>");
	REQUIRE(box_of(view, "big").block_fragments.size() == 2);
	const LayoutTree &tree = view->get_layout_tree();
	const BoxId big = tree.node_to_box[view->get_element_by_id("big")->get_node()];
	CHECK(tree.hit_test(Vector2(50, 30)) == big);
	CHECK(tree.hit_test(Vector2(COL + 50.0f, 30)) == big);
	CHECK(tree.hit_test(Vector2(190.0f + 8.0f, 30)) != big); // in the gap
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] painting: one box op per piece, no border across the cut, and the rules") {
	HtmlView *view = make_view(String(BASE) + "<div id='mc' style='height:100px;column-fill:auto;column-rule:3px solid blue'><div id='p' class='b'>p</div>"
											  "<div id='card' style='border:2px solid #000;background:#cde'><div class='b'>1</div><div class='b'>2</div><div class='b'>3</div></div></div>");
	REQUIRE(box_of(view, "card").block_fragments.size() == 2);
	int card_ops = 0, rule_ops = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type != PAINT_BOX) {
			continue;
		}
		if (op.color.is_equal_approx(Color(0xcc / 255.0f, 0xdd / 255.0f, 0xee / 255.0f))) {
			card_ops++;
			// The first piece has the top border and no bottom one, the last the other way round.
			if (op.shape.rect.position.x < 100.0f) {
				CHECK(op.border_widths[0] == 2.0f);
				CHECK(op.border_widths[2] == 0.0f);
			} else {
				CHECK(op.border_widths[0] == 0.0f);
				CHECK(op.border_widths[2] == 2.0f);
			}
		}
		if (op.border_widths[3] == 3.0f && op.border_widths[0] == 0.0f && op.color.a == 0.0f) {
			rule_ops++;
		}
	}
	CHECK(card_ops == 2);
	CHECK(rule_ops == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] intrinsic size: an inline-block with columns is as wide as its columns side by side") {
	HtmlView *view = make_view("<style>body{margin:0}.b{width:50px;height:10px}</style><div id='ib' style='display:inline-block;column-count:3;column-gap:10px'><div class='b'></div></div>");
	CHECK(rect_of(view, "ib").size.x == doctest::Approx(3.0f * 50.0f + 2.0f * 10.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] incremental layout equals a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page("<div id='top' class='card'>before</div><div id='mc' style='columns:3;column-gap:12px;width:500px;column-rule:1px solid'>"
				 "<div id='h' style='column-span:all'>heading</div><div id='c1' class='card'><p id='t1'>Hello world and more text so the paragraph spans some lines</p><p id='t2'>second paragraph</p></div>"
				 "<div id='c2' class='card' style='break-inside:avoid'>kept together</div><p id='t3'>tail</p></div><div id='after' class='card'>after</div>",
			"");
	const Fixture::Edit edits[] = {
		{ "t1", "t", LONG_TEXT },
		{ "t1", "t", "x" },
		{ "c2", "s", "height: 90px" },
		{ "h", "t", LONG_TEXT },
		{ "mc", "s", "columns:2;column-gap:12px;width:500px" },
		{ "mc", "s", "columns:3;column-gap:12px;width:500px;height:120px" },
		{ "mc", "a", "appended" },
		{ "c1", "s", "break-before: column" },
		{ "c1", "s", "" },
		{ "top", "t", LONG_TEXT },
		{ "t2", "t", LONG_TEXT },
		{ "mc", "r", "" },
		{ "mc", "s", "columns:3;column-gap:12px;width:500px" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
	CHECK(page.incremental_count > 0);
}

// A page with every kind of content a container's columns cut: paragraphs, a block that holds paragraphs and is cut through, a block
// that stays whole, an inline-block, a nested container, a float, spanners and a table.
static String multicol_soak_html() {
	String h = "<div id='top' class='card'>before</div><div id='mc' style='columns:3;column-gap:12px;width:560px;column-rule:1px solid'>";
	h += "<h3 id='h1' style='column-span:all'>heading one</h3>";
	for (int i = 0; i < 6; i++) {
		h += vformat("<p id='p%d'>Paragraph %d with <b>bold</b> and <i>italic</i> text that wraps over a few lines in a narrow column.</p>", i, i);
	}
	h += "<div id='w1' class='card'><p id='w1a'>A block cut through, first paragraph with some text that goes on for a while.</p><p id='w1b'>second paragraph of the cut block</p><div id='w1c'>a nested <span id='sp'>span <em>em</em></span> line</div></div>";
	h += "<div id='keep' class='card' style='break-inside:avoid'>kept together<br>over two lines</div>";
	h += "<p id='ib'>text <span id='ibx' style='display:inline-block;width:40px;height:20px;background:#ccc'>x</span> after</p>";
	h += "<div id='nest' style='columns:2;column-gap:8px'><p id='n1'>nested one two three four five six seven eight</p><p id='n2'>nested second</p></div>";
	h += "<div id='fl' style='float:left;width:50px;height:30px;background:#888'></div><p id='pf'>beside a float, with a little more text than fits one line</p>";
	h += "<h3 id='h2' style='column-span:all'>heading two</h3>";
	for (int i = 6; i < 10; i++) {
		h += vformat("<p id='p%d'>Paragraph %d with <b>bold</b> text.</p>", i, i);
	}
	h += "<table id='tb' style='border-collapse:separate'><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>";
	h += "</div><div id='after' class='card'>after</div>";
	return h;
}

TEST_CASE("[HtmlUI][Multicol] incremental layout inside columns: scripted edits equal a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page(multicol_soak_html(), "");
	const Fixture::Edit edits[] = {
		{ "p3", "t", LONG_TEXT },
		{ "p3", "t", "short" },
		{ "w1a", "t", LONG_TEXT },
		{ "w1b", "s", "height: 90px" },
		{ "w1", "s", "break-before: column" },
		{ "w1", "s", "" },
		{ "keep", "s", "height: 150px" },
		{ "ibx", "s", "display:inline-block;width:90px;height:50px" },
		{ "n1", "t", LONG_TEXT },
		{ "nest", "s", "columns:3;column-gap:8px" },
		{ "pf", "t", LONG_TEXT },
		{ "h1", "t", LONG_TEXT },
		{ "p8", "s", "margin: 20px 0" },
		{ "mc", "a", "appended" },
		{ "w1", "a", "inside the cut block" },
		{ "mc", "r", "" },
		{ "mc", "s", "columns:2;column-gap:12px;width:560px;column-rule:1px solid" },
		{ "mc", "s", "columns:3;column-gap:12px;width:560px;column-rule:1px solid;height:200px" },
		{ "p0", "t", LONG_TEXT },
		{ "mc", "s", "columns:3;column-gap:12px;width:560px;column-rule:1px solid" },
		{ "p9", "s", "position:relative;top:4px;left:3px" },
		{ "p1", "t", "x" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
	CHECK(page.incremental_count > 0);
}

TEST_CASE("[HtmlUI][Multicol] incremental layout inside columns: random edits equal a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	int laid_out = 0, incremental = 0;
	for (uint32_t seed = 31; seed < 37; seed++) {
		const RandomStats st = run_random("multicol page", multicol_soak_html(), seed, 60, seed >= 34);
		laid_out += st.laid_out;
		incremental += st.incremental;
	}
	CHECK_MESSAGE(incremental > 0, vformat("only %d of %d layouts were incremental", incremental, laid_out));
}

TEST_CASE("[HtmlUI][Multicol] incremental layout inside columns: a grid cut over the columns that is laid out again is cut once (task 737)") {
	// Found by the random edits at HTML_UI_INC_SOAK=4 (seed 32, edit 140) and shrunk to these five. A grid container (`p4`) holds anonymous
	// items that run over two columns of an absolutely positioned multicol box; the last edit lays the grid out again without the layout
	// cache, and its block_fragments, the pieces of the placement before, were not cleared as a block container's are: the columns then
	// moved those pieces once more and the grid's rectangle (the union of its pieces) came out a column to the right.
	using namespace TestHtmlUIIncremental;
	IncPage page(multicol_soak_html(), "");
	apply_edit(page, { "p5", "t", "alpha a lorem beta supercalifragilistic wrap dolor sit lorem ipsum beta " });
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), "after the text of p5");
	apply_edit(page, { "p4", "s", "display: grid" });
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), "after display: grid on p4");
	apply_edit(page, { "p5", "c", "flex" });
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), "after display: flex on p5");
	apply_edit(page, { "mc", "c", "abs" });
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), "after position: absolute on the container");
	// A paragraph appended to the <i> inside p5.
	NodeId inline_in_p5 = INVALID_NODE;
	for (NodeId c = page.dom.get(page.id("p5")).first_child; c != INVALID_NODE && inline_in_p5 == INVALID_NODE; c = page.dom.get(c).next_sibling) {
		if (page.dom.get(c).type == NODE_ELEMENT && page.dom.get(c).tag == StringName("i")) {
			inline_in_p5 = c;
		}
	}
	REQUIRE(inline_in_p5 != INVALID_NODE);
	NodeId added = page.dom.create_element("p");
	page.dom.set_attribute(added, "class", "pad");
	page.dom.append_child(added, page.dom.create_text("delta x x delta delta gamma supercalifragilistic delta x x beta beta a gamma x beta lorem x alpha supercalifragilistic ipsum "));
	page.dom.append_child(inline_in_p5, added);
	page.update();
	const String d = page.diff_from_scratch();
	CHECK_MESSAGE(d.is_empty(), vformat("after the paragraph in the <i>: %s", d));
	// The grid's rectangle is the union of its pieces: it starts in the first column.
	const BoxId grid = page.tree.node_to_box[page.id("p4")];
	CHECK_MESSAGE(page.tree.boxes[grid].block_fragments.size() == 2, "the grid has one piece in each of two columns, not ", page.tree.boxes[grid].block_fragments.size());
}

TEST_CASE("[HtmlUI][Multicol] column-height and column-wrap (Multicol 2): rows of columns") {
	// Eight 30px blocks, two columns 100px tall, a 14px gap between the rows (font-size 14 is the normal row gap).
	HtmlView *view = make_view("<style>body{margin:0;font-size:14px}.b{height:30px}#mc{width:600px;columns:2;column-gap:20px;column-height:100px}</style><div id='mc'>" + blocks(8) + "</div>");
	// Row 1 holds 100px of blocks in each column: b1..b3 and a third of b4 in the first, the rest of b4, b5, b6 and two thirds of b7 in the second.
	CHECK(rect_of(view, "b3").position.y == 60.0f);
	CHECK(rect_of(view, "b5").position.x == doctest::Approx(310.0f).epsilon(0.002));
	CHECK(rect_of(view, "b5").position.y == 20.0f);
	// Row 2 starts 100 + 14 below, and its columns are balanced; the container is as tall as two rows (the last one a full column-height).
	const Box &b8 = box_of(view, "b8");
	REQUIRE(b8.block_fragments.size() == 2);
	CHECK(b8.block_fragments[0].border_rect.position.y == 124.0f);
	CHECK(b8.block_fragments[1].border_rect.position.y == 114.0f);
	CHECK(rect_of(view, "mc").size.y == 214.0f);
	memdelete(view);
	// column-wrap: nowrap leaves the rest in overflow columns to the right, and everything is on one row.
	view = make_view("<style>body{margin:0;font-size:14px}.b{height:30px}#mc{width:600px;columns:2;column-gap:20px;column-height:100px;column-wrap:nowrap}</style><div id='mc'>" + blocks(8) + "</div>");
	CHECK(rect_of(view, "b8").position.x == doctest::Approx(620.0f).epsilon(0.002));
	CHECK(rect_of(view, "mc").size.y == 100.0f);
	memdelete(view);
	// column-wrap: wrap without a column-height takes the container's height, and row-gap sets the space between rows.
	view = make_view("<style>body{margin:0}.b{height:30px}#mc{width:600px;columns:2;column-gap:20px;height:60px;column-wrap:wrap;column-fill:auto;row-gap:25px}</style><div id='mc'>" + blocks(6) + "</div>");
	CHECK(rect_of(view, "b5").position.y == 85.0f);
	CHECK(rect_of(view, "b5").position.x == 0.0f);
	CHECK(rect_of(view, "b6").position.y == 115.0f);
	CHECK(rect_of(view, "b4").position.x == doctest::Approx(310.0f).epsilon(0.002));
	memdelete(view);
	// The rules of a second row sit under those of the first.
	view = make_view("<style>body{margin:0;font-size:14px}.b{height:30px}#mc{width:600px;columns:2;column-gap:20px;column-height:60px;column-rule:2px solid red}</style><div id='mc'>" + blocks(6) + "</div>");
	const Box &mc = box_of(view, "mc");
	REQUIRE(mc.column_rules.size() == 2);
	CHECK(mc.column_rules[1].position.y > mc.column_rules[0].position.y + 59.0f);
	CHECK(mc.column_rules[0].position.x == mc.column_rules[1].position.x);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column-height, column-wrap and column-rule-break: values") {
	HtmlView *view = make_view("<style>#a{column-height:50px;column-wrap:wrap;column-rule-break:intersection}#c{column-height:auto}#d{column-height:-1px;column-wrap:balance;column-rule-break:sometimes}</style><div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> d = view->get_element_by_id("d");
	CHECK(a->get_computed_style("column-height") == "50px");
	CHECK(a->get_computed_style("column-wrap") == "wrap");
	CHECK(a->get_computed_style("column-rule-break") == "intersection");
	CHECK(b->get_computed_style("column-height") == "auto");
	CHECK(b->get_computed_style("column-wrap") == "auto");
	CHECK(b->get_computed_style("column-rule-break") == "normal");
	// Invalid values are dropped, which leaves the initial ones.
	CHECK(d->get_computed_style("column-height") == "auto");
	CHECK(d->get_computed_style("column-wrap") == "auto");
	CHECK(d->get_computed_style("column-rule-break") == "normal");
	memdelete(view);
}

// Items that fill their lines: 30px of text, so nothing in them can be cut but the line boxes between them.
static const char *LINE_ITEMS = ".l{line-height:30px;font-size:14px}";

TEST_CASE("[HtmlUI][Multicol] a grid is cut between its rows, each row moving whole") {
	HtmlView *view = make_view(String("<style>body{margin:0}") + LINE_ITEMS + "#mc{width:600px;column-gap:20px;columns:2;height:70px;column-fill:auto}#g{display:grid;grid-template-columns:1fr 1fr;border:2px solid #000;padding:3px}</style>"
																			  "<div id='mc'><div id='g'><div id='g1' class='l'>1</div><div id='g2' class='l'>2</div><div id='g3' class='l'>3</div><div id='g4' class='l'>4</div><div id='g5' class='l'>5</div><div id='g6' class='l'>6</div></div></div>");
	const float col2 = (600.0f + 20.0f) / 2.0f;
	const Box &g = box_of(view, "g");
	REQUIRE(g.block_fragments.size() == 2);
	// 2 + 3 of border and padding above the first row, then two rows of 30 (the second ends at 65): the third does not fit, so it
	// starts the next column.
	CHECK(rect_of(view, "g1").position.y == 5.0f);
	CHECK(rect_of(view, "g3").position.y == 35.0f);
	CHECK(rect_of(view, "g5").position.y == 0.0f);
	CHECK(rect_of(view, "g5").position.x == doctest::Approx(col2 + 5.0f).epsilon(0.002));
	CHECK(rect_of(view, "g6").position.y == 0.0f);
	CHECK(rect_of(view, "g6").position.x > col2 + 100.0f);
	// The piece in the first column runs to its end; the second has no border or padding above it and ends under the last row.
	CHECK(g.block_fragments[0].border_rect.size.y == 70.0f);
	CHECK(g.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(g.block_fragments[1].border_rect.size.y == 35.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a row of a grid is cut through the space its items are stretched into") {
	HtmlView *view = make_view("<style>body{margin:0;line-height:20px}#mc{width:600px;column-gap:20px;columns:2;height:50px;column-fill:auto}#g{display:grid;grid-template-columns:1fr 1fr;grid-template-rows:30px 60px}</style>"
							   "<div id='mc'><div id='g'><div id='g1'>a</div><div id='g2'>b</div><div id='g3'>c</div><div id='g4'>d</div></div></div>");
	// The second row (30 to 90) begins in the first column (50 tall): its items are stretched and hold one line, so they are cut in the space under it.
	const Box &g3 = box_of(view, "g3");
	REQUIRE(g3.block_fragments.size() == 2);
	CHECK(g3.block_fragments[0].border_rect.position.y == 30.0f);
	CHECK(g3.block_fragments[0].border_rect.size.y == 20.0f);
	CHECK(g3.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(g3.block_fragments[1].border_rect.size.y == 40.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a column flex container is cut between its items, a row flex container where all its items allow") {
	HtmlView *view = make_view(String("<style>body{margin:0}") + LINE_ITEMS + "#mc{width:600px;column-gap:20px;columns:2;height:100px;column-fill:auto}#f{display:flex;flex-direction:column}</style>"
																			  "<div id='mc'><div id='f'><div id='f1' class='l'>1</div><div id='f2' class='l'>2</div><div id='f3' class='l'>3</div><div id='f4' class='l'>4</div></div></div>");
	CHECK(rect_of(view, "f3").position.y == 60.0f);
	CHECK(rect_of(view, "f4").position.y == 0.0f); // it would end at 120, past the 100 of the column
	CHECK(rect_of(view, "f4").position.x == doctest::Approx(310.0f).epsilon(0.002));
	REQUIRE(box_of(view, "f").block_fragments.size() == 2);
	memdelete(view);
	// A row whose items hold lines: it is cut between lines where every item has one, and the lines go on in the next column.
	view = make_view("<style>body{margin:0}#mc{width:600px;column-gap:20px;columns:2;height:80px;column-fill:auto;line-height:20px}#r{display:flex}#r>div{flex:1}</style>"
					 "<div id='mc'><div id='r'><div id='r1'>a<br>b<br>c<br>d<br>e<br>f</div><div id='r2'>a<br>b<br>c<br>d<br>e</div></div></div>");
	const Box &r1 = box_of(view, "r1");
	const Box &r2 = box_of(view, "r2");
	REQUIRE(r1.block_fragments.size() == 2);
	REQUIRE(r2.block_fragments.size() == 2);
	CHECK(r1.block_fragments[1].border_rect.position.y == 0.0f);
	CHECK(r1.block_fragments[1].border_rect.size.y == 40.0f);
	CHECK(r2.block_fragments[1].border_rect.size.y == 40.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a table is cut between rows, a row group ends with its last row and the spacing is not asked for room") {
	HtmlView *view = make_view("<style>body{margin:0}td{line-height:26px;padding:0}table{border-collapse:separate;border-spacing:0 4px}#mc{width:600px;column-gap:20px;columns:2;height:100px;column-fill:auto}</style>"
							   "<div id='mc'><table id='t' style='width:100%'><tbody id='tb'><tr id='r1'><td id='c1'>1</td></tr><tr id='r2'><td id='c2'>2</td></tr><tr id='r3'><td id='c3'>3</td></tr><tr id='r4'><td id='c4'>4</td></tr></tbody></table></div>");
	// Rows at 4, 34 and 64 (the third ends at 90); the fourth (94 to 120) does not fit in 100, and starts the next column.
	CHECK(rect_of(view, "r3").position.y == 64.0f);
	CHECK(rect_of(view, "r4").position.y == 0.0f);
	CHECK(rect_of(view, "r4").position.x == doctest::Approx(310.0f).epsilon(0.002));
	const Box &tb = box_of(view, "tb");
	REQUIRE(tb.block_fragments.size() == 2);
	// The group ends with the third row and the 4px of spacing under it, not at the end of the column; the table itself does reach it.
	CHECK(tb.block_fragments[0].border_rect.position.y == 4.0f);
	CHECK(tb.block_fragments[0].border_rect.size.y == 90.0f);
	REQUIRE(box_of(view, "t").block_fragments.size() == 2);
	CHECK(box_of(view, "t").block_fragments[0].border_rect.size.y == 100.0f);
	memdelete(view);
	// A cut inside a row, through the free space of its cell.
	view = make_view("<style>body{margin:0}td{height:60px;padding:0}table{border-collapse:separate;border-spacing:0}#mc{width:600px;column-gap:20px;columns:2;height:100px;column-fill:auto}</style>"
					 "<div id='mc'><table id='t'><tr id='r1'><td id='c1'></td></tr><tr id='r2'><td id='c2'></td></tr></table></div>");
	const Box &c2 = box_of(view, "c2");
	REQUIRE(c2.block_fragments.size() == 2);
	CHECK(c2.block_fragments[0].border_rect.size.y == 40.0f);
	CHECK(c2.block_fragments[1].border_rect.size.y == 20.0f);
	memdelete(view);
}

// Cost of a from-scratch layout in columns against the same content in one column of the same width (board task 234): the
// numbers are printed with HTML_UI_PERF=1, and the test only checks that the layouts finish.
static double multicol_layout_cpu_ms(const String &p_css, const String &p_html, int p_runs, bool p_paint = false) {
	TestHtmlUIPerf::Page page(p_html, "body{margin:0;font-family:PerfInter;font-size:14px;line-height:20px}" + p_css);
	page.paint_enabled = p_paint;
	page.update(true); // warm: fonts and text shaping
	LocalVector<double> t;
	for (int i = 0; i < p_runs; i++) {
		page.update(true);
		t.push_back(p_paint ? (page.t_build + page.t_paint) : page.c_layout);
	}
	return TestHtmlUIPerf::Sample::median(t) / 1000.0;
}

TEST_CASE("[HtmlUI][Multicol][Perf] a layout in columns against one column") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 40 : 1;
	struct Shape {
		const char *name;
		String html;
	};
	Shape shapes[5];
	shapes[0].name = "300 paragraphs of 3 to 4 lines";
	shapes[1].name = "3,000 one line blocks";
	shapes[2].name = "300 cards (a heading, 2 paragraphs, a list of 4)";
	shapes[3].name = "300 break-inside: avoid cards of varying height";
	shapes[4].name = "2,000 lines of text in one paragraph";
	shapes[3].html = "<div id='mc'>";
	shapes[4].html = "<div id='mc'><p>";
	shapes[0].html = "<div id='mc'>";
	shapes[1].html = "<div id='mc'>";
	shapes[2].html = "<div id='mc'>";
	for (int i = 0; i < 300; i++) {
		shapes[0].html += vformat("<p>Paragraph %d of some text that wraps over a few lines in a column of this width, with <b>bold</b> and <i>other</i> parts in it, so each paragraph holds three or four lines.</p>", i);
		shapes[2].html += vformat("<div class='card'><h4>Card %d</h4><p>First paragraph of the card, long enough to wrap onto a second line.</p><p>Second.</p><ul><li>one<li>two<li>three<li>four</ul></div>", i);
	}
	for (int i = 0; i < 300; i++) {
		shapes[3].html += vformat("<div class='card' style='break-inside:avoid;height:%dpx'>Card %d</div>", 20 + (i * 37) % 90, i);
	}
	for (int i = 0; i < 6000; i++) {
		shapes[4].html += vformat("word%d ", i);
	}
	shapes[4].html += "</p>";
	for (int i = 0; i < 3000; i++) {
		shapes[1].html += vformat("<div>Line %d</div>", i);
	}
	for (Shape &sh : shapes) {
		sh.html += "</div>";
	}
	const String common = "p{margin:0 0 8px}.card{margin:0 0 10px;padding:4px;border:1px solid}h4{margin:0}ul{margin:0;padding-left:20px}";
	for (const Shape &sh : shapes) {
		const double one = multicol_layout_cpu_ms(common + "#mc{width:200px}", sh.html, RUNS);
		const double three = multicol_layout_cpu_ms(common + "#mc{width:640px;column-count:3;column-gap:20px}", sh.html, RUNS);
		const double fixed = multicol_layout_cpu_ms(common + "#mc{width:640px;column-count:3;column-gap:20px;height:2000px;column-fill:auto}", sh.html, RUNS);
		if (print) {
			const double pone = multicol_layout_cpu_ms(common + "#mc{width:200px}", sh.html, RUNS, true);
			const double pthree = multicol_layout_cpu_ms(common + "#mc{width:640px;column-count:3;column-gap:20px}", sh.html, RUNS, true);
			print_line(vformat("multicol paint perf, %s: display list and replay, one column %.3f ms, 3 columns %.3f ms (%.2fx)", sh.name, pone, pthree, pthree / pone));
			print_line(vformat("multicol perf, %s, layout thread CPU: one column %.3f ms, 3 columns balanced %.3f ms (%.2fx), 3 columns fixed height %.3f ms (%.2fx)", sh.name, one, three, three / one, fixed, fixed / one));
		}
		CHECK(one > 0.0);
	}
}

// An edit of one paragraph, laid out incrementally: in one column the paragraph's own region is laid out again, in columns the
// paragraph and the container's own flow are, and what did not change is put back from its columns and moved into them again.
static double multicol_edit_cpu_ms(const String &p_css, const String &p_html, int p_runs, bool &r_incremental) {
	TestHtmlUIPerf::Page page(p_html, "body{margin:0;font-family:PerfInter;font-size:14px;line-height:20px}" + p_css);
	page.update(true);
	page.update(true);
	LocalVector<double> t;
	r_incremental = true;
	for (int i = 0; i < p_runs; i++) {
		page.dom.set_attribute(page.id("e150"), "class", (i & 1) == 0 ? "x" : "");
		page.update();
		t.push_back(page.c_layout);
		r_incremental = r_incremental && page.layout_was_incremental;
	}
	return TestHtmlUIPerf::Sample::median(t) / 1000.0;
}

TEST_CASE("[HtmlUI][Multicol][Perf] an edit inside columns against one column") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 40 : 2;
	String html = "<div id='mc'>";
	for (int i = 0; i < 300; i++) {
		html += vformat("<p id='e%d'>Paragraph %d of some text that wraps over a few lines in a column of this width, with <b>bold</b> and <i>other</i> parts in it, so each paragraph holds three or four lines.</p>", i, i);
	}
	html += "</div>";
	const String common = "p{margin:0 0 8px}.x{height:80px;background:#eee}";
	bool inc_one = false;
	bool inc_three = false;
	const double one = multicol_edit_cpu_ms(common + "#mc{width:200px}", html, RUNS, inc_one);
	const double three = multicol_edit_cpu_ms(common + "#mc{width:640px;column-count:3;column-gap:20px}", html, RUNS, inc_three);
	if (print) {
		print_line(vformat("multicol edit perf, 300 paragraphs, one paragraph resized: one column %.3f ms (incremental: %s), 3 columns %.3f ms (incremental: %s, %.2fx)", one, inc_one ? "yes" : "no", three, inc_three ? "yes" : "no", three / one));
	}
	CHECK(one > 0.0);
	CHECK(inc_three);
}

// ---- Nested multicol containers (Chrome 159 is the reference: parity fixtures multicol_nested_*)

static String nested_lines(int p_n) {
	String h;
	for (int i = 1; i <= p_n; i++) {
		h += vformat("<p class='l' id='p%d'>%d</p>", i, i);
	}
	return h;
}

TEST_CASE("[HtmlUI][Multicol] a nested multicol container carries on in a new row of columns in the next outer column") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}p{margin:0}.l{height:20px}#o{width:600px;column-gap:20px;columns:2;height:200px;column-fill:auto}#i{columns:2;column-gap:10px;column-rule:2px solid #000}</style>";
	HtmlView *view = make_view(style + "<div id='o'><p class='l' id='a'>a</p><div id='i'>" + nested_lines(30) + "</div><p class='l' id='z'>z</p></div>");
	// 180px of the first outer column are left for the nested container: 9 lines in each of its two columns, 18 lines.
	CHECK(rect_of(view, "p9").position == Point2(0, 180));
	CHECK(rect_of(view, "p10").position == Point2(150, 20));
	CHECK(rect_of(view, "p18").position == Point2(150, 180));
	// The rest in the second outer column: a new row of two columns, balanced (12 lines, 6 each), and what follows under it.
	CHECK(rect_of(view, "p19").position == Point2(310, 0));
	CHECK(rect_of(view, "p24").position == Point2(310, 100));
	CHECK(rect_of(view, "p25").position == Point2(460, 0));
	CHECK(rect_of(view, "z").position == Point2(310, 120));
	const Box &i = box_of(view, "i");
	REQUIRE(i.block_fragments.size() == 2);
	CHECK(i.block_fragments[0].border_rect == Rect2(0, 20, 290, 180));
	CHECK(i.block_fragments[1].border_rect == Rect2(310, 0, 290, 120));
	// One rule between the columns of each row, in the outer column of its row.
	REQUIRE(i.column_rules.size() == 2);
	CHECK(i.column_rules[0].position.x < 290.0f);
	CHECK(i.column_rules[1].position.x > 310.0f);
	CHECK(i.column_rules[1].size.y == 120.0f);
	memdelete(view);

	// Balanced outer columns: the nested container's first row is as tall as the outer columns turn out to be.
	view = make_view(style + "<style>#o{height:auto;column-fill:balance}</style><div id='o'><p class='l' id='a'>a</p><div id='i'>" + nested_lines(30) + "</div><p class='l' id='z'>z</p></div>");
	CHECK(rect_of(view, "o").size.y == 180.0f);
	CHECK(rect_of(view, "p9").position == Point2(150, 20));
	CHECK(rect_of(view, "p17").position == Point2(310, 0));
	CHECK(rect_of(view, "z").position == Point2(310, 140));
	memdelete(view);

	// No room for a line in what is left of the column: the whole container starts in the next one.
	view = make_view(style + "<style>#o{height:183px}</style><div id='o'><p class='l' id='a1' style='height:180px'>a</p><div id='i'>" + nested_lines(10) + "</div></div>");
	CHECK(rect_of(view, "p1").position == Point2(310, 0));
	CHECK(box_of(view, "i").block_fragments.is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] widows are given up when moving lines would leave the column fewer than orphans") {
	// Three lines of 20px, 80px of column left for two: with orphans 2 and widows 2 Chrome cuts after the second line (the widows
	// violation costs nothing, moving a line would break the orphans); multicol_orphans_matrix holds the other combinations.
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}#mc{width:400px;column-gap:20px;columns:2;height:100px;column-fill:auto}p{margin:0;width:50px}</style>";
	HtmlView *view = make_view(style + "<div id='mc'><div style='height:60px'></div><p id='a'>wwwww wwwww wwwww</p></div>");
	REQUIRE(box_of(view, "a").block_fragments.size() == 2);
	CHECK(box_of(view, "a").block_fragments[0].border_rect.size.y == 40.0f);
	CHECK(box_of(view, "a").block_fragments[1].border_rect.size.y == 20.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] column-rule-break: none carries a rule through the gap between rows of columns") {
	const String style = "<style>body{margin:0}.mc{width:380px;column-count:3;column-gap:20px;column-height:60px;column-wrap:wrap;row-gap:20px;column-rule:4px solid #000}.mc>div{height:26px;margin:2px 0}</style>";
	String blocks;
	for (int i = 0; i < 12; i++) {
		blocks += "<div></div>";
	}
	HtmlView *view = make_view(style + "<div class='mc' id='a'>" + blocks + "</div><div class='mc' id='b' style='column-rule-break:none'>" + blocks + "</div>");
	CHECK(box_of(view, "a").column_rules.size() == 4); // two rules in each of the two rows
	const Box &b = box_of(view, "b");
	REQUIRE(b.column_rules.size() == 2);
	CHECK(b.column_rules[0].size.y == 140.0f); // both rows and the gap between them, the last row as tall as the column-height
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a table row is not cut between the lines of a cell that would leave it one, and breaks inside a one cell row count for the row") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}#mc{width:420px;column-gap:20px;columns:2;height:100px;column-fill:auto}table{border-collapse:separate;border-spacing:0;width:100%}td{padding:0;vertical-align:top}</style>";
	HtmlView *view = make_view(style + "<div id='mc'><table><tr><td style='height:60px'></td></tr><tr id='r'><td id='c1'>a</td><td id='c2'>x<br>y<br>z</td></tr></table></div>");
	// The second cell holds three lines, the row starts at 60: two lines fit, which leaves the cell one for the next column.
	REQUIRE(box_of(view, "r").block_fragments.size() == 2);
	memdelete(view);
	view = make_view(style + "<div id='mc'><table><tr><td style='height:80px'></td></tr><tr id='r'><td id='c1'>a</td><td id='c2'>x<br>y</td></tr></table></div>");
	// One line of the two cells' two fits: the cell would be left with one line in this column (orphans 2), the row moves on whole.
	CHECK(box_of(view, "r").block_fragments.is_empty());
	CHECK(rect_of(view, "r").position.x > 200.0f);
	memdelete(view);
	view = make_view(style + "<div id='mc'><table><tr><td><div id='q1' style='height:20px'></div></td></tr><tr><td><div id='q2' style='height:20px;break-after:column'></div></td></tr><tr><td><div id='q3' style='height:20px'></div></td></tr></table></div>");
	CHECK(rect_of(view, "q3").position.x > 200.0f);
	CHECK(rect_of(view, "q2").position.x < 200.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a table that ends a set of columns drops the spacing under its last row, with or without edges, and keeps it when cut") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}.mc{width:420px;column-gap:20px;columns:2}table{width:100%;border-spacing:6px 4px}td{padding:2px}</style>";
	HtmlView *view = make_view(style + "<div class='mc' id='a'><table id='t1'><tr><td>one</td></tr></table></div>"
									   "<div class='mc' id='b'><table id='t2' style='padding:10px;border:5px solid #484'><tr><td>one</td></tr></table></div>");
	CHECK(rect_of(view, "t1").size == Size2(200, 28)); // 4 above the row, the row of 24: the 4 under it are not in the box
	CHECK(rect_of(view, "a").size.y == 28.0f);
	CHECK(rect_of(view, "t2").size == Size2(200, 58)); // the same, inside 5px of border and 10px of padding
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a column-span: all that is not a child splits the boxes around it into a part above and a part below") {
	const String style = "<!DOCTYPE html><style>body{margin:0}#mc{width:600px;column-gap:20px;columns:3}#w{padding:8px 6px;border:2px solid #000}.b{height:30px;break-inside:avoid}#s{column-span:all;height:24px}</style>";
	HtmlView *view = make_view(style + "<div id='mc'><div id='w'><div class='b' id='a1'></div><div class='b' id='a2'></div><div id='s'></div><div class='b' id='b1'></div><div class='b' id='b2'></div><div class='b' id='b3'></div></div></div><div id='after'></div>");
	// The spanner is across the whole width, under the part of the box above it (its first set of columns) and above the part below.
	CHECK(rect_of(view, "s") == Rect2(0, 40, 600, 24));
	CHECK(rect_of(view, "a1").position == Point2(8, 10));
	CHECK(rect_of(view, "a2").position.x == doctest::Approx(COL + 8.0f).epsilon(0.002));
	CHECK(rect_of(view, "a2").position.y == 0.0f);
	CHECK(rect_of(view, "b1").position == Point2(8, 64));
	CHECK(rect_of(view, "b2").position.x == doctest::Approx(COL + 8.0f).epsilon(0.002));
	CHECK(rect_of(view, "b3").position.x == doctest::Approx(2.0f * COL + 8.0f).epsilon(0.002));
	CHECK(rect_of(view, "b3").position.y == 64.0f);
	CHECK(rect_of(view, "mc").size.y == doctest::Approx(104.0f).epsilon(0.001)); // the balanced height of the set below is found in steps
	CHECK(rect_of(view, "after").position.y == doctest::Approx(104.0f).epsilon(0.001));
	// The box is one box with four pieces: the part above has the block-start edges, the part below the block-end edges.
	const Box &w = box_of(view, "w");
	REQUIRE(w.block_fragments.size() >= 4);
	CHECK(w.block_fragments[0].first);
	for (int i = 0; i < 4; i++) {
		CHECK(!w.block_fragments[i].last);
		CHECK(w.block_fragments[i].first == (i == 0));
	}
	CHECK(!w.block_fragments[4].first);
	CHECK(w.block_fragments[4].last);
	CHECK(w.block_fragments[0].border_rect == Rect2(0, 0, 186.65625f, 40));
	CHECK(w.block_fragments[2].border_rect.position.y == 64.0f);
	CHECK(w.block_fragments[4].border_rect.position.y == 64.0f);
	CHECK(w.block_fragments[4].border_rect.size.y == doctest::Approx(40.0f));
	CHECK(w.border_rect.position == Point2(0, 0));
	CHECK(w.border_rect.size.y == doctest::Approx(104.0f).epsilon(0.001));
	CHECK(w.border.top == 2.0f);
	CHECK(w.border.bottom == 2.0f);
	CHECK(w.padding.top == 8.0f);
	CHECK(w.padding.bottom == 8.0f);
	memdelete(view);

	// A spanner under two boxes, one of them a block that the layout cannot split (a scroll container): that one is no spanner's parent.
	view = make_view(style + "<div id='mc'><div id='w'><div class='b' id='a1'></div><div id='o' style='overflow:hidden'><div id='s'></div></div><div class='b' id='b1'></div></div></div>");
	CHECK(box_of(view, "w").block_fragments.size() < 4);
	CHECK(rect_of(view, "s").size.x < 300.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] incremental layout with a column-span: all deeper than a child equals a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page("<div id='top' class='card'>before</div><div id='mc' style='columns:3;column-gap:12px;width:500px;column-rule:1px solid'>"
				 "<p id='p0'>first paragraph of the container</p><div id='w' class='card'><p id='a1'>Hello world and more text so the paragraph spans some lines</p><div id='x' class='card'><p id='a2'>nested one</p><h3 id='s' style='column-span:all'>heading</h3><p id='b2'>after the heading, still inside the nested box and its parent</p></div><p id='b1'>tail of the outer box</p></div><p id='z'>last</p></div><div id='after' class='card'>after</div>",
			"");
	const Fixture::Edit edits[] = {
		{ "a1", "t", LONG_TEXT },
		{ "b2", "t", LONG_TEXT },
		{ "s", "t", LONG_TEXT },
		{ "s", "s", "column-span:none" },
		{ "s", "s", "column-span:all" },
		{ "w", "s", "padding:20px;border:5px solid" },
		{ "x", "s", "margin:30px 0" },
		{ "b1", "t", "x" },
		{ "p0", "t", LONG_TEXT },
		{ "mc", "s", "columns:2;column-gap:12px;width:500px" },
		{ "mc", "s", "columns:3;column-gap:12px;width:500px;height:150px" },
		{ "w", "a", "appended" },
		{ "x", "r", "" },
		{ "mc", "s", "columns:3;column-gap:12px;width:500px" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
	CHECK(page.incremental_count > 0);
}

TEST_CASE("[HtmlUI][Multicol] a table row is aligned by the cuts of the layout pass that last placed it, after a nested container changed them") {
	// The nested container is laid out in rows by the outer columns (a second pass), which moves the table: the row the cut passes through
	// in the first pass is no longer cut in the second, and its cells go back to their own vertical-align (Chrome: the middle).
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}p{margin:0}#o{columns:2;column-gap:20px;width:420px;column-fill:auto;height:100px}#n{columns:2;column-gap:10px}table{border-collapse:separate;border-spacing:0;width:100%}td{padding:0;vertical-align:middle}</style>";
	String n;
	for (int i = 0; i < 19; i++) {
		n += vformat("n%d<br>", i);
	}
	const String html = style + "<div id='o'><p id='p'>p</p><div id='n'>" + n + "</div><table><tbody><tr id='r0'><td id='c0a'>x0<br>x1</td><td id='c0b'>y0<br>y1</td></tr><tr id='r1'><td id='c1a'>x0</td><td id='c1b'>y0<br>y1<br>y2<br>y3</td></tr></tbody></table></div>";
	HtmlView *view = make_view(html);
	const Box &c1a = box_of(view, "c1a");
	REQUIRE(c1a.lines.size() == 1);
	CHECK(rect_of(view, "r1").size.y == 80.0f);
	CHECK(c1a.lines[0].rect.position.y == rect_of(view, "r1").position.y + 30.0f);
	memdelete(view);

	using namespace TestHtmlUIIncremental;
	IncPage page(html, "");
	const Fixture::Edit edits[] = {
		{ "c1b", "t", "y0" },
		{ "c1b", "t", LONG_TEXT },
		{ "n", "s", "color:red" },
		{ "p", "t", LONG_TEXT },
		{ "p", "t", "p" },
		{ "o", "s", "height:140px" },
		{ "o", "s", "height:100px" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
}

TEST_CASE("[HtmlUI][Multicol] a table cut over balanced columns: the spacing under its last row counts in the first guess and takes no room") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}.mc{width:420px;column-gap:20px;columns:2}table{width:100%;border-spacing:6px}td{padding:2px}</style>";
	HtmlView *view = make_view(style + "<div class='mc' id='a'><table style='padding:10px;border:5px solid #484'><tr><td>one</td></tr><tr><td>two</td></tr></table></div>"
									   "<div class='mc' id='b'><table style='padding:12px;border:4px solid #484'><tr><td>1</td></tr><tr><td>2</td></tr><tr><td>3</td></tr><tr><td>4</td></tr><tr><td>5</td></tr></table></div>");
	// Two rows in two columns: Chrome's first guess for the column height is half of all of it, the spacing under the last row too (96 / 2).
	CHECK(rect_of(view, "a").size.y == 48.0f);
	// Five rows: two in the first column and three in the second, which is as tall as its rows and edges are, the spacing under the
	// last row not counted (the table piece is cut off at the column's end): 16 above, 6 before each row, 3 rows, 16 below.
	CHECK(rect_of(view, "b").size.y == 100.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] the items of a flex or grid line are cut each on its own: a forced break inside one of them, and what follows the line") {
	const String style = "<!DOCTYPE html><style>body{margin:0}#mc{width:600px;column-gap:20px;columns:3;height:80px;column-fill:auto}.r{display:flex}.r>div{flex:1}.g{display:grid;grid-template-columns:1fr 1fr}.u{height:20px}</style>";
	const String items = "<div id='A'><div class='u' id='a1'></div><div class='u' id='a2' style='break-before:column'></div></div><div id='B'><div class='u' id='b1'></div><div class='u' id='b2'></div><div class='u' id='b3'></div><div class='u' id='b4'></div><div class='u' id='b5'></div></div>";
	for (const char *kind : { "r", "g" }) {
		HtmlView *view = make_view(style + "<div id='mc'><div class='" + kind + "' id='band'>" + items + "</div><div class='u' id='z'></div></div>");
		const String k = kind;
		// A is cut at its forced break, B where its column ends: A's second block and B's fifth are both at the top of the second column.
		CHECK_MESSAGE(rect_of(view, "a1").position == Point2(0, 0), k);
		CHECK_MESSAGE(rect_of(view, "a2").position.x == doctest::Approx(COL).epsilon(0.002), k);
		CHECK_MESSAGE(rect_of(view, "a2").position.y == 0.0f, k);
		for (int i = 1; i <= 4; i++) {
			CHECK_MESSAGE(rect_of(view, vformat("b%d", i)).position.y == (float)(i - 1) * 20.0f, k);
			CHECK_MESSAGE(rect_of(view, vformat("b%d", i)).position.x < COL, k);
		}
		CHECK_MESSAGE(rect_of(view, "b5").position.x > COL, k);
		CHECK_MESSAGE(rect_of(view, "b5").position.y == 0.0f, k);
		// The line is as tall in the second column as the most its items have left (20), and what follows comes up to it.
		CHECK_MESSAGE(rect_of(view, "z").position.x == doctest::Approx(COL).epsilon(0.002), k);
		CHECK_MESSAGE(rect_of(view, "z").position.y == 20.0f, k);
		// The items are stretched to the line: B's fragment in the second column is as tall as the line there.
		const Box &b = box_of(view, "B");
		REQUIRE_MESSAGE(b.block_fragments.size() == 2, k);
		CHECK_MESSAGE(b.block_fragments[1].border_rect.size.y == 20.0f, k);
		CHECK_MESSAGE(b.block_fragments[0].border_rect.size.y == 80.0f, k);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Multicol] side by side paragraphs keep their own widows: each is cut where it has enough lines left") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}#mc{width:600px;column-gap:20px;columns:2;height:80px;column-fill:auto}.r{display:flex}.r>div{flex:1}</style>";
	HtmlView *view = make_view(style + "<div id='mc'><div class='r'><div id='A'>a<br>b<br>c<br>d<br>e<br>f</div><div id='B'>a<br>b<br>c<br>d<br>e</div></div></div>");
	// A (six lines) is cut after four, B (five) after three: with four lines it would leave one for the second column, under the two widows.
	const Box &a = box_of(view, "A");
	const Box &b = box_of(view, "B");
	REQUIRE(a.lines.size() == 6);
	REQUIRE(b.lines.size() == 5);
	const float a_y[] = { 0, 20, 40, 60, 0, 20 };
	const float b_y[] = { 0, 20, 40, 0, 20 };
	for (int i = 0; i < 6; i++) {
		CHECK(a.lines[i].rect.position.y == a_y[i]);
	}
	for (int i = 0; i < 5; i++) {
		CHECK(b.lines[i].rect.position.y == b_y[i]);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] incremental layout of side by side items cut each on its own equals a layout from scratch") {
	using namespace TestHtmlUIIncremental;
	IncPage page("<div id='top' class='card'>before</div><div id='mc' style='columns:3;column-gap:12px;width:500px;height:120px;column-fill:auto'>"
				 "<p id='p0'>intro</p><div id='band' style='display:flex'><div id='ia'><p id='a1'>one</p><p id='a2' style='break-before:column'>two</p></div><div id='ib'><p id='b1'>Hello world and more text so the paragraph spans some lines</p></div></div><p id='z'>after the line</p></div><div id='after' class='card'>after</div>",
			"");
	const Fixture::Edit edits[] = {
		{ "b1", "t", LONG_TEXT },
		{ "a1", "t", LONG_TEXT },
		{ "a2", "s", "break-before:auto" },
		{ "a2", "s", "break-before:column" },
		{ "band", "s", "display:grid;grid-template-columns:1fr 1fr" },
		{ "band", "s", "display:flex;align-items:flex-start" },
		{ "z", "t", LONG_TEXT },
		{ "mc", "s", "columns:2;column-gap:12px;width:500px;height:120px;column-fill:auto" },
		{ "mc", "s", "columns:3;column-gap:12px;width:500px" },
		{ "ib", "a", "appended" },
		{ "band", "s", "display:flex" },
	};
	for (const Fixture::Edit &e : edits) {
		apply_edit(page, e);
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("after editing %s (%s): %s", e.id, e.kind, d));
	}
	CHECK(page.incremental_count > 0);
}

TEST_CASE("[HtmlUI][Multicol] the part of a box above a column-span: all ends with the margin of its last child, as far as the column goes") {
	const String style = "<!DOCTYPE html><style>body{margin:0;line-height:20px}#mc{columns:3;column-gap:20px;width:600px}p{margin:12px 0}h2{margin:15px 0 25px;height:24px;font-size:16px;line-height:24px;column-span:all}.w{padding:8px 6px;border:2px solid #080;margin:10px 0}.x{padding:4px;border:1px solid #a60;margin:6px 0}</style>";
	HtmlView *view = make_view(style + "<div id='mc'><div class='w' id='w'><p id='a'>1<br>2<br>3<br>4<br>5<br>6<br>7</p><h2 id='s'>S</h2><p id='b'>1<br>2</p></div></div>"
									   "<div id='mc2' style='columns:3;column-gap:20px;width:600px;margin-top:300px'><div class='w' id='w2'><p id='a2'>1<br>2<br>3<br>4<br>5</p><div class='x' id='x2'><p id='c2'>1<br>2<br>3<br>4</p><h2 id='s2'>S</h2><p id='d2'>1<br>2</p></div><p id='e2'>1<br>2</p></div></div>");
	// Chrome 159 (fragments of the box, from getClientRects): above the spanner the last piece reaches the margin under its last child
	// (52 = 40 + 12), a piece that carries on fills its column (72); the margin does not go past the end of the column.
	const Box &w = box_of(view, "w");
	REQUIRE(w.block_fragments.size() >= 4);
	CHECK(w.block_fragments[0].border_rect == Rect2(0, 10, 186.65625f, 62));
	CHECK(w.block_fragments[1].border_rect.size.y == 72.0f);
	CHECK(w.block_fragments[2].border_rect.size.y == 52.0f);
	// Below the spanner the box starts at the top of the columns (136 = the spanner's end and its margin), the first paragraph's margin inside it.
	CHECK(w.block_fragments[3].border_rect.position.y == 136.0f);
	// Two boxes split by the same spanner: both reach the bottom of the column here, where the margin of the last paragraph goes past it.
	const Box &w2 = box_of(view, "w2");
	REQUIRE(w2.block_fragments.size() >= 3);
	CHECK(w2.block_fragments[2].border_rect.size.y == 97.0f);
	const Box &x2 = box_of(view, "x2");
	REQUIRE(x2.block_fragments.size() >= 1);
	CHECK(x2.block_fragments[0].border_rect.size.y == 97.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Multicol] a container whose only content is empty inline boxes has no lines to move: it lays out where Chrome puts the boxes (task 796)") {
	// `<i></i>` makes an inline formatting context with no line box. The columns used to look up the first line's shift and
	// stopped with "Index p_index = 0 out of bounds". The keyword children are the page the crash was reported with.
	const String style = "<!DOCTYPE html><style>body{margin:0}.mc{padding:5px;width:600px}</style>";
	const char *pages[] = {
		"<div class='mc' id='a' style='column-count:2'><i id='i'></i></div>",
		"<div class='mc' id='a' style='column-count:2'><i id='i' style='column-count:inherit'></i><u style='column-count:initial'></u><b style='column-count:unset'></b><s></s></div>",
		"<div class='mc' id='a' style='column-width:150px'><i id='i' style='column-width:inherit'><u></u></i></div>",
		"<div class='mc' id='a' style='columns:3 10px'><i id='i' style='columns:unset'></i><u style='columns:initial'></u></div>",
		"<div class='mc' id='a' style='column-count:2;column-fill:auto;height:80px'><i id='i'></i></div>",
		"<div style='column-count:2'><div class='mc' id='a' style='column-count:2'><i id='i'></i></div></div>",
	};
	for (const char *page : pages) {
		HtmlView *view = make_view(style + page);
		const Box &a = box_of(view, "a");
		const Box &i = box_of(view, "i");
		// Chrome 159: an empty inline box sits at the content origin and has no size (parity fixture multicol_empty_inline).
		CHECK(i.border_rect.position.x == a.border_rect.position.x + 5.0f);
		CHECK(i.border_rect.position.y == a.border_rect.position.y + 5.0f);
		CHECK(i.border_rect.size == Size2());
		// And it lays out the same again after an edit.
		view->get_element_by_id("a")->set_style("width", "500px");
		view->update_now();
		CHECK(box_of(view, "i").border_rect.size == Size2());
		memdelete(view);
	}
}

} // namespace TestHtmlUIMulticol
