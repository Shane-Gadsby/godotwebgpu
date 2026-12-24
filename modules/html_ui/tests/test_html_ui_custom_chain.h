/**************************************************************************/
/*  test_html_ui_custom_chain.h                                           */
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

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_pool.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 771: custom properties as a chained map (an element that declares one property holds that entry and a reference to its parent's map,
// not a copy of the whole map) and a walk that does not visit the elements below one a changed property reaches when none of them reads it.
// Counts, never times. The controls are `set_chained_custom_maps_for_test(false)` (a flat copy per map, as before) and
// `set_skip_custom_subtrees_for_test(false)` (every element below is visited, as before).

namespace TestHtmlUICustomChain {

using namespace HtmlUI;

static const int THEME_VARS = 60;

// A theme root with sixty variables, cards that each declare one property of their own (--own), and a few labels that read --accent.
static String page_html(int p_cards, const String &p_extra_css = String(), const String &p_card_attr = String()) {
	String theme = ":root{--accent:#f00;--gap:4px;";
	for (int i = 0; i < THEME_VARS; i++) {
		theme += vformat("--v%d:%d;", i, i * 3);
	}
	theme += "} .card{padding:2px;background:#246} .card span{color:#fff} .card b{color:#eee} .label{color:var(--accent)} .hot{color:var(--accent)} ";
	String html = "<style>" + theme + p_extra_css + "</style><div id='root'>";
	for (int i = 0; i < p_cards; i++) {
		html += vformat("<div class='card' id='c%d' style='--own:%d'%s><span id='s%d'>item %d</span><b id='b%d'>b</b></div>", i, i, p_card_attr, i, i, i);
	}
	for (int i = 0; i < 5; i++) {
		html += vformat("<p class='label' id='l%d'>label</p>", i);
	}
	return html + "</div>";
}

static HtmlView *make(const String &p_html, bool p_chained, bool p_skip) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	view->get_style_engine().set_chained_custom_maps_for_test(p_chained);
	view->get_style_engine().set_skip_custom_subtrees_for_test(p_skip);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static StyleEngine::CustomMapStats stats(HtmlView *p_view) {
	return p_view->get_style_engine().get_custom_map_stats(p_view->get_dom(), p_view->get_style_result());
}

// Every element of the page, the values the page reads of it and every custom property it has.
static String describe(HtmlView *p_view, const Ref<HtmlElement> &p_element, int p_vars) {
	String out = p_element->get_id() + ":";
	for (const String &prop : Vector<String>({ "--accent", "--gap", "--own", "--hot", "color", "padding-top" })) {
		out += prop + "=" + p_view->get_computed_style(p_element, prop) + ";";
	}
	for (int i = 0; i < p_vars; i += 7) {
		out += p_view->get_computed_style(p_element, vformat("--v%d", i)) + ",";
	}
	return out;
}

static int differing(HtmlView *p_a, HtmlView *p_b, int p_vars = THEME_VARS) {
	TypedArray<HtmlElement> a = p_a->query_selector_all("#root, #root *");
	TypedArray<HtmlElement> b = p_b->query_selector_all("#root, #root *");
	int bad = a.size() == b.size() ? 0 : 1;
	for (int i = 0; i < MIN(a.size(), b.size()); i++) {
		Ref<HtmlElement> ea = a[i];
		Ref<HtmlElement> eb = b[i];
		if (describe(p_a, ea, p_vars) != describe(p_b, eb, p_vars)) {
			bad++;
			if (bad == 1) {
				MESSAGE("first difference: ", describe(p_a, ea, p_vars), " | ", describe(p_b, eb, p_vars));
			}
		}
	}
	return bad;
}

TEST_CASE("[HtmlUI][CustomChain] an element that declares one custom property holds that entry, not a copy of the map") {
	const bool report = !OS::get_singleton()->get_environment("HTML_UI_CUSTOM_CHAIN_REPORT").is_empty();
	const int cards = 300;
	const String extra = " #c5{--v3:initial} #c6{--v4:#abc} #c7{--v4:12} #c8{--own:8}"; // (c8 declares what it has: nothing to add)
	HtmlView *chained = make(page_html(cards, extra), true, true);
	HtmlView *flat = make(page_html(cards, extra), false, true);
	const StyleEngine::CustomMapStats a = stats(chained);
	const StyleEngine::CustomMapStats b = stats(flat);
	if (report) {
		print_line(vformat("chained: maps %d entries %d resolved %d longest chain %d", (int64_t)a.maps, (int64_t)a.entries, (int64_t)a.resolved, a.longest_chain));
		print_line(vformat("flat:    maps %d entries %d resolved %d longest chain %d", (int64_t)b.maps, (int64_t)b.entries, (int64_t)b.resolved, b.longest_chain));
	}
	// The same values said either way, a lot fewer held.
	CHECK(a.resolved == b.resolved);
	CHECK(b.entries >= uint64_t(cards) * (THEME_VARS + 2));
	CHECK(a.entries <= uint64_t(cards + THEME_VARS + 40));
	CHECK(a.longest_chain >= 2);
	CHECK(b.longest_chain == 1);
	CHECK(differing(chained, flat) == 0);
	// A name unset (`initial` is the guaranteed-invalid value) hides the parent's, for the element and what is inside it; its siblings keep it.
	CHECK(chained->get_computed_style(chained->get_element_by_id("c5"), "--v3") == "");
	CHECK(chained->get_computed_style(chained->get_element_by_id("s5"), "--v3") == "");
	CHECK(chained->get_computed_style(chained->get_element_by_id("c4"), "--v3") == "9");
	CHECK(chained->get_computed_style(chained->get_element_by_id("c5"), "--v2") == "6");
	CHECK(chained->get_computed_style(chained->get_element_by_id("c6"), "--v4") == "#abc");
	CHECK(chained->get_computed_style(chained->get_element_by_id("b6"), "--v4") == "#abc");
	CHECK(chained->get_computed_style(chained->get_element_by_id("c9"), "--v4") == "12");

	// A change of a variable on the root reaches every map through the chain, and what reads it.
	for (HtmlView *view : Vector<HtmlView *>({ chained, flat })) {
		view->get_element_by_id("root")->set_style("--v1", "99");
		view->get_element_by_id("root")->set_style("--accent", "#0f0");
		view->update_now();
	}
	CHECK(chained->get_computed_style(chained->get_element_by_id("s299"), "--v1") == "99");
	CHECK(chained->get_computed_style(chained->get_element_by_id("l3"), "color") == "rgb(0, 255, 0)");
	CHECK(differing(chained, flat) == 0);
	// A card that declares what it inherits holds nothing of its own: two views, one with the declaration and one without, hold the same.
	HtmlView *plain = make(page_html(40), true, true);
	HtmlView *same = make(page_html(40, " #c3{--v5:15} #c4{--gap:4px}"), true, true);
	CHECK(stats(same).entries == stats(plain).entries);
	CHECK(differing(plain, same) == 0);
	memdelete(chained);
	memdelete(flat);
	memdelete(plain);
	memdelete(same);
}

TEST_CASE("[HtmlUI][CustomChain] a chain is cut short and every name is readable at the end of it") {
	// Twenty nested elements each declare one property: a lookup passes a few maps, not twenty.
	String html = "<style>:root{--base:b}</style><div id='n0' style='--d0:0'>";
	const int depth = 20;
	for (int i = 1; i < depth; i++) {
		html += vformat("<div id='n%d' style='--d%d:%d'>", i, i, i);
	}
	html += "<span id='leaf'>x</span>";
	for (int i = 0; i < depth; i++) {
		html += "</div>";
	}
	HtmlView *view = make(html, true, true);
	HtmlView *flat = make(html, false, true);
	CHECK(stats(view).longest_chain <= CustomPropertyMap::MAX_DEPTH + 1);
	CHECK(stats(view).longest_chain >= 3);
	Ref<HtmlElement> leaf = view->get_element_by_id("leaf");
	for (int i = 0; i < depth; i++) {
		CHECK(view->get_computed_style(leaf, vformat("--d%d", i)) == itos(i));
		CHECK(view->get_computed_style(leaf, vformat("--d%d", i)) == flat->get_computed_style(flat->get_element_by_id("leaf"), vformat("--d%d", i)));
	}
	CHECK(view->get_computed_style(leaf, "--base") == "b");
	// A change near the top reaches the end of the chain.
	view->get_element_by_id("n3")->set_style("--d3", "x");
	view->get_element_by_id("n0")->set_style("--base", "c");
	view->update_now();
	CHECK(view->get_computed_style(leaf, "--d3") == "x");
	CHECK(view->get_computed_style(leaf, "--base") == "c");
	CHECK(view->get_computed_style(leaf, "--d19") == "19");
	memdelete(view);
	memdelete(flat);
}

struct Change {
	uint64_t walked = 0;
	uint64_t restyled = 0;
	uint64_t skipped = 0;
	int stale = 0;
};

// Sets --accent on the root of the page and reports what the update did.
static Change change_accent(HtmlView *p_view, const String &p_value) {
	Change c;
	StyleEngine &engine = p_view->get_style_engine();
	const uint64_t walked = engine.get_style_walk_children();
	const uint64_t restyled = engine.get_restyled_element_count();
	const uint64_t skipped = engine.get_custom_subtrees_skipped();
	p_view->get_element_by_id("root")->set_style("--accent", p_value);
	p_view->update_now();
	c.walked = engine.get_style_walk_children() - walked;
	c.restyled = engine.get_restyled_element_count() - restyled;
	c.skipped = engine.get_custom_subtrees_skipped() - skipped;
	c.stale = TestHtmlUIStylePool::stale_boxes(p_view);
	return c;
}

// Cards that declare nothing and read nothing, and five labels that read --accent.
static String plain_page(int p_cards) {
	String html = "<style>:root{--accent:#f00;--gap:4px} .label{color:var(--accent)} .card{padding:2px} .card span{color:#fff}</style><div id='root'>";
	for (int i = 0; i < p_cards; i++) {
		html += vformat("<div class='card' id='c%d'><span id='s%d'>item</span><b id='b%d'>b</b></div>", i, i, i);
	}
	for (int i = 0; i < 5; i++) {
		html += vformat("<p class='label' id='l%d'>label</p>", i);
	}
	return html + "</div>";
}

TEST_CASE("[HtmlUI][CustomChain] a custom property changed on the root does not visit the elements that cannot read it") {
	const bool report = !OS::get_singleton()->get_environment("HTML_UI_CUSTOM_CHAIN_REPORT").is_empty();
	const int cards = 600;
	HtmlView *skipping = make(plain_page(cards), true, true);
	HtmlView *control = make(plain_page(cards), true, false);
	const Change a = change_accent(skipping, "#0f0");
	const Change b = change_accent(control, "#0f0");
	if (report) {
		print_line(vformat("skip:    walked %d restyled %d subtrees skipped %d stale boxes %d", (int64_t)a.walked, (int64_t)a.restyled, (int64_t)a.skipped, a.stale));
		print_line(vformat("control: walked %d restyled %d subtrees skipped %d stale boxes %d", (int64_t)b.walked, (int64_t)b.restyled, (int64_t)b.skipped, b.stale));
	}
	// The control visits every element below the root; the walk that skips visits the cards and not what is inside them.
	CHECK(b.walked >= uint64_t(3 * cards));
	CHECK(b.skipped == 0);
	CHECK(a.skipped >= uint64_t(cards - 1));
	CHECK(a.walked <= uint64_t(cards + 20));
	CHECK(a.walked * 2 < b.walked);
	CHECK(a.stale == 0);
	CHECK(a.restyled == b.restyled);
	CHECK(skipping->get_computed_style(skipping->get_element_by_id("l2"), "color") == "rgb(0, 255, 0)");
	// An element nobody visited says the new value (it has no map of its own: it reads its parent's).
	CHECK(skipping->get_computed_style(skipping->get_element_by_id("s599"), "--accent") == "#0f0");
	CHECK(skipping->get_computed_style(skipping->get_element_by_id("b0"), "--accent") == "#0f0");
	CHECK(differing(skipping, control, 0) == 0);
	// A name nothing declares or reads is the same.
	const uint64_t walked = skipping->get_style_engine().get_style_walk_children();
	skipping->get_element_by_id("root")->set_style("--gap", "9px");
	skipping->update_now();
	CHECK(skipping->get_style_engine().get_style_walk_children() - walked <= uint64_t(cards + 20));
	CHECK(skipping->get_computed_style(skipping->get_element_by_id("s10"), "--gap") == "9px");
	memdelete(skipping);
	memdelete(control);

	// Cards that declare --own are elements that declare a custom property: the walk goes into them, and says what a full walk says.
	HtmlView *declaring = make(page_html(cards), true, true);
	HtmlView *declaring_control = make(page_html(cards), true, false);
	const Change c = change_accent(declaring, "#0f0");
	const Change d = change_accent(declaring_control, "#0f0");
	CHECK(c.restyled == d.restyled);
	CHECK(differing(declaring, declaring_control) == 0);
	memdelete(declaring);
	memdelete(declaring_control);
}

// A tiny deterministic generator for the sequence of changes.
struct Rng {
	uint32_t state = 12345;
	int next(int p_n) {
		state = state * 1664525u + 1013904223u;
		return int((state >> 8) % uint32_t(p_n));
	}
};

TEST_CASE("[HtmlUI][CustomChain] a page changed at random says what a page that visits every element says") {
	const int cards = 40;
	for (const bool chained : { true, false }) {
		const String css = " .reader{border-color:var(--gap)} .deep{--accent:#00f}";
		String html = "<style>:root{--accent:#f00;--gap:4px} .hot{color:var(--accent)} .label{color:var(--accent)}" + css + "</style><div id='root'>";
		for (int i = 0; i < cards; i++) {
			html += vformat("<div class='card' id='c%d'><span id='s%d'><i id='i%d'>t</i></span><b id='b%d'>b</b></div>", i, i, i, i);
		}
		html += "<p class='label' id='l0'>x</p></div>";
		HtmlView *skipping = make(html, chained, true);
		HtmlView *control = make(html, chained, false);
		Rng rng;
		uint64_t stale_fixed_seen = 0;
		for (int step = 0; step < 120; step++) {
			const int op = rng.next(7);
			const int card = rng.next(cards);
			const String id = vformat(rng.next(3) == 0 ? "c%d" : (rng.next(2) == 0 ? "s%d" : "i%d"), card);
			for (HtmlView *view : Vector<HtmlView *>({ skipping, control })) {
				Ref<HtmlElement> e = view->get_element_by_id(id);
				switch (op) {
					case 0:
						view->get_element_by_id("root")->set_style("--accent", vformat("#%03d", step % 1000));
						break;
					case 1:
						view->get_element_by_id("root")->set_style("--gap", vformat("%dpx", step % 9 + 1));
						break;
					case 2:
						e->toggle_class("hot", true); // starts reading --accent
						break;
					case 3:
						e->toggle_class("hot", false);
						break;
					case 4:
						e->toggle_class("reader", step % 2 == 0);
						break;
					case 5:
						e->toggle_class("deep", step % 2 == 0); // declares --accent: what is below it is its own
						break;
					default:
						view->get_element_by_id(vformat("c%d", card))->set_style("padding", vformat("%dpx", step % 5));
						break;
				}
				view->update_now();
			}
			stale_fixed_seen = skipping->get_style_engine().get_custom_stale_fixed();
			if (step % 10 == 9 || op >= 2) {
				REQUIRE_MESSAGE(differing(skipping, control, 0) == 0, vformat("step %d op %d on %s", step, op, id));
			}
		}
		// Elements a skipped walk left on an old map were given the right one when a walk got to them, and the boxes point at the styles.
		CHECK(TestHtmlUIStylePool::stale_boxes(skipping) == 0);
		CHECK(skipping->get_style_engine().get_custom_subtrees_skipped() > 0);
		MESSAGE("subtrees skipped ", (int64_t)skipping->get_style_engine().get_custom_subtrees_skipped(), ", stale elements fixed ", (int64_t)stale_fixed_seen, ", chained ", chained);
		memdelete(skipping);
		memdelete(control);
	}
}

TEST_CASE("[HtmlUI][CustomChain] an element below a skipped subtree that starts to read the property gets the new value") {
	const String html = "<style>:root{--accent:#f00} .hot{color:var(--accent)}</style><div id='root'><div id='a'><div id='b'><div id='c'><span id='d'>x</span></div></div></div><p id='other'>y</p><div id='a2'><div id='h' style='display:none'><span id='hs'>z</span></div></div></div>";
	HtmlView *view = make(html, true, true);
	// (a first change: nothing below the root reads it, so b, c and d are left on the old map)
	change_accent(view, "#00f");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "--accent") == "#00f");
	// a second one, then a class on the deepest element that reads it: it is styled from its parents, each of which is given the map on the way down
	change_accent(view, "#0f0");
	view->get_element_by_id("d")->add_class("hot");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "color") == "rgb(0, 255, 0)");
	CHECK(view->get_computed_style(view->get_element_by_id("c"), "--accent") == "#0f0");
	// and one more change after, which the element now reads
	change_accent(view, "#123");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "color") == "rgb(17, 34, 51)");
	CHECK(view->get_computed_style(view->get_element_by_id("other"), "--accent") == "#123");
	// (an element that is not displayed has no style: the one it is worked out from is that of the ancestor, which was left on the old map)
	CHECK(view->get_computed_style(view->get_element_by_id("hs"), "--accent") == "#123");
	CHECK(view->get_computed_style(view->get_element_by_id("h"), "--accent") == "#123");
	CHECK(TestHtmlUIStylePool::stale_boxes(view) == 0);
	memdelete(view);
}

// Task 815: whether an element has a pseudo-element style is asked of every element a walk visits, and answered from StyleResult::pseudo_owners.
// An element whose only reader of a custom property is its pseudo-element is visited and styled again when an ancestor changes it.
TEST_CASE("[HtmlUI][CustomChain] a pseudo-element that reads a property of an ancestor gets the new value") {
	const String html = "<style>#p::before{content:'a';color:var(--c)}</style><div id='root' style='--c:rgb(255, 0, 0)'><div><p id='p'>y</p></div></div>";
	for (const bool skip : { true, false }) {
		HtmlView *view = make(html, true, skip);
		const NodeId p = view->get_dom().get_element_by_id("p");
		const ComputedStyle *before = view->get_style_result().get_pseudo(p, PSEUDO_ELEMENT_BEFORE);
		REQUIRE(before);
		CHECK(before->color == Color(1, 0, 0));
		view->get_element_by_id("root")->set_style("--c", "rgb(0, 0, 255)");
		view->update_now();
		before = view->get_style_result().get_pseudo(p, PSEUDO_ELEMENT_BEFORE);
		REQUIRE(before);
		CHECK(before->color == Color(0, 0, 1));
		memdelete(view);
	}
}

} // namespace TestHtmlUICustomChain
