/**************************************************************************/
/*  test_html_ui_vertical.h                                               */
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

#include "modules/html_ui/layout/layout_frame.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Vertical writing modes (writing-mode, text-orientation, text-combine-upright, the logical properties against the writing mode,
// block, inline, flex layout in a turned frame, orthogonal flows, scrolling towards where the lines come from) and ruby. The parity
// fixtures vert_*, ruby_* and sb_vert_* hold the numbers against Chrome; these check the rules and the places the fixtures cannot reach
// (values, maps, hit testing, the display list). Sizes are compared with each other or with a line's own height, not with a font's.

namespace TestHtmlUIVertical {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, const Size2 &p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String style_of(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

// The text fragments of the text node child of an element, in the page's coordinates.
static Vector<TextFragment> fragments_of(HtmlView *p_view, const String &p_id) {
	Vector<TextFragment> out;
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	for (NodeId c = p_view->get_dom().get(e->get_node()).first_child; c != INVALID_NODE; c = p_view->get_dom().get(c).next_sibling) {
		const HashMap<NodeId, BoxId>::ConstIterator it = t.node_to_box.find(c);
		if (it) {
			for (const TextFragment &f : t.boxes[it->value].text_fragments) {
				out.push_back(f);
			}
		}
	}
	return out;
}

static const String LINE = "line-height:20px;font-size:16px;";
// Enough Japanese text for several lines in a short box (the system's fallback fonts draw it; the tests need no glyph to be exact).
static const String KANJI = String::utf8("日本語の縦書きの文章は右から左へ行が進みます。山川海空風花鳥月星光影人。");

TEST_CASE("[HtmlUI][Vertical] writing-mode, text-orientation, text-combine-upright and ruby values") {
	HtmlView *view = make_view(
			"<div id='a' style='writing-mode:vertical-rl;text-orientation:upright;text-combine-upright:all'><span id='b'>x</span></div>"
			"<div id='c' style='writing-mode:sideways-lr'></div><div id='d' style='writing-mode:tb-lr'></div><div id='e' style='writing-mode:rl'></div>"
			"<div id='f' style='writing-mode:diagonal;text-combine-upright:digits 7;ruby-align:justify'></div>"
			"<div id='g' style='text-combine-upright:digits 3;ruby-position:under;ruby-align:space-between'></div>"
			"<div id='h' style='text-orientation:sideways-right'></div>");
	CHECK(style_of(view, "a", "writing-mode") == "vertical-rl");
	CHECK(style_of(view, "a", "text-orientation") == "upright");
	CHECK(style_of(view, "a", "text-combine-upright") == "all");
	// all of them are inherited
	CHECK(style_of(view, "b", "writing-mode") == "vertical-rl");
	CHECK(style_of(view, "b", "text-orientation") == "upright");
	CHECK(style_of(view, "b", "text-combine-upright") == "all");
	CHECK(style_of(view, "c", "writing-mode") == "sideways-lr");
	// the legacy values compute to what Chrome gives them
	CHECK(style_of(view, "d", "writing-mode") == "vertical-rl");
	CHECK(style_of(view, "e", "writing-mode") == "horizontal-tb");
	// an invalid value is ignored, and so is an invalid digits count
	CHECK(style_of(view, "f", "writing-mode") == "horizontal-tb");
	CHECK(style_of(view, "f", "text-combine-upright") == "none");
	CHECK(style_of(view, "f", "ruby-align") == "space-around");
	CHECK(style_of(view, "g", "text-combine-upright") == "digits 3");
	CHECK(style_of(view, "g", "ruby-position") == "under");
	CHECK(style_of(view, "g", "ruby-align") == "space-between");
	CHECK(style_of(view, "h", "text-orientation") == "sideways");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] an inline box of another writing mode is an atomic inline") {
	HtmlView *view = make_view(
			"<p style='" + LINE + "'>a <span id='s' style='writing-mode:vertical-rl'>b</span> <span id='t'>c</span></p>"
								  "<p style='writing-mode:vertical-rl;" +
			LINE + "'>a <span id='u' style='writing-mode:vertical-lr'>b</span> <span id='v' style='writing-mode:horizontal-tb'>c</span></p>");
	CHECK(style_of(view, "s", "display") == "inline-block");
	CHECK(style_of(view, "t", "display") == "inline");
	CHECK(style_of(view, "u", "display") == "inline-block"); // vertical-lr in vertical-rl differs too, as in Chrome
	CHECK(style_of(view, "v", "display") == "inline-block");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] the logical properties name the physical sides of the writing mode") {
	// margin-block-start, margin-inline-start, border-block-end, padding-inline-end and the sizes, in each mode and direction.
	struct Case {
		const char *mode;
		const char *direction;
		const char *block_start;
		const char *block_end;
		const char *inline_start;
		const char *inline_end;
		bool inline_is_height;
	};
	const Case cases[] = {
		{ "horizontal-tb", "ltr", "top", "bottom", "left", "right", false },
		{ "horizontal-tb", "rtl", "top", "bottom", "right", "left", false },
		{ "vertical-rl", "ltr", "right", "left", "top", "bottom", true },
		{ "vertical-rl", "rtl", "right", "left", "bottom", "top", true },
		{ "vertical-lr", "ltr", "left", "right", "top", "bottom", true },
		{ "sideways-rl", "ltr", "right", "left", "top", "bottom", true },
		{ "sideways-lr", "ltr", "left", "right", "bottom", "top", true },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String("<div id='d' style='writing-mode:") + c.mode + ";direction:" + c.direction +
				";margin-block-start:1px;margin-block-end:2px;margin-inline-start:3px;margin-inline-end:4px;"
				"padding-block:5px 6px;padding-inline:7px 8px;border-block-start:9px solid;border-inline-end:10px solid;"
				"inline-size:111px;block-size:222px;min-inline-size:11px;max-block-size:333px'></div>");
		INFO(c.mode << " " << c.direction);
		CHECK(style_of(view, "d", String("margin-") + c.block_start) == "1px");
		CHECK(style_of(view, "d", String("margin-") + c.block_end) == "2px");
		CHECK(style_of(view, "d", String("margin-") + c.inline_start) == "3px");
		CHECK(style_of(view, "d", String("margin-") + c.inline_end) == "4px");
		CHECK(style_of(view, "d", String("padding-") + c.block_start) == "5px");
		CHECK(style_of(view, "d", String("padding-") + c.block_end) == "6px");
		CHECK(style_of(view, "d", String("padding-") + c.inline_start) == "7px");
		CHECK(style_of(view, "d", String("padding-") + c.inline_end) == "8px");
		CHECK(style_of(view, "d", String("border-") + c.block_start + "-width") == "9px");
		CHECK(style_of(view, "d", String("border-") + c.inline_end + "-width") == "10px");
		CHECK(style_of(view, "d", c.inline_is_height ? "height" : "width") == "111px");
		CHECK(style_of(view, "d", c.inline_is_height ? "width" : "height") == "222px");
		CHECK(style_of(view, "d", c.inline_is_height ? "min-height" : "min-width") == "11px");
		CHECK(style_of(view, "d", c.inline_is_height ? "max-width" : "max-height") == "333px");
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Vertical] frame maps: inverse, composition, the sides of a box, the sides of the style") {
	const Vector2 logical(100, 40); // a box 100 along the line and 40 across it
	for (uint8_t frame : { (uint8_t)FRAME_RL, (uint8_t)FRAME_LR, (uint8_t)FRAME_SLR }) {
		const FrameXf to_page = frame_to_physical(frame, logical);
		const FrameXf back = to_page.inverse();
		const Rect2 r(10, 5, 30, 12);
		const Rect2 there = to_page.rect(r);
		CHECK(there.size == Vector2(12, 30));
		CHECK(back.rect(there).is_equal_approx(r));
		CHECK(to_page.then(back).is_identity());
		CHECK(physical_to_frame(frame, to_page.size(logical)).rect(to_page.rect(r)).is_equal_approx(r));
		// where the line starts and where the blocks start, as the page sees them
		const Vector2 start_of_line = to_page.point(Vector2(0, 0));
		const Vector2 end_of_line = to_page.point(Vector2(100, 0));
		if (frame == FRAME_SLR) {
			CHECK(end_of_line.y < start_of_line.y); // sideways-lr runs upwards
		} else {
			CHECK(end_of_line.y > start_of_line.y);
		}
		CHECK(Math::is_equal_approx(to_page.point(Vector2(0, 40)).x - to_page.point(Vector2(0, 0)).x, (real_t)(frame == FRAME_RL ? -40.0 : 40.0)));
	}
	// The sides of the logical frame (top is where blocks start, left where lines start) on the page.
	CHECK(frame_side(FRAME_RL, 0) == 1); // block start: the right
	CHECK(frame_side(FRAME_RL, 3) == 0); // line start: the top
	CHECK(frame_side(FRAME_LR, 0) == 3);
	CHECK(frame_side(FRAME_SLR, 3) == 2); // sideways-lr starts at the bottom
	EdgeSizes e;
	e.top = 1;
	e.right = 2;
	e.bottom = 3;
	e.left = 4;
	const EdgeSizes mapped = frame_to_physical(FRAME_RL, Vector2(10, 10)).edges(e);
	CHECK(mapped.right == 1); // the block start side became the right
	CHECK(mapped.bottom == 2); // the line end became the bottom
	CHECK(mapped.left == 3);
	CHECK(mapped.top == 4);
	CHECK(relabel_edges(e, FRAME_H, FRAME_RL).top == 2); // the physical right is the top of the turned frame
	// A baseline turns with the line: a y baseline of the logical frame is an x of the page.
	float value = 0.0f;
	bool is_x = false;
	frame_to_physical(FRAME_RL, Vector2(100, 40)).baseline(10.0f, false, value, is_x);
	CHECK(is_x);
	CHECK(value == doctest::Approx(30.0f));
}

TEST_CASE("[HtmlUI][Vertical] which characters stand upright in mixed vertical text") {
	CHECK(char_is_upright(0x65E5, TEXT_ORIENTATION_MIXED)); // 日
	CHECK(char_is_upright(0x3042, TEXT_ORIENTATION_MIXED)); // あ
	CHECK(char_is_upright(0x30FC, TEXT_ORIENTATION_MIXED)); // ー (Tr: shown with its vertical form)
	CHECK(char_is_upright(0xFF21, TEXT_ORIENTATION_MIXED)); // fullwidth A
	CHECK_FALSE(char_is_upright('a', TEXT_ORIENTATION_MIXED));
	CHECK_FALSE(char_is_upright('1', TEXT_ORIENTATION_MIXED));
	CHECK_FALSE(char_is_upright(0x0416, TEXT_ORIENTATION_MIXED)); // Cyrillic
	CHECK(char_is_upright('a', TEXT_ORIENTATION_UPRIGHT));
	CHECK_FALSE(char_is_upright(0x65E5, TEXT_ORIENTATION_SIDEWAYS));
}

TEST_CASE("[HtmlUI][Vertical] vertical-rl and vertical-lr: the lines run down the page and stack from the right, or the left") {
	for (const char *mode : { "vertical-rl", "vertical-lr" }) {
		const bool rl = String(mode) == "vertical-rl";
		HtmlView *view = make_view(String("<div id='d' style='position:absolute;left:100px;top:50px;width:100px;height:140px;") + LINE + "writing-mode:" + mode + "'>" + KANJI + "</div>");
		INFO(mode);
		const Rect2 box = rect_of(view, "d");
		CHECK(box == Rect2(100, 50, 100, 140));
		const Vector<TextFragment> lines = fragments_of(view, "d");
		REQUIRE(lines.size() >= 3);
		// every line starts at the top, is as long as the box lets it be (a whole number of characters), and one line-height wide
		for (int i = 0; i < lines.size(); i++) {
			INFO("line " << i);
			CHECK(lines[i].rect.position.y == doctest::Approx(50.0f));
			CHECK(lines[i].rect.size.y <= 140.01f);
			if (i + 1 < lines.size()) {
				CHECK(lines[i].rect.size.y >= 100.0f); // (the last line is what is left)
			}
			CHECK(lines[i].flow == (rl ? FRAME_RL : FRAME_LR));
			CHECK(lines[i].baseline_x);
			if (i > 0) {
				// the next line is a line-height away, to the left in vertical-rl and to the right in vertical-lr
				CHECK(lines[i].rect.position.x - lines[i - 1].rect.position.x == doctest::Approx(rl ? -20.0f : 20.0f));
			}
		}
		// the first line is against the right edge of the box (vertical-rl) or the left (vertical-lr): inside its line box
		if (rl) {
			CHECK(lines[0].rect.get_end().x <= box.get_end().x + 0.01f);
			CHECK(lines[0].rect.get_end().x > box.get_end().x - 20.0f);
		} else {
			CHECK(lines[0].rect.position.x >= box.position.x - 0.01f);
			CHECK(lines[0].rect.position.x < box.position.x + 20.0f);
		}
		// the box is as tall as asked and as wide as asked; text does not change it
		CHECK(rect_of(view, "d").size == Size2(100, 140));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Vertical] an orthogonal flow is as long as it needs, up to the room, and as wide as its lines") {
	HtmlView *view = make_view(
			"<style>body{margin:0}div{writing-mode:vertical-rl;" + LINE + "}</style>"
																		  "<div id='short'>" +
			String::utf8("短い") + "</div>"
								   "<div id='long'>" +
			KANJI + KANJI + KANJI + "</div>"
									"<div id='fixed' style='height:100px'>" +
			KANJI + "</div>");
	const Rect2 s = rect_of(view, "short");
	const Rect2 l = rect_of(view, "long");
	const Rect2 f = rect_of(view, "fixed");
	// a short text is one line, as tall as its text; no wider than a line
	CHECK(s.size.x == doctest::Approx(20.0f));
	CHECK(s.size.y < 100.0f);
	CHECK(s.position.x == 0.0f); // block-level, so at the left of its parent, not at the right of the page
	// a long one takes all the height there is (the viewport's) and as many lines as it needs
	CHECK(l.size.y == doctest::Approx(600.0f));
	CHECK(l.size.x > 40.0f);
	CHECK(Math::fmod(l.size.x, (real_t)20.0) == doctest::Approx(0.0f).epsilon(0.01));
	// a height of its own is the length of the lines
	CHECK(f.size.y == doctest::Approx(100.0f));
	CHECK(f.size.x > 20.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] a vertical root element lays the page out from the right, and the viewport is turned") {
	HtmlView *view = make_view("<html style='writing-mode:vertical-rl'><body style='margin:0;" + LINE + "'><p id='a' style='margin:0'>" + KANJI + "</p><p id='b' style='margin:0'>" + KANJI + "</p></body></html>", Size2(400, 300));
	const Rect2 a = rect_of(view, "a");
	const Rect2 b = rect_of(view, "b");
	CHECK(a.get_end().x == doctest::Approx(400.0f)); // the first block against the right edge
	CHECK(a.size.y == doctest::Approx(300.0f)); // as long as the viewport is tall
	CHECK(b.get_end().x == doctest::Approx(a.position.x)); // and the next to its left
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] flex and grid follow the writing mode: the main axis runs down the page") {
	HtmlView *view = make_view(
			"<style>body{margin:0}.i{background:#ccc}</style>"
			"<div id='f' style='writing-mode:vertical-rl;display:flex;width:200px;height:300px;gap:10px;" +
			LINE + "'>"
				   "<div class='i' id='a' style='height:50px'>a</div><div class='i' id='b' style='flex:1'>b</div><div class='i' id='c' style='height:70px'>c</div></div>"
				   "<div id='g' style='writing-mode:vertical-lr;display:grid;grid-template-columns:40px 1fr;grid-template-rows:30px 30px;width:200px;height:200px;" +
			LINE + "'>"
				   "<div id='g1'></div><div id='g2'></div><div id='g3'></div><div id='g4'></div></div>");
	const Rect2 a = rect_of(view, "a"), b = rect_of(view, "b"), c = rect_of(view, "c");
	// along the inline axis (down): in order, with the gap, filling the height
	CHECK(a.position.y == doctest::Approx(0.0f));
	CHECK(a.size.y == doctest::Approx(50.0f));
	CHECK(b.position.y == doctest::Approx(60.0f));
	CHECK(c.get_end().y == doctest::Approx(300.0f));
	CHECK(b.get_end().y == doctest::Approx(c.position.y - 10.0f));
	// across (the block axis, from the right): all on the first line's side
	CHECK(a.get_end().x == doctest::Approx(200.0f));
	// a grid's columns are along the lines (down), its rows across them (rows 30px wide, from the left in vertical-lr)
	const Rect2 g1 = rect_of(view, "g1"), g2 = rect_of(view, "g2"), g3 = rect_of(view, "g3"), g4 = rect_of(view, "g4");
	CHECK(g1.size == Size2(30, 40)); // 30px across (a row), 40px along (a column)
	CHECK(g2.position.x == g1.position.x); // the second column: same row, further down
	CHECK(g2.position.y == doctest::Approx(g1.get_end().y));
	CHECK(g3.position.x == doctest::Approx(g1.get_end().x)); // the second row: to the right in vertical-lr
	CHECK(g4.position.y == g2.position.y);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] floats go to the line-left (the top) and clear along the block axis") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style><div style='writing-mode:vertical-rl;width:200px;height:200px'>"
			"<div id='l' style='float:left;width:30px;height:40px'></div><div id='r' style='float:right;width:30px;height:40px'></div>"
			"<div id='s' style='float:inline-start;width:30px;height:40px'></div></div>");
	CHECK(rect_of(view, "l").position.y == doctest::Approx(0.0f));
	CHECK(rect_of(view, "r").get_end().y == doctest::Approx(200.0f));
	CHECK(rect_of(view, "s").position.y == doctest::Approx(40.0f)); // beside the first float, further down
	CHECK(rect_of(view, "l").get_end().x == doctest::Approx(200.0f)); // against the right edge, where blocks start
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] absolutely positioned boxes and insets follow the frame of their containing block") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style><div style='writing-mode:vertical-rl;position:relative;width:200px;height:200px'>"
			"<div id='a' style='position:absolute;inset-block-start:10px;inset-inline-start:20px;width:30px;height:40px'></div>"
			"<div id='b' style='position:absolute;right:5px;bottom:7px;width:30px;height:40px'></div></div>");
	const Rect2 a = rect_of(view, "a"), b = rect_of(view, "b");
	CHECK(a.position.x == doctest::Approx(200.0f - 10.0f - 30.0f)); // block start is the right edge
	CHECK(a.position.y == doctest::Approx(20.0f)); // inline start is the top
	CHECK(b.get_end().x == doctest::Approx(195.0f)); // right and bottom stay physical
	CHECK(b.get_end().y == doctest::Approx(193.0f));
	memdelete(view);
}

// The expected sizes are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
TEST_CASE("[HtmlUI][Vertical] text-combine-upright takes one cell along the line, and digits N the runs of up to N digits") {
	const String t = "<style>body{margin:0}div{position:absolute;writing-mode:vertical-rl;width:40px;font-size:20px;line-height:20px;height:auto}</style>";
	HtmlView *view = make_view(t +
			"<div id='plain' style='left:0'>" + String::utf8("日") + "<span id='p'>1234</span>" + String::utf8("日") + "</div>"
																													   "<div id='all' style='left:60px'>" +
			String::utf8("日") + "<span id='a' style='text-combine-upright:all'>1234</span>" + String::utf8("日") + "</div>"
																													"<div id='dig' style='left:120px;text-combine-upright:digits 2'>" +
			String::utf8("日") + "<span id='d'>12</span>" + String::utf8("日") + "<span id='e'>123</span>" + String::utf8("日") + "</div>");
	// all: the digits are one cell, an em along the line, so the box is three cells long; plain, the digits are sideways and take their width
	CHECK(rect_of(view, "a").size.y == doctest::Approx(20.0f));
	CHECK(rect_of(view, "all").size.y == doctest::Approx(60.0f).epsilon(0.01));
	CHECK(rect_of(view, "plain").size.y > 60.0f);
	CHECK(fragments_of(view, "a")[0].combined);
	// digits 2: 12 is combined (a cell), 123 is longer and stays as it is
	CHECK(rect_of(view, "d").size.y == doctest::Approx(20.0f));
	CHECK(rect_of(view, "e").size.y > 20.0f);
	memdelete(view);
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][Vertical] hit testing finds the box under a point in a turned frame") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style><div id='d' style='position:absolute;left:100px;top:50px;width:100px;height:140px;writing-mode:vertical-rl;" + LINE + "'>"
																																								"<span id='s1'>" +
			String::utf8("日本語") + "</span></div>");
	const Rect2 s = rect_of(view, "s1");
	REQUIRE(s.size.y > 0.0f);
	Ref<HtmlElement> hit = view->get_element_at_point(s.get_center());
	REQUIRE(hit.is_valid());
	CHECK(hit->get_id() == "s1");
	Ref<HtmlElement> below = view->get_element_at_point(Vector2(s.get_center().x, s.get_end().y + 30.0f));
	REQUIRE(below.is_valid());
	CHECK(below->get_id() == "d"); // inside the box, below the text
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] a scroll container whose lines stack leftwards scrolls leftwards, from its right end") {
	HtmlView *view = make_view(
			"<style>body{margin:0}</style><div id='d' style='position:absolute;left:0;top:0;width:100px;height:100px;overflow:auto;writing-mode:vertical-rl;" + LINE + "'>" + KANJI + KANJI + "</div>");
	const LayoutTree &t = view->get_layout_tree();
	const BoxId box = t.node_to_box[view->get_element_by_id("d")->get_node()];
	const Box &b = t.boxes[box];
	// the lines past the first reach to the left of the box: the scrollable overflow starts before the scrollport
	CHECK(b.scroll_min.x < -20.0f);
	CHECK(b.scroll_min.y == 0.0f);
	CHECK(b.scroll_size.x > b.scrollport_rect().size.x + 20.0f);
	// untouched, it shows its first line, at the right
	CHECK(b.scroll_position().x == doctest::Approx(0.0f));
	CHECK(b.scroll_offset.x == doctest::Approx(-b.scroll_min.x));
	// the first line is where Chrome has it: against the right edge of the box
	const Vector<TextFragment> lines = fragments_of(view, "d");
	REQUIRE(lines.size() > 4);
	CHECK(lines[0].rect.get_end().x <= 100.0f);
	CHECK(lines[0].rect.get_end().x > 80.0f);
	REQUIRE(lines.size() > 8);
	CHECK(lines[8].rect.get_end().x < 0.0f); // later lines are out to the left, to be scrolled to
	// a horizontal box does not scroll that way
	HtmlView *plain = make_view("<style>body{margin:0}</style><div id='d' style='width:100px;height:100px;overflow:auto;" + LINE + "'>" + KANJI + KANJI + "</div>");
	const BoxId pb = plain->get_layout_tree().node_to_box[plain->get_element_by_id("d")->get_node()];
	CHECK(plain->get_layout_tree().boxes[pb].scroll_min == Vector2());
	memdelete(plain);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] the display list draws vertical text with a flow, and the central baseline sits in the middle of the line") {
	HtmlView *view = make_view("<style>body{margin:0}</style><div id='d' style='position:absolute;left:0;top:0;width:60px;height:200px;writing-mode:vertical-rl;" + LINE + "'>" + String::utf8("日本語") + " abc</div>");
	const Vector<TextFragment> lines = fragments_of(view, "d");
	REQUIRE(lines.size() >= 1);
	for (const TextFragment &f : lines) {
		CHECK(f.central); // vertical-rl with text-orientation: mixed keeps to the central baseline
		// the line box is 20px wide at the right edge of the box: its middle is 10px in
		CHECK(f.baseline == doctest::Approx(50.0f).epsilon(0.02));
		CHECK(f.alpha_baseline < f.baseline); // the alphabetic baseline is on the under side (the left) of the central one
	}
	DisplayListContext ctx;
	DisplayList list;
	build_display_list(view->get_layout_tree(), ctx, list);
	int text_ops = 0;
	for (const PaintOp &op : list.ops) {
		text_ops += op.type == PAINT_TEXT ? 1 : 0;
	}
	CHECK(text_ops >= 1);
	memdelete(view);
	HtmlView *sideways = make_view("<style>body{margin:0}</style><div id='d' style='position:absolute;left:0;top:0;width:60px;height:200px;writing-mode:vertical-rl;text-orientation:sideways;" + LINE + "'>" + String::utf8("日本語") + "</div>");
	for (const TextFragment &f : fragments_of(sideways, "d")) {
		CHECK_FALSE(f.central); // sideways text keeps to the alphabetic baseline
	}
	memdelete(sideways);
}

TEST_CASE("[HtmlUI][Vertical] a vertical box with nothing vertical in it, and a horizontal page, are laid out as before") {
	HtmlView *view = make_view("<p id='a' style='margin:0;" + LINE + "width:200px'>" + KANJI + "</p>");
	CHECK_FALSE(view->get_layout_tree().has_flows);
	const Vector<TextFragment> lines = fragments_of(view, "a");
	for (const TextFragment &f : lines) {
		CHECK(f.flow == FRAME_H);
		CHECK_FALSE(f.baseline_x);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] text-emphasis: the shorthand, the values, the side, and the room the marks take") {
	HtmlView *view = make_view(
			"<style>body{margin:0}div{" + LINE + "width:300px}</style>"
												 "<div id='a' style='text-emphasis:filled sesame red'>x</div><div id='b' style='text-emphasis:open circle'>x</div>"
												 "<div id='c' style='text-emphasis-style:triangle;text-emphasis-position:under left'>x</div><div id='d' style='text-emphasis:\"*\"'>x</div>"
												 "<div id='e' style='text-emphasis:filled'>x</div><div id='f' style='writing-mode:vertical-rl;text-emphasis:filled'>x</div>"
												 "<div id='g' style='text-emphasis:bogus'>x</div><div id='h' style='text-emphasis:none'>x</div>");
	CHECK(style_of(view, "a", "text-emphasis-style") == "filled sesame");
	CHECK(style_of(view, "a", "text-emphasis-color") == "rgb(255, 0, 0)");
	CHECK(style_of(view, "b", "text-emphasis-style") == "open circle");
	CHECK(style_of(view, "c", "text-emphasis-style") == "filled triangle");
	CHECK(style_of(view, "c", "text-emphasis-position") == "under left");
	CHECK(style_of(view, "d", "text-emphasis-style") == "\"*\"");
	CHECK(style_of(view, "e", "text-emphasis-style") == "filled dot"); // a fill alone: a dot in horizontal text...
	CHECK(style_of(view, "f", "text-emphasis-style") == "filled sesame"); // ...and a sesame in vertical text
	CHECK(style_of(view, "g", "text-emphasis-style") == "none");
	CHECK(style_of(view, "h", "text-emphasis-style") == "none");
	CHECK(style_of(view, "a", "text-emphasis-position") == "over right");
	memdelete(view);
	// The marks need room beside the content area: a line whose half-leading is too small for them grows on the marks' side
	HtmlView *marks = make_view("<style>body{margin:0}p{margin:0;font-size:20px;line-height:24px}</style><p id='plain'>x</p><p id='over' style='text-emphasis:filled dot'>x</p><p id='under' style='text-emphasis:filled dot;text-emphasis-position:under'>x</p>"
								"<p id='roomy' style='line-height:60px;text-emphasis:filled dot'>x</p><p id='plain60' style='line-height:60px'>x</p>");
	const float plain = rect_of(marks, "plain").size.y;
	CHECK(rect_of(marks, "over").size.y > plain + 1.0f);
	CHECK(rect_of(marks, "under").size.y == doctest::Approx(rect_of(marks, "over").size.y));
	CHECK(rect_of(marks, "roomy").size.y == doctest::Approx(rect_of(marks, "plain60").size.y)); // plenty of leading: nothing grows
	memdelete(marks);
}

// ---- Ruby ----

TEST_CASE("[HtmlUI][Ruby] ruby, rt and rp: display, annotation size and the column") {
	HtmlView *view = make_view(
			"<style>body{margin:0}p{margin:0;" + LINE + "}</style>"
														"<p><span id='x'>" +
			String::utf8("漢字") + "</span><ruby id='r'>" + String::utf8("漢字") + "<rp>(</rp><rt id='t'>" + String::utf8("かんじ") + "</rt><rp id='rp'>)</rp></ruby></p>");
	CHECK(style_of(view, "r", "display") == "ruby");
	CHECK(style_of(view, "t", "display") == "ruby-text");
	CHECK(style_of(view, "rp", "display") == "none");
	CHECK(style_of(view, "t", "font-size") == "8px"); // half of the base's
	const Rect2 x = rect_of(view, "x"), r = rect_of(view, "r"), t = rect_of(view, "t");
	// the ruby is as wide as the base text and is where the text would have been after it; its annotation is above it, as wide as the column
	CHECK(r.size.x == doctest::Approx(x.size.x).epsilon(0.02));
	CHECK(r.position.x == doctest::Approx(x.get_end().x));
	CHECK(t.size.x == doctest::Approx(r.size.x));
	CHECK(t.position.x == doctest::Approx(r.position.x));
	CHECK(t.get_end().y < r.get_center().y);
	CHECK(t.position.y < r.position.y);
	memdelete(view);
}

// The expected widths and faces are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
TEST_CASE("[HtmlUI][Ruby] a column is as wide as the wider of base and annotation, with the other in its middle or spread") {
	HtmlView *view = make_view(
			"<style>body{margin:0}p{margin:0;" + LINE + "}</style>"
														"<p><ruby id='r1'>" +
			String::utf8("漢") + "<rt id='t1'>" + String::utf8("かんじかんじ") + "</rt></ruby></p>"
																				 "<p><ruby id='r2' style='ruby-align:start'>" +
			String::utf8("漢") + "<rt id='t2'>" + String::utf8("かんじかんじ") + "</rt></ruby></p>"
																				 "<p><ruby id='r3'>" +
			String::utf8("漢字漢字") + "<rt id='t3'>" + String::utf8("か") + "</rt></ruby></p>");
	// the annotation is wider than the base: the column is as wide as it, and the base is centred in it
	const Rect2 r1 = rect_of(view, "r1"), t1 = rect_of(view, "t1");
	CHECK(r1.size.x == doctest::Approx(t1.size.x).epsilon(0.01));
	CHECK(t1.size.x > 40.0f);
	Vector<TextFragment> base = fragments_of(view, "r1");
	REQUIRE(base.size() == 1);
	CHECK(base[0].rect.size.x == doctest::Approx(t1.size.x).epsilon(0.01)); // the fragment is the whole column, as Chrome reports it
	CHECK(base[0].inset == doctest::Approx((t1.size.x - 16.0f) / 2.0f).epsilon(0.05)); // with the one character in the middle
	// ruby-align: start puts it at the start
	CHECK(fragments_of(view, "r2")[0].inset == doctest::Approx(0.0f));
	// a narrow annotation over a wide base: the annotation is spread over it (inset: half a gap), and the column is the base
	const Rect2 r3 = rect_of(view, "r3"), t3 = rect_of(view, "t3");
	CHECK(r3.size.x == doctest::Approx(t3.size.x).epsilon(0.01));
	CHECK(fragments_of(view, "t3")[0].inset > 0.0f);
	memdelete(view);
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][Ruby] ruby-position: under puts the annotation below, and the line box grows by what it needs") {
	HtmlView *view = make_view(
			"<style>body{margin:0}p{margin:0;" + LINE + "}</style>"
														"<p id='plain'>" +
			String::utf8("漢字") + "</p><p id='over'><ruby>" + String::utf8("漢字") + "<rt id='o'>" + String::utf8("かんじ") + "</rt></ruby></p>"
																															   "<p id='under' style='ruby-position:under'><ruby>" +
			String::utf8("漢字") + "<rt id='u'>" + String::utf8("かんじ") + "</rt></ruby></p>");
	const float plain = rect_of(view, "plain").size.y;
	CHECK(rect_of(view, "over").size.y > plain + 3.0f);
	CHECK(rect_of(view, "under").size.y > plain + 3.0f);
	const Rect2 o = rect_of(view, "o"), u = rect_of(view, "u"), over = rect_of(view, "over"), under = rect_of(view, "under");
	CHECK(o.position.y < over.position.y + (over.size.y - plain)); // above the text line
	CHECK(u.get_end().y > under.get_end().y - (under.size.y - plain) - 0.01f); // below it
	CHECK(u.position.y > o.position.y);
	memdelete(view);
}

// The expected sizes are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
TEST_CASE("[HtmlUI][Ruby] several columns of one ruby break between columns, and a ruby column does not break inside") {
	HtmlView *view = make_view(
			"<style>body{margin:0}p{margin:0;" + LINE + "width:70px}</style>"
														"<p><ruby id='r'>" +
			String::utf8("漢") + "<rt>" + String::utf8("か") + "</rt>" + String::utf8("字") + "<rt>" + String::utf8("じ") + "</rt>" + String::utf8("漢") + "<rt>" + String::utf8("か") + "</rt>" +
			String::utf8("字") + "<rt>" + String::utf8("じ") + "</rt>" + String::utf8("漢") + "<rt>" + String::utf8("か") + "</rt></ruby></p>");
	const Vector<TextFragment> frags = fragments_of(view, "r");
	REQUIRE(frags.size() >= 5);
	// five columns of 16px do not fit in 70px: they are on two lines, and a column is never split
	CHECK(rect_of(view, "r").size.y > 20.0f);
	float lowest = 0.0f, highest = 1e9f;
	for (const TextFragment &f : frags) {
		CHECK(f.rect.size.x == doctest::Approx(16.0f).epsilon(0.02));
		lowest = MAX(lowest, f.rect.position.y);
		highest = MIN(highest, f.rect.position.y);
	}
	CHECK(lowest > highest + 10.0f);
	memdelete(view);
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][Ruby] in vertical text the annotation is to the right of the base, to the left for under") {
	HtmlView *view = make_view(
			"<style>body{margin:0}div{position:absolute;top:0;width:120px;height:200px;writing-mode:vertical-rl;" + LINE + "}</style>"
																														   "<div id='d1' style='left:0'>" +
			String::utf8("日") + "<ruby id='r1'>" + String::utf8("漢字") + "<rt id='t1'>" + String::utf8("かんじ") + "</rt></ruby></div>"
																													 "<div id='d2' style='left:200px;ruby-position:under'>" +
			String::utf8("日") + "<ruby id='r2'>" + String::utf8("漢字") + "<rt id='t2'>" + String::utf8("かんじ") + "</rt></ruby></div>"
																													 "<div id='d3' style='left:400px;writing-mode:vertical-lr'>" +
			String::utf8("日") + "<ruby id='r3'>" + String::utf8("漢字") + "<rt id='t3'>" + String::utf8("かんじ") + "</rt></ruby></div>");
	CHECK(rect_of(view, "t1").position.x > rect_of(view, "r1").get_center().x); // over is the right in vertical-rl
	CHECK(rect_of(view, "t2").get_end().x < rect_of(view, "r2").get_center().x); // under, the left
	CHECK(rect_of(view, "t3").position.x > rect_of(view, "r3").get_center().x); // and the right in vertical-lr too, though its lines stack from the left
	// the annotation runs down the column, in step with the base
	CHECK(rect_of(view, "t1").position.y == doctest::Approx(rect_of(view, "r1").position.y));
	CHECK(rect_of(view, "t1").size.y == doctest::Approx(rect_of(view, "r1").size.y));
	// and the line grows to make room for it
	CHECK(rect_of(view, "d1").size.x == doctest::Approx(120.0f));
	memdelete(view);
}

} // namespace TestHtmlUIVertical
