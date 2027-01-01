/**************************************************************************/
/*  test_html_ui_number_work.h                                            */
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
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/tests/test_html_ui_localisation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_locale_format.h"
#include "modules/html_ui/view/html_view.h"

#include <cmath>
#ifdef LINUXBSD_ENABLED
#include <dlfcn.h>
#endif

// Task 710 (item 33 of the first-principles review, DATA-23 and DATA-24): numbers are written without looking the locale up again
// and again, and a translated paragraph is made again only when something in it changed. Each case counts the work (layout/text_stats.h)
// and asserts the count that follows; the count before the change is in the message of the case (see the pending note).

namespace TestHtmlUINumberWork {

using namespace HtmlUI;

// The values and decimals every locale row writes in the digest below.
static const double VALUES[] = { 0.0, 1.0, -1.0, 7.0, 12.0, 123.0, 999.0, 1000.0, 1234.0, -1234.5, 12345.0, 12345.678, 99999.5, 123456.0, 1234567.891, 0.5, 0.005, 0.994999, 999999.995, 1e9 + 0.5, 123456789012.0, 1e15, 1.5e16, 0.1 + 0.2, 1.0 / 3.0 };
static const int DECIMALS[] = { -1, 0, 1, 2, 3, 6 };
static const double FRACTIONS[] = { 0.0, 0.256, -0.5, 1.5, 12.3456, 1234.5678, 0.00049 };
static const int PERCENT_DECIMALS[] = { 0, 1, 2 };

// What one locale row writes for all of them, as text and as the hash of it.
static String written_in(const String &p_locale) {
	String out;
	for (double v : VALUES) {
		for (int d : DECIMALS) {
			out += vformat("%s|%d>%s\n", String::num(v, 6), d, LocaleFormat::format_number(v, d, p_locale));
		}
	}
	for (double v : FRACTIONS) {
		for (int d : PERCENT_DECIMALS) {
			out += vformat("%%%s|%d>%s\n", String::num(v, 6), d, LocaleFormat::format_percent(v, d, p_locale));
		}
	}
	out += LocaleFormat::format_number((double)NAN, 2, p_locale) + "|" + LocaleFormat::format_number((double)INFINITY, 2, p_locale) + "|" + LocaleFormat::format_number(-(double)INFINITY, 0, p_locale) + "\n";
	return out;
}

static Vector<String> locale_names() {
	Vector<String> names;
	for (int i = 0; i < LocaleFormat::number_locale_count(); i++) {
		const String key = LocaleFormat::number_locale_key(i);
		names.push_back(key);
		if (key.find_char('_') < 0) {
			names.push_back(key + "_XX"); // a region the table has no row for: the language's row
			names.push_back(key.to_upper().replace("_", "-")); // and the way a project may spell it
		}
	}
	return names;
}

// How many times the process called malloc, when it runs under the counting shim (`LD_PRELOAD`, see the pending note); -1 when it does not.
static int64_t malloc_calls() {
#ifdef LINUXBSD_ENABLED
	static const volatile uint64_t *counter = (const volatile uint64_t *)dlsym(RTLD_DEFAULT, "hui_malloc_count");
	return counter ? (int64_t)*counter : -1;
#else
	return -1;
#endif
}

// Written once from the code before the change (the dump case below), so that the digest of every locale row is the one it had.
TEST_CASE("[HtmlUI][TextWork][Format] every locale row writes numbers and percentages as it did") {
	Ref<FileAccess> f = FileAccess::open("res://modules/html_ui/tests/format_golden/number_format.txt", FileAccess::READ);
	REQUIRE_MESSAGE(f.is_valid(), "the golden file is missing");
	HashMap<String, String> golden;
	while (!f->eof_reached()) {
		const String line = f->get_line();
		const int tab = line.find_char('\t');
		if (tab > 0) {
			golden[line.substr(0, tab)] = line.substr(tab + 1);
		}
	}
	const Vector<String> names = locale_names();
	HashSet<String> distinct;
	for (const String &name : names) {
		distinct.insert(name);
	}
	CHECK(golden.size() == distinct.size());
	int wrong = 0;
	for (const String &name : names) {
		const String *want = golden.getptr(name);
		REQUIRE_MESSAGE(want, name);
		const String text = written_in(name);
		const String got = String::num_int64((int64_t)text.hash64());
		if (got != *want) {
			wrong++;
			MESSAGE("locale ", name, " writes differently now: ", got, " not ", *want);
		}
	}
	CHECK(wrong == 0);
}

TEST_CASE("[HtmlUI][TextWork][.dump] the digest of every locale row (writes tests/format_golden/number_format.txt)") {
	String out;
	for (const String &name : locale_names()) {
		out += name + "\t" + String::num_int64((int64_t)written_in(name).hash64()) + "\n";
	}
	const String path = OS::get_singleton()->get_environment("HTML_UI_FORMAT_GOLDEN");
	if (!path.is_empty()) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(out);
	} else {
		print_line(out);
	}
}

// DATA-24. Before: the locale was read, lower-cased and normalised twice a call, and the table scanned for its row.
TEST_CASE("[HtmlUI][TextWork][Format] the locale of a number is looked up once, not at every call") {
	const String locale_before = TranslationServer::get_singleton()->get_locale();
	TranslationServer::get_singleton()->set_locale("de");
	[[maybe_unused]] String warm = LocaleFormat::format_number(1234567.89, 2, "de");
	warm = LocaleFormat::format_number(1234567.89, 2);
	warm = LocaleFormat::format_number(1234567.89, 2, "fr");
	warm = LocaleFormat::format_number(1234567.89, 2, "ja");
	const TextWorkStats before = text_work();
	const int64_t m0 = malloc_calls();
	[[maybe_unused]] String last;
	for (int i = 0; i < 1000; i++) {
		last = LocaleFormat::format_number(1234567.0 + i / 100.0, 2, "de");
		last = LocaleFormat::format_number(1234.0 + i, 0); // the project's own locale
		last = LocaleFormat::format_number(i, 2, i % 2 ? "fr" : "ja"); // and two others, one after the other
	}
	const int64_t m1 = malloc_calls();
	const TextWorkStats after = text_work();
	MESSAGE("DATA-24: 4000 numbers: ", after.locale_resolves - before.locale_resolves, " locale reads, ", after.locale_row_scans - before.locale_row_scans, " table rows looked at", m0 >= 0 ? vformat(", %d malloc calls (%.1f a number)", m1 - m0, double(m1 - m0) / 4000.0) : String());
	CHECK_MESSAGE(after.locale_resolves - before.locale_resolves == 0, "locale reads: ", after.locale_resolves - before.locale_resolves);
	CHECK_MESSAGE(after.locale_row_scans - before.locale_row_scans == 0, "table rows looked at: ", after.locale_row_scans - before.locale_row_scans);
	if (m0 >= 0) {
		CHECK_MESSAGE(m1 - m0 <= 4000 * 4, "malloc calls: ", m1 - m0); // the result, and what a String makes of it: was about 30 a number
	}
	TranslationServer::get_singleton()->set_locale(locale_before);
}

TEST_CASE("[HtmlUI][TextWork][Format] a locale switch is seen at once, and a locale with no row writes as its language does") {
	const String locale_before = TranslationServer::get_singleton()->get_locale();
	TranslationServer::get_singleton()->set_locale("de");
	CHECK(LocaleFormat::format_number(1234.5, 1) == "1.234,5");
	TranslationServer::get_singleton()->set_locale("en");
	CHECK(LocaleFormat::format_number(1234.5, 1) == "1,234.5");
	TranslationServer::get_singleton()->set_locale("de_AT");
	CHECK(LocaleFormat::format_number(1234.5, 1) == LocaleFormat::format_number(1234.5, 1, "de_AT"));
	CHECK(LocaleFormat::format_number(1234.5, 1, "de-DE") == LocaleFormat::format_number(1234.5, 1, "de_de"));
	TranslationServer::get_singleton()->set_locale(locale_before);
}

// The text nodes under an element, in tree order.
static Vector<NodeId> text_nodes_of(const Dom &p_dom, NodeId p_root) {
	Vector<NodeId> out;
	for (NodeId n = p_dom.next_in_tree_order(p_root, p_root); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_root)) {
		if (p_dom.get(n).type == NODE_TEXT) {
			out.push_back(n);
		}
	}
	return out;
}

// DATA-23. Before: any change anywhere made every translated paragraph serialised, looked up and mapped again when its text was asked for.
TEST_CASE("[HtmlUI][TextWork][Localisation] a change elsewhere does not translate the paragraphs again, a change in one does, once") {
	TestHtmlUILocalisation::Catalogue cat;
	cat.fr->add_message("Hello [1]world[/1] again", "Bonjour [1]monde[/1] encore");
	TranslationServer::get_singleton()->set_locale("fr");
	String html = "<span id='live'>0</span>";
	for (int i = 0; i < 50; i++) {
		html += vformat("<p id='p%d'>Hello <b id='b%d'>world</b> again</p>", i, i);
	}
	HtmlView *view = TestHtmlUILocalisation::make_view(html);
	CHECK(TestHtmlUILocalisation::shown(view, "p3") == "Bonjour monde encore");
	const Dom &dom = view->get_dom();
	Vector<NodeId> texts;
	for (int i = 0; i < 50; i++) {
		texts.append_array(text_nodes_of(dom, view->get_element_by_id(vformat("p%d", i))->get_node()));
	}
	REQUIRE(texts.size() == 150);
	const int64_t start = text_work().paragraph_recomputes;
	for (int frame = 1; frame <= 10; frame++) {
		view->get_element_by_id("live")->set_text_content(itos(frame * 37));
		view->update_now();
		for (NodeId n : texts) { // what layout, search and accessibility ask for after a change
			(void)dom.get_display_text(n);
		}
	}
	const int64_t elsewhere = text_work().paragraph_recomputes - start;
	MESSAGE("DATA-23: 10 changes of a number elsewhere on a page of 50 translated paragraphs: ", elsewhere, " paragraphs translated again");
	CHECK_MESSAGE(elsewhere <= 10, "paragraphs translated again: ", elsewhere); // (the counter's own paragraph, 10 times; the 50 others not at all)
	CHECK(TestHtmlUILocalisation::shown(view, "p3") == "Bonjour monde encore");
	// A change inside one paragraph translates that one, and the page shows it.
	const int64_t before_edit = text_work().paragraph_recomputes;
	view->get_element_by_id("b7")->set_text_content("planet");
	view->update_now();
	for (NodeId n : texts) {
		(void)dom.get_display_text(n);
	}
	CHECK(TestHtmlUILocalisation::shown(view, "p7") == "Hello planet again");
	CHECK(TestHtmlUILocalisation::shown(view, "p8") == "Bonjour monde encore");
	CHECK_MESSAGE(text_work().paragraph_recomputes - before_edit == 1, "paragraphs translated for one edit: ", text_work().paragraph_recomputes - before_edit);
	view->get_element_by_id("b7")->set_text_content("world");
	view->update_now();
	CHECK(TestHtmlUILocalisation::shown(view, "p7") == "Bonjour monde encore");
	// A paragraph that gains an element is translated as what it is now.
	view->get_element_by_id("p9")->set_inner_html("Hello <b>world</b> again<i> more</i>");
	view->update_now();
	CHECK(TestHtmlUILocalisation::shown(view, "p9") == "Hello world again more");
	view->get_element_by_id("p9")->set_inner_html("Hello <b>world</b> again");
	view->update_now();
	CHECK(TestHtmlUILocalisation::shown(view, "p9") == "Bonjour monde encore");
	memdelete(view);
}

} // namespace TestHtmlUINumberWork
