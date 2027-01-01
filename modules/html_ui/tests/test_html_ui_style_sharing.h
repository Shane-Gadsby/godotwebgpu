/**************************************************************************/
/*  test_html_ui_style_sharing.h                                          */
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
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"

// Style sharing package: an element that every selector reads the same as an element already styled, under the same parent
// style, takes that style without matching a selector (StyleEngine::set_style_sharing_enabled). Sharing must never change a
// result, so each page here is styled twice, with sharing on and off, and every computed value of every element (and every
// pseudo-element) is compared, after the first style pass and after each edit. The pages are built to defeat sharing: attribute
// selectors, structural pseudo-classes, sibling combinators, state on one row, inline style, custom properties, ancestors that
// differ, attr(); a seeded fuzzer builds a few hundred more.

namespace TestHtmlUIStyleSharing {

using namespace HtmlUI;

// One document, one engine.
struct Rig {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	Rig(const String &p_html, const String &p_css, bool p_sharing) {
		html_parse_document("<html><body>" + p_html + "</body></html>", dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = Vector2(1280, 720);
		engine.set_environment(env);
		engine.set_style_sharing_enabled(p_sharing);
		engine.set_style_pooling_enabled(p_sharing); // off: every element has a slot of its own (the pooled styles of task 400 part B)
	}

	void update(bool p_full = false) {
		engine.update(dom, result, p_full);
	}
};

static Vector<StringName> compared_properties() {
	static Vector<StringName> props;
	if (props.is_empty()) {
		props = css_get_supported_properties();
		props.push_back(StringName("--x"));
		props.push_back(StringName("--y"));
		props.push_back(StringName("--z"));
	}
	return props;
}

// A description of the first difference between what the two rigs computed, or an empty string. The DOMs are the same
// document, node for node.
static String compare_rigs(Rig &p_on, Rig &p_off) {
	// (an update leaves the elements below a subtree no element of which read a changed custom property on the old map: settled, the styles are compared slot by slot)
	p_on.engine.settle_custom_maps(p_on.dom, p_on.result);
	p_off.engine.settle_custom_maps(p_off.dom, p_off.result);
	const Vector<StringName> props = compared_properties();
	for (uint32_t i = 0; i < p_on.dom.size(); i++) {
		if (p_on.dom.is_alive(i) != p_off.dom.is_alive(i)) {
			return "the two documents differ";
		}
		if (!p_on.dom.is_alive(i) || p_on.dom.get(i).type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *a = p_on.result.get(p_on.dom, i);
		const ComputedStyle *b = p_off.result.get(p_off.dom, i);
		if (!a || !b) {
			if (a != b) {
				return vformat("node %d: one engine has no style", (int)i);
			}
			continue;
		}
		const String who = vformat("node %d <%s id='%s'>", (int)i, String(p_on.dom.get(i).tag), String(p_on.dom.get(i).id));
		if (css_diff_styles(*a, *b) != 0) {
			return who + vformat(": css_diff_styles %d", (int)css_diff_styles(*a, *b));
		}
		for (const StringName &p : props) {
			const String x = p_on.engine.get_computed_value_text(p_on.dom, p_on.result, i, p);
			const String y = p_off.engine.get_computed_value_text(p_off.dom, p_off.result, i, p);
			if (x != y) {
				return who + vformat(": %s is '%s' with sharing and '%s' without", String(p), x, y);
			}
		}
		for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_MARKER; pe++) {
			const ComputedStyle *pa = p_on.result.get_pseudo(i, (PseudoElement)pe);
			const ComputedStyle *pb = p_off.result.get_pseudo(i, (PseudoElement)pe);
			if ((pa == nullptr) != (pb == nullptr) || (pa && css_diff_styles(*pa, *pb) != 0)) {
				return who + vformat(": pseudo-element %d differs", pe);
			}
		}
	}
	return String();
}

// Styles p_html with p_css with sharing on and off, compares, then runs p_edit (called once per rig, with the same document)
// and compares again; p_edits are applied in order, each followed by an incremental update and a comparison.
typedef void (*EditFn)(Dom &p_dom);

static StyleEngine::SharingStats check_page(const String &p_what, const String &p_html, const String &p_css, const Vector<EditFn> &p_edits = Vector<EditFn>()) {
	Rig on(p_html, p_css, true);
	Rig off(p_html, p_css, false);
	on.engine.reset_sharing_stats();
	on.update(true);
	off.update(true);
	const StyleEngine::SharingStats stats = on.engine.get_sharing_stats();
	String diff = compare_rigs(on, off);
	CHECK_MESSAGE(diff.is_empty(), p_what, ": ", diff);
	int step = 0;
	for (EditFn edit : p_edits) {
		edit(on.dom);
		edit(off.dom);
		on.update();
		off.update();
		diff = compare_rigs(on, off);
		CHECK_MESSAGE(diff.is_empty(), p_what, " after edit ", step, ": ", diff);
		step++;
	}
	return stats;
}

static String rows(int p_count, const String &p_tag, const String &p_class_pattern, const String &p_extra = String()) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<%s class='%s' id='r%d'%s>%d</%s>", p_tag, p_class_pattern.replace("#", itos(i % 3)), i, p_extra.replace("#", itos(i)), i, p_tag);
	}
	return h;
}

TEST_CASE("[HtmlUI][StyleSharing] a long list of alike rows is styled without matching a selector per row") {
	const String css = "ul { margin: 0; } li { height: 20px; } .row { color: #123456; padding: 2px; } .row .cell { width: 10px; } span { color: red; }";
	String html = "<ul>";
	for (int i = 0; i < 400; i++) {
		html += vformat("<li class='row' id='row%d' data-n='%d'><span class='cell'>a</span><span class='cell'>b</span></li>", i, i);
	}
	html += "</ul>";
	const StyleEngine::SharingStats s = check_page("alike rows", html, css);
	CHECK_MESSAGE(s.shared > 1100, "rows and cells should take shared styles, shared ", (int)s.shared, " cascaded ", (int)s.cascaded);
	CHECK(s.cascaded < 20);
}

TEST_CASE("[HtmlUI][StyleSharing] zebra striping and structural pseudo-classes share by their results") {
	const String css = ".row:nth-child(odd) { background: #111; } .row:nth-child(3n+1) { margin-left: 3px; } .row:last-child { height: 9px; } .row:first-child { height: 7px; } .row { color: #222; }";
	const StyleEngine::SharingStats s = check_page("zebra", "<ul>" + rows(300, "li", "row") + "</ul>", css);
	// Six kinds of row (odd x 3n+1 position) and the ends: a handful of cascades, everything else shared.
	CHECK_MESSAGE(s.shared > 280, "zebra rows should share, shared ", (int)s.shared, " cascaded ", (int)s.cascaded);
	check_page("only/empty/of-type/last-of-type", "<div><p></p><p>t</p><span></span><p class='x'>t</p></div><div><p></p></div><div></div>",
			"p:empty { width: 1px; } p:only-child { height: 2px; } p:first-of-type { margin-top: 3px; } p:last-of-type { margin-bottom: 4px; } p:nth-of-type(2) { color: red; } p:nth-last-child(2) { color: blue; } div:empty { width: 5px; } p:nth-child(2 of .x) { height: 6px; } p:not(:first-child) { opacity: 0.5; }");
}

TEST_CASE("[HtmlUI][StyleSharing] attribute selectors read the attribute, not the element") {
	const String css = "[data-kind=a] { color: #010101; } [data-kind='b'] { color: #020202; } [data-k^='x'] { width: 11px; } [data-flag] { height: 12px; } li[data-kind~=c] { opacity: 0.5; } [data-kind|=en] { margin-left: 4px; } li[lang] { padding-left: 5px; }";
	String html = "<ul>";
	const char *kinds[] = { "a", "b", "c d", "en-US", "z", "" };
	for (int i = 0; i < 120; i++) {
		html += vformat("<li class='row' id='q%d' data-kind='%s'%s%s>x</li>", i, kinds[i % 6], i % 5 == 0 ? vformat(" data-k='x%d'", i) : String(), i % 7 == 0 ? " data-flag" : "");
	}
	html += "<li lang='fr'>l</li></ul>";
	const StyleEngine::SharingStats s = check_page("attributes", html, css);
	CHECK_MESSAGE(s.shared > 40, "alike attribute values still share, shared ", (int)s.shared);
	// An attribute value nobody reads does not stop sharing; the one a selector reads does.
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("q4"), "data-kind", "a"); });
	edits.push_back([](Dom &d) { d.remove_attribute(d.get_element_by_id("q5"), "data-k"); d.set_attribute(d.get_element_by_id("q6"), "data-k", "xx"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("q9"), "data-flag", ""); });
	check_page("attributes, edited", html, css, edits);
}

TEST_CASE("[HtmlUI][StyleSharing] sibling combinators read previous siblings") {
	const String css = ".a + .b { color: #aa0000; } .a ~ .c { width: 13px; } .a + .b .in { height: 14px; } .c + .c { margin-left: 15px; } .b { opacity: 0.9; }";
	String html;
	const char *classes[] = { "a", "b", "c", "c", "b", "a", "c", "b", "b" };
	for (int i = 0; i < 180; i++) {
		html += vformat("<div class='%s' id='d%d'><span class='in'>x</span></div>", classes[i % 9], i);
	}
	html += "<section>" + html + "</section>";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("d1"), "class", "c"); });
	edits.push_back([](Dom &d) { d.remove_child(d.get_element_by_id("d5")); });
	edits.push_back([](Dom &d) {
		NodeId n = d.create_element("div");
		d.set_attribute(n, "class", "a");
		d.insert_before(d.get_document_element(), n, INVALID_NODE);
	});
	check_page("sibling combinators", html, css, edits);
}

TEST_CASE("[HtmlUI][StyleSharing] state, inline style and custom properties on one row") {
	const String css = ".row { color: #101010; --x: 1px; } .row:hover { color: #ff0000; } .row:focus-within .c { width: 3px; } .row .c { height: var(--x); margin-left: var(--y, 2px); } .m { --y: 9px; } .row.sel { --x: 5px; } :root { --z: 4px; } .row { padding-left: var(--z); }";
	String html = "<ul>";
	for (int i = 0; i < 100; i++) {
		html += vformat("<li class='row%s' id='r%d'><span class='c'>x</span></li>", i % 10 == 3 ? " m" : "", i);
	}
	html += "</ul>";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("r7"), STATE_HOVER, true); });
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("r7"), STATE_HOVER, false); d.set_state(d.get_element_by_id("r8"), STATE_FOCUS_WITHIN, true); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("r20"), "style", "color: #00ff00; --x: 20px"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("r21"), "class", "row sel"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("r20"), "style", ""); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("r22"), "style", "--y: 30px"); });
	const StyleEngine::SharingStats s = check_page("state and inline", html, css, edits);
	CHECK(s.shared > 100);
}

TEST_CASE("[HtmlUI][StyleSharing] elements with the same style attribute share one style, others do not") {
	const String css = ".card { --w: 30px; color: #202020; } .card:hover { color: #ff0000; } .wide { --w: 60px; } .imp { left: 5px !important; } .card::before { content: 'x'; width: var(--w); }";
	const char *styles[] = { "left: 10px; width: var(--w)", "left: 20px; width: var(--w)", "left: 10px; width: 10px", "width: var(--w); left: 10px", "--w: 7px; width: var(--w)", "left: 10px !important", "font-size: 2em; margin: 1em" };
	String html = "<section>";
	for (int i = 0; i < 280; i++) {
		html += vformat("<div class='card%s' id='c%d' style='%s'><b>%d</b></div>", i % 4 == 3 ? " wide" : (i % 4 == 2 ? " imp" : ""), i, styles[i % 7], i);
	}
	html += "</section><section style='font-size: 30px'>";
	for (int i = 280; i < 320; i++) {
		html += vformat("<div class='card' id='c%d' style='%s'>%d</div>", i, styles[i % 7], i);
	}
	html += "</section>";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("c0"), "style", "left: 11px; width: var(--w)"); });
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("c28"), STATE_HOVER, true); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("c0"), "style", "left: 10px; width: var(--w)"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("c56"), "style", ""); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("c84"), "class", "card wide"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get(d.get_element_by_id("c1")).parent, "style", "font-size: 9px"); });
	check_page("same style attributes", html, css, edits);

	Rig on(html, css, true);
	Rig off(html, css, false);
	on.update(true);
	off.update(true);
	const int pseudo = 320; // (every ::before has a style of its own)
	CHECK_MESSAGE((on.result.styles.live_count() - pseudo) * 4 < off.result.styles.live_count() - pseudo, vformat("%d styles with sharing, %d without", on.result.styles.live_count(), off.result.styles.live_count()));
	CHECK(on.dom.get(on.dom.get_element_by_id("c84")).style_index == on.dom.get(on.dom.get_element_by_id("c112")).style_index);
	// A script's write to one of them leaves the others as they were.
	for (int i = 0; i < 4; i++) {
		for (Rig *r : { &on, &off }) {
			r->engine.set_inline_property(r->dom, r->dom.get_element_by_id("c84"), "left", vformat("%dpx", 100 + i));
			r->engine.set_inline_property(r->dom, r->dom.get_element_by_id("c85"), "width", vformat("%dpx", 50 + i));
			r->update();
		}
		const String diff = compare_rigs(on, off);
		CHECK_MESSAGE(diff.is_empty(), vformat("after write %d: %s", i, diff));
	}
}

TEST_CASE("[HtmlUI][StyleSharing] style attributes that are nearly the same text do not share a style") {
	// The last two differ in two neighboring characters that String::hash64() alone gives the same value.
	const char *styles[] = { "orphans:2;widows:2", "orphans:2;widows:3", "orphans:3;widows:2", "orphans:3;widows:3", "flex-grow:0.46", "flex-grow:0.47", "flex-grow:0.48", "--p:1Az;color:red", "--p:2 z;color:red" };
	String html;
	for (int i = 0; i < 90; i++) {
		html += vformat("<p id='p%d' style='%s'>x</p>", i, styles[i % 9]);
	}
	REQUIRE(String(styles[7]).hash64() == String(styles[8]).hash64());
	check_page("nearly the same", html, "p::before { content: var(--p); }");
	Rig rig(html, "", true);
	rig.update(true);
	const StringName p("--p");
	auto style = [&](int p_i) -> const ComputedStyle & { return rig.result.styles[rig.dom.get(rig.dom.get_element_by_id("p" + itos(p_i))).style_index]; };
	for (int i = 18; i < 90; i++) {
		CHECK(style(i).inherited_text().orphans == style(i % 9).inherited_text().orphans);
		CHECK(style(i).inherited_text().widows == style(i % 9).inherited_text().widows);
		CHECK(style(i).flex_grow == style(i % 9).flex_grow);
		CHECK(StyleEngine::get_property_value_text(style(i), p) == StyleEngine::get_property_value_text(style(i % 9), p));
	}
	CHECK(StyleEngine::get_property_value_text(style(7), p) != StyleEngine::get_property_value_text(style(8), p));
}

TEST_CASE("[HtmlUI][StyleSharing] ancestors that differ keep cousins apart") {
	const String css = ".dark .x { color: #000001; } .light .x { color: #ffffff; } .box > .x { width: 3px; } .hov:hover .x { height: 4px; } .x { margin-left: 1px; } [data-theme=a] .x { opacity: 0.4; } :lang(fr) .x { padding-left: 6px; } .x:dir(rtl) { margin-top: 2px; }";
	String html;
	const char *themes[] = { "dark", "light", "dark box", "mid", "light" };
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='%s' id='g%d'%s%s><p><span class='x'>a</span><span class='x'>b</span></p></div>", themes[i % 5], i, i % 3 == 0 ? " data-theme='a'" : "", i % 7 == 0 ? " lang='fr'" : "");
	}
	html += "<div class='hov' id='hv'><span class='x'>h</span></div>";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("g3"), "class", "light"); });
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("hv"), STATE_HOVER, true); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("g5"), "dir", "rtl"); d.set_attribute(d.get_element_by_id("g6"), "lang", "fr"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("g8"), "data-theme", "b"); });
	const StyleEngine::SharingStats s = check_page("cousins", html, css, edits);
	CHECK_MESSAGE(s.shared > 30, "cousins with equal ancestry share, shared ", (int)s.shared);
}

TEST_CASE("[HtmlUI][StyleSharing] id selectors, attr() content and pseudo-elements") {
	check_page("id", "<div><p id='a'>1</p><p id='b'>2</p><p id='c'>3</p><p>4</p></div>", "#b { color: #0000ff; } p { width: 5px; } #a + p { height: 2px; }");
	check_page("attr", "<div><p data-t='one'>1</p><p data-t='two'>2</p><p data-t='one'>3</p></div>", "p { content: attr(data-t); width: 3px; } p::before { content: attr(data-t); color: red; }");
	check_page("pseudo", "<ul><li class='r'>1</li><li class='r'>2</li><li class='r k'>3</li></ul>", "li::marker { color: #333; } .r::before { content: 'x'; width: 2px; } .k::after { content: 'y'; }");
}

TEST_CASE("[HtmlUI][StyleSharing] form state: disabled, checked, link, placeholder, text content") {
	const String css = "input:disabled { opacity: 0.3; } input:enabled { opacity: 0.9; } :checked + span { color: #00ff00; } a:link { color: #0000ee; } input:placeholder-shown { width: 7px; } textarea:placeholder-shown { height: 8px; } div:empty { margin-left: 2px; }";
	String html = "<div>";
	for (int i = 0; i < 30; i++) {
		html += vformat("<input id='i%d'%s%s%s><a id='a%d'%s>l</a><textarea id='t%d' placeholder='p'>%s</textarea><div id='e%d'>%s</div>", i, i % 3 == 0 ? " disabled" : "", i % 4 == 0 ? " placeholder='h'" : "", i % 5 == 0 ? " value='v'" : "", i, i % 2 == 0 ? " href='#'" : "", i, i % 6 == 0 ? "text" : "", i, i % 2 ? "x" : "");
	}
	html += "</div>";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("i1"), "disabled", ""); });
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("i2"), STATE_CHECKED, true); });
	edits.push_back([](Dom &d) { d.set_text_content(d.get_element_by_id("t1"), "typed"); });
	edits.push_back([](Dom &d) { d.set_text_content(d.get_element_by_id("e0"), "now not empty"); });
	check_page("forms", html, css, edits);
}

// Presentational attributes (bgcolor, align, border, cellpadding, body link...) are cascade input no selector reads, and a
// table's or the body's reach the cells and anchors below: elements that differ only in them must not share.
TEST_CASE("[HtmlUI][StyleSharing] presentational attributes keep otherwise alike elements apart") {
	String html = "<table id='t1' border='1' cellpadding='9'>";
	for (int r = 0; r < 12; r++) {
		html += vformat("<tr><td id='a%d'%s>x</td><td>y</td></tr>", r, r % 4 == 1 ? " bgcolor='red'" : "");
	}
	html += "</table><table id='t2'><tr><td id='b0'>x</td></tr></table><table id='t3' cellpadding='3' rules='all'><tr><td id='c0'>x</td></tr></table>";
	for (int i = 0; i < 12; i++) {
		html += vformat("<a href='#' id='l%d'%s>link</a><div id='d%d'%s>d</div>", i, i % 5 == 2 ? " bgcolor='blue'" : "", i, i % 3 == 0 ? " align='center'" : "");
	}
	const String css = "td { color: #123456; } a { margin-left: 1px; } div { margin-top: 2px; }";
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("t1"), "cellpadding", "2"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("t1"), "border", "0"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_body(), "link", "green"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("a3"), "bgcolor", "red"); });
	edits.push_back([](Dom &d) { d.remove_attribute(d.get_element_by_id("a1"), "bgcolor"); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("d1"), "align", "right"); });
	const StyleEngine::SharingStats s = check_page("presentational attributes", html, css, edits);
	CHECK_MESSAGE(s.shared > 20, "alike cells and anchors still share, shared ", (int)s.shared);
}

// :nth-child() and :nth-last-child() read a position cache that the Dom keeps; it must follow every change of the tree.
TEST_CASE("[HtmlUI][StyleSharing] the sibling position cache follows the document") {
	Dom dom;
	html_parse_document("<html><body><ul id='u'><li id='a'>1</li>text<li id='b'>2</li><!-- c --><li id='c'>3</li><li id='d'>4</li></ul><ol id='o'><li id='e'>5</li></ol></body></html>", dom);
	SelectorList list;
	Vector<String> selectors;
	selectors.push_back(":nth-child(1)");
	selectors.push_back(":nth-child(2)");
	selectors.push_back(":nth-child(odd)");
	selectors.push_back(":nth-child(3n+2)");
	selectors.push_back(":nth-last-child(1)");
	selectors.push_back(":nth-last-child(2)");
	selectors.push_back(":nth-last-child(even)");
	auto check = [&](const String &p_when) {
		for (const String &sel : selectors) {
			SelectorList l;
			REQUIRE(css_parse_selector_list(sel, l));
			for (uint32_t i = 0; i < dom.size(); i++) {
				if (!dom.is_alive(i) || dom.get(i).type != NODE_ELEMENT || dom.get(i).parent == INVALID_NODE) {
					continue;
				}
				// The reference: count the element siblings by hand.
				int from_start = 1, from_end = 1;
				for (NodeId n = dom.get(i).prev_sibling; n != INVALID_NODE; n = dom.get(n).prev_sibling) {
					from_start += dom.get(n).type == NODE_ELEMENT ? 1 : 0;
				}
				for (NodeId n = dom.get(i).next_sibling; n != INVALID_NODE; n = dom.get(n).next_sibling) {
					from_end += dom.get(n).type == NODE_ELEMENT ? 1 : 0;
				}
				const bool last = sel.begins_with(":nth-last");
				const int pos = last ? from_end : from_start;
				bool expected = false;
				if (sel.contains("(1)")) {
					expected = pos == 1;
				} else if (sel.contains("(2)")) {
					expected = pos == 2;
				} else if (sel.contains("odd")) {
					expected = pos % 2 == 1;
				} else if (sel.contains("even")) {
					expected = pos % 2 == 0;
				} else {
					expected = pos >= 2 && (pos - 2) % 3 == 0;
				}
				CHECK_MESSAGE(css_selector_list_matches(l, dom, i) == expected, p_when, ": ", sel, " on node ", (int)i);
			}
		}
	};
	check("parsed");
	const NodeId u = dom.get_element_by_id("u");
	NodeId n = dom.create_element("li");
	dom.set_attribute(n, "id", "n");
	dom.insert_before(u, n, dom.get_element_by_id("b"));
	check("inserted");
	dom.remove_child(dom.get_element_by_id("c"));
	check("removed");
	dom.set_text_content(dom.get_element_by_id("d"), "x");
	check("text changed");
	dom.destroy_subtree(dom.get_element_by_id("a"));
	check("destroyed");
}

// ---- Fuzz: random documents, random stylesheets, random edits. ----

static const char *FZ_TAGS[] = { "div", "span", "li", "p" };
static const char *FZ_CLASSES[] = { "a", "b", "c", "d" };

static String fz_class_list(RandomPCG &p_rng) {
	String c;
	const int n = p_rng.rand() % 3;
	for (int i = 0; i < n; i++) {
		c += String(i ? " " : "") + FZ_CLASSES[p_rng.rand() % 4];
	}
	return c;
}

static String fz_element(RandomPCG &p_rng, int p_depth, int &r_id, const Vector<String> &p_templates) {
	const char *tag = FZ_TAGS[p_rng.rand() % 4];
	String h = vformat("<%s", tag);
	if (p_rng.rand() % 3) {
		h += vformat(" class='%s'", fz_class_list(p_rng));
	}
	if (p_rng.rand() % 3 == 0) {
		h += vformat(" data-k='%d'", p_rng.rand() % 3);
	}
	if (p_rng.rand() % 4 == 0) {
		h += vformat(" id='i%d'", r_id);
	}
	if (p_rng.rand() % 23 == 0) {
		h += " lang='fr'";
	}
	r_id++;
	h += ">";
	if (p_depth < 4) {
		const int kids = p_rng.rand() % (p_depth == 0 ? 8 : 4);
		for (int i = 0; i < kids; i++) {
			if (!p_templates.is_empty() && p_rng.rand() % 3 == 0) {
				h += p_templates[p_rng.rand() % p_templates.size()]; // A repeated row: the case sharing is for.
			} else {
				h += fz_element(p_rng, p_depth + 1, r_id, p_templates);
			}
		}
	}
	if (p_rng.rand() % 4 == 0) {
		h += "t";
	}
	h += vformat("</%s>", tag);
	return h;
}

static String fz_compound(RandomPCG &p_rng) {
	static const char *simple[] = {
		".a", ".b", ".c", ".d", "span", "div", "li", "p", ".a.b", "span.c", "[data-k]", "[data-k='1']", "[data-k^='2']", "[data-k='0']",
		".a:first-child", ".b:last-child", ".c:nth-child(2n+1)", ".a:nth-child(2)", "li:nth-of-type(odd)", ":nth-last-child(2)", ".b:empty",
		":not(.a)", ".c:only-child", ".a:hover", ".b:is(.c, :first-child)", ":nth-child(2 of .a)", "#i3", "#i7", "p:first-of-type",
		".d:not(:nth-child(3))", ":where(.a, .b)", "*", ":lang(fr)", ".a:focus-within", ".c:last-of-type", "li:nth-last-of-type(2)"
	};
	return simple[p_rng.rand() % (sizeof(simple) / sizeof(simple[0]))];
}

static String fz_css(RandomPCG &p_rng) {
	static const char *combs[] = { " ", " > ", " + ", " ~ " };
	String css = ":root { --x: 1px; } .a { --y: 7px; }\n";
	const int rules = 6 + p_rng.rand() % 14;
	for (int i = 0; i < rules; i++) {
		String sel = fz_compound(p_rng);
		const int parts = p_rng.rand() % 3;
		for (int k = 0; k < parts; k++) {
			sel = fz_compound(p_rng) + combs[p_rng.rand() % 4] + sel;
		}
		String decl;
		switch (p_rng.rand() % 10) {
			case 8:
				decl = p_rng.rand() % 2 ? "vertical-align: inherit" : "margin-left: inherit";
				break;
			case 9:
				decl = p_rng.rand() % 2 ? "width: inherit" : "display: inherit";
				break;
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
				decl = vformat("--x: %dpx", p_rng.rand() % 30);
				break;
			case 4:
				decl = "height: var(--x, 3px)";
				break;
			case 5:
				decl = vformat("font-size: %dpx", 8 + p_rng.rand() % 20);
				break;
			case 6:
				decl = vformat("padding-left: %dem", p_rng.rand() % 4);
				break;
			default:
				decl = vformat("opacity: 0.%d%s", p_rng.rand() % 10, p_rng.rand() % 5 == 0 ? " !important" : "");
				break;
		}
		css += vformat("%s { %s }\n", sel, decl);
	}
	return css;
}

static void fz_edit(RandomPCG &p_rng, Rig &p_a, Rig &p_b) {
	// Both documents are the same, node for node, so the same ids are valid in both.
	Vector<NodeId> els;
	for (uint32_t i = 0; i < p_a.dom.size(); i++) {
		if (p_a.dom.is_alive(i) && p_a.dom.get(i).type == NODE_ELEMENT) {
			const StringName tag = p_a.dom.get(i).tag;
			if (tag != "html" && tag != "body" && tag != "head") {
				els.push_back(i);
			}
		}
	}
	if (els.is_empty()) {
		return;
	}
	const NodeId n = els[p_rng.rand() % els.size()];
	const int kind = p_rng.rand() % 9;
	const String cls = fz_class_list(p_rng);
	const int v = p_rng.rand() % 3;
	const int pos = int(p_rng.rand() % 12); // % 4 and % 3 below; rand() is a uint32_t, which as an int could be negative.
	for (Rig *r : { &p_a, &p_b }) {
		Dom &d = r->dom;
		switch (kind) {
			case 0:
				d.set_attribute(n, "class", cls);
				break;
			case 1:
				d.set_attribute(n, "data-k", itos(v));
				break;
			case 2:
				d.set_state(n, STATE_HOVER, !(d.get(n).state & STATE_HOVER));
				break;
			case 3:
				d.set_attribute(n, "style", v == 0 ? "" : vformat("--x: %dpx; color: #0%d0", 5 + v, v));
				break;
			case 4: {
				if (d.get(n).parent != INVALID_NODE && els.size() > 6) {
					d.destroy_subtree(n);
				}
				break;
			}
			case 5: {
				NodeId c = d.create_element(FZ_TAGS[pos % 4]);
				d.set_attribute(c, "class", cls);
				NodeId before = d.get(n).first_child;
				for (int k = 0; k < pos % 3 && before != INVALID_NODE; k++) {
					before = d.get(before).next_sibling;
				}
				d.insert_before(n, c, before);
				break;
			}
			case 6:
				d.set_state(n, STATE_FOCUS_WITHIN, !(d.get(n).state & STATE_FOCUS_WITHIN));
				break;
			case 7:
				d.set_text_content(n, v == 0 ? "" : "z");
				break;
			default:
				d.set_attribute(n, "lang", v == 0 ? "fr" : "en");
				break;
		}
	}
}

TEST_CASE("[HtmlUI][StyleSharing] random pages and edits style the same with sharing on and off") {
	uint32_t shared_total = 0;
	const int pages = 120;
	for (int page = 0; page < pages; page++) {
		RandomPCG rng(1000 + page);
		Vector<String> templates;
		int id = 0;
		for (int t = 0; t < 3; t++) {
			templates.push_back(fz_element(rng, 2, id, Vector<String>()));
		}
		const String html = fz_element(rng, 0, id, templates) + fz_element(rng, 0, id, templates);
		const String css = fz_css(rng);
		Rig on(html, css, true);
		Rig off(html, css, false);
		on.engine.reset_sharing_stats();
		on.update(true);
		off.update(true);
		shared_total += on.engine.get_sharing_stats().shared;
		String diff = compare_rigs(on, off);
		REQUIRE_MESSAGE(diff.is_empty(), "page ", page, ": ", diff, "\nhtml: ", html, "\ncss: ", css);
		for (int e = 0; e < 8; e++) {
			fz_edit(rng, on, off);
			on.update();
			off.update();
			diff = compare_rigs(on, off);
			REQUIRE_MESSAGE(diff.is_empty(), "page ", page, " edit ", e, ": ", diff, "\nhtml: ", html, "\ncss: ", css);
		}
	}
	CHECK_MESSAGE(shared_total > 500, "the fuzzer should hit sharing often enough to mean something, shared ", (int)shared_total);
}

} // namespace TestHtmlUIStyleSharing
