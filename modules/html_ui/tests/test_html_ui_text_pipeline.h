/**************************************************************************/
/*  test_html_ui_text_pipeline.h                                          */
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
#include "modules/html_ui/view/html_localization.h"
#include "modules/html_ui/view/html_view.h"

// The text a box lays out is made once from the text node (white space processing, text-transform) and is the same whichever way it is
// made: a text run with no transform skips the per-character transform, and one that has a transform which changes nothing in it goes
// the long way round. The two must agree, with the white space modes, tabs and line breaks, and with a ::first-line.

namespace TestHtmlUITextPipeline {

using namespace HtmlUI;

struct Run {
	String text;
	int fragments = 0;
	int lines = 0;
	Rect2 rect;
};

static Run laid_out(const String &p_html, const String &p_css, const String &p_style) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 300));
	view->load_html_string("<style>html{font-size:16px;line-height:20px} body{margin:0} #t{margin:0;width:200px;" + p_style + "}" + p_css + "</style><div id='t'>" + p_html + "</div>");
	view->update_now();
	const LayoutTree &tree = view->get_layout_tree();
	const NodeId node = view->get_dom().get_element_by_id(StringName("t"));
	const BoxId *start = tree.node_to_box.getptr(node);
	REQUIRE(start != nullptr);
	Run out;
	LocalVector<BoxId> stack;
	stack.push_back(*start);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[id];
		if (bx.type == BOX_TEXT) {
			out.text += bx.text + "|";
			out.fragments += bx.text_fragments.size();
			for (int i = 0; i < bx.text_fragments.size(); i++) {
				out.rect = out.rect.merge(bx.text_fragments[i].rect);
			}
		}
		out.lines += bx.lines.size();
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	memdelete(view);
	return out;
}

// `full-size-kana` maps nothing in these texts but sends the text through transform_char() character by character.
static const char *SLOW = "text-transform:full-size-kana;";

TEST_CASE("[HtmlUI][TextPipeline] white space processing gives the text CSS says in each mode") {
	const String html = "  Alpha \t beta\n\n   gamma  <b> delta </b>\tepsilon\n zeta  ";
	struct Mode {
		const char *style;
		const char *text;
	};
	const Mode modes[] = {
		{ "white-space:normal;", "Alpha beta gamma |delta |epsilon zeta |" },
		{ "white-space:nowrap;", "Alpha beta gamma |delta |epsilon zeta |" },
		{ "white-space:pre-line;", "Alpha beta\n\ngamma |delta |epsilon\nzeta |" },
	};
	for (const Mode &m : modes) {
		const Run fast = laid_out(html, "", m.style);
		CHECK_MESSAGE(fast.text == String(m.text), vformat("mode %s gave %s", m.style, fast.text.c_escape()));
		const Run slow = laid_out(html, "", String(m.style) + SLOW);
		CHECK_MESSAGE(slow.text == fast.text, vformat("mode %s: fast %s, slow %s", m.style, fast.text.c_escape(), slow.text.c_escape()));
		CHECK(slow.fragments == fast.fragments);
		CHECK(slow.lines == fast.lines);
		CHECK(slow.rect == fast.rect);
	}
}

TEST_CASE("[HtmlUI][TextPipeline] preserved white space expands tabs and keeps its breaks the same on both paths") {
	const String html = "a\tb\n  c\t\td   e\n\nf";
	for (const char *ws : { "white-space:pre;", "white-space:pre-wrap;", "white-space:break-spaces;" }) {
		const Run fast = laid_out(html, "", ws);
		const Run slow = laid_out(html, "", String(ws) + SLOW);
		CHECK_MESSAGE(slow.text == fast.text, vformat("%s: fast %s, slow %s", ws, fast.text.c_escape(), slow.text.c_escape()));
		CHECK(slow.fragments == fast.fragments);
		CHECK(slow.rect == fast.rect);
		CHECK(fast.text.find("\t") < 0); // a tab is spaces up to the next tab stop
		CHECK(fast.text.find("\n") >= 0);
	}
}

TEST_CASE("[HtmlUI][TextPipeline] a ::first-line takes the text through both paths and lays out the same") {
	const String html = "The first line is bigger, the rest of the paragraph is not, however long it runs on for.";
	const String css = "#t::first-line{font-size:28px}";
	const Run fast = laid_out(html, css, "");
	const Run slow = laid_out(html, css, SLOW);
	CHECK(fast.text == slow.text);
	CHECK(fast.fragments == slow.fragments);
	CHECK(fast.fragments >= 3);
	CHECK(fast.rect == slow.rect);
	// A transform on the first line only: it is made of the box's own text by the long way, and reaches no further than the first line.
	const Run upper = laid_out(html, "#t::first-line{text-transform:uppercase}", "");
	CHECK(upper.text.begins_with("THE FIRST LINE"));
	CHECK(upper.text.ends_with("however long it runs on for.|"));
	CHECK(upper.text.length() == fast.text.length());
}

TEST_CASE("[HtmlUI][TextPipeline] a transform still changes the text, and the length with it") {
	const Run upper = laid_out(U"straße <b>x</b>", "", "text-transform:uppercase;");
	CHECK(upper.text == "STRASSE |X|");
	const Run lower = laid_out(U"ÀB", "", "text-transform:lowercase;");
	CHECK(lower.text == U"àb|");
}

TEST_CASE("[HtmlUI][TextPipeline] the message of a paragraph keeps its inline markers and its edges") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 300));
	view->load_html_string(
			"<p id='a'>  Read\tthe\n <a href='#'>terms</a>   and <b> conditions </b> [ok].  </p>"
			"<p id='c'>Tags <sub>sub</sub><sup>sup</sup><mark>mark</mark><time>t</time><var>v</var> <button>b</button> <input></p>");
	view->update_now();
	const Dom &dom = view->get_dom();
	auto message = [&](const String &p_id) { return ViewLocalization::paragraph_message_of(dom, view->get_element_by_id(p_id)->get_node()); };
	CHECK(message("a") == "Read the [1]terms[/1] and [2]conditions [/2][[ok]].");
	CHECK(message("c") == "Tags [1]sub[/1][2]sup[/2][3]mark[/3][4]t[/4][5]v[/5] [6/] [7/]");
	CHECK(ViewLocalization::message_of("  one \t two\n\nthree  ") == "one two three");
	CHECK(ViewLocalization::message_of("   ") == "");
	CHECK(ViewLocalization::message_of("") == "");
	CHECK(ViewLocalization::message_of("x") == "x");
	memdelete(view);
}

} // namespace TestHtmlUITextPipeline
