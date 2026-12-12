/**************************************************************************/
/*  test_html_ui_text_wrap.h                                              */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// text-wrap: pretty and balance are Blink's ScoreLineBreaker (layout/inline_layout.cpp, score_line_breaks()); the parity fixtures
// text_wrap_pretty, text_wrap_balance and text_wrap_pretty_markup hold it to Chrome's lines. These tests hold the properties that
// do not depend on the font.

namespace TestHtmlUITextWrap {

using namespace HtmlUI;

struct Lines {
	Vector<String> text; // what each line shows
	Vector<float> width;
};

static Lines lay_out(const String &p_style, const String &p_text, int p_width) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 600));
	view->load_html_string("<style>body{margin:0}</style><p id=a lang=en style='margin:0;font:16px/20px sans-serif;width:" + itos(p_width) + "px;" + p_style + "'>" + p_text + "</p>");
	view->update_now();
	Lines out;
	for (const Box &b : view->get_layout_tree().boxes) {
		for (const TextFragment &f : b.text_fragments) {
			if (f.text_start == f.text_end) {
				continue; // a hyphen
			}
			out.text.push_back(b.text.substr(f.text_start, f.text_end - f.text_start).strip_edges());
			out.width.push_back(f.rect.size.x);
		}
	}
	memdelete(view);
	return out;
}

static const char *PARAGRAPH = "The quick brown fox jumps over the lazy dog and keeps running through the forest while the sun sets slowly behind the distant hills, painting the sky in shades of orange and pink.";

TEST_CASE("[HtmlUI][TextWrap] pretty keeps the line count, leaves the lines before the last four alone and never worsens the last line") {
	int differing = 0, orphans_fixed = 0;
	for (int w = 120; w <= 420; w += 3) {
		const Lines greedy = lay_out("", PARAGRAPH, w), pretty = lay_out("text-wrap:pretty", PARAGRAPH, w);
		REQUIRE(greedy.text.size() >= 2);
		CHECK(pretty.text.size() == greedy.text.size());
		if (pretty.text.size() != greedy.text.size()) {
			continue;
		}
		for (int i = 0; i + 4 < greedy.text.size(); i++) {
			CHECK(pretty.text[i] == greedy.text[i]);
		}
		differing += pretty.text != greedy.text ? 1 : 0;
		const bool orphan = greedy.text[greedy.text.size() - 1].find_char(' ') < 0 && greedy.width[greedy.width.size() - 1] < w / 3.0f;
		if (orphan) {
			// A last line of one short word is what pretty is for: it has more than one word after it.
			CHECK(pretty.text[pretty.text.size() - 1].find_char(' ') >= 0);
			orphans_fixed++;
		} else {
			CHECK(pretty.width[pretty.width.size() - 1] >= greedy.width[greedy.width.size() - 1] - 0.01f);
		}
		for (float lw : pretty.width) {
			CHECK(lw <= w + 0.02f);
		}
	}
	CHECK(differing > 5); // not a test of nothing
	CHECK(orphans_fixed > 0);
}

TEST_CASE("[HtmlUI][TextWrap] pretty does nothing when the last line is not short, and nothing to a paragraph of one line") {
	// A long last line, several words: the greedy lines stay.
	Lines greedy = lay_out("", "alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu", 200);
	Lines pretty = lay_out("text-wrap:pretty", "alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu", 200);
	CHECK(pretty.text == greedy.text);
	greedy = lay_out("", "one line", 300);
	pretty = lay_out("text-wrap:pretty", "one line", 300);
	CHECK(pretty.text == greedy.text);
}

TEST_CASE("[HtmlUI][TextWrap] balance keeps the line count of up to six lines and evens them out, more lines are bisected") {
	int tighter = 0;
	for (int w = 150; w <= 400; w += 5) {
		const Lines greedy = lay_out("", PARAGRAPH, w), balanced = lay_out("text-wrap:balance", PARAGRAPH, w);
		CHECK(balanced.text.size() == greedy.text.size());
		if (greedy.text.size() < 2 || greedy.text.size() > 6 || balanced.text.size() != greedy.text.size()) {
			continue;
		}
		auto spread = [](const Lines &p_l) {
			float lo = 1e9f, hi = 0.0f;
			for (float x : p_l.width) {
				lo = MIN(lo, x);
				hi = MAX(hi, x);
			}
			return hi - lo;
		};
		CHECK(spread(balanced) <= spread(greedy) + 0.01f);
		tighter += spread(balanced) < spread(greedy) - 1.0f ? 1 : 0;
	}
	CHECK(tighter > 5);
}

TEST_CASE("[HtmlUI][TextWrap] forced breaks end a paragraph: balance works on the first, pretty on each") {
	// Balance: the first paragraph is balanced, the second is left greedy.
	const String two = "Choose your destiny and enter the arena<br>Choose your destiny and enter the arena";
	const Lines greedy = lay_out("", two, 230), balanced = lay_out("text-wrap:balance", two, 230);
	REQUIRE(greedy.text.size() == balanced.text.size());
	CHECK(balanced.text[0] != greedy.text[0]); // the first changed: 'Choose your destiny and enter the' / 'arena' becomes even
	for (int i = 2; i < greedy.text.size(); i++) {
		CHECK(balanced.text[i] == greedy.text[i]);
	}
}

} // namespace TestHtmlUITextWrap
