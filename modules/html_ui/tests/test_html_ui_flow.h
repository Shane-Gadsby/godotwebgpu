/**************************************************************************/
/*  test_html_ui_flow.h                                                   */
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
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"

// Tests of the flow work package: box generation, block/inline/positioned layout, fonts, hit testing and the dump.
// Styles are built in code (no style engine) and the DOM is the stand-in Dom until the parse package lands.

namespace TestHtmlUIFlow {

using namespace HtmlUI;

static const char *TEST_FAMILY = "htmlui-test";

struct Doc {
	Dom dom;
	StyleResult styles;
	LayoutTree tree;
	LayoutEngine engine;
	NodeId html = INVALID_NODE;
	NodeId body = INVALID_NODE;

	static Ref<Font> load_font(const char *p_name) {
		Ref<FontFile> f;
		f.instantiate();
		Error err = f->load_dynamic_font(String("thirdparty/fonts/") + p_name);
		CHECK_MESSAGE(err == OK, "cannot load the test font");
		return f;
	}

	Doc() {
		FontResolver::clear_font_faces();
		FontResolver::register_font_face(TEST_FAMILY, 400, FONT_STYLE_NORMAL, load_font("Inter_Regular.woff2"));
		html = dom.create_element("html");
		dom.append_child(dom.get_document(), html);
		body = dom.create_element("body");
		dom.append_child(html, body);
		ComputedStyle hs = block();
		set_style(html, hs);
		ComputedStyle bs = block();
		set_style(body, bs);
	}

	~Doc() {
		tree.clear();
		FontResolver::clear_font_faces();
	}

	static ComputedStyle block() {
		ComputedStyle s;
		s.display = DISPLAY_BLOCK;
		s.font_family.push_back(TEST_FAMILY);
		s.font_size = 16;
		s.line_height.kind = LineHeight::LENGTH;
		s.line_height.value = 20;
		return s;
	}

	static ComputedStyle inline_style() {
		ComputedStyle s = block();
		s.display = DISPLAY_INLINE;
		return s;
	}

	void set_style(NodeId p_node, const ComputedStyle &p_style) {
		int idx = styles.styles.size();
		styles.styles.push_back(p_style);
		dom.get_mut(p_node).style_index = idx;
	}

	NodeId add(NodeId p_parent, const char *p_tag, const ComputedStyle &p_style) {
		NodeId n = dom.create_element(p_tag);
		dom.append_child(p_parent, n);
		set_style(n, p_style);
		return n;
	}

	NodeId text(NodeId p_parent, const String &p_text) {
		NodeId n = dom.create_text(p_text);
		dom.append_child(p_parent, n);
		return n;
	}

	NodeId div(NodeId p_parent, float p_w, float p_h) {
		ComputedStyle s = block();
		s.width = Length::make_px(p_w);
		s.height = Length::make_px(p_h);
		return add(p_parent, "div", s);
	}

	void layout(float p_w = 800, float p_h = 600) {
		// Style pointers must be stable: nothing is added after this point.
		engine.layout(dom, styles, Vector2(p_w, p_h), tree);
	}

	BoxId box_of(NodeId p_node) const {
		const BoxId *b = tree.node_to_box.getptr(p_node);
		return b ? *b : INVALID_BOX;
	}

	const Box &box(NodeId p_node) const {
		BoxId id = box_of(p_node);
		REQUIRE_MESSAGE(id != INVALID_BOX, "node generated no box");
		return tree.boxes[id];
	}

	Rect2 rect(NodeId p_node) const { return box(p_node).border_rect; }
};

static bool near_px(float p_a, float p_b, float p_eps = 0.51f) {
	return Math::abs(p_a - p_b) <= p_eps;
}

#undef CHECK_NEAR
#define CHECK_NEAR(m_a, m_b) CHECK_MESSAGE(near_px((m_a), (m_b)), vformat("%s != %s", rtos((m_a)), rtos((m_b))))

TEST_CASE("[HtmlUI][Flow] block widths and heights") {
	Doc d;
	NodeId a = d.div(d.body, 200, 50);
	NodeId fill_style_div = 0;
	{
		ComputedStyle s = Doc::block();
		s.height = Length::make_px(30);
		fill_style_div = d.add(d.body, "div", s);
	}
	d.layout();
	Rect2 ra = d.rect(a);
	CHECK_NEAR(ra.position.x, 0);
	CHECK_NEAR(ra.position.y, 0);
	CHECK_NEAR(ra.size.x, 200);
	CHECK_NEAR(ra.size.y, 50);
	Rect2 rf = d.rect(fill_style_div);
	CHECK_NEAR(rf.position.y, 50);
	CHECK_NEAR(rf.size.x, 800); // auto width fills the containing block
	CHECK_NEAR(rf.size.y, 30);
	// html and body shrink-wrap their height, fill the width.
	CHECK_NEAR(d.rect(d.body).size.y, 80);
	CHECK_NEAR(d.rect(d.html).size.x, 800);
}

TEST_CASE("[HtmlUI][Flow] box-sizing, padding and border") {
	Doc d;
	ComputedStyle s = Doc::block();
	s.width = Length::make_px(100);
	s.height = Length::make_px(40);
	for (int i = 0; i < 4; i++) {
		s.padding[i] = Length::make_px(10);
		s.border_width[i] = 2;
		s.border_style[i] = BORDER_SOLID;
	}
	NodeId content_box = d.add(d.body, "div", s);
	s.box_sizing = BOX_SIZING_BORDER_BOX;
	NodeId border_box = d.add(d.body, "div", s);
	d.layout();
	CHECK_NEAR(d.rect(content_box).size.x, 124);
	CHECK_NEAR(d.rect(content_box).size.y, 64);
	CHECK_NEAR(d.rect(border_box).size.x, 100);
	CHECK_NEAR(d.rect(border_box).size.y, 40);
	CHECK_NEAR(d.rect(border_box).position.y, 64);
	Rect2 content = d.box(content_box).content_rect();
	CHECK_NEAR(content.position.x, 12);
	CHECK_NEAR(content.size.x, 100);
}

TEST_CASE("[HtmlUI][Flow] percentages, min and max sizes, auto margins") {
	Doc d;
	ComputedStyle s = Doc::block();
	s.width = Length::make_percent(50);
	s.height = Length::make_px(10);
	NodeId half = d.add(d.body, "div", s);
	ComputedStyle m = Doc::block();
	m.width = Length::make_px(500);
	m.max_width = Length::make_px(300);
	m.height = Length::make_px(10);
	NodeId capped = d.add(d.body, "div", m);
	ComputedStyle n = Doc::block();
	n.width = Length::make_px(50);
	n.min_width = Length::make_px(120);
	n.height = Length::make_px(10);
	NodeId floored = d.add(d.body, "div", n);
	ComputedStyle c = Doc::block();
	c.width = Length::make_px(200);
	c.height = Length::make_px(10);
	c.margin[1] = Length::make(Length::AUTO);
	c.margin[3] = Length::make(Length::AUTO);
	NodeId centred = d.add(d.body, "div", c);
	ComputedStyle r = c;
	r.margin[3] = Length::make(Length::AUTO);
	r.margin[1] = Length::make_px(0);
	NodeId pushed = d.add(d.body, "div", r);
	d.layout();
	CHECK_NEAR(d.rect(half).size.x, 400);
	CHECK_NEAR(d.rect(capped).size.x, 300);
	CHECK_NEAR(d.rect(floored).size.x, 120);
	CHECK_NEAR(d.rect(centred).position.x, 300);
	CHECK_NEAR(d.rect(pushed).position.x, 600);
}

TEST_CASE("[HtmlUI][Flow] margin collapsing") {
	SUBCASE("siblings collapse to the larger margin") {
		Doc d;
		ComputedStyle a = Doc::block();
		a.height = Length::make_px(10);
		a.margin[2] = Length::make_px(20);
		NodeId first = d.add(d.body, "div", a);
		ComputedStyle b = Doc::block();
		b.height = Length::make_px(10);
		b.margin[0] = Length::make_px(30);
		NodeId second = d.add(d.body, "div", b);
		d.layout();
		CHECK_NEAR(d.rect(first).position.y, 0);
		CHECK_NEAR(d.rect(second).position.y, 40); // 10 + max(20, 30)
	}
	SUBCASE("parent and first child margins collapse through the parent") {
		Doc d;
		ComputedStyle p = Doc::block();
		NodeId parent = d.add(d.body, "div", p);
		ComputedStyle c = Doc::block();
		c.height = Length::make_px(10);
		c.margin[0] = Length::make_px(25);
		NodeId child = d.add(parent, "div", c);
		d.layout();
		CHECK_NEAR(d.rect(parent).position.y, 25);
		CHECK_NEAR(d.rect(child).position.y, 25);
		CHECK_NEAR(d.rect(parent).size.y, 10);
	}
	SUBCASE("padding or a border stops the collapse") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.padding[0] = Length::make_px(1);
		NodeId parent = d.add(d.body, "div", p);
		ComputedStyle c = Doc::block();
		c.height = Length::make_px(10);
		c.margin[0] = Length::make_px(25);
		NodeId child = d.add(parent, "div", c);
		d.layout();
		CHECK_NEAR(d.rect(parent).position.y, 0);
		CHECK_NEAR(d.rect(child).position.y, 26);
	}
	SUBCASE("an overflow root keeps the child margin inside") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.overflow_x = OVERFLOW_HIDDEN;
		p.overflow_y = OVERFLOW_HIDDEN;
		NodeId parent = d.add(d.body, "div", p);
		ComputedStyle c = Doc::block();
		c.height = Length::make_px(10);
		c.margin[0] = Length::make_px(25);
		c.margin[2] = Length::make_px(5);
		NodeId child = d.add(parent, "div", c);
		d.layout();
		CHECK_NEAR(d.rect(parent).position.y, 0);
		CHECK_NEAR(d.rect(child).position.y, 25);
		CHECK_NEAR(d.rect(parent).size.y, 40);
	}
	SUBCASE("empty blocks collapse through") {
		Doc d;
		ComputedStyle a = Doc::block();
		a.height = Length::make_px(10);
		a.margin[2] = Length::make_px(20);
		NodeId first = d.add(d.body, "div", a);
		ComputedStyle e = Doc::block();
		e.margin[0] = Length::make_px(15);
		e.margin[2] = Length::make_px(25);
		d.add(d.body, "div", e);
		ComputedStyle c = Doc::block();
		c.height = Length::make_px(10);
		c.margin[0] = Length::make_px(5);
		NodeId last = d.add(d.body, "div", c);
		d.layout();
		CHECK_NEAR(d.rect(first).position.y, 0);
		CHECK_NEAR(d.rect(last).position.y, 35); // 10 + max(20, 15, 25, 5)
	}
	SUBCASE("negative margins add to the largest positive") {
		Doc d;
		ComputedStyle a = Doc::block();
		a.height = Length::make_px(10);
		a.margin[2] = Length::make_px(20);
		d.add(d.body, "div", a);
		ComputedStyle b = Doc::block();
		b.height = Length::make_px(10);
		b.margin[0] = Length::make_px(-8);
		NodeId second = d.add(d.body, "div", b);
		d.layout();
		CHECK_NEAR(d.rect(second).position.y, 22); // 10 + (20 - 8)
	}
	SUBCASE("last child's bottom margin collapses through an auto-height parent") {
		Doc d;
		NodeId parent = d.add(d.body, "div", Doc::block());
		ComputedStyle c = Doc::block();
		c.height = Length::make_px(10);
		c.margin[2] = Length::make_px(30);
		d.add(parent, "div", c);
		ComputedStyle n = Doc::block();
		n.height = Length::make_px(10);
		NodeId next = d.add(d.body, "div", n);
		d.layout();
		CHECK_NEAR(d.rect(parent).size.y, 10);
		CHECK_NEAR(d.rect(next).position.y, 40);
	}
}

TEST_CASE("[HtmlUI][Flow] box generation") {
	SUBCASE("anonymous blocks wrap inline content next to blocks, whitespace between blocks generates nothing") {
		Doc d;
		NodeId parent = d.add(d.body, "div", Doc::block());
		d.text(parent, "before");
		NodeId blk = d.div(parent, 10, 10);
		d.text(parent, "   ");
		NodeId blk2 = d.div(parent, 10, 10);
		d.text(parent, "after");
		d.layout();
		const Box &p = d.box(parent);
		int count = 0;
		int anon = 0;
		for (BoxId c = p.first_child; c != INVALID_BOX; c = d.tree.boxes[c].next_sibling) {
			count++;
			if (d.tree.boxes[c].anonymous) {
				anon++;
				CHECK(d.tree.boxes[c].has_inline_children);
			}
		}
		CHECK(count == 4);
		CHECK(anon == 2);
		CHECK(!p.has_inline_children);
		CHECK_NEAR(d.rect(blk).position.y, 20);
		CHECK_NEAR(d.rect(blk2).position.y, 30);
		CHECK_NEAR(d.rect(parent).size.y, 60);
	}
	SUBCASE("display none generates no box, display contents passes its children up") {
		Doc d;
		ComputedStyle none = Doc::block();
		none.display = DISPLAY_NONE;
		NodeId hidden = d.add(d.body, "div", none);
		ComputedStyle contents = Doc::block();
		contents.display = DISPLAY_CONTENTS;
		NodeId wrapper = d.add(d.body, "div", contents);
		NodeId inner = d.div(wrapper, 10, 10);
		d.layout();
		CHECK(d.box_of(hidden) == INVALID_BOX);
		CHECK(d.box_of(wrapper) == INVALID_BOX);
		REQUIRE(d.box_of(inner) != INVALID_BOX);
		CHECK(d.box(inner).parent == d.box_of(d.body));
	}
	SUBCASE("inline-level boxes are atomic or inline") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		NodeId span = d.add(p, "span", Doc::inline_style());
		d.text(span, "x");
		ComputedStyle ib = Doc::block();
		ib.display = DISPLAY_INLINE_BLOCK;
		NodeId inline_block = d.add(p, "div", ib);
		d.layout();
		CHECK(d.box(span).type == BOX_INLINE);
		CHECK(d.box(span).inline_level);
		CHECK(d.box(inline_block).type == BOX_BLOCK_CONTAINER);
		CHECK(d.box(inline_block).inline_level);
		CHECK(d.box(inline_block).establishes_bfc);
		CHECK(d.box(p).has_inline_children);
	}
	SUBCASE("a list item gets a marker") {
		Doc d;
		ComputedStyle li = Doc::block();
		li.display = DISPLAY_LIST_ITEM;
		li.list_style_type = 3;
		NodeId item = d.add(d.body, "li", li);
		d.text(item, "one");
		d.layout();
		const Box &bx = d.box(item);
		bool found_marker = false;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = d.tree.boxes[c].next_sibling) {
			if (d.tree.boxes[c].pseudo == PSEUDO_ELEMENT_MARKER) {
				found_marker = true;
				// Outside marker: ends where the content starts, on the first line.
				CHECK_NEAR(d.tree.boxes[c].border_rect.position.x + d.tree.boxes[c].border_rect.size.x, bx.content_rect().position.x);
			}
		}
		CHECK(found_marker);
	}
	SUBCASE("a line break starts a new line") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		d.text(p, "one");
		d.add(p, "br", Doc::inline_style());
		d.text(p, "two");
		d.layout();
		CHECK(d.box(p).lines.size() == 2);
		CHECK_NEAR(d.rect(p).size.y, 40);
	}
}

TEST_CASE("[HtmlUI][Flow] positioned layout") {
	SUBCASE("relative offsets move the box but not its siblings") {
		Doc d;
		ComputedStyle r = Doc::block();
		r.height = Length::make_px(20);
		r.position = POSITION_RELATIVE;
		r.inset[3] = Length::make_px(5);
		r.inset[0] = Length::make_px(7);
		NodeId rel = d.add(d.body, "div", r);
		NodeId next = d.div(d.body, 10, 10);
		d.layout();
		CHECK_NEAR(d.rect(rel).position.x, 5);
		CHECK_NEAR(d.rect(rel).position.y, 7);
		CHECK_NEAR(d.rect(next).position.y, 20);
		CHECK_NEAR(d.rect(d.body).size.y, 30);
	}
	SUBCASE("absolute with left and top inside a relative container") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.position = POSITION_RELATIVE;
		c.width = Length::make_px(300);
		c.height = Length::make_px(200);
		c.margin[3] = Length::make_px(40);
		c.padding[0] = Length::make_px(10);
		c.border_width[3] = 4;
		c.border_style[3] = BORDER_SOLID;
		NodeId cont = d.add(d.body, "div", c);
		ComputedStyle a = Doc::block();
		a.position = POSITION_ABSOLUTE;
		a.inset[0] = Length::make_px(15);
		a.inset[3] = Length::make_px(25);
		a.width = Length::make_px(50);
		a.height = Length::make_px(30);
		NodeId abs = d.add(cont, "div", a);
		d.layout();
		// The padding box starts after the 4px left border; the top has no border.
		CHECK_NEAR(d.rect(abs).position.x, 40 + 4 + 25);
		CHECK_NEAR(d.rect(abs).position.y, 0 + 15);
		CHECK_NEAR(d.rect(abs).size.x, 50);
		CHECK_NEAR(d.rect(abs).size.y, 30);
		// Out of flow: the container's height is not affected.
		CHECK_NEAR(d.rect(cont).size.y, 210);
	}
	SUBCASE("absolute with both insets fills the padding box, right and bottom anchor") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.position = POSITION_RELATIVE;
		c.width = Length::make_px(300);
		c.height = Length::make_px(200);
		NodeId cont = d.add(d.body, "div", c);
		ComputedStyle fill = Doc::block();
		fill.position = POSITION_ABSOLUTE;
		for (int i = 0; i < 4; i++) {
			fill.inset[i] = Length::make_px(10);
		}
		NodeId filled = d.add(cont, "div", fill);
		ComputedStyle br = Doc::block();
		br.position = POSITION_ABSOLUTE;
		br.inset[1] = Length::make_px(5);
		br.inset[2] = Length::make_px(5);
		br.width = Length::make_px(40);
		br.height = Length::make_px(20);
		NodeId corner = d.add(cont, "div", br);
		d.layout();
		CHECK_NEAR(d.rect(filled).position.x, 10);
		CHECK_NEAR(d.rect(filled).size.x, 280);
		CHECK_NEAR(d.rect(filled).size.y, 180);
		CHECK_NEAR(d.rect(corner).position.x, 255);
		CHECK_NEAR(d.rect(corner).position.y, 175);
	}
	SUBCASE("absolute shrink-to-fit and static position") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.position = POSITION_RELATIVE;
		c.width = Length::make_px(300);
		NodeId cont = d.add(d.body, "div", c);
		NodeId spacer = d.div(cont, 10, 40);
		ComputedStyle a = Doc::block();
		a.position = POSITION_ABSOLUTE;
		NodeId abs = d.add(cont, "div", a);
		d.div(abs, 70, 15);
		d.layout();
		CHECK_NEAR(d.rect(abs).position.x, 0);
		CHECK_NEAR(d.rect(abs).position.y, 40); // where it would have been in the flow
		CHECK_NEAR(d.rect(abs).size.x, 70); // shrink-to-fit
		CHECK_NEAR(d.rect(abs).size.y, 15);
		(void)spacer;
	}
	SUBCASE("absolute centred with auto margins; fixed against the viewport") {
		Doc d;
		ComputedStyle a = Doc::block();
		a.position = POSITION_ABSOLUTE;
		a.width = Length::make_px(100);
		a.height = Length::make_px(50);
		for (int i = 0; i < 4; i++) {
			a.inset[i] = Length::make_px(0);
			a.margin[i] = Length::make(Length::AUTO);
		}
		NodeId centred = d.add(d.body, "div", a);
		ComputedStyle f = Doc::block();
		f.position = POSITION_FIXED;
		f.width = Length::make_px(10);
		f.height = Length::make_px(10);
		f.inset[1] = Length::make_px(0);
		f.inset[2] = Length::make_px(0);
		NodeId fixed = d.add(d.body, "div", f);
		d.layout(800, 600);
		CHECK_NEAR(d.rect(centred).position.x, 350);
		CHECK_NEAR(d.rect(centred).position.y, 275);
		CHECK_NEAR(d.rect(fixed).position.x, 790);
		CHECK_NEAR(d.rect(fixed).position.y, 590);
	}
}

TEST_CASE("[HtmlUI][Flow] inline layout: line breaking") {
	String words = "alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho sigma tau";
	SUBCASE("a narrow container wraps, a wide one does not") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.width = Length::make_px(150);
		NodeId narrow = d.add(d.body, "p", p);
		d.text(narrow, words);
		ComputedStyle w = Doc::block();
		w.width = Length::make_px(5000);
		NodeId wide = d.add(d.body, "p", w);
		d.text(wide, words);
		d.layout();
		const Box &nb = d.box(narrow);
		const Box &wb = d.box(wide);
		CHECK(nb.lines.size() > 3);
		CHECK(wb.lines.size() == 1);
		CHECK_NEAR(d.rect(narrow).size.y, nb.lines.size() * 20.0f);
		float prev_y = -1;
		for (int i = 0; i < nb.lines.size(); i++) {
			CHECK(nb.lines[i].rect.position.y > prev_y);
			prev_y = nb.lines[i].rect.position.y;
		}
		// Every fragment stays within the container (words are shorter than the container), in increasing x per line.
		BoxId tid = nb.first_child;
		REQUIRE(tid != INVALID_BOX);
		const Box &tb = d.tree.boxes[tid];
		REQUIRE(tb.type == BOX_TEXT);
		CHECK(tb.text_fragments.size() == nb.lines.size());
		for (int i = 0; i < tb.text_fragments.size(); i++) {
			const TextFragment &f = tb.text_fragments[i];
			CHECK(f.rect.position.x >= -0.01f);
			CHECK(f.rect.position.x + f.rect.size.x <= 150.5f);
			CHECK(f.text_end > f.text_start);
			if (i > 0) {
				CHECK(f.text_start >= tb.text_fragments[i - 1].text_end);
				CHECK(f.rect.position.y > tb.text_fragments[i - 1].rect.position.y);
			}
		}
	}
	SUBCASE("nowrap keeps one line, overflowing; pre keeps newlines and spaces") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.width = Length::make_px(100);
		p.text_wrap_mode = TEXT_NOWRAP;
		NodeId nowrap = d.add(d.body, "p", p);
		d.text(nowrap, words);
		ComputedStyle pre = Doc::block();
		pre.white_space_collapse = WS_PRESERVE;
		pre.text_wrap_mode = TEXT_NOWRAP;
		NodeId preformatted = d.add(d.body, "pre", pre);
		d.text(preformatted, "one\ntwo  spaced\n\nfour");
		d.layout();
		CHECK(d.box(nowrap).lines.size() == 1);
		const Box &tb = d.tree.boxes[d.box(nowrap).first_child];
		REQUIRE(tb.text_fragments.size() == 1);
		CHECK(tb.text_fragments[0].rect.size.x > 100);
		CHECK(d.box(preformatted).lines.size() == 4);
		const Box &pt = d.tree.boxes[d.box(preformatted).first_child];
		CHECK(pt.text.contains("  ")); // preserved
	}
	SUBCASE("collapsible white space collapses and is trimmed at line ends") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		d.text(p, "   hello \n\t  world   ");
		NodeId q = d.add(d.body, "p", Doc::block());
		d.text(q, " \n  ");
		d.layout();
		const Box &tb = d.tree.boxes[d.box(p).first_child];
		CHECK(tb.text == "hello world ");
		REQUIRE(tb.text_fragments.size() == 1);
		// The trailing space is not part of the fragment.
		CHECK(tb.text_fragments[0].text_end == 11);
		CHECK(d.box(q).lines.size() == 0);
		CHECK_NEAR(d.rect(q).size.y, 0);
	}
	SUBCASE("overflow-wrap breaks a long word, word-break: break-all breaks anywhere") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.width = Length::make_px(60);
		NodeId plain = d.add(d.body, "p", p);
		d.text(plain, "supercalifragilisticexpialidocious");
		ComputedStyle bw = p;
		bw.overflow_wrap = OVERFLOW_WRAP_BREAK_WORD;
		NodeId broken = d.add(d.body, "p", bw);
		d.text(broken, "supercalifragilisticexpialidocious");
		ComputedStyle ba = p;
		ba.word_break = WORD_BREAK_BREAK_ALL;
		NodeId all = d.add(d.body, "p", ba);
		d.text(all, "ab ab ab ab ab ab ab ab");
		d.layout();
		CHECK(d.box(plain).lines.size() == 1);
		CHECK(d.box(broken).lines.size() > 1);
		for (int i = 0; i < d.box(broken).lines.size(); i++) {
			const Box &tb = d.tree.boxes[d.box(broken).first_child];
			CHECK(tb.text_fragments[i].rect.size.x <= 60.5f);
		}
		CHECK(d.box(all).lines.size() > 1);
	}
	SUBCASE("text-indent shifts only the first line") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.width = Length::make_px(120);
		p.set_rare(&inherited_text_record::text_indent, Length::make_px(30));
		NodeId para = d.add(d.body, "p", p);
		d.text(para, words);
		d.layout();
		const Box &tb = d.tree.boxes[d.box(para).first_child];
		REQUIRE(tb.text_fragments.size() > 2);
		CHECK_NEAR(tb.text_fragments[0].rect.position.x, 30);
		CHECK_NEAR(tb.text_fragments[1].rect.position.x, 0);
	}
	SUBCASE("height from line-height: normal and numbers") {
		Doc d;
		ComputedStyle p = Doc::block();
		p.line_height.kind = LineHeight::NUMBER;
		p.line_height.value = 2.0f;
		NodeId para = d.add(d.body, "p", p);
		d.text(para, "one");
		d.layout();
		CHECK_NEAR(d.rect(para).size.y, 32);
	}
}

TEST_CASE("[HtmlUI][Flow] inline layout: alignment and inline boxes") {
	SUBCASE("text-align center and right") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.width = Length::make_px(300);
		c.text_align = TEXT_ALIGN_CENTER;
		NodeId centred = d.add(d.body, "p", c);
		d.text(centred, "mid");
		ComputedStyle r = c;
		r.text_align = TEXT_ALIGN_RIGHT;
		NodeId right = d.add(d.body, "p", r);
		d.text(right, "end");
		ComputedStyle e = c;
		e.text_align = TEXT_ALIGN_END;
		e.direction = DIRECTION_LTR;
		NodeId end_aligned = d.add(d.body, "p", e);
		d.text(end_aligned, "end");
		d.layout();
		const Box &ct = d.tree.boxes[d.box(centred).first_child];
		const Box &rt = d.tree.boxes[d.box(right).first_child];
		const Box &et = d.tree.boxes[d.box(end_aligned).first_child];
		REQUIRE(ct.text_fragments.size() == 1);
		float cx = ct.text_fragments[0].rect.position.x;
		float cw = ct.text_fragments[0].rect.size.x;
		CHECK_NEAR(cx, (300 - cw) / 2);
		CHECK_NEAR(rt.text_fragments[0].rect.position.x + rt.text_fragments[0].rect.size.x, 300);
		CHECK_NEAR(et.text_fragments[0].rect.position.x + et.text_fragments[0].rect.size.x, 300);
	}
	SUBCASE("justify stretches wrapped lines but not the last one") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.width = Length::make_px(200);
		c.text_align = TEXT_ALIGN_JUSTIFY;
		NodeId p = d.add(d.body, "p", c);
		d.text(p, "alpha beta gamma delta epsilon zeta eta theta iota kappa lambda");
		d.layout();
		const Box &tb = d.tree.boxes[d.box(p).first_child];
		REQUIRE(tb.text_fragments.size() >= 3);
		for (int i = 0; i + 1 < tb.text_fragments.size(); i++) {
			CHECK_NEAR(tb.text_fragments[i].rect.position.x + tb.text_fragments[i].rect.size.x, 200);
		}
		const TextFragment &last = tb.text_fragments[tb.text_fragments.size() - 1];
		CHECK(last.rect.position.x + last.rect.size.x < 200);
	}
	SUBCASE("a span with padding and border has fragments per line and shifts the text") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.width = Length::make_px(200);
		NodeId p = d.add(d.body, "p", c);
		d.text(p, "x");
		ComputedStyle sp = Doc::inline_style();
		sp.padding[3] = Length::make_px(10);
		sp.padding[1] = Length::make_px(10);
		sp.border_width[3] = 2;
		sp.border_style[3] = BORDER_SOLID;
		sp.margin[3] = Length::make_px(4);
		NodeId span = d.add(p, "span", sp);
		NodeId inner = d.text(span, "y");
		d.layout();
		const Box &sb = d.box(span);
		REQUIRE(sb.inline_fragments.size() == 1);
		CHECK(sb.inline_fragments[0].first);
		CHECK(sb.inline_fragments[0].last);
		const Box &xt = d.box(d.dom.get(p).first_child);
		float x_end = xt.text_fragments[0].rect.position.x + xt.text_fragments[0].rect.size.x;
		// margin-left 4 before the border box; border 2 + padding 10 before the text.
		CHECK_NEAR(sb.inline_fragments[0].border_rect.position.x, x_end + 4);
		const Box &yt = d.box(inner);
		CHECK_NEAR(yt.text_fragments[0].rect.position.x, x_end + 4 + 2 + 10);
		CHECK_NEAR(sb.inline_fragments[0].border_rect.size.x, 2 + 10 + yt.text_fragments[0].rect.size.x + 10);
	}
	SUBCASE("a span split across lines has first and last fragments") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.width = Length::make_px(100);
		NodeId p = d.add(d.body, "p", c);
		NodeId span = d.add(p, "span", Doc::inline_style());
		d.text(span, "alpha beta gamma delta epsilon zeta");
		d.layout();
		const Box &sb = d.box(span);
		REQUIRE(sb.inline_fragments.size() > 1);
		CHECK(sb.inline_fragments[0].first);
		CHECK(!sb.inline_fragments[0].last);
		CHECK(!sb.inline_fragments[sb.inline_fragments.size() - 1].first);
		CHECK(sb.inline_fragments[sb.inline_fragments.size() - 1].last);
	}
}

TEST_CASE("[HtmlUI][Flow] inline layout: vertical-align and atomic inlines") {
	SUBCASE("sub and super move the text below and above the baseline") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		d.text(p, "a");
		ComputedStyle sup = Doc::inline_style();
		sup.vertical_align.kind = VerticalAlign::SUPER;
		NodeId sup_span = d.add(p, "sup", sup);
		NodeId sup_text = d.text(sup_span, "b");
		ComputedStyle sub = Doc::inline_style();
		sub.vertical_align.kind = VerticalAlign::SUB;
		NodeId sub_span = d.add(p, "sub", sub);
		NodeId sub_text = d.text(sub_span, "c");
		d.layout();
		float base_y = d.box(d.dom.get(p).first_child).text_fragments[0].baseline;
		float sup_y = d.box(sup_text).text_fragments[0].baseline;
		float sub_y = d.box(sub_text).text_fragments[0].baseline;
		CHECK(sup_y < base_y - 2);
		CHECK(sub_y > base_y + 2);
		// The raised and lowered boxes make the line taller than one line-height.
		CHECK(d.rect(p).size.y > 20);
	}
	SUBCASE("an inline-block sits on the baseline of its last line, a plain one on its bottom edge") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		d.text(p, "text");
		ComputedStyle ib = Doc::block();
		ib.display = DISPLAY_INLINE_BLOCK;
		ib.width = Length::make_px(40);
		ib.height = Length::make_px(50);
		NodeId empty_box = d.add(p, "span", ib);
		ComputedStyle tb = ib;
		tb.height = Length::make(Length::AUTO);
		NodeId text_box = d.add(p, "span", tb);
		NodeId in_text = d.text(text_box, "in");
		d.layout();
		float line_baseline = d.box(p).lines[0].baseline;
		// The empty box rests its bottom margin edge on the baseline.
		CHECK_NEAR(d.rect(empty_box).position.y + d.rect(empty_box).size.y, line_baseline);
		// The box with text aligns its text baseline with the line's.
		CHECK_NEAR(d.box(in_text).text_fragments[0].baseline, line_baseline);
		CHECK_NEAR(d.rect(d.body).size.y, d.rect(p).size.y);
		CHECK(d.rect(p).size.y >= 50);
	}
	SUBCASE("vertical-align top and bottom align to the line box") {
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		d.text(p, "text");
		ComputedStyle t = Doc::block();
		t.display = DISPLAY_INLINE_BLOCK;
		t.width = Length::make_px(10);
		t.height = Length::make_px(60);
		t.vertical_align.kind = VerticalAlign::TOP;
		NodeId top = d.add(p, "i", t);
		ComputedStyle bo = t;
		bo.vertical_align.kind = VerticalAlign::BOTTOM;
		bo.height = Length::make_px(30);
		NodeId bottom = d.add(p, "i", bo);
		d.layout();
		CHECK_NEAR(d.rect(top).position.y, d.rect(p).position.y);
		CHECK_NEAR(d.rect(bottom).position.y + 30, d.rect(p).position.y + d.rect(p).size.y);
		CHECK_NEAR(d.rect(p).size.y, 60);
	}
	SUBCASE("inline-blocks shrink-to-fit and wrap as units") {
		Doc d;
		ComputedStyle c = Doc::block();
		c.width = Length::make_px(100);
		NodeId p = d.add(d.body, "p", c);
		ComputedStyle ib = Doc::block();
		ib.display = DISPLAY_INLINE_BLOCK;
		ib.width = Length::make_px(60);
		ib.height = Length::make_px(10);
		NodeId a = d.add(p, "span", ib);
		NodeId b = d.add(p, "span", ib);
		d.layout();
		CHECK(d.box(p).lines.size() == 2);
		CHECK(d.rect(b).position.y > d.rect(a).position.y);
		ComputedStyle auto_ib = Doc::block();
		auto_ib.display = DISPLAY_INLINE_BLOCK;
		Doc d2;
		NodeId p2 = d2.add(d2.body, "p", Doc::block());
		NodeId shrink = d2.add(p2, "span", auto_ib);
		d2.text(shrink, "short");
		d2.layout();
		CHECK(d2.rect(shrink).size.x < 100);
		CHECK(d2.rect(shrink).size.x > 10);
		CHECK_NEAR(d2.rect(shrink).size.x, d2.engine.max_content_width(d2.box_of(shrink)));
	}
}

TEST_CASE("[HtmlUI][Flow] replaced elements") {
	SUBCASE("sizes from presentational hints, ratio and constraints") {
		// An <img>'s width and height attributes reach layout as style (style/presentational_hints.cpp: width, height and
		// `aspect-ratio: auto w / h`), so these styles are what the attributes 120 and 60 give, with an author `height: auto`
		// where the test wants the ratio to decide.
		Doc d;
		NodeId p = d.add(d.body, "p", Doc::block());
		ComputedStyle img = Doc::inline_style();
		img.aspect_ratio = 2.0f;
		img.aspect_ratio_auto = true;
		ComputedStyle hinted = img;
		hinted.width = Length::make_px(120);
		hinted.height = Length::make_px(60);
		NodeId plain = d.add(p, "img", hinted);
		ComputedStyle scaled = img;
		scaled.width = Length::make_px(60);
		NodeId half = d.add(p, "img", scaled);
		ComputedStyle maxed = img;
		maxed.width = Length::make_px(120);
		maxed.max_width = Length::make_px(30);
		NodeId small_img = d.add(p, "img", maxed);
		d.layout();
		CHECK_NEAR(d.rect(plain).size.x, 120);
		CHECK_NEAR(d.rect(plain).size.y, 60);
		CHECK_NEAR(d.rect(half).size.x, 60);
		CHECK_NEAR(d.rect(half).size.y, 30); // the ratio is kept
		CHECK_NEAR(d.rect(small_img).size.x, 30);
		CHECK_NEAR(d.rect(small_img).size.y, 15);
		// Images sit on the baseline: the bottom edge of the tallest rests on it.
		CHECK_NEAR(d.rect(plain).position.y + 60, d.box(p).lines[0].baseline);
	}
	SUBCASE("a block-level replaced element with auto margins is centred") {
		Doc d;
		ComputedStyle img = Doc::block();
		img.width = Length::make_px(100);
		img.height = Length::make_px(20);
		img.margin[1] = Length::make(Length::AUTO);
		img.margin[3] = Length::make(Length::AUTO);
		NodeId i = d.add(d.body, "img", img);
		d.layout();
		CHECK_NEAR(d.rect(i).position.x, 350);
	}
}

TEST_CASE("[HtmlUI][Flow] intrinsic sizes") {
	Doc d;
	ComputedStyle p = Doc::block();
	p.display = DISPLAY_INLINE_BLOCK;
	NodeId para = d.add(d.body, "div", p);
	d.text(para, "alpha beta gamma");
	NodeId wide = d.add(d.body, "div", Doc::block());
	d.text(wide, "alpha");
	d.layout();
	BoxId id = d.box_of(para);
	float mn = d.engine.min_content_width(id);
	float mx = d.engine.max_content_width(id);
	CHECK(mn > 10);
	CHECK(mx > mn * 2);
	// Max-content is the single-line width: the box shrink-wraps to it.
	CHECK_NEAR(d.rect(para).size.x, mx);
	// A box laid out at its min-content width wraps once per word; the height follows.
	float h_min = d.engine.height_for_width(id, mn);
	float h_max = d.engine.height_for_width(id, mx);
	CHECK_NEAR(h_min, 60);
	CHECK_NEAR(h_max, 20);
}

TEST_CASE("[HtmlUI][Flow] font resolution") {
	FontResolver::clear_font_faces();
	Ref<Font> regular = Doc::load_font("Inter_Regular.woff2");
	Ref<Font> bold = Doc::load_font("Inter_Bold.woff2");
	FontResolver::register_font_face("Faces", 400, FONT_STYLE_NORMAL, regular);
	FontResolver::register_font_face("Faces", 700, FONT_STYLE_NORMAL, bold);
	ComputedStyle s;
	s.font_family.push_back("Faces");
	auto matched = [&](int p_weight) -> Ref<Font> {
		s.font_weight = p_weight;
		Ref<FontVariation> wrapper = FontResolver::resolve(s);
		REQUIRE(wrapper.is_valid());
		Ref<FontVariation> adapted = wrapper->get_base_font();
		REQUIRE(adapted.is_valid());
		return adapted->get_base_font();
	};
	CHECK(matched(400) == regular);
	CHECK(matched(700) == bold);
	CHECK(matched(900) == bold); // above 500: the nearest heavier, else the nearest lighter
	CHECK(matched(300) == regular); // below 400: lighter first, then heavier
	CHECK(matched(500) == regular); // 500: 400 before heavier
	CHECK(matched(600) == bold); // 600: heavier first
	// The same style resolves to the same cached font.
	s.font_weight = 700;
	CHECK(FontResolver::resolve(s) == FontResolver::resolve(s));
	// An unknown family still resolves (fallbacks).
	ComputedStyle unknown;
	unknown.font_family.push_back("no-such-family-xyz");
	CHECK(FontResolver::resolve(unknown).is_valid());
	FontResolver::clear_font_faces();
}

TEST_CASE("[HtmlUI][Flow] hit testing and dump") {
	Doc d;
	NodeId a = d.div(d.body, 100, 100);
	ComputedStyle over = Doc::block();
	over.position = POSITION_ABSOLUTE;
	over.inset[0] = Length::make_px(0);
	over.inset[3] = Length::make_px(50);
	over.width = Length::make_px(100);
	over.height = Length::make_px(100);
	over.z_index_auto = false;
	over.z_index = 2;
	NodeId b = d.add(d.body, "div", over);
	ComputedStyle under = over;
	under.z_index = -1;
	under.inset[3] = Length::make_px(0);
	NodeId c = d.add(d.body, "div", under);
	ComputedStyle clip = Doc::block();
	clip.width = Length::make_px(50);
	clip.height = Length::make_px(50);
	clip.overflow_x = OVERFLOW_HIDDEN;
	clip.overflow_y = OVERFLOW_HIDDEN;
	NodeId clipper = d.add(d.body, "div", clip);
	ComputedStyle tall = Doc::block();
	tall.width = Length::make_px(50);
	tall.height = Length::make_px(300);
	NodeId overflowing = d.add(clipper, "div", tall);
	d.layout();
	// Topmost: b (z 2) over a at x 50..100; a alone at x < 50.
	CHECK(d.tree.hit_test(Vector2(75, 10)) == d.box_of(b));
	CHECK(d.tree.hit_test(Vector2(10, 10)) == d.box_of(a));
	// The negative z-index box is below a: a wins where they overlap.
	CHECK(d.tree.hit_test(Vector2(10, 10)) != d.box_of(c));
	// Below the 50px clip box nothing of the overflowing child is hit.
	CHECK(d.tree.hit_test(Vector2(10, 110)) == d.box_of(overflowing));
	CHECK(d.tree.hit_test(Vector2(10, 160)) != d.box_of(overflowing));
	CHECK(d.tree.hit_test(Vector2(10, 160)) != d.box_of(clipper));
	// Scroll size of the clipping box covers its overflowing child.
	CHECK_NEAR(d.box(clipper).scroll_size.y, 300 + 0);

	SUBCASE("pointer-events and visibility") {
		// Rebuild with the top box ignoring the pointer.
		Doc e;
		NodeId x = e.div(e.body, 100, 100);
		ComputedStyle ghost = Doc::block();
		ghost.position = POSITION_ABSOLUTE;
		ghost.inset[0] = Length::make_px(0);
		ghost.inset[3] = Length::make_px(0);
		ghost.width = Length::make_px(100);
		ghost.height = Length::make_px(100);
		ghost.pointer_events = false;
		e.add(e.body, "div", ghost);
		e.layout();
		CHECK(e.tree.hit_test(Vector2(10, 10)) == e.box_of(x));
	}

	SUBCASE("dump has the harness shape") {
		Dictionary dump = d.tree.dump(d.dom);
		CHECK(dump.has("viewport"));
		Array boxes = dump["boxes"];
		REQUIRE(boxes.size() >= 3);
		Dictionary first = boxes[0];
		CHECK(String(first["path"]) == "html");
		Dictionary second = boxes[1];
		CHECK(String(second["path"]) == "html>body");
		Dictionary third = boxes[2];
		CHECK(String(third["path"]) == "html>body>div:nth-child(1)");
		CHECK(String(third["tag"]) == "div");
		CHECK(float(third["w"]) == 100.0f);
		CHECK(third.has("text"));
	}
}

} // namespace TestHtmlUIFlow
