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

TEST_CASE("[HtmlUI][Counters] a document with counters lays out in full, and fresh equals incremental") {
	HtmlView *v = make_view("p { counter-increment: n } p::before { content: counter(n) '. ' }", "<body><div style='display:flex;flex-direction:column;width:300px;height:200px'><p id=a>a</p><p id=b>b</p><p id=c>c</p></div></body>");
	CHECK(generated(v) == "b:1. |b:2. |b:3. ");
	CHECK(v->get_layout_tree().counters_author);
	const uint32_t before = v->get_layout_tree().incremental_layouts;
	v->get_element_by_id("a")->set_text_content("changed");
	v->update_now();
	CHECK(v->get_layout_tree().incremental_layouts == before); // A counter depends on everything before it.
	CHECK(generated(v) == "b:1. |b:2. |b:3. ");
	memdelete(v);
}

} // namespace TestHtmlUIPropertyCounters
