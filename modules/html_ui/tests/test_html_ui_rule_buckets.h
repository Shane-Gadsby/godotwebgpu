/**************************************************************************/
/*  test_html_ui_rule_buckets.h                                           */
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
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 681: a rule is tested against the elements it can match, not against every element, and a pseudo-element is looked for only on the
// elements that can have one. Counts of the matcher's work (StyleEngine::get_match_stats()), and a random run of pages and sheets that holds
// the bucketed result against the same engine trying every selector against every element (set_brute_force_matching_for_test()).

namespace TestHtmlUIRuleBuckets {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;
using TestHtmlUIInvalidationSets::Lcg;

static StyleEngine::MatchStats delta(const StyleEngine::MatchStats &p_after, const StyleEngine::MatchStats &p_before) {
	StyleEngine::MatchStats d;
	d.elements = p_after.elements - p_before.elements;
	d.candidates = p_after.candidates - p_before.candidates;
	d.universal = p_after.universal - p_before.universal;
	d.tests = p_after.tests - p_before.tests;
	d.pseudo_candidates = p_after.pseudo_candidates - p_before.pseudo_candidates;
	d.pseudo_tests = p_after.pseudo_tests - p_before.pseudo_tests;
	d.pseudo_cascades = p_after.pseudo_cascades - p_before.pseudo_cascades;
	return d;
}

static String plain_page(int p_count) {
	String h = "<div id='root'>";
	for (int i = 0; i < p_count / 2; i++) {
		h += vformat("<div id='d%d' class='card'><span id='s%d' class='title'>x</span></div>", i, i);
	}
	return h + "</div>";
}

static void report(const String &p_what, const StyleEngine::MatchStats &p_d) {
	print_line(vformat("rule buckets: %s: %d elements, %d candidates (%d universal), %d tests; pseudo-elements: %d cascades, %d candidates, %d tests", p_what, (int)p_d.elements, (int)p_d.candidates, (int)p_d.universal, (int)p_d.tests, (int)p_d.pseudo_cascades, (int)p_d.pseudo_candidates, (int)p_d.pseudo_tests));
}

TEST_CASE("[HtmlUI][RuleBuckets] an element of a plain page is tested against almost no rule from the universal bucket") {
	FuzzRig r(plain_page(1000), "", true, false);
	const StyleEngine::MatchStats before = r.engine.get_match_stats();
	r.update(true);
	const StyleEngine::MatchStats d = delta(r.engine.get_match_stats(), before);
	report("plain page", d);
	CHECK(d.elements >= 1000);
	CHECK_MESSAGE(d.universal < d.elements * 5, "selectors from the universal bucket looked at per element: ", double(d.universal) / double(d.elements));
}

TEST_CASE("[HtmlUI][RuleBuckets] CSS nesting does not make each nested rule a test for every element") {
	const String css = ".card { color: #111111; &:hover { color: #ff0000; } & .title { margin-left: 1px; } &.on { width: 3px; } @media (min-width: 1px) { &:focus { height: 2px; } } .title:hover & { top: 1px; } }";
	FuzzRig r(plain_page(1000), css, true, false);
	const StyleEngine::MatchStats before = r.engine.get_match_stats();
	r.update(true);
	const StyleEngine::MatchStats d = delta(r.engine.get_match_stats(), before);
	report("nested sheet", d);
	CHECK_MESSAGE(d.universal < d.elements * 5, "selectors from the universal bucket looked at per element: ", double(d.universal) / double(d.elements));
	// The rules still apply.
	const NodeId card = r.dom.get_element_by_id("d3");
	r.dom.set_state(card, STATE_HOVER, true);
	r.dom.set_attribute(card, "class", "card on");
	r.update();
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, card, StringName("color")) == "rgb(255, 0, 0)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, card, StringName("width")) == "3px");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("s3"), StringName("margin-left")) == "1px");
}

TEST_CASE("[HtmlUI][RuleBuckets] an element that cannot have a pseudo-element is not looked at for one") {
	const String css = ".pe::before { content: 'x'; color: #123456; } .pe::after { content: 'y'; } #q::first-line { color: #654321; }";
	String html = plain_page(1000);
	html += "<p id='q' class='pe'>text</p><div id='w'>text</div>";
	FuzzRig r(html, css, true, false);
	const StyleEngine::MatchStats before = r.engine.get_match_stats();
	r.update(true);
	const StyleEngine::MatchStats d = delta(r.engine.get_match_stats(), before);
	report("pseudo-element page", d);
	CHECK_MESSAGE(d.pseudo_tests * 20 < d.elements, "selector tests for a pseudo-element per element: ", double(d.pseudo_tests) / double(d.elements));
	const NodeId q = r.dom.get_element_by_id("q");
	const ComputedStyle *b = r.result.get_pseudo(q, PSEUDO_ELEMENT_BEFORE);
	REQUIRE(b != nullptr);
	CHECK(r.result.get_pseudo(q, PSEUDO_ELEMENT_AFTER) != nullptr);
	CHECK(r.result.get_pseudo(q, PSEUDO_ELEMENT_FIRST_LINE) != nullptr);
	CHECK(r.result.get_pseudo(r.dom.get_element_by_id("w"), PSEUDO_ELEMENT_BEFORE) == nullptr);
	CHECK(r.result.get_pseudo(r.dom.get_element_by_id("d3"), PSEUDO_ELEMENT_BEFORE) == nullptr);
	// A class that comes later brings the pseudo-element, and one that goes takes it.
	const NodeId d3 = r.dom.get_element_by_id("d3");
	r.dom.set_attribute(d3, "class", "pe");
	r.update();
	CHECK(r.result.get_pseudo(d3, PSEUDO_ELEMENT_BEFORE) != nullptr);
	r.dom.set_attribute(d3, "class", "card");
	r.update();
	CHECK(r.result.get_pseudo(d3, PSEUDO_ELEMENT_BEFORE) == nullptr);
}

// ---- Bucketed equals brute force ----

static const char *BUCKET_CORPUS[] = {
	":is(.a, .b) .c { color: #010101; }",
	":is(.a, #n3, span) { margin-left: 3px; }",
	":where(div, p) > .c { margin-top: 4px; }",
	"[hidden] { padding-left: 5px; }",
	"[data-k]:not(.a) { padding-top: 6px; }",
	"[data-k=x i] { opacity: 0.5; }",
	"[dir=rtl] .c { margin-right: 7px; }",
	"[popover] { border-left-width: 2px; border-left-style: solid; }",
	":focus-visible { outline-width: 3px; }",
	":hover { margin-bottom: 8px; }",
	".a { &:hover { color: #020202; } & .b { width: 9px; } &.c { height: 10px; } .d & { min-width: 11px; } }",
	".a { color: #030303; @media (min-width: 1px) { &:active { letter-spacing: 1px; } } & > .b { word-spacing: 2px; } }",
	"div { & span { z-index: 3; } &:first-child { z-index: 4; } }",
	"input:not([type]), input[type=text], input[type=password] { padding-left: 12px; }",
	":is(input[type=checkbox], input[type=radio]):checked { width: 13px; }",
	":is(.a:hover, .b:focus-within) span { line-height: 2; }",
	"*:hover > .c { text-indent: 4px; }",
	"* { box-sizing: border-box; }",
	"*|* { font-size: 12px; }",
	".a::before { content: 'a'; color: #040404; }",
	":is(.a, .b)::after { content: 'b'; width: 5px; }",
	"span::before, p::after { content: ''; display: block; }",
	"[data-k]::before { content: 'k'; }",
	"::before { content: ''; color: #050505; }",
	"div::first-line { color: #060606; }",
	"p::first-letter { font-size: 2em; }",
	"input::placeholder { color: #070707; }",
	":is(div, span)::selection { color: #080808; }",
	"#n3::before { content: '3'; }",
	"li::marker { color: #090909; }",
	".a:hover::before { content: 'h'; }",
	"details > summary:first-of-type { padding-right: 6px; }",
	":not(.a)::after { content: 'n'; }",
};

static String bucket_html(Lcg &p_rng) {
	static const char *classes[] = { "", "a", "b", "c", "d", "a b", "B c", "a c" };
	static const char *tags[] = { "div", "span", "p", "ul", "li", "input", "button", "details", "section", "a" };
	String h = "<div id='n0' class='a'>";
	int id = 1;
	for (int i = 0; i < 24; i++) {
		const char *tag = tags[p_rng.next(10)];
		String attrs;
		if (p_rng.next(3) == 0) {
			attrs += " hidden";
		}
		if (p_rng.next(4) == 0) {
			attrs += p_rng.next(2) ? " dir='rtl'" : " dir='ltr'";
		}
		if (p_rng.next(5) == 0) {
			attrs += " popover";
		}
		if (p_rng.next(3) == 0) {
			attrs += vformat(" data-k='%s'", p_rng.next(2) ? "x" : "Y");
		}
		if (String(tag) == "input") {
			static const char *types[] = { "", " type='text'", " type='checkbox'", " type='radio' checked", " type='password'", " type='button'" };
			attrs += types[p_rng.next(6)];
		}
		const bool void_tag = String(tag) == "input";
		h += vformat("<%s id='n%d' class='%s'%s>", tag, id++, classes[p_rng.next(8)], attrs);
		if (!void_tag) {
			h += "text";
			if (String(tag) == "details") {
				h += vformat("<summary id='n%d'>s</summary><summary id='n%d'>t</summary>", id, id + 1);
				id += 2;
			} else if (p_rng.next(2)) {
				h += vformat("<span id='n%d' class='%s'>y</span>", id++, classes[p_rng.next(8)]);
			}
			h += vformat("</%s>", tag);
		}
	}
	return h + "</div>";
}

static String compare_with_brute(FuzzRig &p_a, FuzzRig &p_b) {
	String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(p_a, p_b);
	if (!diff.is_empty()) {
		return diff;
	}
	for (uint32_t i = 0; i < p_a.dom.size(); i++) {
		if (!p_a.dom.is_alive(i) || p_a.dom.get(i).type != NODE_ELEMENT) {
			continue;
		}
		for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_BACKDROP; pe++) {
			const ComputedStyle *a = p_a.result.get_pseudo(i, (PseudoElement)pe);
			const ComputedStyle *b = p_b.result.get_pseudo(i, (PseudoElement)pe);
			if ((a == nullptr) != (b == nullptr)) {
				return vformat("node %d pseudo-element %d: %s with the buckets, %s trying every selector", (int)i, pe, String(a ? "made" : "none"), String(b ? "made" : "none"));
			}
			if (a && css_diff_styles(*a, *b) != 0) {
				return vformat("node %d pseudo-element %d: styles differ (%d)", (int)i, pe, (int)css_diff_styles(*a, *b));
			}
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][RuleBuckets][Random] random pages and sheets give the styles the engine gives when it tries every selector on every element") {
	for (uint64_t run = 2; run <= 101; run++) {
		const uint64_t seed = run / 2;
		const bool sharing = run % 2 == 0;
		const bool standards = seed % 3 != 0;
		Lcg rng(seed + 1000);
		String css;
		const int rules = 6 + rng.next(8);
		for (int i = 0; i < rules; i++) {
			css += BUCKET_CORPUS[rng.next(sizeof(BUCKET_CORPUS) / sizeof(BUCKET_CORPUS[0]))];
			css += "\n";
		}
		if (!standards) {
			css += ".A .B { margin-left: 13px; } [DATA-K] .C { margin-top: 14px; } .B::BEFORE { content: 'q'; }\n";
		}
		const String html = bucket_html(rng);
		FuzzRig buckets(html, css, standards, sharing);
		FuzzRig brute(html, css, standards, sharing);
		brute.engine.set_brute_force_matching_for_test(true);
		buckets.update(true);
		brute.update(true);
		String diff = compare_with_brute(buckets, brute);
		if (!diff.is_empty()) {
			print_line(vformat("BUCKETS seed %d %s %s: %s\n%s", (int)seed, String(standards ? "standards" : "quirks"), String(sharing ? "sharing" : "no sharing"), diff, css));
		}
		CHECK(diff.is_empty());
		if (!diff.is_empty()) {
			break;
		}
		// Some state and attribute changes, then the same again.
		for (int step = 0; step < 6; step++) {
			const NodeId n = buckets.dom.get_element_by_id(vformat("n%d", 1 + rng.next(20)));
			if (n == INVALID_NODE) {
				continue;
			}
			const int kind = rng.next(4);
			const int v = rng.next(3);
			for (FuzzRig *rig : { &buckets, &brute }) {
				switch (kind) {
					case 0:
						rig->dom.set_state(n, v == 0 ? STATE_HOVER : (v == 1 ? STATE_FOCUS_VISIBLE : STATE_ACTIVE), true);
						break;
					case 1:
						rig->dom.set_attribute(n, "hidden", "");
						break;
					case 2:
						rig->dom.set_attribute(n, "class", v == 0 ? "a" : (v == 1 ? "b c" : ""));
						break;
					default:
						rig->dom.set_attribute(n, "data-k", v == 0 ? "x" : "y");
						break;
				}
			}
			buckets.update();
			brute.update();
			diff = compare_with_brute(buckets, brute);
			if (!diff.is_empty()) {
				print_line(vformat("BUCKETS seed %d step %d: %s\n%s", (int)seed, step, diff, css));
			}
			CHECK(diff.is_empty());
			if (!diff.is_empty()) {
				break;
			}
		}
	}
}

} // namespace TestHtmlUIRuleBuckets
