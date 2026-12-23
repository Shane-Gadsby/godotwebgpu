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

#include "core/io/file_access.h"
#include "core/os/memory.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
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

// ---- What hyphens: auto costs (board task 709, item 32 of the first-principles review). The counters are the ones the finding names:
// heap for the dictionary at first use, strings made to look a word up, places looked at in a dictionary, and one-letter shapings at
// breaks. A page that never sets hyphens: auto pays nothing; a page that does pays once for the dictionary, once for each word.

// About 200 words of prose, long ones (a word under five letters is never looked up), the way a text with repeats reads.
static String paragraph_text(int p_words) {
	static const char *words[] = {
		"extraordinarily", "information", "paragraph", "dictionary", "algorithm", "responsibility", "communication", "understanding",
		"environment", "development", "particularly", "government", "organisation", "international", "relationship", "approximately",
		"considerable", "temperature", "mathematics", "performance", "architecture", "competition", "demonstrate", "educational",
		"fundamental", "imagination", "opportunity", "professional", "recognition", "significance", "technology", "traditional",
		"unfortunately", "administration", "characteristic", "comprehensive", "constitutional", "electromagnetic", "the", "of", "and",
		"with", "that", "is", "was", "for", "it", "as", "but", "had", "which"
	};
	const int count = sizeof(words) / sizeof(words[0]);
	String text;
	uint32_t x = 12345;
	for (int i = 0; i < p_words; i++) {
		x = x * 1103515245u + 12345u;
		text += String(words[(x >> 16) % count]) + " ";
	}
	return text;
}

static HtmlView *paragraph_view(int p_words, int p_width) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(p_width, 600));
	view->load_html_string("<style>body{margin:0}</style><p id=a lang=en style='margin:0;font:16px/20px sans-serif;hyphens:auto'>" + paragraph_text(p_words) + "</p>");
	return view;
}

TEST_CASE("[HtmlUI][Hyphenation][Cost] the dictionary of one language is a few blocks and a few hundred kilobytes, read at first use") {
	Hyphenation::unload_builtin();
	Hyphenation::reset_stats();
	const uint64_t before = Memory::get_mem_usage();
	LocalVector<int> out;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, HyphenationLimits(), out);
	const uint64_t grown = Memory::get_mem_usage() - before;
	const HyphenationStats stats = Hyphenation::stats();
	print_line(vformat("hyphenation first use: %d bytes of heap, %d blocks, %d patterns read", (int64_t)grown, (int64_t)stats.dictionary_blocks, (int64_t)stats.patterns_parsed));
	CHECK(out.size() == 2);
	CHECK(grown < 600 * 1024); // was about 2 MB, for both English dictionaries
	CHECK(stats.dictionary_blocks < 100); // was about 40,000
	CHECK(stats.patterns_parsed < 9000); // en-us only: en-gb was read with it
}

TEST_CASE("[HtmlUI][Hyphenation][Cost] a word costs no string, and a word seen before no walk of the dictionary") {
	LocalVector<int> out;
	Hyphenation::hyphenate_run("en", "dictionary", 0, 10, HyphenationLimits(), out); // the dictionary is read
	static const char *words[] = { "extraordinarily", "information", "paragraph", "dictionary", "algorithm", "responsibility", "communication", "understanding", "unfortunately", "characteristic" };
	Hyphenation::reset_stats();
	for (const char *w : words) {
		out.clear();
		const String word = w;
		Hyphenation::hyphenate_run("en", word, 0, word.length(), HyphenationLimits(), out);
		CHECK(out.size() >= 1);
	}
	HyphenationStats stats = Hyphenation::stats();
	print_line(vformat("hyphenation, 10 words: %d strings, %d probes, %d words walked", (int64_t)stats.lookup_strings, (int64_t)stats.probes, (int64_t)stats.words_walked));
	CHECK(stats.lookup_strings == 0); // was about 100 a word
	// The same words again: remembered.
	Hyphenation::reset_stats();
	for (const char *w : words) {
		out.clear();
		const String word = w;
		Hyphenation::hyphenate_run("en", word, 0, word.length(), HyphenationLimits(), out);
	}
	stats = Hyphenation::stats();
	CHECK(stats.words_walked == 0);
	CHECK(stats.probes == 0);
	CHECK(stats.lookup_strings == 0);
}

TEST_CASE("[HtmlUI][Hyphenation][Cost] a 200-word paragraph laid out again at another width asks the dictionary nothing") {
	HtmlView *view = paragraph_view(200, 300);
	view->update_now(); // the dictionary, and every word of it, are read here
	Hyphenation::reset_stats();
	view->set_size(Size2(420, 600));
	view->update_now();
	HyphenationStats stats = Hyphenation::stats();
	print_line(vformat("hyphenation, relayout at another width: %d strings, %d probes, %d words walked, %d letters shaped alone", (int64_t)stats.lookup_strings, (int64_t)stats.probes, (int64_t)stats.words_walked, (int64_t)stats.kern_shapings));
	CHECK(stats.lookup_strings == 0);
	CHECK(stats.words_walked == 0);
	CHECK(stats.probes == 0);
	CHECK(stats.kern_shapings < 60); // one shaping for each break point, a few hundred, before
	memdelete(view);
	Hyphenation::unload_builtin();
	Hyphenation::reset_stats();
	view = paragraph_view(200, 300);
	view->update_now();
	stats = Hyphenation::stats();
	print_line(vformat("hyphenation, first layout of the paragraph: %d strings, %d probes, %d words walked, %d letters shaped alone, %d blocks", (int64_t)stats.lookup_strings, (int64_t)stats.probes, (int64_t)stats.words_walked, (int64_t)stats.kern_shapings, (int64_t)stats.dictionary_blocks));
	CHECK(stats.lookup_strings < 1000); // about 100 a word of the 200, and 3 a call, before: tens of thousands
	CHECK(stats.words_walked < 200); // once for each different word and rest of a word, not once for each time it is asked for
	memdelete(view);
}

// The words of a text file (a letter run each), for the tests that compare many words.
static Vector<String> words_of_file(const String &p_path) {
	Vector<String> out;
	if (!FileAccess::exists(p_path)) {
		return out;
	}
	String word;
	HashSet<String> seen;
	const String content = FileAccess::get_file_as_string(p_path) + " ";
	for (int i = 0; i < content.length(); i++) {
		const char32_t c = content[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
			word += String::chr(c);
		} else {
			if (word.length() >= 5 && !seen.has(word)) {
				seen.insert(word);
				out.push_back(word);
			}
			word = String();
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Hyphenation] a dictionary registered from the built-in files' text gives the built-in dictionary's points") {
	const Vector<String> words = words_of_file("modules/html_ui/docs/HTML-UI-Agent-Guide.md");
	const String patterns = "modules/html_ui/layout/hyphenation/en-us.pat.txt";
	if (words.is_empty() || !FileAccess::exists(patterns)) {
		return; // not run from the repository root
	}
	String text = FileAccess::get_file_as_string(patterns) + "\n!exceptions\n" + FileAccess::get_file_as_string("modules/html_ui/layout/hyphenation/en-us.hyp.txt");
	Hyphenation::register_patterns("xx", text);
	int with_points = 0;
	for (const String &w : words) {
		LocalVector<int> a, b;
		Hyphenation::hyphenate_word("en-us", w, a);
		Hyphenation::hyphenate_word("xx", w, b);
		CHECK(a.size() == b.size());
		with_points += a.size() > 0 ? 1 : 0;
		if (a.size() == b.size()) {
			for (uint32_t i = 0; i < a.size(); i++) {
				CHECK(a[i] == b[i]);
			}
		}
	}
	CHECK(with_points > 100);
	Hyphenation::clear_registered();
}

// For comparing two builds: HYPHEN_DUMP_WORDS names a file of words, HYPHEN_DUMP_OUT where to write each word's points in each built-in
// language, by the patterns alone and as a run (Chrome's limits). The same words give the same file before and after a change.
TEST_CASE("[HtmlUI][Hyphenation][Dump] the points of a list of words") {
	const String in = OS::get_singleton()->get_environment("HYPHEN_DUMP_WORDS");
	const String out_path = OS::get_singleton()->get_environment("HYPHEN_DUMP_OUT");
	if (in.is_empty() || out_path.is_empty()) {
		return;
	}
	Ref<FileAccess> out = FileAccess::open(out_path, FileAccess::WRITE);
	REQUIRE(out.is_valid());
	for (const String &w : FileAccess::get_file_as_string(in).split("\n", false)) {
		for (const char *lang : { "en-us", "en-gb" }) {
			LocalVector<int> a, b, c;
			Hyphenation::hyphenate_word(lang, w.to_lower(), a);
			Hyphenation::hyphenate_run(lang, w, 0, w.length(), HyphenationLimits(), b);
			HyphenationLimits limits;
			limits.before = 3;
			limits.after = 4;
			Hyphenation::hyphenate_run(lang, " \"" + w + "\", ", 0, w.length() + 5, limits, c);
			String line = String(lang) + " " + w + " |";
			for (int p : a) {
				line += " " + itos(p);
			}
			line += " |";
			for (int p : b) {
				line += " " + itos(p);
			}
			line += " |";
			for (int p : c) {
				line += " " + itos(p);
			}
			out->store_line(line);
		}
	}
}

// A long hyphenated page laid out at several widths, timed when HTML_UI_PERF=1 (otherwise once, as a smoke test). Prints a BENCH line.
TEST_CASE("[HtmlUI][Hyphenation][Bench] a long hyphenated page at several widths") {
	const bool timed = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int widths[] = { 180, 240, 300, 360, 420, 480, 560, 640, 720, 800, 900, 1000 };
	const int repeats = timed ? 5 : 1;
	LocalVector<double> firsts, rests;
	for (int r = 0; r < repeats; r++) {
		Hyphenation::unload_builtin(); // each repeat starts as a page that has not hyphenated yet
		HtmlView *view = paragraph_view(1500, widths[0]);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		for (size_t i = 1; i < sizeof(widths) / sizeof(widths[0]); i++) {
			view->set_size(Size2(widths[i], 600));
			view->update_now();
		}
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		firsts.push_back((double)(t1 - t0) / 1000.0);
		rests.push_back((double)(t2 - t1) / 1000.0);
		memdelete(view);
	}
	firsts.sort();
	rests.sort();
	const double first = firsts[firsts.size() / 2], rest = rests[rests.size() / 2];
	if (timed) {
		print_line(vformat("BENCH {\"first_ms\":%.2f,\"rest_ms\":%.2f,\"total_ms\":%.2f}", first, rest, first + rest));
	}
	CHECK(first > 0.0);
}

} // namespace TestHtmlUIHyphenation
