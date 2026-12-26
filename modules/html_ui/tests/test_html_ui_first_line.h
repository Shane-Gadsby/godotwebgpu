/**************************************************************************/
/*  test_html_ui_first_line.h                                             */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// ::first-line and ::first-letter: which properties apply, the first line broken with its own metrics, the first letter cut out of the
// text node (and floated into a drop cap), nested blocks, and what happens when the rules change.

namespace TestHtmlUIFirstLine {

using namespace HtmlUI;

static HtmlView *make(const String &p_html, const String &p_css) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 400));
	view->load_html_string("<style>html{font-size:16px;line-height:20px} body{margin:0} p{margin:0;width:300px}" + p_css + "</style>" + p_html);
	view->update_now();
	return view;
}

// The text boxes under the element with this id, in tree order, with their fragments.
struct TextRun {
	String text;
	Vector<TextFragment> fragments;
	const ComputedStyle *style = nullptr;
	PseudoElement pseudo = PSEUDO_ELEMENT_NONE;
};

static Vector<TextRun> runs_of(HtmlView *p_view, const String &p_id) {
	Vector<TextRun> out;
	const LayoutTree &tree = p_view->get_layout_tree();
	Dom &dom = p_view->get_dom();
	const NodeId node = dom.get_element_by_id(StringName(p_id));
	const BoxId *start = tree.node_to_box.getptr(node);
	REQUIRE(start != nullptr);
	LocalVector<BoxId> stack;
	stack.push_back(*start);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[id];
		if (bx.type == BOX_TEXT) {
			TextRun r;
			r.text = bx.text;
			r.fragments = bx.text_fragments;
			r.style = bx.style;
			r.pseudo = bx.pseudo;
			out.push_back(r);
		}
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	return out;
}

// The style one fragment of a text box is drawn with.
static const ComputedStyle &fragment_style(const TextRun &p_run, int p_fragment) {
	return p_run.fragments[p_fragment].style() ? *p_run.fragments[p_fragment].style() : *p_run.style;
}

TEST_CASE("[HtmlUI][FirstLine] ::first-line is broken with its own font, and only its lines are drawn with it") {
	HtmlView *view = make("<p id='a'>The first line is bigger and red, the rest of the paragraph is not, however long it runs on for.</p>", "#a::first-line{font-size:30px;color:#ff0000} #a{color:#0000ff}");
	const Vector<TextRun> runs = runs_of(view, "a");
	REQUIRE(runs.size() == 1);
	const TextRun &run = runs[0];
	REQUIRE(run.fragments.size() >= 3);
	CHECK(fragment_style(run, 0).font_size == 30.0f);
	CHECK(fragment_style(run, 0).color == Color(1, 0, 0));
	for (int i = 1; i < run.fragments.size(); i++) {
		CHECK(fragment_style(run, i).font_size == 16.0f);
		CHECK(fragment_style(run, i).color == Color(0, 0, 1));
	}
	// A larger first line is taller than the lines below it, and still fits the box.
	CHECK(run.fragments[0].rect.size.y > run.fragments[1].rect.size.y);
	CHECK(run.fragments[0].rect.size.x <= 300.01f);
	// The fragments continue where the first line stopped.
	CHECK(run.fragments[1].text_start - run.fragments[0].text_end <= 1); // the space the line broke at is trimmed
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] only the properties CSS allows apply, and a span keeps what it sets") {
	HtmlView *view = make("<p id='a'>Plain <span id='s' style='color:#00ff00'>green</span> <b id='b'>bold</b> and more text to make the paragraph wrap over lines.</p>",
			"#a::first-line{color:#ff0000;width:10px;margin-left:50px;font-style:italic;opacity:0.5}");
	// width, margin and opacity do not apply to ::first-line: the paragraph keeps its box.
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == 300.0f);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().position.x == 0.0f);
	CHECK(view->get_element_by_id("a")->get_computed_style("opacity") == "1");
	const Vector<TextRun> runs = runs_of(view, "a");
	REQUIRE(runs.size() >= 3);
	CHECK(fragment_style(runs[0], 0).color == Color(1, 0, 0));
	CHECK(fragment_style(runs[0], 0).font_style == FONT_STYLE_ITALIC);
	// The span set its own colour; the italic of the first line reaches it, since it only inherits that.
	const TextRun &span = runs[1];
	CHECK(fragment_style(span, 0).color == Color(0, 1, 0));
	CHECK(fragment_style(span, 0).font_style == FONT_STYLE_ITALIC);
	// The paragraph's own style stays what it was.
	CHECK(runs[0].style->font_style == FONT_STYLE_NORMAL);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] a block takes the ::first-line of the block it starts, not the one it follows") {
	HtmlView *view = make("<div id='d'><p id='a'>Nested paragraph that wraps over several lines, so there is a second line.</p><p id='b'>Second paragraph, equally long, that wraps over several lines in the same way.</p></div>", "#d::first-line{font-size:24px}");
	CHECK(fragment_style(runs_of(view, "a")[0], 0).font_size == 24.0f);
	CHECK(fragment_style(runs_of(view, "a")[0], 1).font_size == 16.0f);
	CHECK(fragment_style(runs_of(view, "b")[0], 0).font_size == 16.0f);
	memdelete(view);
	// Text before the paragraph in the div: the first line is the div's own.
	view = make("<div id='d'>Intro text<p id='a'>Nested paragraph.</p></div>", "#d::first-line{font-size:24px}");
	CHECK(fragment_style(runs_of(view, "a")[0], 0).font_size == 16.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] the rule going away puts the paragraph back") {
	HtmlView *view = make("<p id='a' class='x'>Bigger first line of a paragraph that wraps onto a second and a third line of text.</p>", ".x::first-line{font-size:30px}");
	const float with = view->get_element_by_id("a")->get_bounding_rect().size.y;
	view->get_element_by_id("a")->set_attribute("class", "y");
	view->update_now();
	const float without = view->get_element_by_id("a")->get_bounding_rect().size.y;
	CHECK(with > without);
	CHECK(runs_of(view, "a")[0].fragments[0].style() == nullptr);
	view->get_element_by_id("a")->set_attribute("class", "x");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.y == with);
	CHECK(runs_of(view, "a")[0].fragments[0].style() != nullptr);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] ::first-letter: the letter with its punctuation, in a box of its own") {
	HtmlView *view = make("<p id='a'>  &quot;Hello&quot; world</p><p id='b'>Hello</p><p id='c'>1st place</p><p id='d'><img width='10' height='10'> Hello</p><p id='e'>... </p>", "p::first-letter{font-size:32px;color:#ff0000}");
	Vector<TextRun> runs = runs_of(view, "a");
	REQUIRE(runs.size() == 2);
	CHECK(runs[0].style->font_size == 32.0f);
	CHECK(runs[0].fragments.size() == 1);
	CHECK(runs[1].style->font_size == 16.0f);
	// The letter box shows the quote and the H; the rest starts at "ello".
	CHECK(runs[0].fragments[0].text_end - runs[0].fragments[0].text_start == 2);
	CHECK(runs_of(view, "b").size() == 2);
	CHECK(runs_of(view, "c")[0].style->font_size == 32.0f); // a digit is a letter unit
	CHECK(runs_of(view, "d")[0].style->font_size == 16.0f); // an image comes first: no first letter
	CHECK(runs_of(view, "e").size() == 1); // nothing but punctuation
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] ::first-letter floated is a drop cap the text wraps around") {
	HtmlView *view = make("<p id='a'>Drop cap paragraph with enough words to wrap beside the floated letter and below it, over several lines of text.</p>", "p::first-letter{float:left;font-size:48px;line-height:40px;margin-right:6px}");
	const LayoutTree &tree = view->get_layout_tree();
	BoxId cap = INVALID_BOX;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		if (tree.boxes[i].pseudo == PSEUDO_ELEMENT_FIRST_LETTER && tree.boxes[i].type == BOX_BLOCK_CONTAINER) {
			cap = i;
		}
	}
	REQUIRE(cap != INVALID_BOX);
	const float cap_right = tree.boxes[cap].border_rect.position.x + tree.boxes[cap].border_rect.size.x + tree.boxes[cap].margin.right;
	const Vector<TextRun> runs = runs_of(view, "a");
	REQUIRE(runs.size() == 2);
	// The lines beside the cap start right of it, and the one below it is back at the left edge.
	CHECK(runs[1].fragments[0].rect.position.x >= cap_right - 0.01f);
	CHECK(runs[1].fragments[runs[1].fragments.size() - 1].rect.position.x == 0.0f);
	memdelete(view);
}

// The expected sizes are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
static const Box &box_of(HtmlView *p_view, const String &p_id) {
	const LayoutTree &tree = p_view->get_layout_tree();
	const NodeId node = p_view->get_dom().get_element_by_id(StringName(p_id));
	const BoxId *id = tree.node_to_box.getptr(node);
	REQUIRE(id != nullptr);
	return tree.boxes[*id];
}

// A literal id: no String is made at the call, so a reference kept from it does not look dangling to GCC (-Wdangling-reference).
static const Box &box_of(HtmlView *p_view, const char *p_id) {
	return box_of(p_view, String(p_id));
}

TEST_CASE("[HtmlUI][FirstLine] a ::first-line background is one rectangle behind the first line, in the first line's own font") {
	HtmlView *view = make("<p id='a'>First line with a background and then more words so that the paragraph wraps onto a second line.</p><p id='b'>Plain paragraph that wraps over several lines, with no first line background at all in it.</p>",
			"#a::first-line{background:#ff0000} #a{background:#0000ff} #a::first-line{font-size:30px}");
	const Box &a = box_of(view, "a");
	REQUIRE(a.first_line_style != nullptr);
	REQUIRE(a.inline_fragments.size() == 1);
	CHECK(a.first_line_style->background_color == Color(1, 0, 0)); // the block's own blue is not the first line's
	const Rect2 rect = a.inline_fragments[0].border_rect;
	const Vector<TextRun> runs = runs_of(view, "a");
	// It covers the content of the first line, at the height of a 30px font's content area (taller than the 20px line).
	CHECK(rect.position.x == runs[0].fragments[0].rect.position.x);
	CHECK(rect.size.x == doctest::Approx(runs[0].fragments[0].rect.size.x).epsilon(0.02));
	CHECK(rect.size.y > 30.0f);
	CHECK(box_of(view, "b").first_line_style == nullptr);
	CHECK(box_of(view, "b").inline_fragments.is_empty());
	// No background declared: no rectangle, even when the block has one.
	memdelete(view);
	view = make("<p id='a'>Only the block has a background and the first line is bigger than the rest of the text of it.</p>", "#a{background:#0000ff} #a::first-line{font-size:30px}");
	CHECK(box_of(view, "a").first_line_style == nullptr);
	memdelete(view);
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][FirstLine] a ::first-line background paints before the text, once, and not on the other lines") {
	HtmlView *view = make("<p id='a'>First line with a background and then more words so that the paragraph wraps onto a second line.</p>", "#a::first-line{background:#ff0000;background-image:linear-gradient(red,blue)}");
	view->set_size(Size2(300, 400));
	view->update_now();
	const DisplayList &list = view->get_display_list();
	int boxes = 0;
	int texts = 0;
	int first_text = -1;
	int first_box = -1;
	for (int i = 0; i < (int)list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BOX && list.ops[i].color == Color(1, 0, 0)) {
			boxes++;
			first_box = first_box < 0 ? i : first_box;
		} else if (list.ops[i].type == PAINT_TEXT) {
			texts++;
			first_text = first_text < 0 ? i : first_text;
		}
	}
	CHECK(boxes == 1);
	CHECK(texts >= 2);
	CHECK(first_box < first_text);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] text-transform maps with the full case mapping, so the first line's length can differ from the text's") {
	HtmlView *view = make("<p id='a'>stra&szlig;e</p><p id='b'>&szlig;</p><p id='c'>&#304;</p><p id='d'>&#931;&#931;</p>",
			"#a{text-transform:uppercase} #b{text-transform:capitalize} #c{text-transform:lowercase} #d{text-transform:lowercase}");
	CHECK(runs_of(view, "a")[0].text == "STRASSE");
	CHECK(runs_of(view, "b")[0].text == "Ss");
	CHECK(runs_of(view, "c")[0].text == String("i") + String::chr(0x307));
	CHECK(runs_of(view, "d")[0].text == String::chr(0x3C3) + String::chr(0x3C2)); // the last sigma of a word is the final form
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] a ::first-line that changes the text's length ends the first line where its own text ends") {
	// In upper case the first line is "GROSSE STRASSE UND" (the sharp s is two letters); the rest of the text is not transformed.
	HtmlView *view = make("<p id='a'>Gro&szlig;e Stra&szlig;e und fu&szlig;ball spielen die Mei&szlig;ner Stra&szlig;enkinder.</p>", "#a::first-line{text-transform:uppercase} #a{width:200px}");
	const Vector<TextRun> runs = runs_of(view, "a");
	REQUIRE(runs.size() == 1);
	REQUIRE(runs[0].fragments.size() >= 2);
	const String text = runs[0].text;
	CHECK(text.begins_with("GROSSE STRASSE UND "));
	CHECK(text.substr(19, 4) == "fu" + String::chr(0xDF) + "b");
	CHECK(runs[0].fragments[0].text_end <= 19);
	CHECK(runs[0].fragments[1].text_start >= 18);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FirstLine] a ::first-line text-transform applies on top of the box's own, as Chrome composes them") {
	HtmlView *view = make("<p id='a'>mixed case words here and there and more words follow in this paragraph.</p>"
						  "<p id='b'>mixed case words here and there and more words follow in this paragraph.</p>"
						  "<p id='c'>Mixed Case Words here and there and more words follow in this paragraph.</p>",
			"#a{text-transform:uppercase} #a::first-line{text-transform:capitalize} #b{text-transform:uppercase} #b::first-line{text-transform:none} #c{text-transform:uppercase} #c::first-line{text-transform:lowercase}");
	// Capitalising upper case text, or saying `none`, leaves the first line upper case; the lines below are upper case too.
	CHECK(runs_of(view, "a")[0].text.begins_with("MIXED CASE WORDS HERE AND THERE AND MORE WORDS FOLLOW"));
	CHECK(runs_of(view, "b")[0].text.begins_with("MIXED CASE WORDS HERE AND THERE AND MORE WORDS FOLLOW"));
	// Lower casing upper case text lowers it, on the first line only.
	const TextRun c = runs_of(view, "c")[0];
	CHECK(c.text.begins_with("mixed case words here and there"));
	CHECK(c.text.ends_with("PARAGRAPH."));
	memdelete(view);
}

} // namespace TestHtmlUIFirstLine
