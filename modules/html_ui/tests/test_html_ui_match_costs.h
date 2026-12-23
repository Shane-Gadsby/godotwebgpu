/**************************************************************************/
/*  test_html_ui_match_costs.h                                            */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/presentational_hints.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 681, the small items: what the selector matcher reads when it tests an element (names read for capital letters), what a script's
// selector costs the second time, and how far the presentational hints walk up the tree. Counts of work, never times.

namespace TestHtmlUIMatchCosts {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;

TEST_CASE("[HtmlUI][MatchCosts] a selector tests an element without reading attribute names for capital letters") {
	String html;
	for (int i = 0; i < 50; i++) {
		html += vformat("<input id='i%d' type='%s' %s %s><button id='b%d' %s>x</button><a id='a%d' href='#'>l</a>", i, i % 2 ? "text" : "checkbox", i % 3 ? "required" : "disabled", i % 5 ? "min='1'" : "checked", i, i % 2 ? "disabled" : "", i);
	}
	Dom dom;
	html_parse_document("<!DOCTYPE html><html><body>" + html + "</body></html>", dom);
	static const char *selectors[] = { ":disabled", ":enabled", ":required", ":optional", ":read-write", ":read-only", ":default", ":in-range", ":valid", "a:link", "[type=text]", "[href]", "input:not(:disabled)" };
	Vector<SelectorList> lists;
	for (const char *text : selectors) {
		SelectorList list;
		REQUIRE(css_parse_selector_list(text, list));
		lists.push_back(list);
	}
	int matched = 0;
	const uint64_t before = Dom::get_name_normalisation_count();
	for (uint32_t n = 0; n < dom.size(); n++) {
		if (!dom.is_alive(n) || dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		for (const SelectorList &list : lists) {
			for (const Selector &sel : list.selectors) {
				matched += css_selector_matches(sel, dom, n) ? 1 : 0;
			}
		}
	}
	const uint64_t reads = Dom::get_name_normalisation_count() - before;
	print_line(vformat("match costs: %d matches, %d attribute names read for capital letters", matched, (int)reads));
	CHECK(matched > 200);
	CHECK_MESSAGE(reads == 0, "attribute names read for capital letters while matching: ", (int)reads);
}

TEST_CASE("[HtmlUI][MatchCosts] a script's selectors are parsed once while it keeps asking for the same few hundred") {
	const uint64_t before = css_selector_cache_parse_count();
	for (int i = 0; i < 10000; i++) {
		SelectorList list;
		REQUIRE(css_parse_selector_list_cached(vformat("#row-%d", i % 300), list));
		CHECK(list.selectors.size() == 1);
	}
	const uint64_t parses = css_selector_cache_parse_count() - before;
	print_line(vformat("match costs: %d selector parses for 10,000 asks of 300 selectors", (int)parses));
	CHECK_MESSAGE(parses < 700, "selector lists parsed for 10,000 asks of 300: ", (int)parses);
	// And the names a selector can have still all parse.
	Vector<String> names = css_get_pseudo_class_names();
	CHECK(names.size() > 50);
	for (const String &n : names) {
		SelectorList list;
		const bool parsed = css_parse_selector_list(":" + n, list);
		CHECK_MESSAGE(parsed, "pseudo-class :", n);
	}
}

TEST_CASE("[HtmlUI][MatchCosts] an attributed element is not walked up to the root to look for an svg") {
	String html = "<svg id='s' width='20' height='10'><rect id='r' fill='#ff0000' stroke='blue'></rect><g><circle id='c' fill='green'></circle></g></svg>";
	html += "<div fill='#00ff00' id='nosvg'></div>";
	for (int i = 0; i < 6; i++) {
		html += "<section>";
	}
	for (int i = 0; i < 400; i++) {
		html += vformat("<div id='d%d' class='card' data-k='%d' title='t'><span class='t'>x</span></div>", i, i);
	}
	for (int i = 0; i < 6; i++) {
		html += "</section>";
	}
	FuzzRig r(html, ".card { color: #123456; }", true, false);
	const uint64_t before = css_presentational_hint_ancestor_steps();
	r.update(true);
	const uint64_t steps = css_presentational_hint_ancestor_steps() - before;
	print_line(vformat("match costs: %d ancestors looked at for table or svg hints", (int)steps));
	CHECK_MESSAGE(steps < 100, "ancestors looked at while 400 attributed elements were styled: ", (int)steps);
	// What the hints do stays.
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("r"), StringName("fill")) == "rgb(255, 0, 0)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("c"), StringName("fill")) == "rgb(0, 128, 0)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("nosvg"), StringName("fill")) != "rgb(0, 255, 0)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("s"), StringName("width")) == "20px");
}

} // namespace TestHtmlUIMatchCosts
