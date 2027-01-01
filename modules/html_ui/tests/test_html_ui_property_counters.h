/**************************************************************************/
/*  test_html_ui_property_counters.h                                      */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// @property (registered custom properties: typed, validated, inheriting or not, animated) and CSS counters (counter-reset,
// counter-increment, counter-set, counter(), counters(), list item numbering and counter styles).

namespace TestHtmlUIPropertyCounters {

using namespace HtmlUI;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	Page(const String &p_html, const String &p_css) {
		html_parse_document(p_html, dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		engine.update(dom, result, true);
	}
	NodeId id(const String &p_id) { return dom.get_element_by_id(StringName(p_id)); }
	const ComputedStyle &style(const String &p_id) {
		const ComputedStyle *s = result.get(dom, id(p_id));
		REQUIRE(s != nullptr);
		return *s;
	}
	// The computed value of a property (custom ones too) as getComputedStyle shows it.
	String computed(const String &p_id, const String &p_prop) {
		return engine.get_computed_value_text(dom, result, id(p_id), StringName(p_prop));
	}
	// What the view does in a frame: advance the animations, then restyle what they changed.
	void tick(double p_time) {
		engine.animate(dom, result, p_time);
		engine.update(dom, result);
	}
	void set_class(const String &p_id, const String &p_class) {
		dom.set_attribute(id(p_id), StringName("class"), p_class);
		engine.update(dom, result);
	}
};

static CssTokenList toks(const String &p_text) {
	CssTokenList t;
	css_tokenize(p_text, t);
	while (!t.is_empty() && (t[t.size() - 1].type == CSS_TOKEN_EOF || t[t.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		t.remove_at(t.size() - 1);
	}
	return t;
}

// ---- @property ----

TEST_CASE("[HtmlUI][Property] a registered length is computed to px, and inherits as px") {
	Page p("<div id=a><div id=b></div></div>",
			"@property --w { syntax: '<length>'; inherits: true; initial-value: 7px }"
			"#a { font-size: 20px; --w: 2em; --plain: 2em } #b { font-size: 10px }");
	CHECK(p.computed("a", "--w") == "40px");
	CHECK(p.computed("b", "--w") == "40px"); // The child inherits the computed value, not 2em of its own font.
	CHECK(p.computed("b", "--plain") == "2em"); // An unregistered one stays text.
	CHECK(p.computed("a", "font-size") == "20px");
}

TEST_CASE("[HtmlUI][Property] a registered length drives a width through var()") {
	Page p("<div id=a></div><div id=b></div>",
			"@property --w { syntax: '<length>'; inherits: false; initial-value: 30px }"
			"#a { width: var(--w) } #b { --w: calc(10px + 5px); width: var(--w) }");
	CHECK_NEAR(p.style("a").width.px, 30.0); // The initial value.
	CHECK_NEAR(p.style("b").width.px, 15.0);
	CHECK(p.computed("b", "--w") == "15px");
}

TEST_CASE("[HtmlUI][Property] a value that does not match the syntax falls back to the initial value") {
	Page p("<div id=a></div><div id=b></div>",
			"@property --w { syntax: '<length>'; inherits: false; initial-value: 30px }"
			"#a { --w: red; width: var(--w) } #b { --w: 5; width: var(--w) }");
	CHECK(p.computed("a", "--w") == "30px");
	CHECK_NEAR(p.style("a").width.px, 30.0);
	CHECK(p.computed("b", "--w") == "30px"); // A bare 5 is no <length>.
	Page u("<div id=a></div>", "#a { --w: red; width: var(--w, 12px) }");
	CHECK(u.computed("a", "--w") == "red"); // Unregistered: anything goes.
}

TEST_CASE("[HtmlUI][Property] inherits decides whether a child sees the parent's value") {
	Page p("<div id=a><div id=b><div id=c></div></div></div>",
			"@property --keep { syntax: '<number>'; inherits: true; initial-value: 1 }"
			"@property --drop { syntax: '<number>'; inherits: false; initial-value: 2 }"
			"#a { --keep: 10; --drop: 20 }");
	CHECK(p.computed("a", "--keep") == "10");
	CHECK(p.computed("b", "--keep") == "10");
	CHECK(p.computed("c", "--keep") == "10");
	CHECK(p.computed("a", "--drop") == "20");
	CHECK(p.computed("b", "--drop") == "2"); // Back to the initial value.
	CHECK(p.computed("c", "--drop") == "2");
}

TEST_CASE("[HtmlUI][Property] registrations that Chrome ignores") {
	// Each of these is invalid, so --x stays an ordinary custom property that keeps its text.
	const char *bad[] = {
		"@property --x { syntax: '<length>'; initial-value: 1px }", // no inherits
		"@property --x { inherits: false; initial-value: 1px }", // no syntax
		"@property --x { syntax: '<length>'; inherits: false }", // no initial-value for a typed syntax
		"@property --x { syntax: '<length>'; inherits: false; initial-value: red }", // initial-value does not match
		"@property --x { syntax: '<length>'; inherits: false; initial-value: 1em }", // not computationally independent
		"@property --x { syntax: '<length>'; inherits: false; initial-value: var(--y) }",
		"@property --x { syntax: '<lengthy>'; inherits: false; initial-value: 1px }", // unknown data type
		"@property --x { syntax: 'length'; inherits: false; initial-value: 1px }", // an ident, so `1px` does not match
		"@property --x { syntax: '<length> |'; inherits: false; initial-value: 1px }",
		"@property --x { syntax: '<transform-list>+'; inherits: false; initial-value: none }",
		"@property --x { syntax: <length>; inherits: false; initial-value: 1px }", // not a string
		"@property --x { syntax: '<length>'; inherits: maybe; initial-value: 1px }",
		"@property --x { syntax: 'inherit'; inherits: false; initial-value: inherit }", // a CSS-wide keyword
	};
	for (const char *rule : bad) {
		Page p("<div id=a></div>", String(rule) + " #a { --x: 3em }");
		CHECK_MESSAGE(p.computed("a", "--x") == "3em", rule);
	}
	// And these are fine. A universal syntax needs no initial value (the property then has none until it is declared).
	{
		Page p("<div id=a></div>", "@property --x { syntax: '*'; inherits: false } #a { --x: 3em }");
		CHECK(p.computed("a", "--x") == "3em");
	}
	const char *good[] = {
		"@property --x { syntax: '*'; inherits: true; initial-value: whatever }",
		"@property --x { syntax: ' <length> | <percentage> '; inherits: false; initial-value: 10% }",
		"@property --x { syntax: '<length>#'; inherits: false; initial-value: 1px, 2px }",
		"@property --x { syntax: 'auto | <length>+'; inherits: false; initial-value: auto }",
		"@property --x { syntax: '<color>'; inherits: false; initial-value: #ff0000 }",
		"@property --x { syntax: '<transform-list>'; inherits: false; initial-value: translateX(10px) }",
	};
	for (const char *rule : good) {
		Page p("<div id=a></div>", String(rule));
		CHECK_MESSAGE(p.computed("a", "--x") != "", rule);
	}
}

TEST_CASE("[HtmlUI][Property] syntax alternatives and multipliers compute their values") {
	Page p("<div id=a></div>",
			"@property --len { syntax: '<length>#'; inherits: false; initial-value: 1px }"
			"@property --lp { syntax: '<length-percentage>'; inherits: false; initial-value: 0px }"
			"@property --col { syntax: '<color>'; inherits: false; initial-value: black }"
			"@property --ang { syntax: '<angle>'; inherits: false; initial-value: 0deg }"
			"@property --tim { syntax: '<time>'; inherits: false; initial-value: 0s }"
			"@property --int { syntax: '<integer>'; inherits: false; initial-value: 0 }"
			"@property --kw { syntax: 'auto | none | <number>+'; inherits: false; initial-value: auto }"
			"@property --pct { syntax: '<percentage>'; inherits: false; initial-value: 0% }"
			"@property --tr { syntax: '<transform-function>'; inherits: false; initial-value: rotate(5deg) }"
			"#a { --len: 1in, 12pt, 3px; --lp: calc(10px + 50%); --col: red; --ang: 0.25turn; --tim: 500ms; --int: calc(2 + 3);"
			" --kw: 1 2 3; --pct: 40%; --tr: translateX(10px) }");
	CHECK(p.computed("a", "--len") == "96px, 16px, 3px");
	CHECK(p.computed("a", "--lp") == "calc(10px + 50%)");
	CHECK(p.computed("a", "--col") == "rgb(255, 0, 0)");
	CHECK(p.computed("a", "--ang") == "90deg");
	CHECK(p.computed("a", "--tim") == "0.5s");
	CHECK(p.computed("a", "--int") == "5");
	CHECK(p.computed("a", "--kw") == "1 2 3");
	CHECK(p.computed("a", "--pct") == "40%");
	CHECK(p.computed("a", "--tr") == "translateX(10px)");
	Page q("<div id=a></div>",
			"@property --kw { syntax: 'auto | <number>+'; inherits: false; initial-value: auto }"
			"@property --a { syntax: '<angle>'; inherits: false; initial-value: 0deg }"
			"@property --i { syntax: '<integer>'; inherits: false; initial-value: 4 }"
			"#a { --kw: 1, 2; --a: 30; --i: 1.5 }");
	CHECK(q.computed("a", "--kw") == "auto"); // Commas are not a space separated list.
	CHECK(q.computed("a", "--a") == "0deg"); // A unitless 30 is no angle.
	CHECK(q.computed("a", "--i") == "4");
}

TEST_CASE("[HtmlUI][Property] currentcolor stays a keyword and var() reads computed colours") {
	Page p("<div id=a><span id=b></span></div>",
			"@property --c { syntax: '<color>'; inherits: true; initial-value: blue }"
			"#a { color: #00ff00; --c: currentcolor } #b { color: #ff0000; background-color: var(--c) }");
	CHECK(p.computed("a", "--c") == "currentcolor");
	// It inherits as the keyword and resolves against the element that uses it.
	CHECK(p.style("b").background_color == Color(1, 0, 0));
	Page q("<div id=a></div>", "@property --c { syntax: '<color>'; inherits: false; initial-value: blue } #a { background-color: var(--c) }");
	CHECK(q.style("a").background_color == Color(0, 0, 1));
}

TEST_CASE("[HtmlUI][Property] currentcolor is a valid initial value of a <color> and stays the keyword, as in Chrome 159") {
	Page p("<div id=a><span id=b></span></div>",
			"@property --at { syntax: '<color>'; inherits: false; initial-value: currentcolor }"
			"@property --atm { syntax: '<color>'; inherits: false; initial-value: color-mix(in srgb, currentcolor 50%, white) }"
			"@property --ati { syntax: '<color> | <length>'; inherits: true; initial-value: CurrentColor }"
			"#a { color: #ff0000 } #b { color: #0000ff; background-color: var(--at); border-top-color: var(--atm) }");
	CHECK(p.computed("a", "--at") == "currentcolor");
	CHECK(p.computed("b", "--at") == "currentcolor");
	CHECK(p.computed("b", "--ati") == "currentcolor");
	// A mix that reads currentcolor is kept, written as Chrome writes it: the even split left out, the white as rgb().
	CHECK(p.computed("b", "--atm") == "color-mix(in srgb, currentcolor, rgb(255, 255, 255))");
	CHECK(p.style("b").border_color[0] == Color(0.5, 0.5, 1));
	// The keyword resolves where the property is used: the element's own colour, not the one the initial value was read on.
	CHECK(p.style("b").background_color == Color(0, 0, 1));
	// What else still is not computationally independent.
	Page q("<div id=a></div>", "@property --x { syntax: '<color>'; inherits: false; initial-value: var(--y) } #a { --x: 3 }");
	CHECK(q.computed("a", "--x") == "3");
}

TEST_CASE("[HtmlUI][Property] a transition of a registered angle interpolates, an unregistered one does not") {
	const String css =
			"@property --a { syntax: '<angle>'; inherits: false; initial-value: 0deg }"
			"#a { --a: 0deg; --u: 0deg; transition: --a 1s linear, --u 1s linear }"
			"#a.on { --a: 90deg; --u: 90deg }";
	Page p("<div id=a></div>", css);
	p.tick(0.0);
	p.set_class("a", "on");
	CHECK(p.computed("a", "--a") == "0deg");
	p.tick(0.25);
	CHECK(p.computed("a", "--a") == "22.5deg");
	p.tick(0.5);
	CHECK(p.computed("a", "--a") == "45deg");
	p.tick(0.75);
	CHECK(p.computed("a", "--a") == "67.5deg");
	CHECK(p.computed("a", "--u") == "90deg"); // Not registered: no transition, it simply changed.
	p.tick(0.9);
	CHECK(p.computed("a", "--a") == "81deg");
	p.tick(1.5);
	CHECK(p.computed("a", "--a") == "90deg");
	const Vector<StyleEvent> ev = p.engine.take_events();
	REQUIRE(ev.size() == 1);
	CHECK(ev[0].type == StringName("transitionend"));
	CHECK(ev[0].name == StringName("--a"));
}

TEST_CASE("[HtmlUI][Property] a transition of a registered colour reaches what var() feeds") {
	Page p("<div id=a><div id=b></div></div>",
			"@property --c { syntax: '<color>'; inherits: true; initial-value: #000000 }"
			"@property --w { syntax: '<length>'; inherits: false; initial-value: 100px }"
			"#a { --c: #000000; --w: 100px; background-color: var(--c); width: var(--w); transition: all 1s linear }"
			"#a.on { --c: #ffffff; --w: 200px } #b { background-color: var(--c) }");
	p.tick(0.0);
	p.set_class("a", "on");
	p.tick(0.5);
	CHECK_NEAR(p.style("a").width.px, 150.0);
	CHECK_NEAR(p.style("a").background_color.r, 0.5);
	CHECK_NEAR(p.style("b").background_color.g, 0.5); // The child inherits the animated colour.
	CHECK(p.computed("a", "--w") == "150px");
	p.tick(1.0);
	CHECK_NEAR(p.style("a").width.px, 200.0);
	CHECK_NEAR(p.style("b").background_color.r, 1.0);
	// Reversing starts from where the value is.
	p.tick(1.5);
	p.set_class("a", "");
	p.tick(1.5);
	CHECK_NEAR(p.style("a").width.px, 200.0);
	p.tick(2.0);
	CHECK_NEAR(p.style("a").width.px, 150.0);
}

TEST_CASE("[HtmlUI][Property] a keyframe animation of a registered angle spins a gradient") {
	Page p("<div id=a></div>",
			"@property --angle { syntax: '<angle>'; inherits: false; initial-value: 0deg }"
			"@keyframes spin { from { --angle: 0deg } to { --angle: 360deg } }"
			"#a { background-image: linear-gradient(var(--angle), red, blue); animation: spin 2s linear infinite }");
	p.tick(0.0);
	CHECK(p.computed("a", "--angle") == "0deg");
	p.tick(0.5);
	CHECK(p.computed("a", "--angle") == "90deg");
	CHECK_MESSAGE(p.computed("a", "background-image").contains("90deg"), p.computed("a", "background-image"));
	p.tick(1.5);
	CHECK(p.computed("a", "--angle") == "270deg");
	CHECK_MESSAGE(p.computed("a", "background-image").contains("270deg"), p.computed("a", "background-image"));
	p.tick(2.5); // Looped.
	CHECK(p.computed("a", "--angle") == "90deg");
}

TEST_CASE("[HtmlUI][Property] an unregistered custom property in keyframes flips at 50%") {
	const String sheet = "@keyframes k { from { --u: 10px } to { --u: 30px } } #a { animation: k 1s linear forwards; width: var(--u) }";
	Page p("<div id=a></div>", sheet);
	p.tick(0.0);
	p.tick(0.4);
	CHECK(p.computed("a", "--u") == "10px");
	CHECK_NEAR(p.style("a").width.px, 10.0);
	p.tick(0.6);
	CHECK(p.computed("a", "--u") == "30px");
	CHECK_NEAR(p.style("a").width.px, 30.0);
	// The same keyframes on a registered <length> are smooth.
	Page q("<div id=a></div>", "@property --u { syntax: '<length>'; inherits: false; initial-value: 0px }" + sheet);
	q.tick(0.0);
	q.tick(0.4);
	CHECK(q.computed("a", "--u") == "18px");
	CHECK_NEAR(q.style("a").width.px, 18.0);
	q.tick(0.6);
	CHECK(q.computed("a", "--u") == "22px");
}

TEST_CASE("[HtmlUI][Property] typed values interpolate by component and discretely otherwise") {
	CssSyntax lp, kw, list, num;
	REQUIRE(css_parse_syntax("<length-percentage>", lp));
	REQUIRE(css_parse_syntax("auto | <length>", kw));
	REQUIRE(css_parse_syntax("<number>+", list));
	REQUIRE(css_parse_syntax("<integer>", num));
	CssTokenList out;
	css_syntax_interpolate(lp, toks("10px"), toks("50%"), 0.5, Color(), out);
	CHECK(css_serialize_tokens(out) == "calc(5px + 25%)");
	css_syntax_interpolate(kw, toks("auto"), toks("10px"), 0.4, Color(), out);
	CHECK(css_serialize_tokens(out) == "auto");
	css_syntax_interpolate(kw, toks("auto"), toks("10px"), 0.6, Color(), out);
	CHECK(css_serialize_tokens(out) == "10px");
	css_syntax_interpolate(kw, toks("10px"), toks("30px"), 0.25, Color(), out);
	CHECK(css_serialize_tokens(out) == "15px");
	css_syntax_interpolate(list, toks("1 2 3"), toks("3 4 5"), 0.5, Color(), out);
	CHECK(css_serialize_tokens(out) == "2 3 4");
	css_syntax_interpolate(list, toks("1 2"), toks("3 4 5"), 0.25, Color(), out); // Different lengths: discrete.
	CHECK(css_serialize_tokens(out) == "1 2");
	css_syntax_interpolate(num, toks("1"), toks("4"), 0.5, Color(), out);
	CHECK(css_serialize_tokens(out) == "3"); // Integers round.
}

// ---- Counters ----

static String generated(HtmlView *p_view) {
	const LayoutTree &tree = p_view->get_layout_tree();
	String s;
	// In tree order: the boxes of an item an incremental layout built again have higher ids than the ones after it.
	LocalVector<BoxId> stack;
	stack.push_back(0);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &b = tree.boxes[id];
		if (b.type == BOX_TEXT && b.pseudo != PSEUDO_ELEMENT_NONE && !b.text.is_empty()) {
			const char *kind = b.pseudo == PSEUDO_ELEMENT_MARKER ? "m" : (b.pseudo == PSEUDO_ELEMENT_BEFORE ? "b" : "a");
			s += (s.is_empty() ? "" : "|") + String(kind) + ":" + (b.rare().marker_symbol.is_empty() ? b.text : b.rare().marker_symbol);
		}
		LocalVector<BoxId> kids;
		for (BoxId c = b.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	return s;
}

static HtmlView *make_view(const String &p_css, const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->add_stylesheet_string(p_css);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Counters] numbered headings with counter-reset and counter-increment") {
	HtmlView *v = make_view(
			"body { counter-reset: chapter } h1 { counter-increment: chapter; counter-reset: section }"
			"h2 { counter-increment: section } h1::before { content: counter(chapter) '. ' }"
			"h2::before { content: counter(chapter) '.' counter(section) ' ' }",
			"<body><h1>A</h1><h2>a</h2><h2>b</h2><h1>B</h1><h2>c</h2><h2>d</h2><h2>e</h2><h1>C</h1><h2>f</h2></body>");
	CHECK(generated(v) == "b:1. |b:1.1 |b:1.2 |b:2. |b:2.1 |b:2.2 |b:2.3 |b:3. |b:3.1 ");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] counters() nests, and a sibling's counter is replaced rather than nested") {
	HtmlView *v = make_view(
			"ol { counter-reset: item; list-style: none; padding: 0 } li { counter-increment: item } li::before { content: counters(item, '.') ' ' }",
			"<body><ol><li>a<ol><li>b</li><li>c<ol><li>d</li></ol></li></ol></li><li>e</li></ol><ol><li>f</li></ol></body>");
	CHECK(generated(v) == "b:1 |b:1.1 |b:1.2 |b:1.2.1 |b:2 |b:1 ");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] counter-set, negative steps, several counters and counter styles") {
	HtmlView *v = make_view(
			"#r { counter-reset: a 5 b } .s { counter-increment: a -2 b 3 } #t { counter-set: a 10 } "
			"span::before { content: counter(a) '/' counter(b) ' ' counter(a, upper-roman) ' ' counter(b, lower-alpha) ' ' counter(a, decimal-leading-zero) ';' }",
			"<body><div id=r><span class=s></span><span class=s></span><span id=t></span></div></body>");
	CHECK(generated(v) == "b:3/3 III c 03;|b:1/6 I f 01;|b:10/6 X f 10;");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] an ordered list numbers through the list-item counter") {
	HtmlView *v = make_view(String(), "<body><ol><li>a</li><li>b</li><li value=7>c</li><li>d</li></ol><ol start=5><li>e</li><li>f</li></ol>"
									  "<ol reversed><li>g</li><li>h</li><li>i</li></ol><ol reversed start=10><li>j</li><li>k</li></ol><ul><li>l</li></ul></body>");
	CHECK(generated(v) == "m:1. |m:2. |m:7. |m:8. |m:5. |m:6. |m:3. |m:2. |m:1. |m:10. |m:9. |m:" + String::chr(0x2022) + " ");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] list-style-type picks the counter style of a marker") {
	HtmlView *v = make_view(
			".lr { list-style-type: lower-roman } .ur { list-style-type: upper-roman } .la { list-style-type: lower-alpha } .ua { list-style-type: upper-alpha }"
			".dl { list-style-type: decimal-leading-zero } .lg { list-style-type: lower-greek } .none { list-style-type: none }",
			"<body><ol class=lr start=3><li>a</li><li>b</li><li>c</li><li>d</li></ol><ol class=ur start=9><li>a</li><li>b</li><li>c</li></ol>"
			"<ol class=la start=26><li>a</li><li>b</li></ol><ol class=ua start=0><li>a</li><li>b</li></ol><ol class=dl start=9><li>a</li><li>b</li></ol>"
			"<ol class=lg><li>a</li><li>b</li></ol><ol class=none><li>a</li></ol></body>");
	CHECK(generated(v) == "m:iii. |m:iv. |m:v. |m:vi. |m:IX. |m:X. |m:XI. |m:z. |m:aa. |m:0. |m:A. |m:09. |m:10. |m:" + String::chr(0x3B1) + ". |m:" + String::chr(0x3B2) + ". ");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] ::marker content, list-item in content and ::after") {
	HtmlView *v = make_view(
			"li::marker { content: counter(list-item) ') ' } .x li::marker { content: '>> ' } .y li::after { content: ' (' counter(list-item, upper-alpha) ')' }",
			"<body><ol><li>a</li><li>b</li></ol><ol class=x><li>c</li></ol><ol class=y><li>d</li><li>e</li></ol></body>");
	CHECK(generated(v) == "m:1) |m:2) |m:>> |m:1) |a: (A)|m:2) |a: (B)");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] display: none elements and their children count nothing") {
	HtmlView *v = make_view(
			"body { counter-reset: n } p { counter-increment: n } p::before { content: counter(n) ' ' } .hide { display: none }",
			"<body><p>a</p><p class=hide>b</p><div class=hide><p>c</p></div><p>d</p></body>");
	CHECK(generated(v) == "b:1 |b:2 ");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters] a changed document numbers again, and lists stay on the incremental path") {
	HtmlView *v = make_view(String(), "<body><div id=box style='display:flex;width:300px;height:200px'><ol id=l start=3><li id=a>a</li><li id=b>b</li><li id=c>c</li></ol></div></body>");
	CHECK(generated(v) == "m:3. |m:4. |m:5. ");
	const LayoutTree &tree = v->get_layout_tree();
	CHECK_FALSE(tree.counters_author);
	CHECK_FALSE(tree.counters_exotic);
	v->update_now();
	// A text edit inside an item is an incremental layout, and the markers are still those of the list.
	const uint32_t before = tree.incremental_layouts;
	v->get_element_by_id("b")->set_text_content("changed");
	v->update_now();
	CHECK(tree.incremental_layouts == before + 1);
	CHECK(generated(v) == "m:3. |m:4. |m:5. ");
	// An item added to the list changes the numbers after it.
	Ref<HtmlElement> list = v->get_element_by_id("l");
	list->set_inner_html("<li>p</li><li>q</li><li>r</li><li>s</li>");
	v->update_now();
	CHECK(generated(v) == "m:3. |m:4. |m:5. |m:6. ");
	memdelete(v);
}

// ---- A page with counters is laid out in part (task 745) ----

// The two pages' boxes as the layout dump writes them: empty when equal, else where they part.
static String counters_layout_difference(HtmlView *p_live, HtmlView *p_fresh) {
	const String a = JSON::stringify(p_live->dump_layout(), "", true);
	const String b = JSON::stringify(p_fresh->dump_layout(), "", true);
	if (a == b) {
		return String();
	}
	int at = 0;
	while (at < a.length() && at < b.length() && a[at] == b[at]) {
		at++;
	}
	const int from = MAX(0, at - 120);
	return vformat("the layouts differ at character %d:\n  live:  ...%s\n  fresh: ...%s", at, a.substr(from, 260), b.substr(from, 260));
}

static const char *ROWS_CSS = "#list { counter-reset: n } .row { height: 24px } .row::before { counter-increment: n; content: counter(n) '. ' } #after::before { content: 'end ' }";

static String rows_page(int p_rows, const String &p_after) {
	String h = "<body><div id=wrap><div id=list>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div class=row id=r%d><span id=t%d>row %d</span></div>", i, i, i);
	}
	return h + "</div>" + p_after + "</div></body>";
}

// What the last update did: whether it was a layout in part, and how many blocks it laid out.
struct Edit {
	bool partial = false;
	int64_t blocks = 0;
	bool full = false;
};

static Edit last_edit(HtmlView *p_view, uint32_t p_incremental_before, int64_t p_blocks_before) {
	const Dictionary s = p_view->get_update_stats();
	Edit e;
	e.partial = p_view->get_layout_tree().incremental_layouts > p_incremental_before;
	e.blocks = int64_t(s["blocks_laid_out_total"]) - p_blocks_before;
	e.full = bool(s["full_layout"]);
	return e;
}

// The page as it is, made again from nothing: the counters it must show.
static String fresh_difference(HtmlView *p_live, const String &p_css) {
	HtmlView *fresh = make_view(p_css, p_live->get_element_by_id("wrap")->get_outer_html().insert(0, "<body>") + "</body>");
	const String d = counters_layout_difference(p_live, fresh);
	const String live_text = generated(p_live);
	const String fresh_text = generated(fresh);
	memdelete(fresh);
	if (!d.is_empty()) {
		return d;
	}
	return live_text == fresh_text ? String() : vformat("counters differ: live %s, fresh %s", live_text, fresh_text);
}

#define EDIT_OF(m_view, m_code, m_edit) \
	const uint32_t inc_before_##m_edit = (m_view)->get_layout_tree().incremental_layouts; \
	const int64_t blocks_before_##m_edit = int64_t((m_view)->get_update_stats()["blocks_laid_out_total"]); \
	m_code; \
	(m_view)->update_now(); \
	const Edit m_edit = last_edit((m_view), inc_before_##m_edit, blocks_before_##m_edit); \
	(void)m_edit

TEST_CASE("[HtmlUI][Counters] a document with counters lays out in part, and fresh equals incremental") {
	HtmlView *v = make_view("p { counter-increment: n } p::before { content: counter(n) '. ' }", "<body><div id=wrap style='display:flex;flex-direction:column;width:300px;height:200px'><p id=a>a</p><p id=b>b</p><p id=c>c</p></div></body>");
	CHECK(generated(v) == "b:1. |b:2. |b:3. ");
	CHECK(v->get_layout_tree().counters_author);
	EDIT_OF(v, v->get_element_by_id("a")->set_text_content("changed"), text);
	CHECK(text.partial);
	CHECK(generated(v) == "b:1. |b:2. |b:3. ");
	CHECK(fresh_difference(v, "p { counter-increment: n } p::before { content: counter(n) '. ' }").is_empty());
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial] a text edit and an appended row lay out a few boxes, not the page") {
	for (const int rows : { 60, 600 }) {
		HtmlView *v = make_view(ROWS_CSS, rows_page(rows, "<p id=after>after</p>"));
		CHECK(v->get_layout_tree().counters_author);
		CHECK(generated(v).begins_with("b:1. |b:2. |b:3. "));
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("t5")->set_text_content(vformat("%d", 1000 + i)), text);
			CHECK_MESSAGE(text.partial, "a text edit, ", rows, " rows");
			CHECK_MESSAGE(text.blocks < 12, "a text edit laid out ", text.blocks, " blocks, ", rows, " rows");
			CHECK(fresh_difference(v, ROWS_CSS).is_empty());
		}
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, {
				Ref<HtmlElement> row = v->create_element("div");
				row->set_attribute("class", "row");
				row->set_text_content("added");
				v->get_element_by_id("list")->append_child(row); }, added);
			CHECK_MESSAGE(added.partial, "an appended row, ", rows, " rows");
			CHECK_MESSAGE(added.blocks < 12, "an appended row laid out ", added.blocks, " blocks, ", rows, " rows");
			CHECK(fresh_difference(v, ROWS_CSS).is_empty());
		}
		CHECK(generated(v).contains(vformat("b:%d. |a:", rows + 3)) == false);
		CHECK(generated(v).contains(vformat("b:%d. ", rows + 3)));
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Counters][Partial] a change that numbers what is after it is laid out as a fresh page is") {
	HtmlView *v = make_view(ROWS_CSS, rows_page(40, "<p id=after>after</p>"));
	// A row put in the middle: every row after it has another number.
	{
		EDIT_OF(v, {
			Ref<HtmlElement> row = v->create_element("div");
			row->set_attribute("class", "row");
			row->set_text_content("middle");
			v->get_element_by_id("list")->insert_before(row, v->get_element_by_id("r10")); }, middle);
		CHECK(generated(v).contains("b:11. "));
		CHECK(generated(v).contains("b:41. "));
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
	}
	// A row's own increment changes: the rows after it follow.
	{
		EDIT_OF(v, v->get_element_by_id("r20")->set_style("counter-increment", "n 5"), step);
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
	}
	// A row that goes, in the middle and at the end.
	{
		EDIT_OF(v, v->get_element_by_id("r30")->set_style("display", "none"), gone);
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
		EDIT_OF(v, v->get_element_by_id("r39")->set_style("display", "none"), last_gone);
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
		EDIT_OF(v, v->get_element_by_id("r39")->set_style("display", "block"), back);
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
	}
	// Two rows at once at the end.
	{
		EDIT_OF(v, {
			for (int i = 0; i < 2; i++) {
				Ref<HtmlElement> row = v->create_element("div");
				row->set_attribute("class", "row");
				row->set_text_content("two");
				v->get_element_by_id("list")->append_child(row);
			} }, two);
		CHECK(fresh_difference(v, ROWS_CSS).is_empty());
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial] something after the list that shows the counter follows it") {
	const String css = String(ROWS_CSS) + " #total::before { content: 'total ' counter(n) }";
	HtmlView *v = make_view(css, rows_page(30, "<p id=total>t</p>"));
	CHECK(generated(v).contains("b:total 30"));
	{
		EDIT_OF(v, {
			Ref<HtmlElement> row = v->create_element("div");
			row->set_attribute("class", "row");
			v->get_element_by_id("list")->append_child(row); }, added);
		CHECK(generated(v).contains("b:total 31"));
		CHECK(fresh_difference(v, css).is_empty());
	}
	// A reader that comes later in the page than the change, in an ::after of a parent, and a counter nobody reads.
	{
		const String css2 = css + " #list::after { content: 'at the end ' counter(n) }";
		HtmlView *w = make_view(css2, rows_page(30, "<p id=total>t</p>"));
		EDIT_OF(w, {
			Ref<HtmlElement> row = w->create_element("div");
			row->set_attribute("class", "row");
			w->get_element_by_id("list")->append_child(row); }, added2);
		CHECK(generated(w).contains("a:at the end 31"));
		CHECK(fresh_difference(w, css2).is_empty());
		memdelete(w);
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial] what is added after a list that grew in part reads the counter as it stands") {
	const String css = String(ROWS_CSS) + " #late::before { content: 'late ' counter(n) }";
	HtmlView *v = make_view(css, rows_page(30, ""));
	for (int i = 0; i < 2; i++) {
		EDIT_OF(v, {
			Ref<HtmlElement> row = v->create_element("div");
			row->set_attribute("class", "row");
			v->get_element_by_id("list")->append_child(row); }, added);
		CHECK(added.partial);
	}
	{
		Ref<HtmlElement> late = v->create_element("p");
		late->set_attribute("id", "late");
		late->set_text_content("later");
		EDIT_OF(v, v->get_element_by_id("wrap")->append_child(late), later);
		CHECK(generated(v).contains("b:late 32"));
		CHECK(fresh_difference(v, css).is_empty());
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial] nested counters, and a list on a page with counters, edited in part equal a fresh page") {
	const String css = "body { counter-reset: chapter } h1 { counter-increment: chapter; counter-reset: section } h2 { counter-increment: section } h1::before { content: counter(chapter) '. ' } h2::before { content: counter(chapter) '.' counter(section) ' ' }";
	String html = "<body><div id=wrap>";
	for (int c = 0; c < 6; c++) {
		html += vformat("<div class=chapter><h1 id=h%d>Chapter</h1>", c);
		for (int s = 0; s < 4; s++) {
			html += vformat("<h2 id=s%d_%d>Section</h2><ol id=o%d_%d><li>x</li><li>y</li></ol>", c, s, c, s);
		}
		html += "</div>";
	}
	html += "</div></body>";
	HtmlView *v = make_view(css, html);
	CHECK(generated(v).begins_with("b:1. |b:1.1 |m:1. |m:2. |b:1.2 "));
	{
		EDIT_OF(v, v->get_element_by_id("s2_1")->set_text_content("A longer title for the section"), text);
		CHECK(fresh_difference(v, css).is_empty());
	}
	{
		EDIT_OF(v, v->get_element_by_id("o3_2")->set_inner_html("<li>x</li><li>y</li><li>z</li>"), items);
		CHECK(fresh_difference(v, css).is_empty());
	}
	{
		EDIT_OF(v, v->get_element_by_id("h4")->set_text_content("Another chapter title"), title);
		CHECK(fresh_difference(v, css).is_empty());
	}
	{
		Ref<HtmlElement> h = v->create_element("h2");
		h->set_text_content("New section");
		EDIT_OF(v, v->get_element_by_id("s1_3")->get_parent()->append_child(h), section);
		CHECK(fresh_difference(v, css).is_empty());
	}
	memdelete(v);
}

// ---- A row that counts itself (task 630) ----

static const char *OWN_CSS = "#list { counter-reset: n } .row { height: 24px; counter-increment: n } .row::before { content: counter(n) '. ' }";

static Ref<HtmlElement> own_row(HtmlView *p_view, const String &p_text) {
	Ref<HtmlElement> row = p_view->create_element("div");
	row->set_attribute("class", "row");
	row->set_text_content(p_text);
	return row;
}

TEST_CASE("[HtmlUI][Counters][Partial][OwnOps] a row that holds the counter itself is laid out alone when it changes size or comes at the end") {
	for (const int rows : { 60, 600 }) {
		HtmlView *v = make_view(OWN_CSS, rows_page(rows, "<p id=after>after</p>"));
		CHECK(v->get_layout_tree().counters_author);
		CHECK(generated(v).begins_with("b:1. |b:2. |b:3. "));
		// Its size changes (a selected row, a row that grows): the page was laid out in full of its rows before.
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("r5")->set_style("height", vformat("%dpx", 30 + i)), size);
			CHECK_MESSAGE(size.partial, "a size change, ", rows, " rows");
			CHECK_MESSAGE(size.blocks < 12, "a size change laid out ", size.blocks, " blocks, ", rows, " rows");
			CHECK(fresh_difference(v, OWN_CSS).is_empty());
		}
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("r7")->set_style("padding", vformat("%dpx", 2 + i)), padding);
			CHECK_MESSAGE(padding.partial, "a padding change, ", rows, " rows");
			CHECK_MESSAGE(padding.blocks < 12, "a padding change laid out ", padding.blocks, " blocks, ", rows, " rows");
			CHECK(fresh_difference(v, OWN_CSS).is_empty());
		}
		// A row at the end: nothing after it reads the counter.
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("list")->append_child(own_row(v, "added")), added);
			CHECK_MESSAGE(added.partial, "an appended row, ", rows, " rows");
			CHECK_MESSAGE(added.blocks < 12, "an appended row laid out ", added.blocks, " blocks, ", rows, " rows");
			CHECK(fresh_difference(v, OWN_CSS).is_empty());
		}
		CHECK(generated(v).contains(vformat("b:%d. ", rows + 3)));
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Counters][Partial][OwnOps] a row that holds the counter itself and numbers what is after it is laid out as a fresh page is") {
	HtmlView *v = make_view(OWN_CSS, rows_page(40, "<p id=after>after</p>"));
	{
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "middle"), v->get_element_by_id("r10")), middle);
		CHECK(generated(v).contains("b:11. "));
		CHECK(generated(v).contains("b:41. "));
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
	}
	{
		EDIT_OF(v, v->get_element_by_id("r20")->set_style("counter-increment", "n 5"), step);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
	}
	{
		EDIT_OF(v, v->get_element_by_id("r30")->set_style("display", "none"), gone);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
		EDIT_OF(v, v->get_element_by_id("r30")->set_style("display", "block"), back);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
		EDIT_OF(v, v->get_element_by_id("r39")->set_style("display", "none"), last_gone);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
		EDIT_OF(v, v->get_element_by_id("r39")->set_style("display", "block"), last_back);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
	}
	// A row that makes a counter of its own, in a list that counts: it nests a scope the rows around it do not see.
	{
		EDIT_OF(v, v->get_element_by_id("r15")->set_style("counter-reset", "n 100"), reset);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
	}
	// Two rows at once at the end.
	{
		EDIT_OF(v, {
			v->get_element_by_id("list")->append_child(own_row(v, "one"));
			v->get_element_by_id("list")->append_child(own_row(v, "two")); }, two);
		CHECK(fresh_difference(v, OWN_CSS).is_empty());
	}
	memdelete(v);
}

static String list_page(int p_items, const String &p_attrs) {
	String h = "<body><div id=wrap><ol id=list " + p_attrs + ">";
	for (int i = 0; i < p_items; i++) {
		h += vformat("<li id=i%d>item %d</li>", i, i);
	}
	return h + "</ol><div id=tag></div></div></body>";
}

static const char *LIST_CSS = "li { height: 24px } #tag { counter-reset: z } li::marker { content: counter(list-item) '. ' }";

TEST_CASE("[HtmlUI][Counters][Partial][OwnOps] list items of a list on a page with counters are laid out alone, and a list that counts down is not") {
	for (const int items : { 40, 400 }) {
		HtmlView *v = make_view(LIST_CSS, list_page(items, ""));
		CHECK(v->get_layout_tree().counters_author);
		CHECK(generated(v).begins_with("m:1. |m:2. |m:3. "));
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("i5")->set_style("height", vformat("%dpx", 30 + i)), size);
			CHECK_MESSAGE(size.partial, "an item that changes size, ", items, " items");
			CHECK_MESSAGE(size.blocks < 12, "an item that changes size laid out ", size.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
		}
		for (int i = 0; i < 3; i++) {
			Ref<HtmlElement> li = v->create_element("li");
			li->set_text_content("added");
			EDIT_OF(v, v->get_element_by_id("list")->append_child(li), added);
			CHECK_MESSAGE(added.partial, "an appended item, ", items, " items");
			CHECK_MESSAGE(added.blocks < 12, "an appended item laid out ", added.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
		}
		CHECK(generated(v).contains(vformat("m:%d. ", items + 3)));
		// An item in the middle numbers the ones after it.
		{
			Ref<HtmlElement> li = v->create_element("li");
			li->set_text_content("middle");
			EDIT_OF(v, v->get_element_by_id("list")->insert_before(li, v->get_element_by_id("i3")), middle);
			CHECK(generated(v).contains("m:4. |"));
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
		}
		memdelete(v);
	}
	// A list on a page with no counters of its own: an item that changes size keeps its boxes, and so its number.
	for (const int items : { 40, 400 }) {
		const String bare = "li { height: 24px }";
		HtmlView *b = make_view(bare, list_page(items, ""));
		CHECK_FALSE(b->get_layout_tree().counters_author);
		for (int i = 0; i < 3; i++) {
			EDIT_OF(b, b->get_element_by_id("i5")->set_style("height", vformat("%dpx", 30 + i)), size);
			CHECK_MESSAGE(size.partial, "a bare list, an item that changes size, ", items, " items");
			CHECK_MESSAGE(size.blocks < 12, "a bare list, an item that changes size laid out ", size.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(b, bare).is_empty());
		}
		{
			Ref<HtmlElement> li = b->create_element("li");
			li->set_text_content("added");
			EDIT_OF(b, b->get_element_by_id("list")->append_child(li), added);
			CHECK(fresh_difference(b, bare).is_empty());
			CHECK(generated(b).contains(vformat("m:%d. ", items + 1)));
		}
		{
			EDIT_OF(b, b->get_element_by_id("i5")->set_style("display", "none"), gone);
			CHECK(fresh_difference(b, bare).is_empty());
		}
		memdelete(b);
	}
	// <ol reversed>: the first number is the count of items, so an item that comes changes every number: a fresh page is what it must equal.
	HtmlView *v = make_view(LIST_CSS, list_page(12, "reversed"));
	CHECK(generated(v).begins_with("m:12. |m:11. |m:10. "));
	for (int i = 0; i < 3; i++) {
		Ref<HtmlElement> li = v->create_element("li");
		li->set_text_content("added");
		EDIT_OF(v, v->get_element_by_id("list")->append_child(li), added);
		CHECK(fresh_difference(v, LIST_CSS).is_empty());
	}
	CHECK(generated(v).begins_with("m:15. |m:14. |m:13. "));
	{
		EDIT_OF(v, v->get_element_by_id("i5")->set_style("height", "40px"), size);
		CHECK(fresh_difference(v, LIST_CSS).is_empty());
	}
	memdelete(v);
	// counter-reset: n reversed(n) on a row's list.
	const String css = "#list { counter-reset: reversed(n) } .row { height: 24px; counter-increment: n -1 } .row::before { content: counter(n) '. ' }";
	v = make_view(css, rows_page(12, ""));
	CHECK(generated(v).begins_with("b:12. |b:11. |b:10. "));
	for (int i = 0; i < 3; i++) {
		EDIT_OF(v, v->get_element_by_id("list")->append_child(own_row(v, "added")), added);
		CHECK(fresh_difference(v, css).is_empty());
	}
	CHECK(generated(v).begins_with("b:15. |b:14. "));
	memdelete(v);
}

// ---- A row put in the middle of a counted list, hidden or removed there, and two rows in a frame (task 789) ----

// What a page of counted rows shows after an edit equals a fresh page, and an edit near the end of the list lays out the rows after it only.
static void renumber_rows_case(const char *p_css, int p_rows) {
	const String css = p_css;
	HtmlView *v = make_view(css, rows_page(p_rows, "<p id=after>after</p>"));
	CHECK(v->get_layout_tree().counters_author);
	// A row put in near the end: the rows after it have another number, and only they are laid out.
	{
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "middle"), v->get_element_by_id(vformat("r%d", p_rows - 6))), near_end);
		CHECK_MESSAGE(near_end.partial, "a row put in near the end, ", p_rows, " rows, ", p_css);
		CHECK_MESSAGE(near_end.blocks < 30, "a row put in near the end laid out ", near_end.blocks, " blocks, ", p_rows, " rows, ", p_css);
		CHECK(generated(v).contains(vformat("b:%d. ", p_rows + 1)));
		CHECK(fresh_difference(v, css).is_empty());
	}
	// ... a quarter of the list from the end: laid out alone with the rows after it. In the middle and near the top most of the list shows another number,
	// and is laid out in full (the same page as a fresh one in all three).
	for (const int at : { p_rows * 3 / 4, p_rows / 2, 3 }) {
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "middle"), v->get_element_by_id(vformat("r%d", at))), middle);
		if (at == p_rows * 3 / 4) {
			CHECK_MESSAGE(middle.partial, "a row put in at ", at, ", ", p_rows, " rows, ", p_css);
			CHECK_MESSAGE(middle.blocks < 2 * (p_rows - at) + 30, "a row put in at ", at, " laid out ", middle.blocks, " blocks, ", p_rows, " rows, ", p_css);
		}
		CHECK(fresh_difference(v, css).is_empty());
	}
	// A row hidden, shown again, and taken out of the document, near the end.
	{
		EDIT_OF(v, v->get_element_by_id(vformat("r%d", p_rows - 8))->set_style("display", "none"), hidden);
		CHECK_MESSAGE(hidden.partial, "a row hidden near the end, ", p_rows, " rows, ", p_css);
		CHECK_MESSAGE(hidden.blocks < 30, "a row hidden near the end laid out ", hidden.blocks, " blocks, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, v->get_element_by_id(vformat("r%d", p_rows - 8))->set_style("display", "block"), shown);
		CHECK_MESSAGE(shown.partial, "a row shown near the end, ", p_rows, " rows, ", p_css);
		CHECK_MESSAGE(shown.blocks < 30, "a row shown near the end laid out ", shown.blocks, " blocks, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, v->get_element_by_id(vformat("r%d", p_rows - 9))->remove(), removed);
		CHECK_MESSAGE(removed.partial, "a row taken out near the end, ", p_rows, " rows, ", p_css);
		CHECK_MESSAGE(removed.blocks < 30, "a row taken out near the end laid out ", removed.blocks, " blocks, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, v->get_element_by_id("r0")->remove(), first_removed);
		CHECK(fresh_difference(v, css).is_empty());
	}
	// Two rows in one frame, apart, and a row that is put in and one that goes.
	{
		EDIT_OF(v, {
			v->get_element_by_id("list")->insert_before(own_row(v, "one"), v->get_element_by_id(vformat("r%d", p_rows - 14)));
			v->get_element_by_id("list")->insert_before(own_row(v, "two"), v->get_element_by_id(vformat("r%d", p_rows - 4))); }, two);
		CHECK_MESSAGE(two.partial, "two rows in a frame, ", p_rows, " rows, ", p_css);
		CHECK_MESSAGE(two.blocks < 60, "two rows in a frame laid out ", two.blocks, " blocks, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, {
			v->get_element_by_id("list")->insert_before(own_row(v, "three"), v->get_element_by_id(vformat("r%d", p_rows - 12)));
			v->get_element_by_id(vformat("r%d", p_rows - 7))->set_style("display", "none"); }, mixed);
		CHECK_MESSAGE(mixed.partial, "a row in and a row hidden in a frame, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
	}
	// A row's own increment changes, and a row after it holds a reset or a set (the rest cannot follow: laid out in full, and equal to a fresh page).
	{
		EDIT_OF(v, v->get_element_by_id(vformat("r%d", p_rows - 10))->set_style("counter-increment", "n 3"), step);
		CHECK_MESSAGE(step.partial, "a changed increment, ", p_rows, " rows, ", p_css);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, v->get_element_by_id(vformat("r%d", p_rows - 3))->set_style("counter-set", "n 50"), set);
		CHECK(fresh_difference(v, css).is_empty());
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "before the set"), v->get_element_by_id(vformat("r%d", p_rows - 10))), before_set);
		CHECK(fresh_difference(v, css).is_empty());
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] a row put in the middle of a counted list, hidden or removed there, lays out the rows after it") {
	for (const int rows : { 60, 600 }) {
		renumber_rows_case(OWN_CSS, rows);
		renumber_rows_case(ROWS_CSS, rows);
	}
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] the rows after a row put in show their new numbers by other digits, not by shaping them again") {
	// (a font whose digits are alike, which the system's may not be)
	const String css = String(OWN_CSS) + "@font-face { font-family: Dig; src: url(res://thirdparty/fonts/OpenSans_SemiBold.woff2) } body { font-family: Dig }";
	HtmlView *v = make_view(css, rows_page(100, ""));
	// (A first edit, so that what is shaped for the new row's text is out of the way: the rest are the ones that have another number.)
	{
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "warm"), v->get_element_by_id("r85")), warm);
		CHECK(warm.partial);
	}
	const TextWorkStats start = text_work();
	EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "middle"), v->get_element_by_id("r88")), middle);
	const int64_t shaped = text_work().paragraphs_shaped - start.paragraphs_shaped;
	const int64_t copies = text_work().digit_objects_made - start.digit_objects_made;
	MESSAGE("a row put in near the end of 100: ", middle.blocks, " blocks, ", copies, " texts shown by other digits, ", shaped, " shaped");
	CHECK(middle.partial);
	CHECK_MESSAGE(copies >= 8, "texts shown by other digits: ", copies);
	CHECK_MESSAGE(shaped <= 3, "paragraphs shaped: ", shaped);
	CHECK(fresh_difference(v, css).is_empty());
	memdelete(v);
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] the first row of an empty counted list, and a list that is emptied") {
	for (const char *css : { OWN_CSS, ROWS_CSS }) {
		HtmlView *v = make_view(css, rows_page(0, "<p id=after>after</p>"));
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("list")->append_child(own_row(v, "first")), first);
			CHECK_MESSAGE(first.partial, "a row in an empty list, ", css);
			CHECK_MESSAGE(first.blocks < 12, "a row in an empty list laid out ", first.blocks, " blocks, ", css);
			CHECK(fresh_difference(v, css).is_empty());
		}
		CHECK(generated(v).contains("b:3. "));
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] what shows the counter after the list, and in the list, follows a row put in") {
	// Readers outside the list, a reader that holds counters() of two levels, and a nested list in the rows after the change.
	const String css = String(OWN_CSS) + " #total::before { content: 'total ' counter(n) } .row .sub::before { content: counters(n, '.') '/' }";
	String rows;
	for (int i = 0; i < 30; i++) {
		rows += vformat("<div class=row id=r%d>row %d<span class=sub id=s%d>x</span></div>", i, i, i);
	}
	HtmlView *v = make_view(css, "<body><div id=wrap><div id=list>" + rows + "</div><p id=total>t</p></div></body>");
	for (int i = 0; i < 3; i++) {
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(own_row(v, "in"), v->get_element_by_id(vformat("r%d", 20 + i))), in);
		CHECK(generated(v).contains(vformat("b:total %d", 31 + i)));
		CHECK(fresh_difference(v, css).is_empty());
	}
	{
		EDIT_OF(v, v->get_element_by_id("r25")->remove(), out);
		CHECK(fresh_difference(v, css).is_empty());
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] list items on a page with counters: an item put in, hidden or removed lays out the items after it") {
	for (const int items : { 40, 400 }) {
		HtmlView *v = make_view(LIST_CSS, list_page(items, ""));
		CHECK(v->get_layout_tree().counters_author);
		auto item = [&](const String &p_text) {
			Ref<HtmlElement> li = v->create_element("li");
			li->set_text_content(p_text);
			return li;
		};
		{
			EDIT_OF(v, v->get_element_by_id("list")->insert_before(item("in"), v->get_element_by_id(vformat("i%d", items - 6))), in);
			CHECK_MESSAGE(in.partial, "an item put in near the end, ", items, " items");
			CHECK_MESSAGE(in.blocks < 40, "an item put in near the end laid out ", in.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
			EDIT_OF(v, v->get_element_by_id(vformat("i%d", items - 8))->set_style("display", "none"), hidden);
			CHECK_MESSAGE(hidden.partial, "an item hidden near the end, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
			EDIT_OF(v, v->get_element_by_id(vformat("i%d", items - 9))->remove(), removed);
			CHECK_MESSAGE(removed.partial, "an item taken out near the end, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
			EDIT_OF(v, v->get_element_by_id("list")->insert_before(item("top"), v->get_element_by_id(vformat("i%d", items - 10))), top);
			CHECK_MESSAGE(top.partial, "an item put in near the end, ", items, " items");
			CHECK(fresh_difference(v, LIST_CSS).is_empty());
		}
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] nested lists, a value attribute and a reset in the rows after a change are laid out as a fresh page is") {
	String html = "<body><div id=wrap><ol id=list>";
	for (int i = 0; i < 20; i++) {
		html += vformat("<li id=i%d>item %d<ul><li>a</li><li>b</li></ul></li>", i, i);
	}
	html += "</ol></div></body>";
	const String css = "li { height: 24px } li::marker { content: counter(list-item) '. ' }";
	HtmlView *v = make_view(css, html);
	for (int i = 0; i < 2; i++) {
		Ref<HtmlElement> li = v->create_element("li");
		li->set_text_content("in");
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(li, v->get_element_by_id(vformat("i%d", 14 + i))), in);
		CHECK(fresh_difference(v, css).is_empty());
	}
	v->get_element_by_id("i17")->set_attribute("value", "40");
	v->update_now();
	CHECK(fresh_difference(v, css).is_empty());
	{
		Ref<HtmlElement> li = v->create_element("li");
		li->set_text_content("before the value");
		EDIT_OF(v, v->get_element_by_id("list")->insert_before(li, v->get_element_by_id("i15")), in);
		CHECK(fresh_difference(v, css).is_empty());
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Counters][Partial][Renumber] a bare list: an item added, hidden or removed lays out the items after it") {
	for (const int items : { 40, 400 }) {
		const String bare = "li { height: 24px }";
		HtmlView *v = make_view(bare, list_page(items, ""));
		CHECK_FALSE(v->get_layout_tree().counters_author);
		auto item = [&](const String &p_text) {
			Ref<HtmlElement> li = v->create_element("li");
			li->set_text_content(p_text);
			return li;
		};
		for (int i = 0; i < 3; i++) {
			EDIT_OF(v, v->get_element_by_id("list")->append_child(item("added")), added);
			CHECK_MESSAGE(added.partial, "a bare list, an item at the end, ", items, " items");
			CHECK_MESSAGE(added.blocks < 12, "a bare list, an item at the end laid out ", added.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(v, bare).is_empty());
		}
		CHECK(generated(v).contains(vformat("m:%d. ", items + 3)));
		{
			EDIT_OF(v, v->get_element_by_id("list")->insert_before(item("in"), v->get_element_by_id(vformat("i%d", items - 6))), in);
			CHECK_MESSAGE(in.partial, "a bare list, an item put in near the end, ", items, " items");
			CHECK_MESSAGE(in.blocks < 40, "a bare list, an item put in near the end laid out ", in.blocks, " blocks, ", items, " items");
			CHECK(fresh_difference(v, bare).is_empty());
			EDIT_OF(v, v->get_element_by_id(vformat("i%d", items - 8))->set_style("display", "none"), hidden);
			CHECK_MESSAGE(hidden.partial, "a bare list, an item hidden near the end, ", items, " items");
			CHECK(fresh_difference(v, bare).is_empty());
			EDIT_OF(v, v->get_element_by_id(vformat("i%d", items - 9))->remove(), removed);
			CHECK_MESSAGE(removed.partial, "a bare list, an item taken out near the end, ", items, " items");
			CHECK(fresh_difference(v, bare).is_empty());
			EDIT_OF(v, v->get_element_by_id("list")->insert_before(item("top"), v->get_element_by_id(vformat("i%d", items - 10))), top);
			CHECK_MESSAGE(top.partial, "a bare list, an item put in near the end, ", items, " items");
			CHECK(fresh_difference(v, bare).is_empty());
		}
		memdelete(v);
	}
	// The first item of an empty list.
	{
		const String bare = "li { height: 24px }";
		HtmlView *v = make_view(bare, list_page(0, ""));
		for (int i = 0; i < 3; i++) {
			Ref<HtmlElement> li = v->create_element("li");
			li->set_text_content("first");
			EDIT_OF(v, v->get_element_by_id("list")->append_child(li), first);
			CHECK_MESSAGE(first.partial, "a bare empty list, the first item");
			CHECK(fresh_difference(v, bare).is_empty());
		}
		memdelete(v);
	}
}

} // namespace TestHtmlUIPropertyCounters
