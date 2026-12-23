/**************************************************************************/
/*  test_html_ui_counter_style.h                                          */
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
#include "modules/html_ui/style/css_counter_style.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_counter_style_chrome.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// @counter-style, the predefined counter styles, symbols(), string and custom list-style-type, counter()/counters() with all of
// them, counter-reset: reversed(), <ol reversed>, and HtmlView.register_property(). The expected texts of the counter style cases
// are what Chrome 159 prints (read off its accessibility tree); the marker text of every predefined style against Chrome is
// test_html_ui_counter_style_chrome.h.

namespace TestHtmlUICounterStyle {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_css, const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->add_stylesheet_string(p_css);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// The text of every generated box (markers, ::before, ::after) of the view, in tree order: "m:" marker, "b:" before, "a:" after.
static String generated(HtmlView *p_view, bool p_markers_only = false) {
	const LayoutTree &tree = p_view->get_layout_tree();
	String s;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		const Box &b = tree.boxes[i];
		if (b.type != BOX_TEXT || b.pseudo == PSEUDO_ELEMENT_NONE || b.text.is_empty()) {
			continue;
		}
		if (p_markers_only && b.pseudo != PSEUDO_ELEMENT_MARKER) {
			continue;
		}
		const char *kind = b.pseudo == PSEUDO_ELEMENT_MARKER ? "m" : (b.pseudo == PSEUDO_ELEMENT_BEFORE ? "b" : "a");
		s += (s.is_empty() ? "" : "|") + String(kind) + ":" + (b.rare().marker_symbol.is_empty() ? b.text : b.rare().marker_symbol);
	}
	return s;
}

// The markers of one list whose items have these `value`s, with this css and list-style-type, joined with |.
static String markers_of(const String &p_css, const String &p_type, const String &p_values) {
	String items;
	for (const String &v : p_values.split(" ", false)) {
		items += "<li value=" + v + ">x</li>";
	}
	HtmlView *view = make_view(p_css + " ol{list-style-type:" + p_type + "}", "<body><ol>" + items + "</ol></body>");
	String r = generated(view, true);
	memdelete(view);
	return r.replace("m:", "");
}

static String computed_of(HtmlView *p_view, const String &p_id, const String &p_property) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_property);
}

TEST_CASE("[HtmlUI][CounterStyle] every predefined style writes what Chrome writes") {
	for (const TestHtmlUICounterStyleChrome::ChromeStyle &style : TestHtmlUICounterStyleChrome::chrome_styles) {
		for (const String &line : String::utf8(style.lines).split("\n", false)) {
			const int tab = line.find("\t");
			REQUIRE(tab > 0);
			const int64_t value = line.substr(0, tab).to_int();
			const String want = line.substr(tab + 1);
			const String got = CounterStyles::predefined().marker_text(style.name, value);
			CHECK_MESSAGE(got == want, style.name, " ", itos(value), ": got [", got, "], Chrome gives [", want, "]");
		}
	}
}

struct StyleCase {
	const char *css;
	const char *type;
	const char *values;
	const char *want; // The markers, joined with |.
};

TEST_CASE("[HtmlUI][CounterStyle] @counter-style systems and descriptors, as Chrome writes them") {
	static const StyleCase cases[] = {
		{ "", "foo", "1 2", "1. |2. " },
		{ "", "symbols(cyclic 'a' 'b')", "1 2 3 0 -1", "a |b |a |b |a " },
		{ "", "symbols('a' 'b')", "1 2 3 4 0", "a |b |aa |bb |0 " },
		{ "", "symbols(numeric 'a' 'b')", "0 1 2 3 4 5 -5", "a |b |ba |bb |baa |bab |-bab " },
		{ "", "symbols(fixed 'a' 'b')", "0 1 2 3", "0 |a |b |3 " },
		{ "", "symbols(alphabetic 'a' 'b')", "0 1 2 3 4 5", "0 |a |b |aa |ab |ba " },
		{ "", "lower-roman", "0 1 4 3999 4000 -3", "0. |i. |iv. |mmmcmxcix. |4000. |-3. " },
		{ "", "UPPER-ALPHA", "-1 0 1 26 27 703", "-1. |0. |A. |Z. |AA. |AAA. " },
		{ "@counter-style a{system:numeric;symbols:'0' '1' '2';prefix:'<';suffix:'> ';negative:'(' ')'; pad:5 '*'}", "a", "-10 -1 0 1 2 3 9 10 100",
				"<(101)> |<(**1)> |<****0> |<****1> |<****2> |<***10> |<**100> |<**101> |<10201> " },
		{ "@counter-style a{system:cyclic;symbols:'x' 'y';range:2 4, 10 infinite}", "a", "0 1 2 3 4 5 10 11 -5", "0. |1. |y. |x. |y. |5. |y. |x. |-5. " },
		{ "@counter-style a{system:cyclic;symbols:'x' 'y';range:infinite 2}", "a", "-3 0 2 3", "x. |y. |y. |3. " },
		{ "@counter-style a{system:cyclic;symbols:'z' 'y';range:5 2}", "a", "1 2 3", "z. |y. |z. " }, // An invalid range is dropped: auto.
		{ "@counter-style a{system:fixed 3;symbols:'a' 'b' 'c'}", "a", "1 2 3 4 5 6 7", "1. |2. |a. |b. |c. |6. |7. " },
		{ "@counter-style a{system:fixed;symbols:'a' 'b' 'c'}", "a", "0 1 2 3 4", "0. |a. |b. |c. |4. " },
		{ "@counter-style a{system:fixed -1;symbols:'a' 'b' 'c'}", "a", "-2 -1 0 1 2 3", "-2. |a. |b. |c. |2. |3. " },
		{ "@counter-style a{system:fixed 5 6;symbols:'z' 'y'}", "a", "5 6", "zzz. |yyy. " }, // A bad system is dropped: symbolic.
		{ "@counter-style a{system:additive;additive-symbols:5 'V', 1 'I'}", "a", "0 1 4 5 6 11 -3", "0. |I. |IIII. |V. |VI. |VVI. |-3. " },
		{ "@counter-style a{system:additive;additive-symbols:5 'V', 1 'I', 0 'O'}", "a", "0 1 5", "O. |I. |V. " },
		{ "@counter-style a{system:additive;additive-symbols:1 'I', 5 'V'}", "a", "0 1 5", "0. |1. |5. " }, // Ascending weights: the rule is invalid.
		{ "@counter-style a{system:symbolic;symbols:'a' 'b'}", "a", "-3 0 1 2 3 4 5 6", "-3. |0. |a. |b. |aa. |bb. |aaa. |bbb. " },
		{ "@counter-style a{symbols:'a' 'b' 'c'}", "a", "1 2 4", "a. |b. |aa. " }, // No system: symbolic.
		{ "@counter-style a{additive-symbols:1 'a'}", "a", "1 2", "1. |2. " }, // Symbolic without symbols: invalid.
		{ "@counter-style a{system:alphabetic;symbols:'a'}", "a", "1 2", "1. |2. " }, // Needs two symbols.
		{ "@counter-style a{system:numeric;symbols:'z'}", "a", "1", "1. " },
		{ "@counter-style a{system:numeric;symbols:'a' 'b' 'c';range:-5 5}", "a", "-5 -4 0 1 3 4 5 6", "-bc. |-bb. |a. |b. |ba. |bb. |bc. |6. " },
		{ "@counter-style a{system:cyclic;symbols:'z' 'y';pad:-1 '0'}", "a", "1 2", "z. |y. " },
		{ "@counter-style a{system:numeric;symbols:'0' '1';pad:'0' 4}", "a", "1 2 3", "0001. |0010. |0011. " },
		{ "@counter-style a{system:numeric;symbols:'0' '1';pad:4 'ab'}", "a", "1 2 3", "ababab1. |abab10. |abab11. " },
		{ "@counter-style a{system:numeric;symbols:'0' '1';negative:'[' ']' 'x'}", "a", "-1 1", "-1. |1. " }, // Three symbols: dropped.
		{ "@counter-style a{system:numeric;symbols:'0' '1';negative:'MINUS'}", "a", "-1 1", "MINUS1. |1. " },
		{ "@counter-style a{system:cyclic;symbols:'z';prefix:none}", "a", "1", "nonez. " },
		{ "@counter-style a{system:cyclic;symbols: foo bar}", "a", "1 2", "foo. |bar. " },
		{ "@counter-style a{system:cyclic;symbols:'z';prefix:'';suffix:''}", "a", "1", "z" },
		{ "@counter-style a{system:cyclic;symbols:'a';bogus:1;suffix:1}", "a", "1 2", "a. |a. " }, // A bad descriptor is dropped, the rule stays.
	};
	for (const StyleCase &c : cases) {
		CHECK_MESSAGE(markers_of(c.css, c.type, c.values) == String::utf8(c.want), c.css, " | ", c.type);
	}
}

TEST_CASE("[HtmlUI][CounterStyle] fallback, extends, redefinition and the names that cannot be defined") {
	static const StyleCase cases[] = {
		{ "@counter-style a{system:cyclic;symbols:'a';range:1 3;fallback:f} @counter-style f{system:cyclic;symbols:'F';prefix:'P';suffix:'S'}", "a", "1 4", "a. |F. " },
		{ "@counter-style a{system:cyclic;symbols:'a';range:1 3;fallback:f} @counter-style f{system:cyclic;symbols:'F';range:1 1;fallback:a}", "a", "1 2 4", "a. |a. |4. " },
		{ "@counter-style a{system:cyclic;symbols:'a';range:1 3;fallback:a}", "a", "1 4", "a. |4. " },
		{ "@counter-style a{system:alphabetic;symbols:'a' 'b';fallback:zzz}", "a", "0 1", "0. |a. " },
		{ "@counter-style a{system:extends lower-roman;suffix:') ';prefix:'['}", "a", "-1 0 1 4 4000", "[-1) |[0) |[i) |[iv) |[4000) " },
		{ "@counter-style a{system:extends lower-roman;symbols:'x' 'y'}", "a", "1 4", "1. |4. " }, // Symbols with extends: invalid.
		{ "@counter-style a{system:extends nonexist;suffix:')'}", "a", "1 4", "1)|4)" },
		{ "@counter-style a{system:extends b;suffix:')'} @counter-style b{system:extends a;prefix:'['}", "a", "1 4", "1)|4)" }, // A cycle extends decimal.
		{ "@counter-style a{system:extends a;suffix:')'}", "a", "1 4", "1)|4)" },
		{ "@counter-style a{system:numeric;symbols:'a' 'b';suffix:'!';negative:'~'} @counter-style b{system:extends a;prefix:'['}", "b", "-3 2 3", "[~bb!|[ba!|[bb!" },
		{ "@counter-style a{system:extends decimal-leading-zero}", "a", "-5 5 12", "-5. |05. |12. " },
		{ "@counter-style decimal{system:cyclic;symbols:'z'}", "decimal", "1 2", "1. |2. " },
		{ "@counter-style disc{system:cyclic;symbols:'z'}", "disc", "1 2", "\xE2\x80\xA2 |\xE2\x80\xA2 " },
		{ "@counter-style lower-roman{system:cyclic;symbols:'z'}", "lower-roman", "1 2", "z. |z. " },
		{ "@counter-style lower-roman{system:cyclic;symbols:'z'}", "LOWER-ROMAN", "1 2", "z. |z. " },
		{ "@counter-style Foo{system:cyclic;symbols:'z'}", "foo", "1 2", "1. |2. " }, // Names are case-sensitive.
		{ "@counter-style Foo{system:cyclic;symbols:'z'}", "Foo", "1 2", "z. |z. " },
		{ "@counter-style inherit{system:cyclic;symbols:'z'}", "lower-roman", "1 2", "i. |ii. " },
		{ "@counter-style a{system:cyclic;symbols:'z'} @counter-style a{system:cyclic;symbols:'y'}", "a", "1 2", "y. |y. " },
		{ "@counter-style a{system:cyclic;symbols:'z'} @counter-style a{system:cyclic}", "a", "1 2", "z. |z. " }, // The later rule is invalid: the first stays.
		{ "@media (min-width: 100px) { @counter-style a{system:cyclic;symbols:'m'} }", "a", "1", "m. " },
		{ "", "none", "1 2", "" },
	};
	for (const StyleCase &c : cases) {
		CHECK_MESSAGE(markers_of(c.css, c.type, c.values) == String::utf8(c.want), c.css, " | ", c.type);
	}
}

TEST_CASE("[HtmlUI][CounterStyle] a string is the whole marker") {
	CHECK(markers_of("", "'ab'", "1 2") == "ab|ab");
	CHECK(markers_of("", String::utf8("\"→ \""), "1 2") == String::utf8("→ |→ "));
	CHECK(markers_of("", "\"\"", "1") == ""); // An empty string: no marker.
}

TEST_CASE("[HtmlUI][CounterStyle] counter() and counters() take any counter style") {
	struct ContentCase {
		const char *css;
		const char *content;
		const char *want; // The text of the ::before; "" when the declaration is invalid.
	};
	static const ContentCase cases[] = {
		{ "", "counter(c, upper-roman)", "II" },
		{ "", "counter(c, foo)", "2" },
		{ "", "counter(c, none)", "" },
		{ "", "counter(c, symbols('a' 'b'))", "b" },
		{ "", "counter(c, symbols(cyclic 'x' 'y'))", "y" },
		{ "", "counters(c, '.', lower-alpha)", "e.b" },
		{ "", "counters(c, '-', symbols(fixed 'p' 'q'))", "5-q" },
		{ "", "counter(c, 'x')", "" }, // A string is not a counter style there: the declaration is invalid.
		{ "", "counter(c, DECIMAL)", "2" },
		{ "", "counter(c, circle)", "\xE2\x97\xA6" },
		{ "", "counter(C)", "0" },
		{ "@counter-style foo{system:cyclic;symbols:'Q';prefix:'<';suffix:'>'}", "counter(c, foo)", "Q" }, // No prefix and suffix.
		{ "@counter-style foo{system:cyclic;symbols:'Q';prefix:'<';suffix:'>'}", "counters(c, '/', foo)", "Q/Q" },
		{ "", "counter(c, decimal-leading-zero)", "02" },
	};
	for (const ContentCase &c : cases) {
		HtmlView *view = make_view(String(c.css) + " #t::before{content:" + c.content + "}",
				"<body><div style='counter-reset:c 5'><div style='counter-reset:c 2'><span id=t>Z</span></div></div></body>");
		const String got = generated(view);
		CHECK_MESSAGE(got == (String(c.want).is_empty() ? String() : "b:" + String::utf8(c.want)), c.css, " | ", c.content);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][CounterStyle] list-style-type computes and serialises as Chrome does") {
	struct ComputedCase {
		const char *value;
		const char *want; // "" when the declaration is invalid (the value stays the inherited default, disc).
	};
	static const ComputedCase cases[] = {
		{ "symbols(cyclic '*' '\\2020')", "symbols(cyclic \"*\" \"\xE2\x80\xA0\")" },
		{ "symbols('a' 'b')", "symbols(\"a\" \"b\")" },
		{ "symbols(symbolic 'a')", "symbols(\"a\")" },
		{ "symbols(alphabetic 'a' 'b')", "symbols(alphabetic \"a\" \"b\")" },
		{ "symbols(alphabetic 'a')", "" },
		{ "symbols(numeric 'a')", "" },
		{ "symbols(cyclic)", "" },
		{ "symbols(cyclic a b)", "" },
		{ "symbols(additive 'a' 'b')", "" },
		{ "symbols()", "" },
		{ "symbols(CYCLIC 'a')", "symbols(cyclic \"a\")" },
		{ "SYMBOLS('a')", "symbols(\"a\")" },
		{ "symbols( 'a'  'b' )", "symbols(\"a\" \"b\")" },
		{ "symbols('a\\\"b')", "symbols(\"a\\\"b\")" },
		{ "'x'", "\"x\"" },
		{ "\"a\\\"b\"", "\"a\\\"b\"" },
		{ "\"a\" \"b\"", "" },
		{ "foo", "foo" },
		{ "Foo", "Foo" },
		{ "LOWER-ROMAN", "lower-roman" },
		{ "cjk-decimal", "cjk-decimal" },
		{ "none none", "" },
		{ "decimal inside", "" },
	};
	for (const ComputedCase &c : cases) {
		HtmlView *view = make_view("#u{list-style-type:" + String(c.value) + "}", "<body><ul id=u><li>x</li></ul></body>");
		const String want = String(c.want).is_empty() ? String("disc") : String::utf8(c.want);
		CHECK_MESSAGE(computed_of(view, "u", "list-style-type") == want, c.value);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][CounterStyle] the list-style shorthand takes a string or symbols()") {
	HtmlView *view = make_view("#a{list-style:'x' inside} #b{list-style:symbols('a') outside} #c{list-style:Foo} #d{list-style:none}",
			"<body><ul id=a></ul><ul id=b></ul><ul id=c></ul><ul id=d></ul></body>");
	CHECK(computed_of(view, "a", "list-style-type") == "\"x\"");
	CHECK(computed_of(view, "a", "list-style-position") == "inside");
	CHECK(computed_of(view, "b", "list-style-type") == "symbols(\"a\")");
	CHECK(computed_of(view, "c", "list-style-type") == "Foo");
	CHECK(computed_of(view, "d", "list-style-type") == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][CounterStyle] a counter style is not redefined by a style sheet it is in when it is added later") {
	HtmlView *view = make_view("@counter-style a{system:cyclic;symbols:'p'}", "<body><ol style='list-style-type:a'><li>x</li></ol></body>");
	CHECK(generated(view, true) == "m:p. ");
	view->add_stylesheet_string("@counter-style a{system:cyclic;symbols:'q'}");
	view->update_now();
	CHECK(generated(view, true) == "m:q. ");
	view->clear_stylesheet_strings();
	view->update_now();
	CHECK(generated(view, true) == "m:1. "); // Unknown now: decimal.
	memdelete(view);
}

TEST_CASE("[HtmlUI][CounterStyle] the rule parses its descriptors") {
	CssStyleSheetData sheet;
	css_parse_stylesheet("@counter-style x { system: additive; additive-symbols: 10 'X', 1 'I'; negative: '(' ')'; range: 1 infinite; pad: 3 '0'; speak-as: words; fallback: lower-alpha; prefix: '<' } @counter-style 'bad' { }", sheet);
	REQUIRE(sheet.top_level.size() == 1);
	String name;
	CounterStyleDef d;
	REQUIRE(css_counter_style_parse_rule(sheet.rules[sheet.top_level[0]], name, d));
	CHECK(name == "x");
	CHECK(d.system == CounterStyleDef::SYS_ADDITIVE);
	CHECK(d.additive.size() == 2);
	CHECK(d.additive[0].weight == 10);
	CHECK(d.negative_prefix == "(");
	CHECK(d.negative_suffix == ")");
	CHECK(d.has_range);
	CHECK(d.range[0].lower == 1);
	CHECK(d.range[0].upper == COUNTER_INFINITE_HIGH);
	CHECK(d.pad_length == 3);
	CHECK(d.speak_as == "words");
	CHECK(d.fallback == "lower-alpha");
	CHECK(d.prefix == "<");
	CHECK(d.suffix == ". ");
}

// ---- counter-reset: reversed() and <ol reversed> ----

TEST_CASE("[HtmlUI][CounterStyle] reversed() parses, serialises and is only a counter-reset thing") {
	HtmlView *view = make_view("#a{counter-reset: reversed(x) 5 y reversed(z)} #b{counter-reset: reversed(x) reversed(y) -3} #c{counter-increment: reversed(x)} #d{counter-reset: reversed(none)} #e{counter-reset: REVERSED(x)} #f{counter-reset: reversed(a b)} #g{counter-set: reversed(x)}",
			"<body><p id=a></p><p id=b></p><p id=c></p><p id=d></p><p id=e></p><p id=f></p><p id=g></p></body>");
	CHECK(computed_of(view, "a", "counter-reset") == "reversed(x) 5 y 0 reversed(z)");
	CHECK(computed_of(view, "b", "counter-reset") == "reversed(x) reversed(y) -3");
	CHECK(computed_of(view, "c", "counter-increment") == "none");
	CHECK(computed_of(view, "d", "counter-reset") == "none");
	CHECK(computed_of(view, "e", "counter-reset") == "reversed(x)");
	CHECK(computed_of(view, "f", "counter-reset") == "none");
	CHECK(computed_of(view, "g", "counter-set") == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][CounterStyle] a reversed counter without a value counts its scope") {
	const String css = "ol{counter-reset:reversed(c);list-style:none} li{counter-increment:c -1} li::before{content:counter(c) '.'}";
	HtmlView *v = make_view(css, "<body><ol><li>a</li><li>b</li><li>c</li></ol></body>");
	CHECK(generated(v) == "b:3.|b:2.|b:1.");
	memdelete(v);
	// A value of its own wins, and items that generate no box are not counted.
	v = make_view(css.replace("reversed(c)", "reversed(c) 10"), "<body><ol><li>a</li><li>b</li></ol></body>");
	CHECK(generated(v) == "b:9.|b:8.");
	memdelete(v);
	v = make_view(css + " .h{display:none}", "<body><ol><li>a</li><li class=h>b</li><li>c</li></ol></body>");
	CHECK(generated(v) == "b:2.|b:1.");
	memdelete(v);
	// A nested list instantiates the counter of its own.
	v = make_view(css, "<body><ol><li>a<ol><li>x</li><li>y</li></ol></li><li>b</li></ol></body>");
	CHECK(generated(v) == "b:2.|b:2.|b:1.|b:1."); // The outer counts its two items; the inner list is a counter of its own.
	memdelete(v);
}

TEST_CASE("[HtmlUI][CounterStyle] reversed(list-item) counts the list down by itself") {
	HtmlView *v = make_view("ol{counter-reset:reversed(list-item)}", "<body><ol><li>a</li><li>b</li><li>c</li></ol><ol style='counter-reset:reversed(list-item) 10'><li>d</li><li>e</li></ol></body>");
	CHECK(generated(v, true) == "m:3. |m:2. |m:1. |m:9. |m:8. "); // A value is where the counter starts: the first item steps down from it.
	memdelete(v);
}

TEST_CASE("[HtmlUI][CounterStyle] <ol reversed> starts where Chrome starts it") {
	struct ReversedCase {
		const char *html;
		const char *want;
	};
	static const ReversedCase cases[] = {
		{ "<ol reversed><li>a</li><li>b</li><li>c</li></ol>", "3. |2. |1. " },
		{ "<ol reversed start=10><li>a</li><li>b</li><li>c</li></ol>", "10. |9. |8. " },
		{ "<ol reversed><li>a</li><li value=7>b</li><li>c</li><li>d</li></ol>", "4. |7. |6. |5. " },
		{ "<ol reversed><li>a</li><li style='display:none'>b</li><li>c</li></ol>", "2. |1. " },
		{ "<ol reversed><li>a</li><div><li>b</li><li>c</li></div><li>d</li></ol>", "4. |3. |2. |1. " },
		{ "<ol reversed><li>a</li><li><ol><li>x</li><li>y</li></ol></li><li>c</li></ol>", "3. |2. |1. |2. |1. " },
		{ "<ol reversed><li>a</li><li><ul><li>x</li></ul></li><li>c</li></ol>", "3. |2. |\xE2\x97\xA6 |1. " },
		{ "<ol reversed><li>a</li><div style='display:list-item'>b</div><li>c</li></ol>", "3. |2. |1. " },
		{ "<ol reversed start=0><li>a</li><li>b</li></ol>", "0. |-1. " },
		{ "<ol reversed start=-2><li>a</li><li>b</li></ol>", "-2. |-3. " },
		{ "<ol reversed start=x><li>a</li><li>b</li></ol>", "2. |1. " },
		{ "<ol start=5><li>a</li><li>b</li></ol>", "5. |6. " },
		{ "<ol reversed start=5><li>a</li><li>b</li><li>c</li></ol>", "5. |4. |3. " },
		{ "<ol reversed><li value=3>a</li><li>b</li><li>c</li></ol>", "3. |2. |1. " },
		{ "<ol reversed><li value=3>a</li><li value=3>b</li><li>c</li></ol>", "3. |3. |2. " },
		{ "<ol reversed><li>a</li><li>b</li><li>c</li><li>d</li></ol>", "4. |3. |2. |1. " },
	};
	for (const ReversedCase &c : cases) {
		HtmlView *v = make_view(String(), String("<body>") + c.html + "</body>");
		String got = generated(v, true).replace("m:", "");
		CHECK_MESSAGE(got == String::utf8(c.want), c.html);
		memdelete(v);
	}
}

// ---- HtmlView.register_property ----

TEST_CASE("[HtmlUI][CounterStyle] register_property reports the errors Chrome throws") {
	HtmlView *v = make_view(String(), "<body></body>");
	const String p = "Failed to execute 'registerProperty' on 'CSS': ";
	CHECK(v->register_property("--a", "<length>", false, "1px") == "");
	CHECK(v->register_property("--a", "<length>", false, "1px") == "InvalidModificationError: " + p + "The name provided has already been registered.");
	CHECK(v->register_property("--a", "<foo>", false, "1px") == "InvalidModificationError: " + p + "The name provided has already been registered.");
	CHECK(v->register_property("a", "<length>", false, "1px") == "SyntaxError: " + p + "Custom property names must start with '--'.");
	CHECK(v->register_property("--", "*", false) == "SyntaxError: " + p + "Custom property names must start with '--'.");
	CHECK(v->register_property("", "*", false) == "SyntaxError: " + p + "Custom property names must start with '--'.");
	CHECK(v->register_property("--b", "<foo>", false, "1") == "SyntaxError: " + p + "The syntax provided is not a valid custom property syntax.");
	CHECK(v->register_property("--b", "", false, "1") == "SyntaxError: " + p + "The syntax provided is not a valid custom property syntax.");
	CHECK(v->register_property("--b", "<length> |", false, "1px") == "SyntaxError: " + p + "The syntax provided is not a valid custom property syntax.");
	CHECK(v->register_property("--b", "<length>", false) == "SyntaxError: " + p + "An initial value must be provided if the syntax is not '*'");
	CHECK(v->register_property("--b", "length", false) == "SyntaxError: " + p + "An initial value must be provided if the syntax is not '*'");
	CHECK(v->register_property("--b", "<length>", false, "red") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--b", "<length>", false, "var(--x)") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--b", "<length>", false, "1em") == "SyntaxError: " + p + "The initial value provided is not computationally independent.");
	CHECK(v->register_property("--b", "<length>", false, "1rem") == "SyntaxError: " + p + "The initial value provided is not computationally independent.");
	CHECK(v->register_property("--b", "*", false, "var(--x)") == "SyntaxError: " + p + "The initial value provided is not computationally independent.");
	CHECK(v->register_property("--b", "*", false, "inherit") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--b", "*", false, "a; b") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--b", "*", false, "a}") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--b", "*", false, "1 !important") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	// Nothing was registered by the failures: the name is still free.
	CHECK(v->register_property("--b", "*", true) == "");
	CHECK(v->register_property("--c", " * ", true) == "");
	CHECK(v->register_property("--d", "*", false, "1em") == "");
	CHECK(v->register_property("--e", "foo | bar", false, "bar") == "");
	CHECK(v->register_property("--f", "<length>", false, "calc(2px*3)") == "");
	// currentcolor, system colours and light-dark() are independent for a <color> (Chrome 159); a length still cannot be.
	CHECK(v->register_property("--cc1", "<color>", false, "currentcolor") == "");
	CHECK(v->register_property("--cc2", "<color>", false, "CurrentColor") == "");
	CHECK(v->register_property("--cc3", "<color>", true, "color-mix(in srgb, currentcolor 50%, white)") == "");
	CHECK(v->register_property("--cc4", "*", true, "currentcolor") == "");
	CHECK(v->register_property("--cc5", "<color> | <length>", true, "currentcolor") == "");
	CHECK(v->register_property("--cc6", "<length>", true, "currentcolor") == "SyntaxError: " + p + "The initial value provided does not parse for the given syntax.");
	CHECK(v->register_property("--Q", "*", false) == "");
	CHECK(v->register_property("--q", "*", false) == ""); // Names are case-sensitive.
	memdelete(v);
}

TEST_CASE("[HtmlUI][CounterStyle] a script registration works as an @property rule: typed, inheriting as given") {
	HtmlView *v = make_view("#a{font-size:20px;--w:2em;--n:3} #b{font-size:10px} #c{--w:5px}",
			"<body><div id=a><div id=b><div id=c></div></div></div><div id=d></div></body>");
	CHECK(computed_of(v, "b", "--w") == "2em"); // Unregistered: text.
	REQUIRE(v->register_property("--w", "<length>", true, "7px") == "");
	REQUIRE(v->register_property("--n", "<number>", false, "1") == "");
	v->update_now();
	CHECK(computed_of(v, "a", "--w") == "40px"); // Typed: computed against its own font.
	CHECK(computed_of(v, "b", "--w") == "40px"); // Inherited as the computed value.
	CHECK(computed_of(v, "c", "--w") == "5px");
	CHECK(computed_of(v, "d", "--w") == "7px"); // The initial value.
	CHECK(computed_of(v, "a", "--n") == "3");
	CHECK(computed_of(v, "b", "--n") == "1"); // Does not inherit: the initial value.
	// It outlasts a change of style sheets, and wins over an @property rule of the same name.
	v->add_stylesheet_string("@property --w { syntax: '<length>'; inherits: false; initial-value: 9px } @property --p { syntax: '<length>'; inherits: true; initial-value: 3px }");
	v->update_now();
	CHECK(computed_of(v, "d", "--w") == "7px");
	CHECK(computed_of(v, "b", "--w") == "40px");
	CHECK(computed_of(v, "d", "--p") == "3px");
	memdelete(v);
}

TEST_CASE("[HtmlUI][CounterStyle] a script registration is animatable like an @property rule") {
	Dom dom;
	html_parse_document("<div id=a></div>", dom);
	CssStyleSheetData sheet;
	css_parse_stylesheet("#a { --a: 0deg; --u: 0deg; transition: --a 1s linear, --u 1s linear } #a.on { --a: 90deg; --u: 90deg }", sheet);
	Vector<StyleSheetEntry> sheets;
	StyleSheetEntry e;
	e.sheet = &sheet;
	sheets.push_back(e);
	StyleEngine engine;
	engine.set_sheets(sheets);
	CHECK(engine.register_property("--a", "<angle>", false, true, "0deg") == "");
	StyleResult result;
	engine.update(dom, result, true);
	const NodeId a = dom.get_element_by_id(StringName("a"));
	engine.animate(dom, result, 0.0);
	engine.update(dom, result);
	dom.set_attribute(a, StringName("class"), StringName("on"));
	engine.update(dom, result);
	engine.animate(dom, result, 0.5);
	engine.update(dom, result);
	CHECK(engine.get_computed_value_text(dom, result, a, StringName("--a")) == "45deg"); // Typed: it interpolated.
	CHECK(engine.get_computed_value_text(dom, result, a, StringName("--u")) == "90deg"); // Not registered: it just changed.
}

} // namespace TestHtmlUICounterStyle
