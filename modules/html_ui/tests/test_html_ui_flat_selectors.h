/**************************************************************************/
/*  test_html_ui_flat_selectors.h                                         */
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

#include "core/os/memory.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/dom/html_parser.h"

// Task 775: a selector keeps its simple selectors in one array (CompoundArray), and what read the nested form reads the same through it. These cases hold
// the layout (runs, combinators, the walks), the blocks a selector is made of, the matching of selectors that backtrack and that look forward (:has()),
// a copy that is told apart from what it was copied from, and the refusal of a compound too long to number.

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUIFlatSelectors {

using namespace HtmlUI;

static Selector parse_one(const String &p_text) {
	SelectorList list;
	REQUIRE(css_parse_selector_list(p_text, list));
	REQUIRE(list.selectors.size() == 1);
	return list.selectors[0];
}

TEST_CASE("[HtmlUI][FlatSelectors] the compounds of a selector are runs of one array") {
	const Selector sel = parse_one("a .b#c > d:hover[e] + f ~ g::before");
	const CompoundArray &cs = sel.compounds;
	REQUIRE(cs.size() == 5);
	CHECK(cs.parts.size() == 1 + 2 + 3 + 1 + 2);
	const int sizes[5] = { 1, 2, 3, 1, 2 };
	const Combinator combinators[5] = { COMBINATOR_NONE, COMBINATOR_DESCENDANT, COMBINATOR_CHILD, COMBINATOR_NEXT_SIBLING, COMBINATOR_SUBSEQUENT_SIBLING };
	// The runs follow each other with no gap, as an index, as an iteration and as a walk from either end.
	int start = 0;
	int i = 0;
	for (const CompoundSelector &c : cs) {
		REQUIRE(i < 5);
		CHECK(c.simple.size() == sizes[i]);
		CHECK(c.combinator == (i == 0 ? COMBINATOR_NONE : combinators[i]));
		CHECK(c.simple.data == cs.parts.ptr() + start);
		CHECK(cs[i].simple.data == c.simple.data);
		CHECK(cs[i].combinator == c.combinator);
		start += sizes[i];
		i++;
	}
	CHECK(i == 5);
	CHECK(start == cs.parts.size());
	CHECK(cs.back().simple.size() == 2);
	CHECK(cs.back().simple[0].name == StringName("g"));
	CHECK(cs.back().simple[1].type == SEL_PSEUDO_ELEMENT);
	int at = cs.subject_start();
	for (int k = 4; k >= 0; k--) {
		CHECK(cs.at_start(at).simple.size() == sizes[k]);
		const int prev = cs.prev_start(at);
		if (k == 0) {
			CHECK(prev == -1);
			CHECK(at == 0);
		} else {
			CHECK(cs.next_start(prev) == at);
		}
		at = prev;
	}
	CHECK(cs.next_start(cs.subject_start()) == cs.parts.size());
}

TEST_CASE("[HtmlUI][FlatSelectors] a selector is one block, and a selector with no simple selector is not made") {
	// The first parse makes what a thread keeps for every parse (the parser keeps the blocks of the compounds it has built, for the next selector) and
	// the names the selector uses.
	parse_one(".a .b .c .d > .e");
	SelectorList list;
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	const uint64_t m0 = Memory::get_mem_usage();
	REQUIRE(css_parse_selector_list(".a .b .c .d > .e", list));
	const uint64_t blocks = Memory::get_thread_alloc_calls() - a0;
	const int64_t kept = (int64_t)(Memory::get_mem_usage() - m0);
	CHECK(list.selectors[0].compounds.size() == 5);
	// Before the change a selector of five compounds was a block for the compounds and one for each compound's simple selectors (6), beside the
	// list and the parser's scratch; now the array is one block, sized once.
	print_line(vformat("FLATSELECTORS blocks to parse a selector of five compounds: %d, heap it keeps: %d bytes", (int64_t)blocks, kept));
	// Five simple selectors in one block of 16 bytes of header and 48 each, and the list's own: 392 bytes. The nested form was a block for each compound's
	// simple selectors (a Vector starts at two slots: 16 and 96 each, five of them) and one for the compounds, over 800.
	CHECK(kept <= 450);
	CHECK(list.selectors[0].compounds.parts.size() == 5);
	CHECK(sizeof(Selector) <= 24);
	CHECK(sizeof(SimpleSelector) <= 48);
	CompoundBuild empty;
	CompoundArray none;
	CHECK_FALSE(none.push_back(empty));
	CHECK(none.is_empty());
	CHECK(none.size() == 0);
	CHECK(none.begin().start == none.end().start);
}

TEST_CASE("[HtmlUI][FlatSelectors] a copy of a selector takes a compound added to it and the first does not") {
	const Selector first = parse_one("a .b#c > d:hover[e] + f ~ g::before");
	Selector copy = first;
	CompoundBuild extra;
	SimpleSelector s;
	s.type = SEL_CLASS;
	s.name = StringName("c");
	extra.simple.push_back(s);
	extra.combinator = COMBINATOR_DESCENDANT;
	REQUIRE(copy.compounds.push_back(extra));
	CHECK(copy.compounds.size() == 6);
	CHECK(first.compounds.size() == 5);
	CHECK(copy.compounds.back().simple[0].name == StringName("c"));
	CHECK(copy.compounds.back().combinator == COMBINATOR_DESCENDANT);
	CHECK(first.compounds.back().simple[0].name == StringName("g"));
	// What the parser and the snapshot loader do: the size of all of it is said first, and then the compounds are taken: one block, no more.
	Vector<CompoundBuild> builds;
	int total = 0;
	for (const CompoundSelector &c : first.compounds) {
		CompoundBuild b;
		b.combinator = c.combinator;
		for (const SimpleSelector &ss : c.simple) {
			b.simple.push_back(ss);
		}
		total += b.simple.size();
		builds.push_back(b);
	}
	CompoundArray again;
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	again.reserve_parts(total);
	for (int i = 0; i < builds.size(); i++) {
		REQUIRE(again.take(builds.write[i]));
	}
	CHECK(Memory::get_thread_alloc_calls() - a0 == 1);
	CHECK(builds[0].simple.is_empty()); // taken from
	REQUIRE(again.parts.size() == first.compounds.parts.size());
	for (int i = 0; i < again.parts.size(); i++) {
		CHECK(again.parts[i].compound_pos == first.compounds.parts[i].compound_pos);
		CHECK(again.parts[i].combinator == first.compounds.parts[i].combinator);
		CHECK(again.parts[i].name == first.compounds.parts[i].name);
	}
}

TEST_CASE("[HtmlUI][FlatSelectors] a compound with more simple selectors than a run can number is an invalid selector") {
	String text = "x";
	for (int i = 0; i < SimpleSelector::MAX_COMPOUND_SIZE + 5; i++) {
		text += ".a";
	}
	SelectorList list;
	CHECK_FALSE(css_parse_selector_list(text, list));
	// A compound that fits is one.
	String fits = "x";
	for (int i = 0; i < 300; i++) {
		fits += ".a";
	}
	CHECK(css_parse_selector_list(fits, list));
	CHECK(list.selectors[0].compounds.back().simple.size() == 301);
}

static bool matches(const Dom &p_dom, const String &p_selector, const String &p_id) {
	SelectorList list;
	REQUIRE(css_parse_selector_list(p_selector, list));
	return css_selector_list_matches(list, p_dom, p_dom.get_element_by_id(StringName(p_id)));
}

TEST_CASE("[HtmlUI][FlatSelectors] selectors match through the runs: combinators, backtracking, :has() and nesting") {
	Dom dom;
	html_parse_document("<!DOCTYPE html><html><body><div id=a class=x><div id=b class=y><p id=p1>t</p><span id=s1 class='k m'>u</span><b id=b1>v</b><i id=i1>w</i></div><span id=s2 class=k>z</span></div></body></html>", dom);
	// Descendant: the nearest ancestor that is `.y` is not the one that has the rest (backtracking to the next).
	CHECK(matches(dom, "div div span", "s1"));
	CHECK_FALSE(matches(dom, "div div span", "s2"));
	CHECK(matches(dom, ".x span", "s2"));
	CHECK(matches(dom, ".x .y .k.m", "s1"));
	CHECK(matches(dom, ".x > .y > span.k", "s1"));
	CHECK_FALSE(matches(dom, ".x > span.k.m", "s1"));
	CHECK(matches(dom, "p + span", "s1"));
	CHECK_FALSE(matches(dom, "p + b", "b1"));
	CHECK(matches(dom, "p ~ b", "b1"));
	CHECK(matches(dom, "p ~ i", "i1"));
	CHECK(matches(dom, "p + span + b ~ i", "i1"));
	CHECK_FALSE(matches(dom, "p + span + i", "i1"));
	CHECK(matches(dom, "#a > #b > p + span.k ~ b", "b1"));
	CHECK(matches(dom, ":is(.x, .z) .y > b", "b1"));
	CHECK(matches(dom, ".x :not(.y) + .k", "s1") == true);
	// :has() looks forward through the runs of a relative selector.
	CHECK(matches(dom, ".y:has(> p + span ~ i)", "b"));
	CHECK_FALSE(matches(dom, ".y:has(> p + i)", "b"));
	CHECK(matches(dom, ".x:has(.y b)", "a"));
	CHECK(matches(dom, ".x:has(> .y > p)", "a"));
	CHECK_FALSE(matches(dom, ".x:has(> p)", "a"));
	CHECK(matches(dom, "p:has(+ span + b)", "p1"));
	CHECK(matches(dom, "p:has(~ b ~ i)", "p1"));
	CHECK_FALSE(matches(dom, "p:has(~ i ~ b)", "p1"));
}

} // namespace TestHtmlUIFlatSelectors
