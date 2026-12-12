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
	return p_run.fragments[p_fragment].style ? *p_run.fragments[p_fragment].style : *p_run.style;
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
	CHECK(runs_of(view, "a")[0].fragments[0].style == nullptr);
	view->get_element_by_id("a")->set_attribute("class", "x");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.y == with);
	CHECK(runs_of(view, "a")[0].fragments[0].style != nullptr);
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

} // namespace TestHtmlUIFirstLine
