/**************************************************************************/
/*  test_html_ui_nested_has.h                                             */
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

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 735 (what is left of 624): a descendant :has() asked of nested anchors walks what is below them once, and `:nth-child(n of S)` finds the
// places of a list's S children once, not for each element. Counts of the elements :has() looked at (css_selector_has_candidate_steps()) and of
// the siblings looked at (Dom::get_sibling_scan_steps()), never times; the answers are held against the plain way (css_selector_pass_set_enabled(false)).

namespace TestHtmlUINestedHas {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;
using TestHtmlUIInvalidationSets::Lcg;

// p_depth nested `div.n`, each with a `p` of its own; p_hot_at: the depth of the div that holds a `.hot` span (-1: none).
static String nest_html(int p_depth, int p_hot_at) {
	String h;
	for (int i = 0; i < p_depth; i++) {
		h += vformat("<div id='d%d' class='n'><p id='p%d'>t</p>", i, i);
		if (i == p_hot_at) {
			h += "<span id='hot' class='hot'>h</span>";
		}
	}
	for (int i = 0; i < p_depth; i++) {
		h += "</div>";
	}
	return h;
}

static String color_of(FuzzRig &p_rig, const String &p_id) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName("color"));
}

// The elements :has() looked at while a full restyle of the page ran, with the passes on or off.
static uint64_t candidates_of_restyle(FuzzRig &p_rig, bool p_pass) {
	css_selector_pass_set_enabled(p_pass);
	const uint64_t before = css_selector_has_candidate_steps();
	p_rig.update(true);
	const uint64_t steps = css_selector_has_candidate_steps() - before;
	css_selector_pass_set_enabled(true);
	return steps;
}

TEST_CASE("[HtmlUI][NestedHas] anchors inside anchors walk what is below them once when nothing matches") {
	const int depth = 120;
	const String css = ".n:has(.hot) { color: #ff0000; } .n:has(.cold) { width: 5px; }";
	FuzzRig plain(nest_html(depth, -1), css, true, false);
	FuzzRig kept(nest_html(depth, -1), css, true, false);
	plain.update(true);
	kept.update(true);
	const uint64_t plain_steps = candidates_of_restyle(plain, false);
	const uint64_t kept_steps = candidates_of_restyle(kept, true);
	print_line(vformat("nested has: %d nested anchors with nothing to find: %d elements looked at the plain way, %d with the pass", depth, (int)plain_steps, (int)kept_steps));
	// Two selectors over 120 nested divs (and as many paragraphs): the plain way walks the divs below each anchor, 2 x 120 x 240 / 2.
	CHECK_MESSAGE(plain_steps > (uint64_t)depth * depth, "the plain way looked at ", (int)plain_steps);
	CHECK_MESSAGE(kept_steps < (uint64_t)depth * 12, "with the pass ", (int)kept_steps);
	CHECK(color_of(kept, "d0") != "rgb(255, 0, 0)");
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain).is_empty());
}

TEST_CASE("[HtmlUI][NestedHas] anchors that all hold a match deep below them find it once") {
	const int depth = 120;
	const String css = ".n:has(.hot) { color: #ff0000; } .n:has(p + .hot) { width: 5px; } .n:has(.cold) { height: 4px; }";
	FuzzRig plain(nest_html(depth, depth - 1), css, true, false);
	FuzzRig kept(nest_html(depth, depth - 1), css, true, false);
	plain.update(true);
	kept.update(true);
	const uint64_t plain_steps = candidates_of_restyle(plain, false);
	const uint64_t kept_steps = candidates_of_restyle(kept, true);
	print_line(vformat("nested has: %d nested anchors with a match at the bottom: %d elements looked at the plain way, %d with the pass", depth, (int)plain_steps, (int)kept_steps));
	CHECK_MESSAGE(plain_steps > (uint64_t)depth * depth, "the plain way looked at ", (int)plain_steps);
	CHECK_MESSAGE(kept_steps < (uint64_t)depth * 14, "with the pass ", (int)kept_steps);
	CHECK(color_of(kept, "d0") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "d60") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "d119") == "rgb(255, 0, 0)");
	CHECK(kept.engine.get_computed_value_text(kept.dom, kept.result, kept.dom.get_element_by_id("d119"), StringName("height")) != "4px");
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain).is_empty());
}

TEST_CASE("[HtmlUI][NestedHas] a match in the middle of the nest reaches the anchors above it and not the ones below") {
	const int depth = 80;
	const String css = ".n:has(.hot) { color: #ff0000; } .n:not(:has(.hot)) { color: #0000ff; } .n:has(> p + .n .hot) { width: 9px; }";
	FuzzRig kept(nest_html(depth, 40), css, true, false);
	FuzzRig plain(nest_html(depth, 40), css, true, false);
	kept.update(true);
	plain.update(true);
	css_selector_pass_set_enabled(false);
	plain.update(true);
	css_selector_pass_set_enabled(true);
	CHECK(color_of(kept, "d0") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "d40") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "d41") == "rgb(0, 0, 255)");
	CHECK(color_of(kept, "d79") == "rgb(0, 0, 255)");
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain).is_empty());
	// The match goes, and so does what it gave the anchors above.
	kept.dom.remove_child(kept.dom.get_element_by_id("hot"));
	kept.update();
	CHECK(color_of(kept, "d0") == "rgb(0, 0, 255)");
	CHECK(color_of(kept, "d40") == "rgb(0, 0, 255)");
}

TEST_CASE("[HtmlUI][NestedHas] a deep nest costs one walk down to the match, not one for each anchor") {
	// 400 nested anchors with the match at the bottom: the first walks down to it (800 elements), the 399 below it take its answer.
	const int depth = 400;
	const String css = ".n:has(.hot) { color: #ff0000; }";
	FuzzRig kept(nest_html(depth, depth - 1), css, true, false);
	kept.update(true);
	const uint64_t steps = candidates_of_restyle(kept, true);
	print_line(vformat("nested has: %d nested anchors, match at the bottom: %d elements looked at with the pass", depth, (int)steps));
	CHECK_MESSAGE(steps < (uint64_t)depth * 8, "with the pass ", (int)steps);
	CHECK(color_of(kept, "d0") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "d399") == "rgb(255, 0, 0)");
}

static String list_html(int p_count) {
	String h = "<ul id='u'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<li id='l%d' class='%s'>x</li>", i, i % 3 == 0 ? "hot" : "cold");
	}
	return h + "</ul>";
}

TEST_CASE("[HtmlUI][NestedHas] :nth-child(n of S) finds the places of S in a list once") {
	const int count = 1500;
	const String css = "li:nth-child(2n of .hot) { color: #ff0000; } li:nth-last-child(2 of .hot) { width: 7px; } li:nth-child(odd of .cold, .hot) { height: 3px; }";
	FuzzRig plain(list_html(count), css, true, false);
	FuzzRig kept(list_html(count), css, true, false);
	plain.update(true);
	kept.update(true);
	css_selector_pass_set_enabled(false);
	const uint64_t plain_before = plain.dom.get_sibling_scan_steps();
	plain.update(true);
	const uint64_t plain_steps = plain.dom.get_sibling_scan_steps() - plain_before;
	css_selector_pass_set_enabled(true);
	const uint64_t kept_before = kept.dom.get_sibling_scan_steps();
	kept.update(true);
	const uint64_t kept_steps = kept.dom.get_sibling_scan_steps() - kept_before;
	print_line(vformat("nested has: :nth-child(n of S) over %d items: %d siblings looked at the plain way, %d with the pass", count, (int)plain_steps, (int)kept_steps));
	CHECK_MESSAGE(plain_steps > (uint64_t)count * count / 8, "the plain way looked at ", (int)plain_steps);
	CHECK_MESSAGE(kept_steps < (uint64_t)count * 12, "with the pass ", (int)kept_steps);
	// Hot items are 0, 3, 6 ...: the second of them (n = 1, place 2) is item 3, and the last two of the list are the hot ones counted from the end.
	CHECK(color_of(kept, "l3") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "l0") != "rgb(255, 0, 0)");
	CHECK(color_of(kept, "l9") == "rgb(255, 0, 0)");
	CHECK(color_of(kept, "l6") != "rgb(255, 0, 0)");
	CHECK(kept.engine.get_computed_value_text(kept.dom, kept.result, kept.dom.get_element_by_id("l1494"), StringName("width")) == "7px"); // (the second hot item from the end)
	CHECK(kept.engine.get_computed_value_text(kept.dom, kept.result, kept.dom.get_element_by_id("l1497"), StringName("width")) != "7px");
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain).is_empty());
	// An edit in the list: the places are made again after it.
	kept.dom.set_attribute(kept.dom.get_element_by_id("l1"), "class", "hot");
	kept.update();
	plain.dom.set_attribute(plain.dom.get_element_by_id("l1"), "class", "hot");
	css_selector_pass_set_enabled(false);
	plain.update();
	css_selector_pass_set_enabled(true);
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain).is_empty()); // (the same edit with the pass off)
	CHECK(color_of(kept, "l1") == "rgb(255, 0, 0)"); // (the second hot item now)
	CHECK(color_of(kept, "l3") != "rgb(255, 0, 0)"); // (the third)
	CHECK(color_of(kept, "l6") == "rgb(255, 0, 0)"); // (the fourth)
	CHECK(color_of(kept, "l0") != "rgb(255, 0, 0)");
}

TEST_CASE("[HtmlUI][NestedHas][Random] random nests and lists give the styles the plain way gives") {
	static const char *RULES[] = {
		".n:has(.hot) { color: #ff0000; }",
		".n:not(:has(.hot)) { color: #0000ff; }",
		".n:has(.hot) p { margin-left: 3px; }",
		".n:has(> .n .hot) { width: 9px; }",
		".n:has(p + .hot) { height: 5px; }",
		".n:has(.n:has(.hot)) { padding-left: 2px; }",
		"li:nth-child(2 of .hot) { color: #00ff00; }",
		"li:nth-last-child(odd of .hot) { width: 6px; }",
		"li:nth-child(n+2 of .hot, .cold) { height: 2px; }",
		".n li:nth-child(2n of .hot) { margin-top: 4px; }",
		"div:has(li:nth-child(2 of .hot)) { margin-bottom: 3px; }",
		".hot ~ li:nth-child(even of .cold) { opacity: .5; }",
	};
	for (uint64_t run = 1; run <= 100; run++) {
		Lcg rng(run + 9000);
		String css;
		const int rules = 3 + rng.next(5);
		for (int i = 0; i < rules; i++) {
			css += RULES[rng.next(sizeof(RULES) / sizeof(RULES[0]))];
			css += "\n";
		}
		String html;
		const int depth = 3 + rng.next(10);
		const int hot_at = rng.next(3) == 0 ? -1 : rng.next(depth);
		for (int i = 0; i < depth; i++) {
			html += vformat("<div id='d%d' class='n'><p id='p%d'>t</p>", i, i);
			if (rng.next(2)) {
				html += vformat("<ul id='u%d'>", i);
				const int items = 2 + rng.next(8);
				for (int k = 0; k < items; k++) {
					html += vformat("<li id='l%d_%d' class='%s'>x</li>", i, k, rng.next(3) == 0 ? "hot" : "cold");
				}
				html += "</ul>";
			}
			if (i == hot_at) {
				html += "<span id='hot' class='hot'>h</span>";
			}
		}
		for (int i = 0; i < depth; i++) {
			html += "</div>";
		}
		FuzzRig kept(html, css, true, false);
		FuzzRig plain(html, css, true, false);
		kept.update(true);
		css_selector_pass_set_enabled(false);
		plain.update(true);
		css_selector_pass_set_enabled(true);
		String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain);
		if (!diff.is_empty()) {
			print_line(vformat("NESTED HAS run %d: %s\n%s\n%s", (int)run, diff, css, html));
		}
		CHECK(diff.is_empty());
		if (!diff.is_empty()) {
			break;
		}
		// Edits, incremental against from scratch.
		for (int step = 0; step < 6; step++) {
			const int which = rng.next(depth);
			const NodeId d = kept.dom.get_element_by_id(StringName(vformat("d%d", which)));
			const NodeId dp = plain.dom.get_element_by_id(StringName(vformat("d%d", which)));
			const int kind = rng.next(3);
			const bool hot_class = rng.next(2) != 0;
			for (FuzzRig *rig : { &kept, &plain }) {
				const NodeId n = rig == &kept ? d : dp;
				const NodeId hot = rig->dom.get_element_by_id("hot");
				if (kind == 0 && hot != INVALID_NODE) {
					rig->dom.remove_child(hot);
				} else if (kind == 1 && n != INVALID_NODE) {
					const NodeId c = rig->dom.create_element("span");
					rig->dom.set_attribute(c, "class", "hot");
					rig->dom.set_attribute(c, "id", vformat("h%d_%d", which, step));
					rig->dom.append_child(n, c);
				} else if (n != INVALID_NODE) {
					rig->dom.set_attribute(n, "class", hot_class ? "n hot" : "n");
				}
			}
			kept.update();
			css_selector_pass_set_enabled(false);
			plain.update(true);
			css_selector_pass_set_enabled(true);
			diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(kept, plain);
			if (!diff.is_empty()) {
				print_line(vformat("NESTED HAS run %d step %d: %s\n%s\n%s", (int)run, step, diff, css, html));
			}
			CHECK(diff.is_empty());
			if (!diff.is_empty()) {
				break;
			}
		}
		if (!diff.is_empty()) {
			break;
		}
	}
}

} // namespace TestHtmlUINestedHas
