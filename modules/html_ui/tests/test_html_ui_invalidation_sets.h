/**************************************************************************/
/*  test_html_ui_invalidation_sets.h                                      */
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
#pragma once

#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// Task 679: a class, an attribute or a state that changes restyles the elements whose matched rules can change, not the subtree below it,
// and not the element when no selector reads what changed. Counts (StyleEngine::get_restyled_element_count(), get_style_walk_children(),
// Dom::get_dirty_ancestor_steps()), never times; every incremental result is also held against a restyle from scratch, and a random
// run of edits over a corpus of selectors checks that nothing was left stale.

namespace TestHtmlUIInvalidationSets {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

// Elements restyled by the update that follows p_edit.
template <typename F>
static uint64_t restyled_by(Rig &p_rig, F p_edit) {
	p_rig.update();
	const uint64_t before = p_rig.engine.get_restyled_element_count();
	p_edit();
	p_rig.update();
	return p_rig.engine.get_restyled_element_count() - before;
}

// A panel with n spans, every tenth one a `.b` (so n / 10 elements are named by the rule), then a second panel the toggle must not reach.
static String panel_html(int p_count) {
	String h = "<div id='panel' class='p'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<span id='s%d' class='%s'><i>x</i></span>", i, i % 10 == 0 ? "b" : "c");
	}
	h += "</div><div id='other' class='p'><span id='o1' class='b'></span></div>";
	return h;
}

TEST_CASE("[HtmlUI][InvalidationSets] a class an ancestor compound reads restyles the elements the rule names, not the subtree") {
	Rig r(panel_html(200), ".open .b { color: #123456; } .open > .c { margin-left: 3px; }", true);
	r.update(true);
	const NodeId panel = r.dom.get_element_by_id("panel");
	const uint64_t on = restyled_by(r, [&]() { r.dom.set_attribute(panel, "class", "p open"); });
	// The panel, the 20 `.b` and the 180 `.c` children (`.open > .c`), and the 20 `<i>` that inherit the colour of a `.b`: never the other 180.
	CHECK_MESSAGE(on <= 221, "restyled when the class went on: ", (int)on);
	CHECK(prop(r, "s0", "color") != prop(r, "s1", "color"));
	CHECK(prop(r, "s1", "margin-left") == "3px");
	CHECK(prop(r, "o1", "color") != "rgb(18, 52, 86)");
	const uint64_t off = restyled_by(r, [&]() { r.dom.set_attribute(panel, "class", "p"); });
	CHECK_MESSAGE(off <= 221, "restyled when the class went off: ", (int)off);
	CHECK(prop(r, "s1", "margin-left") != "3px");
}

TEST_CASE("[HtmlUI][InvalidationSets] a class on the root with a rule for one kind of element restyles those elements") {
	Rig r(panel_html(200), ".dark .b { color: #123456; }", true);
	r.update(true);
	const NodeId html = r.dom.get_document_element();
	const uint64_t on = restyled_by(r, [&]() { r.dom.set_attribute(html, "class", "dark"); });
	// The root, 21 `.b` (20 + the other panel's) and the 20 `<i>` that inherit the colour: nothing else of the 440 elements.
	CHECK_MESSAGE(on <= 42, "restyled when the root's class went on: ", (int)on);
	CHECK(prop(r, "s0", "color") == prop(r, "o1", "color"));
	CHECK(prop(r, "s1", "color") != prop(r, "s0", "color"));
}

TEST_CASE("[HtmlUI][InvalidationSets] an id, an attribute and a sibling relation are keyed the same way") {
	const String css = "#panel .b { color: #123456; } [data-k] .b { height: 5px; } .a ~ .b { width: 7px; } .a + span { margin-top: 2px; }";
	String html = "<div id='panel'>";
	for (int i = 0; i < 100; i++) {
		html += vformat("<div id='g%d' class='%s'><span id='s%d' class='b'></span><span class='c'></span></div>", i, i == 50 ? "a" : "z", i);
	}
	html += "</div><div id='x'><span id='xb' class='b'></span></div>";
	Rig r(html, css, true);
	r.update(true);
	const NodeId x = r.dom.get_element_by_id("x");
	const uint64_t attr_on = restyled_by(r, [&]() { r.dom.set_attribute(x, "data-k", "1"); });
	CHECK_MESSAGE(attr_on <= 3, "an attribute a rule reads from above: ", (int)attr_on);
	CHECK(prop(r, "xb", "height") == "5px");
	const NodeId panel = r.dom.get_element_by_id("panel");
	const uint64_t attr_panel = restyled_by(r, [&]() { r.dom.set_attribute(panel, "data-k", "1"); });
	CHECK_MESSAGE(attr_panel <= 102, "the attribute on the panel: ", (int)attr_panel);
	const uint64_t id_off = restyled_by(r, [&]() { r.dom.set_attribute(panel, "id", "gone"); });
	CHECK_MESSAGE(id_off <= 102, "an id a rule reads from above: ", (int)id_off);
	const uint64_t sib = restyled_by(r, [&]() { r.dom.set_attribute(r.dom.get_element_by_id("g50"), "class", "z"); });
	CHECK_MESSAGE(sib <= 4, "a class read by sibling relations: ", (int)sib);
}

TEST_CASE("[HtmlUI][InvalidationSets] the states the user-agent sheet and an author sheet read are read on named elements, not on any") {
	Rig r("<div id='a'></div>", ".btn:hover { color: #123456; } :is(.x, .y):focus { color: #654321; } #z:active { color: #111111; }", true);
	r.update(true);
	const uint32_t any = r.engine.get_unkeyed_state_reads();
	CHECK_MESSAGE((any & (STATE_HOVER | STATE_ACTIVE | STATE_FOCUS)) == 0, "hover, active and focus are read on any element: ", (int)any);
}

TEST_CASE("[HtmlUI][InvalidationSets] hover, focus and attribute writes no rule reads restyle nothing") {
	String html = "<div id='grid'>";
	for (int i = 0; i < 20; i++) {
		html += vformat("<div class='cell' id='c%d'><span>x</span></div>", i);
	}
	html += "<button class='btn' id='btn'>b</button></div>";
	Rig r(html, ".btn:hover { color: #123456; } .cell { height: 10px; } .box:focus-within { color: #654321; }", true);
	r.update(true);
	const NodeId c3 = r.dom.get_element_by_id("c3");
	const NodeId c4 = r.dom.get_element_by_id("c4");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_state(c3, STATE_HOVER, true); }) == 0, "hover on a plain element");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_state(c3, STATE_HOVER, false); r.dom.set_state(c4, STATE_HOVER, true); }) == 0, "hover moving over plain elements");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_state(c4, STATE_ACTIVE | STATE_FOCUS, true); }) == 0, "active and focus no rule reads");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_attribute(c3, "data-n", "7"); r.dom.set_attribute(c4, "aria-label", "q"); r.dom.set_attribute(c4, "title", "t"); }) == 0, "attributes no rule reads");
	// The controls: a rule that reads the state, and a rule that reads the attribute, still restyle.
	const NodeId btn = r.dom.get_element_by_id("btn");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_state(btn, STATE_HOVER, true); }) >= 1, "hover on the button");
	CHECK(prop(r, "btn", "color") == "rgb(18, 52, 86)");
	CHECK_MESSAGE(restyled_by(r, [&]() { r.dom.set_state(btn, STATE_HOVER, false); }) >= 1, "hover off the button");
	CHECK(prop(r, "btn", "color") != "rgb(18, 52, 86)");
}

TEST_CASE("[HtmlUI][InvalidationSets] an attribute a rule reads restyles the element; so does a state the rule has on a part of the selector") {
	Rig r("<div id='a'><span id='b'></span></div><p id='c' title='x'></p>", "[data-on] { color: #123456; } #a:hover span { color: #654321; } [title^=y] { width: 9px; } :focus-visible { height: 3px; }", true);
	r.update(true);
	const NodeId a = r.dom.get_element_by_id("a");
	CHECK(restyled_by(r, [&]() { r.dom.set_attribute(a, "data-on", ""); }) >= 1);
	CHECK(prop(r, "a", "color") == "rgb(18, 52, 86)");
	CHECK(restyled_by(r, [&]() { r.dom.set_state(a, STATE_HOVER, true); }) >= 1);
	CHECK(prop(r, "b", "color") == "rgb(101, 67, 33)");
	const NodeId c = r.dom.get_element_by_id("c");
	CHECK(restyled_by(r, [&]() { r.dom.set_attribute(c, "title", "yes"); }) >= 1);
	CHECK(prop(r, "c", "width") == "9px");
	CHECK(restyled_by(r, [&]() { r.dom.set_state(c, STATE_FOCUS_VISIBLE, true); }) >= 1);
	CHECK(prop(r, "c", "height") == "3px");
}

TEST_CASE("[HtmlUI][InvalidationSets] a structural selector on an ancestor does not make every restyle a subtree restyle") {
	String html = "<ul id='u'>";
	for (int i = 0; i < 20; i++) {
		html += vformat("<li id='l%d' class='card'><div><span><b>x</b><i>y</i></span></div></li>", i);
	}
	html += "</ul>";
	Rig r(html, "li:first-child span { color: #123456; } .card.hot { margin-left: 2px; } .card { padding-left: 1px; }", true);
	r.update(true);
	const NodeId l5 = r.dom.get_element_by_id("l5");
	const uint64_t hot = restyled_by(r, [&]() { r.dom.set_attribute(l5, "class", "card hot"); });
	CHECK_MESSAGE(hot <= 1, "a class on a card whose subtree no rule reads: ", (int)hot);
	CHECK(prop(r, "l5", "margin-left") == "2px");
	// The structure still does: the first card goes, and the one that is first now takes the rule on its span.
	r.dom.destroy_subtree(r.dom.get_element_by_id("l0"));
	r.update();
	Rig full(html, "li:first-child span { color: #123456; } .card.hot { margin-left: 2px; } .card { padding-left: 1px; }", true);
	full.dom.set_attribute(full.dom.get_element_by_id("l5"), "class", "card hot");
	full.dom.destroy_subtree(full.dom.get_element_by_id("l0"));
	full.update(true);
	CHECK(TestHtmlUIStyleSharing::compare_rigs(r, full).is_empty());
}

// ---- The work a walk does ----

TEST_CASE("[HtmlUI][InvalidationSets] one changed row of a long list is found without reading every sibling") {
	String html = "<ul id='u'>";
	for (int i = 0; i < 2000; i++) {
		html += vformat("<li id='r%d'><b>%d</b></li>", i, i);
	}
	html += "</ul>";
	Rig r(html, "li.hot { color: #123456; } li { height: 18px; }", true);
	r.update(true);
	const uint64_t before = r.engine.get_style_walk_children();
	r.dom.set_attribute(r.dom.get_element_by_id("r1500"), "class", "hot");
	r.update();
	const uint64_t visited = r.engine.get_style_walk_children() - before;
	CHECK_MESSAGE(visited < 100, "children the walk read for one changed row of 2,000: ", (int)visited);
	CHECK(prop(r, "r1500", "color") == "rgb(18, 52, 86)");
}

TEST_CASE("[HtmlUI][InvalidationSets] dirty marks climb each ancestor once per update, not once per mark") {
	String html;
	for (int i = 0; i < 12; i++) {
		html += "<div>";
	}
	html += "<ul id='u'>";
	for (int i = 0; i < 300; i++) {
		html += vformat("<li id='r%d'></li>", i);
	}
	html += "</ul>";
	for (int i = 0; i < 12; i++) {
		html += "</div>";
	}
	Rig r(html, "li.hot { color: #123456; }", true);
	r.update(true);
	const uint64_t before = r.dom.get_dirty_ancestor_steps();
	for (int i = 0; i < 300; i++) {
		r.dom.set_attribute(r.dom.get_element_by_id(vformat("r%d", i)), "class", "hot");
	}
	const uint64_t steps = r.dom.get_dirty_ancestor_steps() - before;
	r.update();
	// 300 marks under 15 ancestors: 4,500 touches when every mark climbs to the root; about 300 + 15 when a climb stops at a marked ancestor.
	CHECK_MESSAGE(steps < 1000, "ancestor touches for 300 marks: ", (int)steps);
	CHECK(prop(r, "r299", "color") == "rgb(18, 52, 86)");
}

// ---- Incremental equals full ----

struct Lcg {
	uint64_t s;
	explicit Lcg(uint64_t p_seed) :
			s(p_seed * 2862933555777941757ull + 3037000493ull) {}
	uint32_t next(uint32_t p_n) {
		s = s * 6364136223846793005ull + 1442695040888963407ull;
		return uint32_t((s >> 33) % p_n);
	}
};

static const char *FUZZ_CORPUS[] = {
	".a .b { color: #010101; }",
	".a > .c { margin-left: 3px; }",
	".a + .b { height: 5px; }",
	".a ~ .c span { width: 7px; }",
	"[data-k] .d { padding-left: 2px; }",
	"[data-k=x] > .b { opacity: 0.5; }",
	".a:not(.b) .c { margin-top: 1px; }",
	":is(.a, .b) i { border-left-width: 2px; border-left-style: solid; }",
	".c:hover .b { margin-right: 4px; }",
	".a:focus-within .d { margin-bottom: 6px; }",
	"li:nth-child(2) .a { padding-top: 3px; }",
	".a li:first-child span { padding-bottom: 4px; }",
	"#n3 .b { color: #020202; }",
	":not(.a) > .b { min-width: 9px; }",
	".a:has(.b) .c { max-width: 11px; }",
	"[data-k] + .d span { line-height: 1.5; }",
	".a .b .c { letter-spacing: 1px; }",
	".a:hover > .b + .c { word-spacing: 2px; }",
	"div:empty + .a { text-indent: 5px; }",
	".d:active ~ .c i { opacity: 0.25; }",
	"[data-k] > li:last-child .b { z-index: 4; }",
	":where(.a) :is(.b, .c) > i { font-size: 11px; }",
	"ul .b:not(:first-child) { margin-left: 8px; }",
	"li:nth-child(odd) i { border-top-width: 1px; border-top-style: solid; }",
	"li:first-child + li { padding-right: 3px; }",
	"li ~ li.b { padding-left: 4px; }",
	"ul:empty { padding-bottom: 5px; }",
	".a li:nth-last-child(2) .b { margin-bottom: 3px; }",
	"li:only-child { min-height: 6px; }",
	"span:first-of-type { margin-right: 2px; }",
	"li:not(:last-child) .c { margin-left: 5px; }",
	".b + .b + .c { height: 6px; }",
	":first-child + span { width: 12px; }",
	"span:last-of-type { max-width: 13px; }",
	"li:nth-child(2 of .b) { z-index: 2; }",
	"ul:has(.b) span { margin-left: 2px; }",
	"div:has(li .b) > ul { padding-right: 4px; }",
	".a:has(> ul:has(.c)) i { border-right-width: 3px; border-right-style: solid; }",
	"li:nth-child(odd of .b, .c) i { opacity: 0.75; }",
	"li:nth-last-child(2 of .a) span { margin-bottom: 5px; }",
	"ul:has(li:nth-child(2 of .b)) { margin-top: 7px; }",
	".c:has(.d) .b { word-spacing: 3px; }",
};

static String fuzz_html(Lcg &p_rng, int &r_count) {
	static const char *classes[] = { "", "a", "b", "c", "d", "a b", "B c", "A d" };
	String h = "<div id='n0' class='a'>";
	r_count = 1;
	for (int s = 0; s < 3; s++) {
		h += vformat("<ul id='n%d' class='%s'>", r_count++, classes[p_rng.next(8)]);
		for (int i = 0; i < 4; i++) {
			h += vformat("<li id='n%d' class='%s'>", r_count++, classes[p_rng.next(8)]);
			for (int k = 0; k < 2; k++) {
				h += vformat("<span id='n%d' class='%s'><i id='n%d' class='%s'></i></span>", r_count, classes[p_rng.next(8)], r_count + 1, classes[p_rng.next(8)]);
				r_count += 2;
			}
			h += "</li>";
		}
		h += "</ul>";
	}
	h += "</div>";
	return h;
}

// One random edit, the same on both documents (the random numbers are drawn once, then applied to each).
struct FuzzEdit {
	int kind = 0;
	int a = 0, b = 0, c = 0;
};

static void apply_edit(Dom &p_dom, const FuzzEdit &p_e, int &r_next_id) {
	static const char *classes[] = { "", "a", "b", "c", "d", "a b", "B c", "A d", "c D" };
	const NodeId n = p_dom.get_element_by_id(StringName(vformat("n%d", p_e.a)));
	if (n == INVALID_NODE) {
		return;
	}
	switch (p_e.kind) {
		case 0:
			p_dom.set_attribute(n, "class", classes[p_e.b % 9]);
			break;
		case 1:
			if (p_e.b % 3 == 0) {
				p_dom.remove_attribute(n, "data-k");
			} else {
				p_dom.set_attribute(n, "data-k", p_e.b % 3 == 1 ? "x" : "y");
			}
			break;
		case 2:
			p_dom.set_state(n, p_e.b % 3 == 0 ? STATE_HOVER : (p_e.b % 3 == 1 ? STATE_FOCUS_WITHIN : STATE_ACTIVE), p_e.c % 2 == 0);
			break;
		case 3:
			p_dom.set_attribute(n, "id", vformat("n%d", p_e.b));
			break;
		case 4: {
			const NodeId c = p_dom.create_element(p_e.b % 2 ? "li" : "span");
			p_dom.set_attribute(c, "id", vformat("n%d", r_next_id++));
			p_dom.set_attribute(c, "class", classes[p_e.c % 9]);
			p_dom.append_child(n, c);
		} break;
		case 5:
			if (p_e.a > 3) {
				p_dom.destroy_subtree(n);
			}
			break;
		case 7: {
			// A new element in front of a sibling (or the first child of the node).
			const NodeId c = p_dom.create_element(p_e.b % 2 ? "li" : "span");
			p_dom.set_attribute(c, "id", vformat("n%d", r_next_id++));
			p_dom.set_attribute(c, "class", classes[p_e.c % 9]);
			const NodeId parent = p_e.b % 3 == 0 || p_dom.get(n).parent == INVALID_NODE ? n : p_dom.get(n).parent;
			p_dom.insert_before(parent, c, parent == n ? p_dom.get(n).first_child : n);
		} break;
		case 8:
			// An element taken out of the page for good, or only for a while.
			if (p_e.a > 3 && p_dom.get(n).parent != INVALID_NODE) {
				p_dom.remove_child(n);
				if (p_e.b % 2) {
					p_dom.destroy_subtree(n);
				}
			}
			break;
		case 9: {
			// An element moved in front of another one, or to the end of another's children.
			const NodeId m = p_dom.get_element_by_id(StringName(vformat("n%d", p_e.b)));
			if (p_e.a > 3 && m != INVALID_NODE && m != n && !p_dom.is_inclusive_ancestor(n, m) && p_dom.get(n).parent != INVALID_NODE) {
				if (p_e.c % 2 && p_dom.get(m).parent != INVALID_NODE) {
					p_dom.insert_before(p_dom.get(m).parent, n, m);
				} else {
					p_dom.append_child(m, n);
				}
			}
		} break;
		default:
			p_dom.set_attribute(n, "title", "t");
			break;
	}
}

// A page and its sheet in standards mode or in quirks mode (a document without a doctype matches class and id names without regard to case).
struct FuzzRig {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	FuzzRig(const String &p_html, const String &p_css, bool p_standards, bool p_sharing) {
		html_parse_document(String(p_standards ? "<!DOCTYPE html>" : "") + "<html><body>" + p_html + "</body></html>", dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_quirks_mode(dom.is_quirks_mode()); // (what HtmlView does: names then match without regard to case)
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = Vector2(1280, 720);
		engine.set_environment(env);
		engine.set_style_sharing_enabled(p_sharing);
		engine.set_style_pooling_enabled(p_sharing);
	}
	void update(bool p_full = false) { engine.update(dom, result, p_full); }
};

static String compare_fuzz_rigs(FuzzRig &p_a, FuzzRig &p_b) {
	// (compare_rigs() takes the other type of rig: the same walk over the same members)
	const Vector<StringName> props = TestHtmlUIStyleSharing::compared_properties();
	for (uint32_t i = 0; i < p_a.dom.size(); i++) {
		if (p_a.dom.is_alive(i) != p_b.dom.is_alive(i)) {
			return "the two documents differ";
		}
		if (!p_a.dom.is_alive(i) || p_a.dom.get(i).type != NODE_ELEMENT || !p_a.dom.is_inclusive_ancestor(0, i)) {
			continue; // (an element that is out of the page has the style it had, or none)
		}
		const String who = vformat("node %d <%s id='%s'>", (int)i, String(p_a.dom.get(i).tag), String(p_a.dom.get(i).id));
		const ComputedStyle *a = p_a.result.get(p_a.dom, i);
		const ComputedStyle *b = p_b.result.get(p_b.dom, i);
		if (!a || !b) {
			if (a != b) {
				return who + ": one engine has no style";
			}
			continue;
		}
		String differ;
		for (const StringName &p : props) {
			const String x = p_a.engine.get_computed_value_text(p_a.dom, p_a.result, i, p);
			const String y = p_b.engine.get_computed_value_text(p_b.dom, p_b.result, i, p);
			if (x != y) {
				differ += vformat(" %s is '%s' after the edits and '%s' from scratch;", String(p), x, y);
			}
		}
		if (!differ.is_empty() || css_diff_styles(*a, *b) != 0) {
			return who + vformat(" (class '%s'):", p_a.dom.get_attribute(i, StringName("class")) ? *p_a.dom.get_attribute(i, StringName("class")) : String()) + differ + vformat(" css_diff_styles %d", (int)css_diff_styles(*a, *b));
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][InvalidationSets][Random] random class, attribute, state and structure edits leave the same styles as a restyle from scratch") {
	for (uint64_t run = 2; run <= 121; run++) {
		const uint64_t seed = run / 2;
		const bool sharing = run % 2 == 0;
		const bool standards = seed % 3 != 0;
		Lcg rng(seed);
		String css;
		const int rules = 5 + rng.next(6);
		for (int i = 0; i < rules; i++) {
			css += FUZZ_CORPUS[rng.next(sizeof(FUZZ_CORPUS) / sizeof(FUZZ_CORPUS[0]))];
			css += "\n";
		}
		if (!standards) {
			css += ".A .B { margin-left: 13px; } [DATA-K] .C { margin-top: 14px; }\n"; // names of another case match in quirks mode
		}
		int count = 0;
		const String html = fuzz_html(rng, count);
		FuzzRig inc(html, css, standards, sharing);
		FuzzRig full(html, css, standards, false);
		inc.update(true);
		full.update(true);
		int next_inc = count + 100, next_full = count + 100;
		String log;
		for (int step = 0; step < 40; step++) {
			const int edits = 1 + rng.next(3);
			log += vformat("step %d:", step);
			for (int e = 0; e < edits; e++) {
				FuzzEdit fe;
				fe.kind = rng.next(11);
				fe.a = rng.next(count);
				fe.b = rng.next(60);
				fe.c = rng.next(9);
				log += vformat(" [kind %d n%d b%d c%d]", fe.kind, fe.a, fe.b, fe.c);
				apply_edit(inc.dom, fe, next_inc);
				apply_edit(full.dom, fe, next_full);
			}
			{
				const NodeId a = inc.dom.get_element_by_id("n22"), b = inc.dom.get_element_by_id("n28");
				const String *ca = a != INVALID_NODE ? inc.dom.get_attribute(a, StringName("class")) : nullptr;
				const String *cb = b != INVALID_NODE ? inc.dom.get_attribute(b, StringName("class")) : nullptr;
				log += vformat("  (n22 class '%s', n28 class '%s', n28 parent n%s)", ca ? *ca : String("-"), cb ? *cb : String("-"), b != INVALID_NODE && inc.dom.get(b).parent != INVALID_NODE ? String(inc.dom.get(inc.dom.get(b).parent).id) : String("-"));
			}
			log += "\n";
			inc.update();
			full.update(true);
			const String diff = compare_fuzz_rigs(inc, full);
			if (!diff.is_empty()) {
				print_line(vformat("RANDOM seed %d %s %s step %d: %s", (int)seed, String(standards ? "standards" : "quirks"), String(sharing ? "sharing" : "no sharing"), step, diff));
			}
			CHECK(diff.is_empty());
			if (!diff.is_empty()) {
				break;
			}
		}
	}
}

} // namespace TestHtmlUIInvalidationSets
