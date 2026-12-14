/**************************************************************************/
/*  test_html_ui_hyphenation.h                                            */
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

#include "modules/html_ui/layout/hyphenation.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// hyphens: auto: the dictionary (layout/hyphenation.cpp) and what the layout does with it.

namespace TestHtmlUIHyphenation {

using namespace HtmlUI;

static Vector<int> points(const String &p_word, const String &p_lang = "en") {
	LocalVector<int> out;
	Hyphenation::hyphenate_word(p_lang, p_word, out);
	Vector<int> v;
	for (int p : out) {
		v.push_back(p);
	}
	return v;
}

static Vector<int> run_points(const String &p_word) {
	LocalVector<int> out;
	Hyphenation::hyphenate_run("en", p_word, 0, p_word.length(), HyphenationLimits(), out);
	Vector<int> v;
	for (int p : out) {
		v.push_back(p);
	}
	return v;
}

TEST_CASE("[HtmlUI][Hyphenation] Liang patterns find the points Chrome's English dictionary does") {
	// From Chrome 159 (hyph-en-us.hyb), by squeezing each word in a box and reading where its lines broke. (Chrome's dictionary is
	// a newer build of the same patterns: of 400 words it differs from these 1990 and 2005 ones in about two in a hundred.)
	CHECK(run_points("dictionary") == Vector<int>({ 3, 6 }));
	CHECK(run_points("algorithm") == Vector<int>({ 2, 4 }));
	CHECK(run_points("information") == Vector<int>({ 2, 5, 7 }));
	CHECK(run_points("paragraph") == Vector<int>({ 4 }));
	CHECK(run_points("extraordinarily").size() >= 3);
	CHECK(points("dictionary") == Vector<int>({ 3, 6 })); // the patterns alone
}

TEST_CASE("[HtmlUI][Hyphenation] limits: two letters before, three after, five in the word, no capitals in English") {
	LocalVector<int> out;
	HyphenationLimits limits;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, limits, out);
	CHECK(out.size() == 2);
	out.clear();
	Hyphenation::hyphenate_run("en", "Dictionary", 0, 10, limits, out);
	CHECK(out.is_empty()); // capitalised
	out.clear();
	Hyphenation::hyphenate_run("en", "dictionary.", 0, 11, limits, out); // trailing punctuation is not the word
	CHECK(out.size() == 2);
	out.clear();
	Hyphenation::hyphenate_run("en", "\"dictionary\" ", 0, 13, limits, out);
	CHECK(out.size() == 2);
	CHECK(out[0] == 4); // offsets into the text, after the quote
	out.clear();
	limits.before = 4;
	limits.after = 4;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, limits, out);
	CHECK(out.size() == 1); // dic|tio|nary: only dictio|nary has four letters on each side
	CHECK(out[0] == 6);
	out.clear();
	limits.before = 5;
	limits.after = 5;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, limits, out);
	CHECK(out.is_empty());
	out.clear();
	limits = HyphenationLimits();
	limits.word = 11;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, limits, out);
	CHECK(out.is_empty()); // under the word limit
	out.clear();
	limits = HyphenationLimits();
	Hyphenation::hyphenate_run("en", "don\u2019tcomplicate", 0, 15, limits, out);
	CHECK(out.is_empty()); // an apostrophe is not a letter of the dictionary
	Hyphenation::hyphenate_run("de", "Dictionary", 0, 10, limits, out);
	CHECK(out.is_empty()); // no German dictionary was registered
}

TEST_CASE("[HtmlUI][Hyphenation] languages: en-US and en-GB are built in, other languages are registered") {
	CHECK(Hyphenation::has_dictionary("en"));
	CHECK(Hyphenation::has_dictionary("en-US"));
	CHECK(Hyphenation::has_dictionary("en-GB"));
	CHECK(Hyphenation::has_dictionary("en-AU")); // maps to en-gb, as Chrome does
	CHECK_FALSE(Hyphenation::has_dictionary("fr"));
	CHECK_FALSE(Hyphenation::has_dictionary(""));
	HtmlView::set_hyphenation_dictionary("fr", "% test\n.ma1\nm2n\n");
	CHECK(Hyphenation::has_dictionary("fr"));
	CHECK(Hyphenation::has_dictionary("fr-CA")); // the parent tag
	HtmlView::clear_hyphenation_dictionaries();
	CHECK_FALSE(Hyphenation::has_dictionary("fr"));
	CHECK(Hyphenation::has_dictionary("en"));
}

struct Frags {
	Vector<String> text;
	int hyphens = 0;
	float height = 0.0f;
};

static Frags lay_out(const String &p_attrs, const String &p_style, const String &p_text, int p_width) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 600));
	view->load_html_string("<style>body{margin:0}</style><p id=a " + p_attrs + " style='margin:0;font:16px/20px sans-serif;width:" + itos(p_width) + "px;" + p_style + "'>" + p_text + "</p>");
	view->update_now();
	Frags out;
	for (const Box &b : view->get_layout_tree().boxes) {
		for (const TextFragment &f : b.text_fragments) {
			if (f.text_start == f.text_end) {
				out.hyphens++;
			} else {
				out.text.push_back(b.text.substr(f.text_start, f.text_end - f.text_start));
			}
		}
	}
	out.height = view->get_element_by_id("a")->get_bounding_rect().size.y;
	memdelete(view);
	return out;
}

TEST_CASE("[HtmlUI][Hyphenation] hyphens: auto breaks a long word where the dictionary says and draws the hyphen") {
	const String word = "dictionary";
	// Squeezed to a width that holds "dic" but not "dictio", the word goes over two lines with a hyphen.
	Frags none = lay_out("lang=en", "hyphens:manual", word, 50);
	CHECK(none.height == doctest::Approx(20.0f)); // manual: nothing to break at
	Frags a = lay_out("lang=en", "hyphens:auto", word, 40);
	CHECK(a.height >= 40.0f);
	CHECK(a.hyphens >= 1);
	CHECK(a.text.size() >= 2);
	String joined;
	for (const String &t : a.text) {
		joined += t;
	}
	CHECK(joined == "dictionary"); // the text is not changed, the hyphen is a fragment of its own
	CHECK(a.hyphens == a.text.size() - 1); // every line but the last ends in one
	// An empty lang: no dictionary to ask. (The view's root takes the game's locale as its lang, so a page without one still has it.)
	Frags no_lang = lay_out("lang=''", "hyphens:auto", word, 40);
	CHECK(no_lang.hyphens == 0);
	// A language without a dictionary.
	Frags fr = lay_out("lang=fr", "hyphens:auto", word, 40);
	CHECK(fr.hyphens == 0);
	// hyphens: none, auto's contrary.
	Frags off = lay_out("lang=en", "hyphens:none", word, 40);
	CHECK(off.hyphens == 0);
	// The limits: a word shorter than the limit is left whole.
	Frags limit = lay_out("lang=en", "hyphens:auto;hyphenate-limit-chars:11", word, 40);
	CHECK(limit.hyphens == 0);
}

TEST_CASE("[HtmlUI][Hyphenation] hyphenate-character and hyphenate-limit-chars parse, inherit and serialise") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 100));
	view->load_html_string("<style>p{hyphenate-character:'~';hyphenate-limit-chars:6 3} b{hyphenate-limit-chars:auto 4 5} i{hyphenate-character:auto}</style><p id=p>x <b id=b>y</b> <i id=i>z</i></p>");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "hyphenate-character") == "\"~\"");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "hyphenate-limit-chars") == "6 3");
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "hyphenate-limit-chars") == "auto 4 5");
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "hyphenate-character") == "\"~\""); // inherited
	CHECK(view->get_computed_style(view->get_element_by_id("i"), "hyphenate-character") == "auto");
	CHECK(view->get_computed_style(view->get_element_by_id("i"), "hyphenate-limit-chars") == "6 3");
	memdelete(view);
}

} // namespace TestHtmlUIHyphenation
