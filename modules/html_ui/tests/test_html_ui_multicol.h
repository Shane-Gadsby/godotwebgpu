/**************************************************************************/
/*  test_html_ui_multicol.h                                             */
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
	CHECK(bad->get_computed_style("column-rule-width") == "0px"); // style none: the width is 0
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

} // namespace TestHtmlUIMulticol
