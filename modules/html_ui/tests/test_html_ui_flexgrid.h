/**************************************************************************/
/*  test_html_ui_flexgrid.h                                               */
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

#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"

// Flex and grid layout (flexgrid work package). Every expected number is worked out by hand from the CSS Flexbox 1 and
// CSS Grid 2 algorithms; the comment above each case shows the arithmetic.

namespace TestHtmlUIFlexGrid {

using namespace HtmlUI;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((float)(m_got) - (float)(m_want)) < 0.02f, "got ", (float)(m_got), ", expected ", (float)(m_want))

struct Scene {
	Dom dom;
	StyleResult styles;
	LayoutTree tree;
	LayoutEngine engine;

	Scene() {
		Box root;
		root.style = new_style();
		tree.boxes.push_back(root);
		engine.attach(tree, dom, styles);
	}
	~Scene() {
		tree.clear();
		FontResolver::clear_font_faces();
	}

	// A leaf holding real text in a monospace font (JetBrains Mono: 0.6 em per character) at 10px, line height 20: every
	// character is 6px wide. The box wraps like text and its min-content is its longest word.
	BoxId text_leaf(BoxId p_parent, const String &p_text) {
		Ref<FontFile> f;
		f.instantiate();
		CHECK(f->load_dynamic_font("thirdparty/fonts/JetBrainsMono_Regular.woff2") == OK);
		FontResolver::register_font_face("htmlui-mono", 400, FONT_STYLE_NORMAL, f);
		const BoxId id = add(p_parent);
		B(id).has_inline_children = true;
		ComputedStyle &st = S(id);
		st.font_family.push_back("htmlui-mono");
		st.font_size = 10;
		st.line_height.kind = LineHeight::LENGTH;
		st.line_height.value = 20;
		Box t;
		t.type = BOX_TEXT;
		t.inline_level = true;
		t.style = &st;
		t.text = p_text;
		t.parent = id;
		const BoxId tid = tree.boxes.size();
		tree.boxes.push_back(t);
		tree.boxes[id].first_child = tid;
		tree.boxes[id].last_child = tid;
		return id;
	}

	ComputedStyle *new_style() {
		ComputedStyle *s = memnew(ComputedStyle);
		s->display = DISPLAY_BLOCK;
		tree.anonymous_styles.push_back(s);
		return s;
	}
	ComputedStyle &S(BoxId p_id) { return const_cast<ComputedStyle &>(*tree.boxes[p_id].style); }
	Box &B(BoxId p_id) { return tree.boxes[p_id]; }
	Rect2 R(BoxId p_id) { return tree.boxes[p_id].border_rect; }

	BoxId add(BoxId p_parent, BoxType p_type = BOX_BLOCK_CONTAINER) {
		Box b;
		b.type = p_type;
		b.style = new_style();
		b.parent = p_parent;
		const BoxId id = tree.boxes.size();
		tree.boxes.push_back(b);
		Box &par = tree.boxes[p_parent];
		if (par.last_child == INVALID_BOX) {
			par.first_child = id;
		} else {
			tree.boxes[par.last_child].next_sibling = id;
		}
		tree.boxes[p_parent].last_child = id;
		return id;
	}
	BoxId flex(BoxId p_parent = 0) {
		const BoxId id = add(p_parent, BOX_FLEX);
		S(id).display = DISPLAY_FLEX;
		return id;
	}
	BoxId grid(BoxId p_parent = 0) {
		const BoxId id = add(p_parent, BOX_GRID);
		S(id).display = DISPLAY_GRID;
		return id;
	}
	// A leaf box; w/h < 0 leave the property auto. `content` sets the size of its own content (Box::intrinsic_size).
	BoxId item(BoxId p_parent, float p_w = -1, float p_h = -1, Vector2 p_content = Vector2(0, 0)) {
		const BoxId id = add(p_parent);
		if (p_w >= 0) {
			S(id).width = Length::make_px(p_w);
		}
		if (p_h >= 0) {
			S(id).height = Length::make_px(p_h);
		}
		B(id).intrinsic_size = p_content;
		return id;
	}
	void run(BoxId p_box, float p_w, float p_h = -1) {
		S(p_box).width = Length::make_px(p_w);
		if (p_h >= 0) {
			S(p_box).height = Length::make_px(p_h);
		}
		AvailableSpace sp;
		sp.width = p_w;
		sp.height = p_h;
		engine.layout_box(p_box, sp, p_w, p_h);
	}
};

static Length px(float p_v) {
	return Length::make_px(p_v);
}
static Length auto_len() {
	return Length::make(Length::AUTO);
}

static GridTrackEntry t_px(float p_v, const char *p_name_before = nullptr) {
	GridTrackEntry e;
	e.size.kind = GridTrackSize::LENGTH;
	e.size.min = px(p_v);
	e.size.max = px(p_v);
	if (p_name_before) {
		e.line_names_before.push_back(StringName(p_name_before));
	}
	return e;
}
static GridTrackEntry t_fr(float p_fr) {
	GridTrackEntry e;
	e.size.kind = GridTrackSize::FLEX;
	e.size.fr = p_fr;
	return e;
}
static GridTrackEntry t_auto() {
	GridTrackEntry e;
	e.size.kind = GridTrackSize::LENGTH;
	e.size.min = auto_len();
	e.size.max = auto_len();
	return e;
}
static GridTrackEntry t_minmax_fr(float p_min_px, float p_fr) {
	GridTrackEntry e;
	e.size.kind = GridTrackSize::MINMAX;
	e.size.min = px(p_min_px);
	e.size.max_is_fr = true;
	e.size.fr = p_fr;
	return e;
}
static GridTrackList track_list(std::initializer_list<GridTrackEntry> p_tracks) {
	GridTrackList l;
	l.none = false;
	for (const GridTrackEntry &t : p_tracks) {
		l.tracks.push_back(t);
	}
	return l;
}
static GridTrackList repeat_list(GridRepeat::Kind p_kind, int p_count, GridTrackEntry p_track) {
	GridTrackList l;
	l.none = false;
	GridRepeat r;
	r.kind = p_kind;
	r.count = p_count;
	r.insert_index = 0;
	r.tracks.push_back(p_track);
	l.repeats.push_back(r);
	return l;
}
static GridLine line(int p_v) {
	GridLine g;
	g.kind = GridLine::LINE;
	g.value = p_v;
	return g;
}
static GridLine span(int p_n) {
	GridLine g;
	g.kind = GridLine::SPAN;
	g.value = p_n;
	return g;
}
static GridLine named(const char *p_name) {
	GridLine g;
	g.kind = GridLine::NAMED;
	g.name = StringName(p_name);
	return g;
}
static void place(ComputedStyle &p_s, GridLine p_cs, GridLine p_ce, GridLine p_rs, GridLine p_re) {
	p_s.grid_column_start = p_cs;
	p_s.grid_column_end = p_ce;
	p_s.grid_row_start = p_rs;
	p_s.grid_row_end = p_re;
}

// ---------------------------------------------------------------------------------------------------------------- Flex

// Container 400, flex-basis 100 each, grow 1:2:1. Free space 400 - 300 = 100: shares 25, 50, 25.
TEST_CASE("[HtmlUI][FlexGrid] flex-grow distributes the free space by factor") {
	Scene sc;
	const BoxId c = sc.flex();
	const float grow[3] = { 1, 2, 1 };
	BoxId it[3];
	for (int i = 0; i < 3; i++) {
		it[i] = sc.item(c);
		sc.S(it[i]).flex_basis = px(100);
		sc.S(it[i]).flex_grow = grow[i];
	}
	sc.run(c, 400, 100);
	CHECK_NEAR(sc.R(it[0]).size.x, 125);
	CHECK_NEAR(sc.R(it[1]).size.x, 150);
	CHECK_NEAR(sc.R(it[2]).size.x, 125);
	CHECK_NEAR(sc.R(it[1]).position.x, 125);
	CHECK_NEAR(sc.R(it[2]).position.x, 275);
	CHECK_NEAR(sc.R(it[0]).size.y, 100); // align-items: normal stretches an auto height
}

// Container 300, basis 200 each, shrink 1:1:2. Scaled shrink factors 200:200:400, negative free space -300:
// 200 - 75 = 125, 125, 200 - 150 = 50. With min-width 80 on C: C is frozen at 80 (min violation +30), the others share
// 300 - 480 = -180 by 200:200: 200 - 90 = 110 each.
TEST_CASE("[HtmlUI][FlexGrid] flex-shrink uses scaled factors and freezes on min violations") {
	{
		Scene sc;
		const BoxId c = sc.flex();
		const float shrink[3] = { 1, 1, 2 };
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c);
			sc.S(it[i]).flex_basis = px(200);
			sc.S(it[i]).flex_shrink = shrink[i];
		}
		sc.run(c, 300, 50);
		CHECK_NEAR(sc.R(it[0]).size.x, 125);
		CHECK_NEAR(sc.R(it[1]).size.x, 125);
		CHECK_NEAR(sc.R(it[2]).size.x, 50);
	}
	{
		Scene sc;
		const BoxId c = sc.flex();
		const float shrink[3] = { 1, 1, 2 };
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c);
			sc.S(it[i]).flex_basis = px(200);
			sc.S(it[i]).flex_shrink = shrink[i];
		}
		sc.S(it[2]).min_width = px(80);
		sc.run(c, 300, 50);
		CHECK_NEAR(sc.R(it[0]).size.x, 110);
		CHECK_NEAR(sc.R(it[1]).size.x, 110);
		CHECK_NEAR(sc.R(it[2]).size.x, 80);
		CHECK_NEAR(sc.R(it[2]).position.x, 220);
	}
}

// Container 400, three items of basis 0 and grow 1, A has max-width 50: the equal share 133.33 exceeds it, A freezes at 50
// and the other two split 400 - 50 = 350: 175 each.
TEST_CASE("[HtmlUI][FlexGrid] flex-grow freezes an item on a max violation") {
	Scene sc;
	const BoxId c = sc.flex();
	BoxId it[3];
	for (int i = 0; i < 3; i++) {
		it[i] = sc.item(c);
		sc.S(it[i]).flex_basis = px(0);
		sc.S(it[i]).flex_grow = 1;
	}
	sc.S(it[0]).max_width = px(50);
	sc.run(c, 400, 40);
	CHECK_NEAR(sc.R(it[0]).size.x, 50);
	CHECK_NEAR(sc.R(it[1]).size.x, 175);
	CHECK_NEAR(sc.R(it[2]).size.x, 175);
	CHECK_NEAR(sc.R(it[2]).position.x, 225);
}

// min-width: auto (CSS Flexbox 4.5): container 200, A (content 120 wide) and B (content 30), basis 0, grow 1. Equal shares
// are 100; A's automatic minimum is its min-content width 120, so A freezes at 120 and B gets 200 - 120 = 80.
TEST_CASE("[HtmlUI][FlexGrid] automatic minimum size keeps an item at its content width") {
	Scene sc;
	const BoxId c = sc.flex();
	const BoxId a = sc.item(c, -1, -1, Vector2(120, 20));
	const BoxId b = sc.item(c, -1, -1, Vector2(30, 20));
	for (BoxId i : { a, b }) {
		sc.S(i).flex_basis = px(0);
		sc.S(i).flex_grow = 1;
	}
	sc.run(c, 200, 20);
	CHECK_NEAR(sc.R(a).size.x, 120);
	CHECK_NEAR(sc.R(b).size.x, 80);
	// min-width: 0 turns the automatic minimum off: 100 / 100.
	Scene sc2;
	const BoxId c2 = sc2.flex();
	const BoxId a2 = sc2.item(c2, -1, -1, Vector2(120, 20));
	const BoxId b2 = sc2.item(c2, -1, -1, Vector2(30, 20));
	for (BoxId i : { a2, b2 }) {
		sc2.S(i).flex_basis = px(0);
		sc2.S(i).flex_grow = 1;
		sc2.S(i).min_width = px(0);
	}
	sc2.run(c2, 200, 20);
	CHECK_NEAR(sc2.R(a2).size.x, 100);
	CHECK_NEAR(sc2.R(b2).size.x, 100);
}

// flex-basis auto uses width; percentages resolve against the container: 50% of 400, basis 25% of 400.
TEST_CASE("[HtmlUI][FlexGrid] flex-basis and percentage widths") {
	Scene sc;
	const BoxId c = sc.flex();
	const BoxId a = sc.item(c, -1, 20);
	sc.S(a).width = Length::make_percent(50);
	sc.S(a).flex_shrink = 0;
	const BoxId b = sc.item(c, -1, 20);
	sc.S(b).flex_basis = Length::make_percent(25);
	sc.S(b).flex_shrink = 0;
	// padding 10 + border-box: width 100 stays 100; content-box makes it 120.
	const BoxId d = sc.item(c, 100, 20);
	for (int i = 0; i < 4; i++) {
		sc.S(d).padding[i] = px(10);
	}
	sc.S(d).flex_shrink = 0;
	const BoxId e = sc.item(c, 100, 20);
	for (int i = 0; i < 4; i++) {
		sc.S(e).padding[i] = px(10);
	}
	sc.S(e).box_sizing = BOX_SIZING_BORDER_BOX;
	sc.S(e).flex_shrink = 0;
	sc.run(c, 800, 20);
	CHECK_NEAR(sc.R(a).size.x, 400);
	CHECK_NEAR(sc.R(b).size.x, 200);
	CHECK_NEAR(sc.R(d).size.x, 120);
	CHECK_NEAR(sc.R(e).size.x, 100);
	CHECK_NEAR(sc.R(e).position.x, 720);
}

// Wrapping: container 250 wide, five 100 x 30 items, no gap: lines of 2, 2, 1; container height 3 * 30 = 90.
// With a 10 px gap both ways: B at 110, the second line at 40, the third at 80, height 3 * 30 + 2 * 10 = 110.
TEST_CASE("[HtmlUI][FlexGrid] flex-wrap breaks lines and gaps separate them") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).flex_wrap = FLEX_WRAP;
		const float gap = pass == 0 ? 0.0f : 10.0f;
		sc.S(c).column_gap = px(gap);
		sc.S(c).row_gap = px(gap);
		BoxId it[5];
		for (int i = 0; i < 5; i++) {
			it[i] = sc.item(c, 100, 30);
			sc.S(it[i]).flex_shrink = 0;
		}
		sc.run(c, 250);
		CHECK_NEAR(sc.R(it[1]).position.x, 100 + gap);
		CHECK_NEAR(sc.R(it[2]).position.x, 0);
		CHECK_NEAR(sc.R(it[2]).position.y, 30 + gap);
		CHECK_NEAR(sc.R(it[3]).position.x, 100 + gap);
		CHECK_NEAR(sc.R(it[4]).position.y, 60 + 2 * gap);
		CHECK_NEAR(sc.R(c).size.y, 90 + 2 * gap);
	}
}

// wrap-reverse, container 250 x 100, four 100 x 30 items: two lines of 30, free space 40, align-content stretch makes
// them 50 each. The first line sits at the bottom (50..100); a definite-height item is flex-start = bottom of its line:
// y = 100 - 30 = 70 for the first line, 50 - 30 = 20 for the second.
TEST_CASE("[HtmlUI][FlexGrid] wrap-reverse stacks lines from the bottom and stretches them") {
	Scene sc;
	const BoxId c = sc.flex();
	sc.S(c).flex_wrap = FLEX_WRAP_REVERSE;
	BoxId it[4];
	for (int i = 0; i < 4; i++) {
		it[i] = sc.item(c, 100, 30);
		sc.S(it[i]).flex_shrink = 0;
	}
	sc.run(c, 250, 100);
	CHECK_NEAR(sc.R(it[0]).position.y, 70);
	CHECK_NEAR(sc.R(it[1]).position.y, 70);
	CHECK_NEAR(sc.R(it[2]).position.y, 20);
	CHECK_NEAR(sc.R(it[2]).position.x, 0);
}

// justify-content with 3 items of 50 in 400: free space 250.
TEST_CASE("[HtmlUI][FlexGrid] justify-content variants") {
	struct Case {
		Alignment a;
		float x[3];
	};
	const Case cases[] = {
		{ ALIGN_FLEX_START, { 0, 50, 100 } },
		{ ALIGN_FLEX_END, { 250, 300, 350 } },
		{ ALIGN_CENTER, { 125, 175, 225 } },
		{ ALIGN_SPACE_BETWEEN, { 0, 175, 350 } },
		{ ALIGN_SPACE_AROUND, { 41.667f, 175, 308.333f } },
		{ ALIGN_SPACE_EVENLY, { 62.5f, 175, 287.5f } },
	};
	for (const Case &cs : cases) {
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).justify_content.value = cs.a;
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c, 50, 20);
		}
		sc.run(c, 400, 50);
		for (int i = 0; i < 3; i++) {
			CHECK_NEAR(sc.R(it[i]).position.x, cs.x[i]);
		}
	}
	// row-reverse starts at the right: 350, 300, 250.
	Scene sc;
	const BoxId c = sc.flex();
	sc.S(c).flex_direction = FLEX_ROW_REVERSE;
	BoxId it[3];
	for (int i = 0; i < 3; i++) {
		it[i] = sc.item(c, 50, 20);
	}
	sc.run(c, 400, 50);
	CHECK_NEAR(sc.R(it[0]).position.x, 350);
	CHECK_NEAR(sc.R(it[1]).position.x, 300);
	CHECK_NEAR(sc.R(it[2]).position.x, 250);
}

// Cross alignment in a 100 high line, items 20 high: start 0, end 80, center 40; an auto height stretches to 100.
TEST_CASE("[HtmlUI][FlexGrid] align-items and align-self") {
	struct Case {
		Alignment a;
		float y;
	};
	const Case cases[] = { { ALIGN_FLEX_START, 0 }, { ALIGN_FLEX_END, 80 }, { ALIGN_CENTER, 40 } };
	for (const Case &cs : cases) {
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).align_items.value = cs.a;
		const BoxId a = sc.item(c, 50, 20);
		const BoxId b = sc.item(c, 50, -1);
		sc.S(b).align_self.value = ALIGN_STRETCH;
		sc.run(c, 400, 100);
		CHECK_NEAR(sc.R(a).position.y, cs.y);
		CHECK_NEAR(sc.R(b).size.y, 100);
	}
}

// align-items: baseline. A is 20 high with its baseline 15 below the top, B is 40 high with baseline 10: the largest
// ascent is 15, so A sits at 0 and B at 15 - 10 = 5. The container's first baseline is A's: 15.
TEST_CASE("[HtmlUI][FlexGrid] baseline alignment and the container baseline") {
	Scene sc;
	const BoxId c = sc.flex();
	sc.S(c).align_items.value = ALIGN_BASELINE;
	const BoxId a = sc.item(c, 50, 20);
	const BoxId b = sc.item(c, 50, 40);
	sc.B(a).intrinsic_baseline = 15;
	sc.B(b).intrinsic_baseline = 10;
	sc.run(c, 400, 100);
	CHECK_NEAR(sc.R(a).position.y, 0);
	CHECK_NEAR(sc.R(b).position.y, 5);
	CHECK_NEAR(sc.B(c).first_baseline, 15);
}

// Auto margins in the main axis absorb the free space: 400 - 3 * 100 = 100. A margin-left:auto item sits at 300; B with
// both margins auto gets 50 each side: x = 100 + 50. Cross axis: auto top and bottom centre (y = 40), auto top only pushes
// to the bottom (y = 80).
TEST_CASE("[HtmlUI][FlexGrid] auto margins") {
	{
		Scene sc;
		const BoxId c = sc.flex();
		const BoxId a = sc.item(c, 100, 20);
		sc.S(a).margin[3] = auto_len();
		sc.run(c, 400, 100);
		CHECK_NEAR(sc.R(a).position.x, 300);
	}
	{
		Scene sc;
		const BoxId c = sc.flex();
		sc.item(c, 100, 20);
		const BoxId b = sc.item(c, 100, 20);
		const BoxId d = sc.item(c, 100, 20);
		sc.S(b).margin[1] = auto_len();
		sc.S(b).margin[3] = auto_len();
		sc.run(c, 400, 100);
		CHECK_NEAR(sc.R(b).position.x, 150);
		CHECK_NEAR(sc.R(d).position.x, 300);
	}
	{
		Scene sc;
		const BoxId c = sc.flex();
		const BoxId a = sc.item(c, 100, 20);
		sc.S(a).margin[0] = auto_len();
		sc.S(a).margin[2] = auto_len();
		const BoxId b = sc.item(c, 100, 20);
		sc.S(b).margin[0] = auto_len();
		sc.run(c, 400, 100);
		CHECK_NEAR(sc.R(a).position.y, 40);
		CHECK_NEAR(sc.R(b).position.y, 80);
	}
}

// Column direction, container 200 x 300, bases 50 with grow 1:1:2: free space 150, so 87.5, 87.5, 125 at y 0, 87.5, 175;
// the items stretch to 200 wide. column-reverse with fixed 50 high items puts the first at 300 - 50 = 250.
TEST_CASE("[HtmlUI][FlexGrid] column direction") {
	{
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).flex_direction = FLEX_COLUMN;
		const float grow[3] = { 1, 1, 2 };
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c);
			sc.S(it[i]).flex_basis = px(50);
			sc.S(it[i]).flex_grow = grow[i];
		}
		sc.run(c, 200, 300);
		CHECK_NEAR(sc.R(it[0]).size.y, 87.5f);
		CHECK_NEAR(sc.R(it[1]).position.y, 87.5f);
		CHECK_NEAR(sc.R(it[2]).position.y, 175);
		CHECK_NEAR(sc.R(it[2]).size.y, 125);
		CHECK_NEAR(sc.R(it[1]).size.x, 200);
	}
	{
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).flex_direction = FLEX_COLUMN_REVERSE;
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c, 40, 50);
		}
		sc.run(c, 200, 300);
		CHECK_NEAR(sc.R(it[0]).position.y, 250);
		CHECK_NEAR(sc.R(it[2]).position.y, 150);
	}
	{
		// An auto height is the sum of the items and gaps: 30 + 40 + 10.
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).flex_direction = FLEX_COLUMN;
		sc.S(c).row_gap = px(10);
		const BoxId a = sc.item(c, 50, 30);
		const BoxId b = sc.item(c, 50, 40);
		sc.run(c, 200);
		CHECK_NEAR(sc.R(c).size.y, 80);
		CHECK_NEAR(sc.R(b).position.y, sc.R(a).position.y + 40);
	}
}

// Column container 200 x 100, two items with a 80 high content each, shrink 1: the automatic minimum (80) stops the shrink
// (A 80, B at y = 80). With min-height 0 both shrink to 50.
TEST_CASE("[HtmlUI][FlexGrid] automatic minimum size in a column") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).flex_direction = FLEX_COLUMN;
		const BoxId a = sc.item(c, -1, -1, Vector2(50, 80));
		const BoxId b = sc.item(c, -1, -1, Vector2(50, 80));
		if (pass == 1) {
			sc.S(a).min_height = px(0);
			sc.S(b).min_height = px(0);
		}
		sc.run(c, 200, 100);
		const float h = pass == 0 ? 80.0f : 50.0f;
		CHECK_NEAR(sc.R(a).size.y, h);
		CHECK_NEAR(sc.R(b).position.y, h);
		CHECK_NEAR(sc.R(b).size.y, h);
	}
}

// `order` re-sorts the items (stable): B (0), C (1), A (2).
TEST_CASE("[HtmlUI][FlexGrid] order") {
	Scene sc;
	const BoxId c = sc.flex();
	const BoxId a = sc.item(c, 50, 20);
	const BoxId b = sc.item(c, 50, 20);
	const BoxId d = sc.item(c, 50, 20);
	sc.S(a).order = 2;
	sc.S(d).order = 1;
	sc.run(c, 400, 50);
	CHECK_NEAR(sc.R(b).position.x, 0);
	CHECK_NEAR(sc.R(d).position.x, 50);
	CHECK_NEAR(sc.R(a).position.x, 100);
}

// An item with aspect-ratio 2 in a 100 high row container stretches to 100, so its width is 200.
TEST_CASE("[HtmlUI][FlexGrid] aspect-ratio items") {
	Scene sc;
	const BoxId c = sc.flex();
	const BoxId a = sc.item(c);
	sc.S(a).aspect_ratio = 2.0f;
	sc.S(a).flex_shrink = 0;
	sc.run(c, 400, 100);
	CHECK_NEAR(sc.R(a).size.x, 200);
	CHECK_NEAR(sc.R(a).size.y, 100);
}

// Nested containers and intrinsic sizes: an inner row of items 50 + 70 (+ 10 gap) has max-content width 130, so the outer
// item takes 130 and the inner second child sits at 130 - 70 = 60 from it.
TEST_CASE("[HtmlUI][FlexGrid] nested flex and flex intrinsic widths") {
	Scene sc;
	const BoxId outer = sc.flex();
	const BoxId inner = sc.flex(outer);
	sc.S(inner).column_gap = px(10);
	sc.S(inner).flex_shrink = 0;
	const BoxId a = sc.item(inner, 50, 20);
	const BoxId b = sc.item(inner, 70, 20);
	sc.run(outer, 400, 50);
	CHECK_NEAR(sc.R(inner).size.x, 130);
	CHECK_NEAR(sc.R(b).position.x, 60);
	CHECK_NEAR(sc.R(a).position.x, 0);
	CHECK_NEAR(sc.engine.flex_intrinsic_width(inner, true), 130);
	CHECK_NEAR(sc.engine.flex_intrinsic_width(inner, false), 130);
	sc.S(inner).flex_wrap = FLEX_WRAP; // wrapping: min-content is the widest item
	CHECK_NEAR(sc.engine.flex_intrinsic_width(inner, false), 70);
	CHECK_NEAR(sc.engine.flex_intrinsic_width(inner, true), 130);
	sc.S(inner).flex_wrap = FLEX_NOWRAP;
	sc.S(inner).flex_direction = FLEX_COLUMN;
	CHECK_NEAR(sc.engine.flex_intrinsic_width(inner, true), 70);
}

// An inline-flex container with auto width shrinks to its content: min(max(min-content, 400), max-content) = 130.
TEST_CASE("[HtmlUI][FlexGrid] inline-flex shrink-to-fit width") {
	Scene sc;
	const BoxId c = sc.flex();
	sc.S(c).display = DISPLAY_INLINE_FLEX;
	sc.item(c, 50, 20);
	sc.item(c, 70, 20);
	sc.S(c).column_gap = px(10);
	AvailableSpace sp;
	sp.width = 400;
	sc.engine.layout_box(c, sp, 400, -1);
	CHECK_NEAR(sc.R(c).size.x, 130);
	CHECK_NEAR(sc.R(c).size.y, 20);
}

// CSS Flexbox 4.1: an out-of-flow child's static position is that of a sole flex item; the container records the content box
// and the alignment (justify-content: center, align-items: flex-end).
TEST_CASE("[HtmlUI][FlexGrid] out-of-flow child static position") {
	Scene sc;
	const BoxId c = sc.flex();
	sc.S(c).justify_content.value = ALIGN_CENTER;
	sc.S(c).align_items.value = ALIGN_FLEX_END;
	const BoxId abs = sc.item(c, 10, 10);
	sc.S(abs).position = POSITION_ABSOLUTE;
	sc.item(c, 50, 20);
	sc.run(c, 400, 100);
	CHECK(sc.B(abs).has_static_area);
	CHECK(sc.B(abs).rare().static_area == Rect2(0, 0, 400, 100));
	CHECK(sc.B(abs).rare().static_align_x == 1);
	CHECK(sc.B(abs).rare().static_align_y == 2);
}

// ---------------------------------------------------------------------------------------------------------------- Grid

// columns 100px 1fr 2fr in 400: the fr is (400 - 100) / 3 = 100, so the columns are 100, 100, 200. One auto row of 20.
TEST_CASE("[HtmlUI][FlexGrid] grid fixed and fr tracks") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100), t_fr(1), t_fr(2) });
	BoxId it[3];
	for (int i = 0; i < 3; i++) {
		it[i] = sc.item(g, -1, -1, Vector2(0, 20));
	}
	sc.run(g, 400);
	CHECK_NEAR(sc.R(it[0]).size.x, 100);
	CHECK_NEAR(sc.R(it[1]).position.x, 100);
	CHECK_NEAR(sc.R(it[1]).size.x, 100);
	CHECK_NEAR(sc.R(it[2]).position.x, 200);
	CHECK_NEAR(sc.R(it[2]).size.x, 200);
	CHECK_NEAR(sc.R(it[2]).size.y, 20);
	CHECK_NEAR(sc.R(g).size.y, 20);
}

// repeat(3, minmax(100px, 1fr)): in 450 each is 150; in 250 the 83.3 fr is below the minimum 100, so all three stay 100.
TEST_CASE("[HtmlUI][FlexGrid] grid minmax with an fr maximum") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 3, t_minmax_fr(100, 1));
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(g, -1, -1, Vector2(0, 10));
		}
		sc.run(g, pass == 0 ? 450 : 250);
		const float w = pass == 0 ? 150.0f : 100.0f;
		CHECK_NEAR(sc.R(it[0]).size.x, w);
		CHECK_NEAR(sc.R(it[2]).position.x, 2 * w);
	}
}

// 1fr 1fr with a 200 wide min-content in the first column: the first track cannot shrink below 200 (automatic minimum),
// so the second gets 300 - 200 = 100. With minmax(0, 1fr) both are 150.
TEST_CASE("[HtmlUI][FlexGrid] fr tracks respect the automatic minimum") {
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_fr(1), t_fr(1) });
		const BoxId a = sc.item(g, -1, -1, Vector2(200, 10));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 10));
		sc.run(g, 300);
		CHECK_NEAR(sc.R(a).size.x, 200);
		CHECK_NEAR(sc.R(b).position.x, 200);
		CHECK_NEAR(sc.R(b).size.x, 100);
	}
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_minmax_fr(0, 1), t_minmax_fr(0, 1) });
		const BoxId a = sc.item(g, -1, -1, Vector2(200, 10));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 10));
		sc.run(g, 300);
		CHECK_NEAR(sc.R(a).size.x, 150);
		CHECK_NEAR(sc.R(b).position.x, 150);
	}
}

// Two auto columns with 100 and 50 wide content in 400: they start at 100 and 50, and stretch (justify-content: normal)
// shares the 250 left over equally: 225 and 175. justify-content: start does not stretch.
TEST_CASE("[HtmlUI][FlexGrid] grid auto tracks stretch") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_auto(), t_auto() });
		if (pass == 1) {
			sc.S(g).justify_content.value = ALIGN_START;
		}
		const BoxId a = sc.item(g, -1, -1, Vector2(100, 10));
		const BoxId b = sc.item(g, -1, -1, Vector2(50, 10));
		sc.run(g, 400);
		CHECK_NEAR(sc.R(a).size.x, pass == 0 ? 225 : 100);
		CHECK_NEAR(sc.R(b).position.x, pass == 0 ? 225 : 100);
		CHECK_NEAR(sc.R(b).size.x, pass == 0 ? 175 : 50);
	}
}

// An item spanning both auto columns with 300 wide content, next to single items of 100 and 50: after the single items the
// tracks are 100 and 50; the spanning item needs 150 more, which (limits already reached) is shared equally beyond them:
// 175 and 125.
TEST_CASE("[HtmlUI][FlexGrid] spanning items grow the tracks they cross") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_auto(), t_auto() });
	sc.S(g).justify_content.value = ALIGN_START;
	const BoxId a = sc.item(g, -1, -1, Vector2(100, 10));
	const BoxId b = sc.item(g, -1, -1, Vector2(50, 10));
	const BoxId c = sc.item(g, -1, -1, Vector2(300, 10));
	place(sc.S(c), line(1), span(2), GridLine(), GridLine());
	sc.run(g, 400);
	CHECK_NEAR(sc.R(a).size.x, 175);
	CHECK_NEAR(sc.R(b).position.x, 175);
	CHECK_NEAR(sc.R(b).size.x, 125);
	CHECK_NEAR(sc.R(c).size.x, 300);
	CHECK_NEAR(sc.R(c).position.y, 10);
}

// repeat(auto-fill, 100px) with a 10px gap in 350: n * 100 + (n - 1) * 10 <= 350 gives 3 columns; the 4th of five items
// wraps to the second row (rows of 20).
TEST_CASE("[HtmlUI][FlexGrid] repeat(auto-fill)") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::AUTO_FILL, 1, t_px(100));
	sc.S(g).column_gap = px(10);
	BoxId it[5];
	for (int i = 0; i < 5; i++) {
		it[i] = sc.item(g, -1, -1, Vector2(0, 20));
	}
	sc.run(g, 350);
	CHECK_NEAR(sc.R(it[2]).position.x, 220);
	CHECK_NEAR(sc.R(it[2]).position.y, 0);
	CHECK_NEAR(sc.R(it[3]).position.x, 0);
	CHECK_NEAR(sc.R(it[3]).position.y, 20);
	CHECK_NEAR(sc.R(g).size.y, 40);
}

// Auto-placement into a wide grid: every item lands in the next column of the first row, then wraps. The occupancy table used to
// double its rows with every new column, so 40 columns asked for terabytes (and 27 crashed).
TEST_CASE("[HtmlUI][FlexGrid] auto-placement fills a 40 column grid") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 40, t_px(10));
	Vector<BoxId> it;
	for (int i = 0; i < 100; i++) {
		it.push_back(sc.item(g, -1, -1, Vector2(0, 20)));
	}
	sc.run(g, 400);
	CHECK_NEAR(sc.R(it[0]).position.x, 0);
	CHECK_NEAR(sc.R(it[39]).position.x, 390);
	CHECK_NEAR(sc.R(it[39]).position.y, 0);
	CHECK_NEAR(sc.R(it[40]).position.x, 0);
	CHECK_NEAR(sc.R(it[40]).position.y, 20);
	CHECK_NEAR(sc.R(it[99]).position.x, 190);
	CHECK_NEAR(sc.R(it[99]).position.y, 40);
	CHECK_NEAR(sc.R(g).size.y, 60);
}

// repeat(auto-fit, minmax(100px, 1fr)) in 350 makes 3 tracks; with two items the empty third collapses, so the two others
// share 350: 175 each. auto-fill keeps it: 116.67 each.
TEST_CASE("[HtmlUI][FlexGrid] repeat(auto-fit) collapses empty tracks") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = repeat_list(pass == 0 ? GridRepeat::AUTO_FIT : GridRepeat::AUTO_FILL, 1, t_minmax_fr(100, 1));
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 10));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 10));
		sc.run(g, 350);
		const float w = pass == 0 ? 175.0f : 116.667f;
		CHECK_NEAR(sc.R(a).size.x, w);
		CHECK_NEAR(sc.R(b).position.x, w);
	}
}

// grid-template-areas "h h" / "s m" with columns 100px 1fr and rows 50px auto in 300: the header spans the first row
// (300 x 50); the sidebar is 100 wide and the main area 200 wide in the second row, whose height is the tallest content (40).
TEST_CASE("[HtmlUI][FlexGrid] grid-template-areas") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100), t_fr(1) });
	sc.S(g).grid_mut().grid_template_rows = track_list({ t_px(50), t_auto() });
	sc.S(g).grid_mut().grid_template_areas.columns = 2;
	sc.S(g).grid_mut().grid_template_areas.rows = 2;
	for (const char *n : { "h", "h", "s", "m" }) {
		sc.S(g).grid_mut().grid_template_areas.cells.push_back(StringName(n));
	}
	const BoxId h = sc.item(g, -1, -1, Vector2(0, 10));
	const BoxId s = sc.item(g, -1, -1, Vector2(0, 30));
	const BoxId m = sc.item(g, -1, -1, Vector2(0, 40));
	place(sc.S(h), named("h"), named("h"), named("h"), named("h"));
	place(sc.S(s), named("s"), named("s"), named("s"), named("s"));
	place(sc.S(m), named("m"), named("m"), named("m"), named("m"));
	sc.run(g, 300);
	CHECK(sc.R(h) == Rect2(0, 0, 300, 50));
	CHECK(sc.R(s) == Rect2(0, 50, 100, 40));
	CHECK(sc.R(m) == Rect2(100, 50, 200, 40));
	CHECK_NEAR(sc.R(g).size.y, 90);
}

// Auto-placement into three 100px columns, sparse: A (0,0); B spans 2 at (0,1); C does not fit in the first row and goes to
// (1,0); D (1,1). Rows are 20.
TEST_CASE("[HtmlUI][FlexGrid] grid auto-placement") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 3, t_px(100));
	const BoxId a = sc.item(g, -1, -1, Vector2(0, 20));
	const BoxId b = sc.item(g, -1, -1, Vector2(0, 20));
	const BoxId c = sc.item(g, -1, -1, Vector2(0, 20));
	const BoxId d = sc.item(g, -1, -1, Vector2(0, 20));
	place(sc.S(b), span(2), GridLine(), GridLine(), GridLine());
	sc.run(g, 300);
	CHECK(sc.R(a) == Rect2(0, 0, 100, 20));
	CHECK(sc.R(b) == Rect2(100, 0, 200, 20));
	CHECK(sc.R(c) == Rect2(0, 20, 100, 20));
	CHECK(sc.R(d) == Rect2(100, 20, 100, 20));
}

// Sparse against dense: A spans 2 columns (0,0), B spans 2 (it cannot fit next to A: row 1), C is one cell. Sparse puts C
// after B at (1,2); dense backfills the hole at (0,2).
TEST_CASE("[HtmlUI][FlexGrid] grid-auto-flow dense backfills holes") {
	for (int pass = 0; pass < 2; pass++) {
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 3, t_px(100));
		if (pass == 1) {
			sc.S(g).grid_mut().grid_auto_flow = GRID_AUTO_FLOW_ROW | GRID_AUTO_FLOW_DENSE;
		}
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 20));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 20));
		const BoxId c = sc.item(g, -1, -1, Vector2(0, 20));
		place(sc.S(a), span(2), GridLine(), GridLine(), GridLine());
		place(sc.S(b), span(2), GridLine(), GridLine(), GridLine());
		sc.run(g, 300);
		CHECK(sc.R(a) == Rect2(0, 0, 200, 20));
		CHECK(sc.R(b) == Rect2(0, 20, 200, 20));
		CHECK_NEAR(sc.R(c).position.x, 200);
		CHECK_NEAR(sc.R(c).position.y, pass == 0 ? 20 : 0);
	}
}

// Explicit lines: 4 columns of 100. `2 / 4` covers columns 2-3 (x 100, 200 wide); start -2 is the 4th column line from the
// end (x 300, one wide); `b / 4` with [a] 100px [b] 100px [c] 100px names starts at the second line; `1 / span 3` is 300 wide.
// grid-row: 2 puts an item in the second of two 50px rows.
TEST_CASE("[HtmlUI][FlexGrid] grid line placement: numbers, negatives, names and spans") {
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 4, t_px(100));
		sc.S(g).grid_mut().grid_template_rows = track_list({ t_px(50), t_px(50) });
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 5));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 5));
		const BoxId c = sc.item(g, -1, -1, Vector2(0, 5));
		place(sc.S(a), line(2), line(4), GridLine(), GridLine());
		place(sc.S(b), line(-2), GridLine(), line(2), GridLine());
		place(sc.S(c), line(1), span(3), line(2), GridLine());
		sc.run(g, 400);
		CHECK(sc.R(a) == Rect2(100, 0, 200, 50));
		CHECK(sc.R(b) == Rect2(300, 50, 100, 50));
		CHECK(sc.R(c) == Rect2(0, 50, 300, 50));
	}
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100, "a"), t_px(100, "b"), t_px(100, "c") });
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 5));
		place(sc.S(a), named("b"), line(4), GridLine(), GridLine());
		sc.run(g, 300);
		CHECK_NEAR(sc.R(a).position.x, 100);
		CHECK_NEAR(sc.R(a).size.x, 200);
	}
}

// Gaps: columns 100px 100px with a 10 px column gap and a 20 px row gap, rows of 30: the second column starts at 110, the
// second row at 50, the container is 30 + 20 + 30 = 80 high.
TEST_CASE("[HtmlUI][FlexGrid] grid gaps") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 2, t_px(100));
	sc.S(g).grid_mut().grid_template_rows = repeat_list(GridRepeat::COUNT, 2, t_px(30));
	sc.S(g).column_gap = px(10);
	sc.S(g).row_gap = px(20);
	BoxId it[4];
	for (int i = 0; i < 4; i++) {
		it[i] = sc.item(g, -1, -1, Vector2(0, 5));
	}
	sc.run(g, 400);
	CHECK_NEAR(sc.R(it[1]).position.x, 110);
	CHECK_NEAR(sc.R(it[2]).position.y, 50);
	CHECK_NEAR(sc.R(it[3]).position.x, 110);
	CHECK_NEAR(sc.R(it[3]).position.y, 50);
	CHECK_NEAR(sc.R(g).size.y, 80);
}

// Implicit tracks: grid-auto-rows: 50px under a single 100px column gives rows at 0, 50, 100 and a 150 high container. With
// grid-auto-flow: column and two 30px rows, the third item starts a new column (grid-auto-columns 80px): x = 80.
TEST_CASE("[HtmlUI][FlexGrid] implicit tracks and column auto-flow") {
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100) });
		GridTrackSize fifty;
		fifty.min = px(50);
		fifty.max = px(50);
		sc.S(g).grid_mut().grid_auto_rows.clear();
		sc.S(g).grid_mut().grid_auto_rows.push_back(fifty);
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(g, -1, -1, Vector2(0, 5));
		}
		sc.run(g, 300);
		CHECK_NEAR(sc.R(it[2]).position.y, 100);
		CHECK_NEAR(sc.R(it[2]).size.y, 50);
		CHECK_NEAR(sc.R(g).size.y, 150);
	}
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_auto_flow = GRID_AUTO_FLOW_COLUMN;
		sc.S(g).grid_mut().grid_template_rows = repeat_list(GridRepeat::COUNT, 2, t_px(30));
		GridTrackSize eighty;
		eighty.min = px(80);
		eighty.max = px(80);
		sc.S(g).grid_mut().grid_auto_columns.clear();
		sc.S(g).grid_mut().grid_auto_columns.push_back(eighty);
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(g, -1, -1, Vector2(0, 5));
		}
		sc.run(g, 400);
		CHECK_NEAR(sc.R(it[1]).position.x, 0);
		CHECK_NEAR(sc.R(it[1]).position.y, 30);
		CHECK_NEAR(sc.R(it[2]).position.x, 80);
		CHECK_NEAR(sc.R(it[2]).position.y, 0);
	}
}

// Item alignment in a 200 x 100 cell for a 50 x 20 item: justify-items center gives x = 75, align-items end y = 80;
// justify-self end x = 150 and align-self center y = 40 override them; the default stretch keeps an explicit size at the start.
TEST_CASE("[HtmlUI][FlexGrid] grid item alignment") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(200) });
	sc.S(g).grid_mut().grid_template_rows = track_list({ t_px(100), t_px(100), t_px(100) });
	sc.S(g).justify_items.value = ALIGN_CENTER;
	sc.S(g).align_items.value = ALIGN_END;
	const BoxId a = sc.item(g, 50, 20);
	const BoxId b = sc.item(g, 50, 20);
	sc.S(b).justify_self.value = ALIGN_END;
	sc.S(b).align_self.value = ALIGN_CENTER;
	const BoxId c = sc.item(g, -1, -1, Vector2(0, 5));
	sc.S(c).justify_self.value = ALIGN_NORMAL;
	sc.S(c).align_self.value = ALIGN_NORMAL;
	sc.run(g, 200);
	CHECK_NEAR(sc.R(a).position.x, 75);
	CHECK_NEAR(sc.R(a).position.y, 80);
	CHECK_NEAR(sc.R(b).position.x, 150);
	CHECK_NEAR(sc.R(b).position.y, 100 + 40);
	CHECK(sc.R(c) == Rect2(0, 200, 200, 100)); // normal stretches
}

// justify-content distributes two 100px columns in 400: center leaves 100 either side, space-between pushes the second to
// 300, space-around gives 50 / 250, space-evenly 66.67 / 233.33, end 200 / 300.
TEST_CASE("[HtmlUI][FlexGrid] grid justify-content") {
	struct Case {
		Alignment a;
		float x0, x1;
	};
	const Case cases[] = {
		{ ALIGN_CENTER, 100, 200 },
		{ ALIGN_END, 200, 300 },
		{ ALIGN_SPACE_BETWEEN, 0, 300 },
		{ ALIGN_SPACE_AROUND, 50, 250 },
		{ ALIGN_SPACE_EVENLY, 66.667f, 233.333f },
	};
	for (const Case &cs : cases) {
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 2, t_px(100));
		sc.S(g).justify_content.value = cs.a;
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 5));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 5));
		sc.run(g, 400);
		CHECK_NEAR(sc.R(a).position.x, cs.x0);
		CHECK_NEAR(sc.R(b).position.x, cs.x1);
	}
}

// A wrapping text-like item (200 wide on one line, 20 high lines) in a 100px column needs two lines: the auto row is 40.
// `auto 50px` columns in 150: the first track grows towards its 200 max-content up to the free 50 (to 100).
TEST_CASE("[HtmlUI][FlexGrid] row height from the item's content at its column width") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_auto(), t_px(50) });
	sc.S(g).justify_content.value = ALIGN_START;
	const BoxId t = sc.text_leaf(g, "aaaaaaaa bbbbbbbb"); // 48px words, 102px on one line
	sc.item(g, -1, -1, Vector2(0, 5));
	sc.run(g, 150);
	CHECK_NEAR(sc.R(t).size.x, 100);
	CHECK_NEAR(sc.R(t).size.y, 40);
	CHECK_NEAR(sc.R(g).size.y, 40);
}

// Intrinsic widths: `100px auto` with a 70 wide item in the auto column is 170 wide; 1fr 1fr columns holding 50 and 80 wide
// content are both as wide as the largest (80), so 160.
TEST_CASE("[HtmlUI][FlexGrid] grid intrinsic widths") {
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100), t_auto() });
		sc.item(g, -1, -1, Vector2(10, 5));
		sc.item(g, -1, -1, Vector2(70, 5));
		CHECK_NEAR(sc.engine.grid_intrinsic_width(g, true), 170);
		CHECK_NEAR(sc.engine.grid_intrinsic_width(g, false), 170);
	}
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_fr(1), t_fr(1) });
		sc.item(g, -1, -1, Vector2(50, 5));
		sc.item(g, -1, -1, Vector2(80, 5));
		CHECK_NEAR(sc.engine.grid_intrinsic_width(g, true), 160);
		sc.S(g).display = DISPLAY_INLINE_GRID;
		AvailableSpace sp;
		sp.width = 500;
		sc.engine.layout_box(g, sp, 500, -1);
		CHECK_NEAR(sc.R(g).size.x, 160);
	}
}

// Out-of-flow children (CSS Grid 9): `grid-column: 2 / 3; grid-row: 1 / 2` makes the grid area (100, 0, 100 x 50) the
// containing block when the grid is it; a child with no placement keeps the padding box and gets the content box as its
// static position rectangle.
TEST_CASE("[HtmlUI][FlexGrid] out-of-flow children in a grid") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 3, t_px(100));
	sc.S(g).grid_mut().grid_template_rows = repeat_list(GridRepeat::COUNT, 2, t_px(50));
	sc.item(g, -1, -1, Vector2(0, 5));
	const BoxId placed = sc.item(g, 10, 10);
	const BoxId free_abs = sc.item(g, 10, 10);
	for (BoxId i : { placed, free_abs }) {
		sc.S(i).position = POSITION_ABSOLUTE;
		sc.B(i).containing_block = g;
	}
	place(sc.S(placed), line(2), line(3), line(1), line(2));
	sc.run(g, 300);
	CHECK(sc.B(placed).has_abspos_cb);
	CHECK(sc.B(placed).rare().abspos_cb == Rect2(100, 0, 100, 50));
	CHECK(!sc.B(free_abs).has_abspos_cb);
	CHECK(sc.B(free_abs).has_static_area);
	CHECK(sc.B(free_abs).rare().static_area == Rect2(0, 0, 300, 100));
}

// Baseline alignment in a row: A (20 high, baseline 15) and B (40 high, baseline 10) share a baseline, so B is shimmed down
// 5 and the row is max(20, 5 + 40) = 45 high. The grid's first baseline is A's: 15.
TEST_CASE("[HtmlUI][FlexGrid] grid baseline alignment") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = repeat_list(GridRepeat::COUNT, 2, t_px(100));
	sc.S(g).align_items.value = ALIGN_BASELINE;
	const BoxId a = sc.item(g, 50, 20);
	const BoxId b = sc.item(g, 50, 40);
	sc.B(a).intrinsic_baseline = 15;
	sc.B(b).intrinsic_baseline = 10;
	sc.run(g, 200);
	CHECK_NEAR(sc.R(a).position.y, 0);
	CHECK_NEAR(sc.R(b).position.y, 5);
	CHECK_NEAR(sc.R(g).size.y, 45);
	CHECK_NEAR(sc.B(g).first_baseline, 15);
}

// Padding and borders of the container offset the tracks: 10px padding and a 2px border put the first column at x = 12.
TEST_CASE("[HtmlUI][FlexGrid] grid and flex containers honour padding and border") {
	Scene sc;
	const BoxId g = sc.grid();
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_fr(1), t_fr(1) });
	for (int i = 0; i < 4; i++) {
		sc.S(g).padding[i] = px(10);
		sc.S(g).border_width[i] = 2;
		sc.S(g).border_style[i] = BORDER_SOLID;
	}
	const BoxId a = sc.item(g, -1, -1, Vector2(0, 20));
	const BoxId b = sc.item(g, -1, -1, Vector2(0, 20));
	sc.S(g).box_sizing = BOX_SIZING_BORDER_BOX;
	sc.run(g, 224);
	CHECK_NEAR(sc.R(a).position.x, 12);
	CHECK_NEAR(sc.R(a).position.y, 12);
	CHECK_NEAR(sc.R(a).size.x, 100);
	CHECK_NEAR(sc.R(b).position.x, 112);
	CHECK_NEAR(sc.R(g).size.y, 44);

	Scene sf;
	const BoxId f = sf.flex();
	for (int i = 0; i < 4; i++) {
		sf.S(f).padding[i] = px(10);
		sf.S(f).border_width[i] = 2;
	}
	sf.S(f).box_sizing = BOX_SIZING_BORDER_BOX;
	const BoxId x = sf.item(f, 50, 20);
	sf.run(f, 224, 100);
	CHECK_NEAR(sf.R(x).position.x, 12);
	CHECK_NEAR(sf.R(x).position.y, 12);
}

// Empty containers lay out to their padding; running a layout twice gives the same boxes (positions never accumulate).
TEST_CASE("[HtmlUI][FlexGrid] empty containers and repeated layout") {
	Scene sc;
	const BoxId f = sc.flex();
	const BoxId g = sc.grid(f);
	sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(60), t_fr(1) });
	sc.S(g).grid_mut().grid_template_rows = track_list({ t_px(10) });
	sc.S(g).flex_grow = 1;
	const BoxId a = sc.item(g, -1, -1, Vector2(0, 5));
	const BoxId b = sc.item(g, -1, -1, Vector2(0, 5));
	const BoxId e = sc.flex(f);
	sc.S(e).flex_shrink = 0;
	sc.run(f, 300, 40);
	const Rect2 ra = sc.R(a);
	const Rect2 rb = sc.R(b);
	CHECK_NEAR(sc.R(g).size.x, 300);
	CHECK_NEAR(sc.R(g).size.y, 40);
	CHECK(ra == Rect2(0, 0, 60, 10));
	CHECK(rb == Rect2(60, 0, 240, 10));
	CHECK(sc.R(e) == Rect2(300, 0, 0, 40));
	sc.engine.layout_box(f, AvailableSpace(), 300, 40);
	CHECK(sc.R(a) == ra);
	CHECK(sc.R(b) == rb);
	Scene empty;
	const BoxId eg = empty.grid();
	empty.S(eg).padding[0] = px(7);
	empty.run(eg, 100);
	CHECK_NEAR(empty.R(eg).size.y, 7);
}

// Right-to-left: a row container starts at the right (items 0 to 2 at 350, 300, 250); a grid mirrors its columns, with
// the second item in the left column.
TEST_CASE("[HtmlUI][FlexGrid] right-to-left containers") {
	{
		Scene sc;
		const BoxId c = sc.flex();
		sc.S(c).direction = DIRECTION_RTL;
		BoxId it[3];
		for (int i = 0; i < 3; i++) {
			it[i] = sc.item(c, 50, 20);
		}
		sc.run(c, 400, 50);
		CHECK_NEAR(sc.R(it[0]).position.x, 350);
		CHECK_NEAR(sc.R(it[2]).position.x, 250);
	}
	{
		Scene sc;
		const BoxId g = sc.grid();
		sc.S(g).direction = DIRECTION_RTL;
		sc.S(g).grid_mut().grid_template_columns = track_list({ t_px(100), t_px(50) });
		const BoxId a = sc.item(g, -1, -1, Vector2(0, 5));
		const BoxId b = sc.item(g, -1, -1, Vector2(0, 5));
		sc.run(g, 300);
		CHECK_NEAR(sc.R(a).position.x, 200); // the 100px column hugs the right edge
		CHECK_NEAR(sc.R(b).position.x, 150);
	}
}

} // namespace TestHtmlUIFlexGrid
