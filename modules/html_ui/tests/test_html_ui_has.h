/**************************************************************************/
/*  test_html_ui_has.h                                                    */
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

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// :has(): parsing of relative selectors, matching (descendant, child, sibling, nested, with state), restyling only what a change
// can reach (counts of restyled elements), sharing on and off giving the same styles, and a fuzzer that checks the incremental
// update against a full restyle after every edit, which is what proves the invalidation misses nothing.

namespace TestHtmlUIHas {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::compare_rigs;
using TestHtmlUIStyleSharing::Rig;

struct Doc {
	Dom dom;
	explicit Doc(const String &p_html) {
		html_parse_document("<html><body>" + p_html + "</body></html>", dom);
	}
	NodeId id(const String &p_id) { return dom.get_element_by_id(StringName(p_id)); }
	bool matches(const String &p_selector, const String &p_id) {
		SelectorList list;
		REQUIRE_MESSAGE(css_parse_selector_list(p_selector, list), p_selector);
		return css_selector_list_matches(list, dom, id(p_id));
	}
};

TEST_CASE("[HtmlUI][Has] relative selectors parse, and what is not valid is rejected") {
	SelectorList l;
	CHECK(css_parse_selector_list("a:has(img)", l));
	CHECK(css_parse_selector_list("a:has(> img)", l));
	CHECK(css_parse_selector_list("a:has(+ img)", l));
	CHECK(css_parse_selector_list("a:has(~ img, > b + c)", l));
	CHECK(css_parse_selector_list(":not(:has(.x))", l));
	CHECK(css_parse_selector_list(":is(.a:has(> .b), .c)", l));
	CHECK(css_parse_selector_list(".card:has(:checked)", l));
	CHECK(css_parse_selector_list(".card:has(:focus-visible)", l));
	CHECK(css_parse_selector_list(".a:has(.b) .c", l));
	// :has() cannot nest, cannot be empty, and a relative selector needs something after its combinator.
	CHECK_FALSE(css_parse_selector_list("a:has(b:has(c))", l));
	CHECK(css_parse_selector_list("a:has(:is(b:has(c)))", l)); // :is() is forgiving: the invalid :has() is dropped, nothing matches
	CHECK_FALSE(css_parse_selector_list("a:has()", l));
	CHECK_FALSE(css_parse_selector_list("a:has(>)", l));
	CHECK_FALSE(css_parse_selector_list("a:has(, b)", l));
	CHECK_FALSE(css_parse_selector_list("a:has(::before)", l));
	// Specificity is the most specific argument's, as :is().
	CHECK(css_parse_selector_list("a:has(.x, #y)", l));
	CHECK(l.selectors[0].specificity == ((1u << 20) | 1u));
	CHECK(css_parse_selector_list("a:has(.x)", l));
	CHECK(l.selectors[0].specificity == ((1u << 10) | 1u));
}

TEST_CASE("[HtmlUI][Has] descendant, child and sibling relations match forward from the anchor") {
	Doc d("<div id='a'><p id='pa'><img id='ia'></p></div>"
		  "<div id='b'><img id='ib'></div>"
		  "<div id='c'></div><img id='ic'>"
		  "<div id='d'></div><span id='sd'></span><p id='pd'></p>"
		  "<section id='s'><i id='i1'></i><b id='b1'></b></section><section id='t'><b id='b2'></b><i id='i2'></i></section>");
	CHECK(d.matches("div:has(img)", "a"));
	CHECK(d.matches("div:has(> img)", "b"));
	CHECK_FALSE(d.matches("div:has(> img)", "a"));
	CHECK(d.matches("div:has(> p > img)", "a"));
	CHECK_FALSE(d.matches("div:has(img)", "c"));
	CHECK(d.matches("div:has(+ img)", "c"));
	CHECK_FALSE(d.matches("div:has(+ img)", "b"));
	CHECK(d.matches("div:has(~ p)", "d"));
	CHECK_FALSE(d.matches("div:has(+ p)", "d"));
	CHECK(d.matches("section:has(> i + b)", "s"));
	CHECK_FALSE(d.matches("section:has(> i + b)", "t"));
	CHECK(d.matches("section:has(> b ~ i)", "t"));
	CHECK(d.matches("body:has(section > i + b)", "a") == false); // #a is a div: the tag is checked first
	CHECK(d.matches(":is(div, section):has(> b)", "t"));
	CHECK(d.matches("div:not(:has(img))", "c"));
	CHECK_FALSE(d.matches("div:not(:has(img))", "a"));
	CHECK(d.matches("div:has(img):not(:has(> img))", "a"));
	CHECK(d.matches("div:is(:has(> img), .none)", "b"));
	// A relative selector lists alternatives.
	CHECK(d.matches("div:has(> i, > img)", "b"));
	CHECK_FALSE(d.matches("div:has(> i, > span)", "b"));
	// What is anchored cannot see itself or its ancestors.
	CHECK_FALSE(d.matches("img:has(img)", "ia"));
	CHECK_FALSE(d.matches("p:has(div)", "pa"));
}

TEST_CASE("[HtmlUI][Has] state pseudo-classes inside :has() read the descendants' state") {
	Doc d("<form id='f'><label id='l'><input id='i' type='checkbox'></label></form><div id='x'><button id='btn'></button></div>");
	CHECK_FALSE(d.matches("form:has(:checked)", "f"));
	d.dom.set_state(d.id("i"), STATE_CHECKED, true);
	CHECK(d.matches("form:has(:checked)", "f"));
	CHECK(d.matches("label:has(> :checked)", "l"));
	CHECK_FALSE(d.matches("div:has(:checked)", "x"));
	CHECK_FALSE(d.matches("div:has(:focus-visible)", "x"));
	d.dom.set_state(d.id("btn"), STATE_FOCUS_VISIBLE, true);
	CHECK(d.matches("div:has(:focus-visible)", "x"));
	CHECK(d.matches("div:has(button:focus-visible)", "x"));
	CHECK_FALSE(d.matches("form:has(:focus-visible)", "f"));
}

// ---- Styling and invalidation ----

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

TEST_CASE("[HtmlUI][Has] a style follows the content of the anchor: class, attribute, state, insertion, removal") {
	const String css = ".card { background-color: #111111; } .card:has(.on) { background-color: #222222; } .card:has(> img) { background-color: #333333; }"
					   ".card:has(:checked) { background-color: #444444; } .card:has([data-x=y]) { background-color: #555555; } .card:has(+ .next) { color: #666666; }";
	Rig r("<div class='card' id='c1'><span id='s1'></span></div><div class='card' id='c2'><span id='s2'><input id='in' type='checkbox'></span></div><div class='card next' id='c3'></div>", css, true);
	r.update(true);
	CHECK(prop(r, "c1", "background-color") == "rgb(17, 17, 17)");
	CHECK(prop(r, "c2", "color") == "rgb(102, 102, 102)");
	CHECK(prop(r, "c1", "color") == "rgb(0, 0, 0)");
	// A class on a descendant, added and taken away.
	r.dom.set_attribute(r.dom.get_element_by_id("s1"), "class", "on");
	r.update();
	CHECK(prop(r, "c1", "background-color") == "rgb(34, 34, 34)");
	r.dom.set_attribute(r.dom.get_element_by_id("s1"), "class", "");
	r.update();
	CHECK(prop(r, "c1", "background-color") == "rgb(17, 17, 17)");
	// An attribute, then a state.
	r.dom.set_attribute(r.dom.get_element_by_id("s2"), "data-x", "y");
	r.update();
	CHECK(prop(r, "c2", "background-color") == "rgb(85, 85, 85)");
	r.dom.remove_attribute(r.dom.get_element_by_id("s2"), "data-x");
	r.dom.set_state(r.dom.get_element_by_id("in"), STATE_CHECKED, true);
	r.update();
	CHECK(prop(r, "c2", "background-color") == "rgb(68, 68, 68)");
	r.dom.set_state(r.dom.get_element_by_id("in"), STATE_CHECKED, false);
	r.update();
	CHECK(prop(r, "c2", "background-color") == "rgb(17, 17, 17)");
	// An element inserted, then removed.
	const NodeId img = r.dom.create_element("img");
	r.dom.append_child(r.dom.get_element_by_id("c1"), img);
	r.update();
	CHECK(prop(r, "c1", "background-color") == "rgb(51, 51, 51)");
	r.dom.remove_child(img);
	r.update();
	CHECK(prop(r, "c1", "background-color") == "rgb(17, 17, 17)");
	// The relation to a following sibling: the card in front of .next.
	const NodeId c3 = r.dom.get_element_by_id("c3");
	r.dom.remove_child(c3);
	r.update();
	CHECK(prop(r, "c2", "color") == "rgb(0, 0, 0)");
	r.dom.append_child(r.dom.get(r.dom.get_element_by_id("c2")).parent, c3);
	r.update();
	CHECK(prop(r, "c2", "color") == "rgb(102, 102, 102)");
}

// ---- What a change restyles ----

static String cards(int p_count, const String &p_inner = "<span class='x'></span>") {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='card' id='c%d'>%s</div>", i, p_inner);
	}
	return h;
}

static uint64_t restyled_by(Rig &p_rig) {
	return p_rig.engine.get_restyled_element_count();
}

TEST_CASE("[HtmlUI][Has] a change restyles the anchors it can reach and not the whole page") {
	const String css = ".card { color: #010101; } .card:has(.on) { color: #020202; } .card:has(:hover) { background-color: #030303; } .card:has(+ .on) { width: 5px; }"
					   ".card:has(> b) { height: 9px; } .x { color: #040404; }";
	Rig r(cards(300), css, true);
	r.update(true);
	const uint64_t full = restyled_by(r);
	CHECK_MESSAGE(full > 600, "the first pass styles the page, restyled ", (int)full);
	const NodeId span = r.dom.get(r.dom.get_element_by_id("c150")).first_child;

	uint64_t before = restyled_by(r);
	r.dom.set_attribute(span, "class", "x on");
	r.update();
	CHECK(prop(r, "c150", "color") == "rgb(2, 2, 2)");
	CHECK(prop(r, "c149", "color") == "rgb(1, 1, 1)");
	uint64_t used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 6, "a class on one span restyles it and its card, restyled ", (int)used);

	before = restyled_by(r);
	r.dom.set_state(span, STATE_HOVER, true);
	r.update();
	CHECK(prop(r, "c150", "background-color") == "rgb(3, 3, 3)");
	used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 6, "hover on one span restyles it and its card, restyled ", (int)used);

	// A sibling relation reaches the card in front, and only that one.
	before = restyled_by(r);
	r.dom.set_attribute(r.dom.get_element_by_id("c80"), "class", "card on");
	r.update();
	CHECK(prop(r, "c79", "width") == "5px");
	CHECK(prop(r, "c78", "width") == "auto");
	used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 6, "a class on a card restyles it and the card before it, restyled ", (int)used);

	// An insertion and a removal reach the parent, not the other cards.
	before = restyled_by(r);
	const NodeId bold = r.dom.create_element("b");
	r.dom.append_child(r.dom.get_element_by_id("c10"), bold);
	r.update();
	CHECK(prop(r, "c10", "height") == "9px");
	used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 8, "an inserted element restyles its parent and itself, restyled ", (int)used);
	before = restyled_by(r);
	r.dom.destroy_subtree(bold);
	r.update();
	CHECK(prop(r, "c10", "height") == "auto");
	used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 8, "a removed element restyles its parent, restyled ", (int)used);

	// A change nothing in a :has() argument reads restyles the element only.
	before = restyled_by(r);
	r.dom.set_attribute(span, "data-other", "1");
	r.update();
	used = restyled_by(r) - before;
	CHECK_MESSAGE(used <= 2, "an attribute no selector reads restyles its element, restyled ", (int)used);
}

TEST_CASE("[HtmlUI][Has] :has() inside a combinator restyles what the combinator reads") {
	const String css = ".card:has(.on) .x { color: #070707; } .card:has(.on) + .card { width: 7px; } .card { color: #010101; }";
	Rig r(cards(40), css, true);
	r.update(true);
	const NodeId span = r.dom.get(r.dom.get_element_by_id("c5")).first_child;
	const NodeId marker = r.dom.create_element("i");
	r.dom.append_child(r.dom.get_element_by_id("c5"), marker);
	r.update();
	r.dom.set_attribute(marker, "class", "on");
	r.update();
	CHECK(prop(r, "c5", "color") == "rgb(1, 1, 1)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, span, "color") == "rgb(7, 7, 7)");
	CHECK(prop(r, "c6", "width") == "7px");
	CHECK(prop(r, "c4", "width") == "auto");
	r.dom.set_attribute(marker, "class", "");
	r.update();
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, span, "color") == "rgb(1, 1, 1)");
	CHECK(prop(r, "c6", "width") == "auto");
}

// ---- Style sharing ----

TEST_CASE("[HtmlUI][Has] sharing: an element whose :has() differs takes no other's style, alike ones still share") {
	// No sibling combinator: what separates the rows is only what their :has() found below them, which the fingerprint must hold.
	const String css = "li { color: #101010; } li:has(> .on) { color: #202020; } li:has(.deep) { height: 6px; } ul:has(.on) { margin-left: 3px; } ul:has(.on) li { opacity: 0.5; }";
	String html;
	for (int i = 0; i < 6; i++) {
		html += "<ul>";
		for (int k = 0; k < 40; k++) {
			html += vformat("<li id='l%d_%d'><span class='%s'></span>%s</li>", i, k, (k + i) % 7 == 0 ? "on" : "off", (k * i) % 11 == 0 ? "<i><b class='deep'></b></i>" : "");
		}
		html += "</ul>";
	}
	Vector<TestHtmlUIStyleSharing::EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get(d.get_element_by_id("l1_3")).first_child, "class", "on"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get(d.get_element_by_id("l2_9")).first_child, "class", "off"); });
	edits.push_back([](Dom &d) { d.destroy_subtree(d.get(d.get_element_by_id("l0_0")).first_child); });
	edits.push_back([](Dom &d) { d.append_child(d.get_element_by_id("l3_5"), d.create_element("i")); });
	const StyleEngine::SharingStats s = TestHtmlUIStyleSharing::check_page(":has() rows", html, css, edits);
	CHECK_MESSAGE(s.shared > 100, "rows with the same :has() results still share, shared ", (int)s.shared, " cascaded ", (int)s.cascaded);
	// A :has() that reads siblings is the one case a fingerprint cannot hold: still the same styles.
	TestHtmlUIStyleSharing::check_page(":has() of siblings", html, "li { color: #101010; } li:has(+ li > .on) { width: 8px; } li:has(~ .deep) { height: 6px; }", edits);
}

// ---- Fuzz: the incremental update against a full restyle ----

static String fz_has_compound(RandomPCG &p_rng) {
	static const char *simple[] = {
		".a", ".b", ".c", "span", "div", "li", "p", "[data-k]", "[data-k='1']", ".a:first-child", ".b:last-child", ":not(.a)",
		".a:has(.b)", ".b:has(> .c)", "div:has(+ p)", "li:has(~ .a)", ":has(span)", ".c:has(> .a + .b)", ":not(:has(.a))", ":is(.a, .b):has(.c)",
		".a:has(:hover)", "div:has(:focus-within)", ".d:has([data-k='2'])", "p:has(> span, > .c)", "li:has(.a .b)", ":has(> :not(.a))", "span:has(+ :is(.a, .b))",
		":is(.c, :has(> .d))", ".b:not(:has(> li))", "*:has(> .a:first-child)"
	};
	return simple[p_rng.rand() % (sizeof(simple) / sizeof(simple[0]))];
}

static String fz_has_css(RandomPCG &p_rng) {
	static const char *combs[] = { " ", " > ", " + ", " ~ " };
	String css;
	const int rules = 8 + p_rng.rand() % 10;
	for (int i = 0; i < rules; i++) {
		String sel = fz_has_compound(p_rng);
		const int parts = p_rng.rand() % 3;
		for (int k = 0; k < parts; k++) {
			sel = fz_has_compound(p_rng) + combs[p_rng.rand() % 4] + sel;
		}
		String decl;
		switch (p_rng.rand() % 5) {
			case 0:
				decl = vformat("width: %dpx", 1 + p_rng.rand() % 40);
				break;
			case 1:
				decl = vformat("color: #%06x", p_rng.rand() & 0xffffff);
				break;
			case 2:
				decl = vformat("margin-left: %dpx", p_rng.rand() % 30);
				break;
			case 3:
				decl = vformat("font-size: %dpx", 8 + p_rng.rand() % 20);
				break;
			default:
				decl = vformat("opacity: 0.%d", p_rng.rand() % 10);
				break;
		}
		css += vformat("%s { %s }\n", sel, decl);
	}
	return css;
}

TEST_CASE("[HtmlUI][Has] random pages and edits: the incremental restyle equals a full one") {
	const int pages = 150;
	for (int page = 0; page < pages; page++) {
		RandomPCG rng(7000 + page);
		Vector<String> templates;
		int id = 0;
		for (int t = 0; t < 3; t++) {
			templates.push_back(TestHtmlUIStyleSharing::fz_element(rng, 2, id, Vector<String>()));
		}
		const String html = TestHtmlUIStyleSharing::fz_element(rng, 0, id, templates) + TestHtmlUIStyleSharing::fz_element(rng, 0, id, templates);
		const String css = fz_has_css(rng);
		// The incremental update with sharing on, against the ground truth: a full restyle with sharing off.
		Rig incremental(html, css, true);
		Rig full(html, css, false);
		incremental.update(true);
		full.update(true);
		for (int e = 0; e < 10; e++) {
			TestHtmlUIStyleSharing::fz_edit(rng, incremental, full); // the same edit on both: their documents are the same, node for node
			incremental.update();
			full.update(true);
			const String diff = compare_rigs(incremental, full);
			REQUIRE_MESSAGE(diff.is_empty(), "page ", page, " edit ", e, ": ", diff, "\nhtml: ", html, "\ncss: ", css);
		}
	}
}

} // namespace TestHtmlUIHas
