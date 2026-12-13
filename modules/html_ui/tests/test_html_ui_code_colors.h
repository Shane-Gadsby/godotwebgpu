/**************************************************************************/
/*  test_html_ui_code_colors.h                                            */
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

#ifdef TOOLS_ENABLED

#include "../editor/html_code_colors.h"
#include "../editor/html_code_editor.h"
#include "../language/lang_colors.h"
#include "../language/lang_document.h"
#include "../style/stylesheet_variables.h"

#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/color_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Colours in the code (task 276): which values of an .html or .css text are colours and what colour each is (var() resolved through
// the document's own custom properties, the project's files and the theme), a picked colour written back in the notation it
// replaces, the WCAG contrast problems of a rule, and the editor's swatches, gutter and picker on a real CodeEdit.

namespace TestHtmlUICodeColors {

using namespace HtmlUI;

static StylesheetVariableIndex index_of(const Ref<LangDocument> &p_doc, const Vector<StylesheetFileScan> &p_more = Vector<StylesheetFileScan>()) {
	StylesheetVariableIndex index;
	for (const StylesheetFileScan &s : p_more) {
		index.set_file(s);
	}
	index.set_file(p_doc->get_variables());
	index.resolve();
	return index;
}

static Vector<LangColorSpan> colors_of(const String &p_path, const String &p_text, const Vector<StylesheetFileScan> &p_more = Vector<StylesheetFileScan>(), Ref<LangDocument> *r_doc = nullptr) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	const StylesheetVariableIndex index = index_of(doc, p_more);
	if (r_doc) {
		*r_doc = doc;
	}
	return lang_find_colors(**doc, &index);
}

static String texts_of(const Vector<LangColorSpan> &p_spans) {
	String out;
	for (const LangColorSpan &s : p_spans) {
		out += (out.is_empty() ? "" : "|") + s.text;
	}
	return out;
}

static const LangColorSpan *span_with(const Vector<LangColorSpan> &p_spans, const String &p_text) {
	for (const LangColorSpan &s : p_spans) {
		if (s.text == p_text) {
			return &s;
		}
	}
	return nullptr;
}

static bool colors_near(const Color &p_a, const Color &p_b, float p_tolerance = 0.003f) {
	return Math::abs(p_a.r - p_b.r) <= p_tolerance && Math::abs(p_a.g - p_b.g) <= p_tolerance && Math::abs(p_a.b - p_b.b) <= p_tolerance && Math::abs(p_a.a - p_b.a) <= p_tolerance;
}

static Color rgb8(int p_r, int p_g, int p_b, float p_a = 1.0f) {
	return Color(p_r / 255.0f, p_g / 255.0f, p_b / 255.0f, p_a);
}

TEST_CASE("[HtmlUI][EditorTools][Colors] every colour value is found where a colour can be: named, hex, functions, gradients, keyframes, style attributes, HTML attributes") {
	const String page =
			"<style>\n"
			":root { --brand: #3366ff; --ink: rgb(10 20 30); }\n"
			".a { color: var(--brand); background: red; border: 1px solid hsl(120 50% 50% / 0.5); }\n"
			".b { background: linear-gradient(to right, #fff, oklch(0.7 0.1 200)); font-family: red; width: 10px; }\n"
			"@keyframes k { from { color: #f00 } }\n"
			".c { box-shadow: 0 0 4px 1px rgba(0,0,0,.5), inset 0 1px #0003; accent-color: color-mix(in srgb, red 50%, blue); }\n"
			"</style>\n"
			"<p style=\"color: tomato\" fill=\"#0f0\">x</p>\n"
			"<input type=\"color\" value=\"#ff8800\"><input value=\"#123456\">\n";
	Ref<LangDocument> doc;
	const Vector<LangColorSpan> spans = colors_of("res://page.html", page, Vector<StylesheetFileScan>(), &doc);
	CHECK_EQ(texts_of(spans), String("#3366ff|rgb(10 20 30)|var(--brand)|red|hsl(120 50% 50% / 0.5)|#fff|oklch(0.7 0.1 200)|#f00|rgba(0,0,0,.5)|#0003|color-mix(in srgb, red 50%, blue)|tomato|#0f0|#ff8800"));
	// What was found is what the text says at the range, and sorted.
	int previous = -1;
	for (const LangColorSpan &s : spans) {
		CHECK_EQ(doc->get_text_in(s.range), s.text);
		CHECK_GT(s.range.begin, previous);
		previous = s.range.begin;
	}
	CHECK_EQ(span_with(spans, "#3366ff")->notation, COLOR_NOTATION_HEX);
	CHECK_EQ(span_with(spans, "#3366ff")->property, String("--brand"));
	CHECK(colors_near(span_with(spans, "#3366ff")->color, rgb8(0x33, 0x66, 0xff)));
	CHECK_EQ(span_with(spans, "rgb(10 20 30)")->notation, COLOR_NOTATION_RGB);
	CHECK(colors_near(span_with(spans, "rgb(10 20 30)")->color, rgb8(10, 20, 30)));
	CHECK_EQ(span_with(spans, "red")->notation, COLOR_NOTATION_NAMED);
	CHECK_EQ(span_with(spans, "hsl(120 50% 50% / 0.5)")->notation, COLOR_NOTATION_HSL);
	CHECK(colors_near(span_with(spans, "hsl(120 50% 50% / 0.5)")->color, Color(0.25, 0.75, 0.25, 0.5)));
	CHECK_EQ(span_with(spans, "oklch(0.7 0.1 200)")->notation, COLOR_NOTATION_OKLCH);
	CHECK_EQ(span_with(spans, "color-mix(in srgb, red 50%, blue)")->notation, COLOR_NOTATION_COLOR_MIX);
	CHECK(colors_near(span_with(spans, "color-mix(in srgb, red 50%, blue)")->color, Color(0.5, 0, 0.5)));
	CHECK_EQ(span_with(spans, "#0003")->color.a, doctest::Approx(0.2f).epsilon(0.01));
	// The arguments of a gradient are not the declaration's own colour; the others are.
	CHECK_FALSE(span_with(spans, "#fff")->direct);
	CHECK_FALSE(span_with(spans, "oklch(0.7 0.1 200)")->direct);
	CHECK(span_with(spans, "red")->direct);
	CHECK(span_with(spans, "#f00")->direct);
	// A style attribute and HTML attributes: the value's own range, quotes outside it.
	CHECK_EQ(span_with(spans, "tomato")->property, String("color"));
	CHECK_EQ(span_with(spans, "#0f0")->attribute, String("fill"));
	CHECK_EQ(span_with(spans, "#ff8800")->attribute, String("value"));
	CHECK_EQ(doc->get_text().substr(span_with(spans, "#ff8800")->range.begin - 1, 1), String("\""));
}

TEST_CASE("[HtmlUI][EditorTools][Colors] a name is a colour only where a colour can be, a hex colour or function anywhere, and nothing in comments, strings and urls") {
	const String css =
			".a { font-family: red; animation-name: blue; content: \"#fff\"; background: url(\"#fff\") no-repeat; grid-area: green; }\n"
			"/* color: #123456; */\n"
			".b { width: calc(10px + 2px); margin: #abc; transition: color 1s, background-color 2s; color-scheme: dark; border: none; }\n"
			".c { color: #12; background: #12345; outline-color: currentcolor; fill: transparent; stroke: CornflowerBlue; }\n";
	const Vector<LangColorSpan> spans = colors_of("res://t.css", css);
	CHECK_EQ(texts_of(spans), String("#abc|transparent|CornflowerBlue"));
	CHECK(colors_near(spans[2].color, rgb8(0x64, 0x95, 0xed)));
	CHECK_EQ(spans[1].color.a, 0.0f);
	// Not a style language: no colours.
	CHECK_EQ(colors_of("res://t.gd", "var c = Color(\"#fff\")\n").size(), 0);
}

// The colour of the first var() (or function with a var() in it) in a document, "none" when there is no swatch for it.
static String var_color(const String &p_css, const Vector<StylesheetFileScan> &p_more = Vector<StylesheetFileScan>()) {
	const Vector<LangColorSpan> spans = colors_of("res://t.css", p_css, p_more);
	for (const LangColorSpan &s : spans) {
		if (s.notation == COLOR_NOTATION_VAR || s.notation == COLOR_NOTATION_OTHER) {
			return "#" + s.color.to_html(s.color.a < 1.0f);
		}
	}
	return "none";
}

TEST_CASE("[HtmlUI][EditorTools][Colors] var() shows the colour the cascade gives it: the rule, the root, other files, fallbacks, and no swatch for what has no value") {
	// The rule's own custom property wins over the root's; a root rule serves a rule that has none.
	CHECK_EQ(var_color(":root { --c: #111111; } .x { --c: #222222; color: var(--c); }"), String("#222222"));
	CHECK_EQ(var_color(":root { --c: #111111; } .x { color: var(--c); }"), String("#111111"));
	// A chain, a colour function over a variable, and a variable of another file.
	CHECK_EQ(var_color(":root { --a: var(--b); --b: var(--c); --c: rgb(0 128 0); } p { color: var(--a); }"), String("#008000"));
	CHECK_EQ(var_color(":root { --mix: color-mix(in srgb, red, blue); } p { color: var(--mix); }"), String("#800080"));
	Vector<StylesheetFileScan> more;
	more.push_back(StylesheetVariables::scan_text(":root { --ext: #abcdef; }", "res://other.css"));
	CHECK_EQ(var_color("p { color: var(--ext); }", more), String("#abcdef"));
	CHECK_EQ(var_color("p { color: var(--ext); }"), String("none"));
	// No value and no fallback, a cycle, a value that is no colour: no swatch. A fallback is the colour when there is nothing else.
	CHECK_EQ(var_color("p { color: var(--missing); }"), String("none"));
	CHECK_EQ(var_color(":root { --a: var(--b); --b: var(--a); } p { color: var(--a); }"), String("none"));
	CHECK_EQ(var_color(":root { --w: 10px; } p { color: var(--w); }"), String("none"));
	CHECK_EQ(var_color("p { color: var(--missing, #0000ff); }"), String("#0000ff"));
	// A var() inside a colour function is substituted (and the swatch says so: it is no longer a plain var()).
	const Vector<LangColorSpan> inside = colors_of("res://t.css", ":root { --r: 255; } p { color: rgb(var(--r) 0 0); }");
	REQUIRE_EQ(inside.size(), 1);
	CHECK_EQ(inside[0].notation, COLOR_NOTATION_OTHER);
	CHECK(colors_near(inside[0].color, rgb8(255, 0, 0)));
	// A swatch for the custom property itself, and for a var() used where no colour is: only in properties that hold colours.
	CHECK_EQ(texts_of(colors_of("res://t.css", ":root { --c: #111; --n: 10px; } p { margin: var(--c); }")), String("#111"));
	// --theme-*: the theme's own sheet fills in what no file of the project says, and a file's :root says it over the theme.
	Vector<StylesheetFileScan> theme;
	theme.push_back(StylesheetVariables::scan_text(":root { --theme-Button-font_color: #654321; --theme-Label-font_color: #123456; }", "!theme.css"));
	CHECK_EQ(var_color("p { color: var(--theme-Button-font_color); }", theme), String("#654321"));
	CHECK_EQ(var_color(":root { --theme-Button-font_color: #00ff00; } p { color: var(--theme-Button-font_color); }", theme), String("#00ff00"));
	CHECK_EQ(var_color("p { color: var(--theme-Label-font_color); }"), String("none"));
}

TEST_CASE("[HtmlUI][EditorTools][Colors] the picked colour is written in the notation of the colour it replaces") {
	const Color orange = rgb8(255, 128, 0);
	// Hex: the length, the alpha digits and the case of the old one; the short form only when it says the same.
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "#00f"), String("#f00"));
	CHECK_EQ(lang_format_color(rgb8(0x33, 0x66, 0xff), "#000"), String("#36f"));
	CHECK_EQ(lang_format_color(rgb8(0x34, 0x66, 0xff), "#000"), String("#3466ff"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "#ABC"), String("#F00"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0, 0.5f), "#ff0000"), String("#ff000080"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "#f00f"), String("#f00f"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "#ff0000ff"), String("#ff0000ff"));
	// rgb(): spaces or commas, percent or numbers, rgb or rgba, the alpha as it was spelt.
	CHECK_EQ(lang_format_color(orange, "rgb(0 0 0)"), String("rgb(255 128 0)"));
	CHECK_EQ(lang_format_color(orange, "rgb(0, 0, 0)"), String("rgb(255, 128, 0)"));
	CHECK_EQ(lang_format_color(rgb8(255, 128, 0, 0.25f), "rgba(0, 0, 0, 0.5)"), String("rgba(255, 128, 0, 0.25)"));
	CHECK_EQ(lang_format_color(rgb8(255, 128, 0, 0.25f), "rgb(0 0 0 / 50%)"), String("rgb(255 128 0 / 25%)"));
	CHECK_EQ(lang_format_color(rgb8(255, 128, 0, 0.5f), "rgb(0, 0, 0)"), String("rgba(255, 128, 0, 0.5)"));
	CHECK_EQ(lang_format_color(rgb8(255, 128, 0, 0.5f), "rgb(0 0 0)"), String("rgb(255 128 0 / 0.5)"));
	CHECK_EQ(lang_format_color(Color(1, 0.5, 0), "rgb(0% 0% 0%)"), String("rgb(100% 50% 0%)"));
	// hsl() and hwb(): the hue's unit, the separators.
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "hsl(210 50% 40%)"), String("hsl(0 100% 50%)"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "hsl(210deg, 50%, 40%)"), String("hsl(0deg, 100%, 50%)"));
	CHECK_EQ(lang_format_color(Color(0.2, 0.4, 0.8), "hsla(10, 10%, 10%, 1)"), String("hsla(220, 60%, 50%, 1)"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "hwb(200 10% 10%)"), String("hwb(0 0% 0%)"));
	// The wide gamut notations.
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "oklch(0.5 0.1 100)"), String("oklch(0.628 0.2577 29.2)"));
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "oklch(50% 0.1 100deg)"), String("oklch(62.8% 0.2577 29.2deg)"));
	CHECK_EQ(lang_format_color(Color(1, 0.5, 0), "color(srgb 0 0 0)"), String("color(srgb 1 0.5 0)"));
	// A name stays a name when the colour has one; anything else a hex colour. A function that cannot be edited in place is replaced.
	CHECK_EQ(lang_format_color(rgb8(255, 0, 0), "blue"), String("red"));
	CHECK_EQ(lang_format_color(rgb8(0x33, 0x66, 0xcc), "red"), String("#3366cc"));
	CHECK_EQ(lang_format_color(Color(0, 0, 0, 0), "transparent"), String("transparent"));
	CHECK_EQ(lang_format_color(rgb8(0x33, 0x66, 0xcc), "var(--brand)"), String("#3366cc"));
	CHECK_EQ(lang_format_color(rgb8(0x33, 0x66, 0xcc, 0.5f), "color-mix(in srgb, red, blue)"), String("#3366cc80"));
	CHECK_EQ(lang_format_color(rgb8(0x33, 0x66, 0xcc), "light-dark(#fff, #000)"), String("#3366cc"));
	// Whatever the notation, what is written reads back as the colour picked.
	const Color picks[] = { rgb8(255, 0, 0), rgb8(12, 200, 99), rgb8(3, 3, 250), Color(0.2, 0.4, 0.8), rgb8(255, 255, 255), rgb8(0, 0, 0), rgb8(120, 120, 121, 0.5f) };
	const char *notations[] = { "#000", "#000000", "rgb(0 0 0)", "rgba(0, 0, 0, 1)", "hsl(0 0% 0%)", "hwb(0 0% 0%)", "lab(0 0 0)", "lch(0 0 0)", "oklab(0 0 0)", "oklch(0 0 0)", "color(srgb 0 0 0)", "red", "var(--x)" };
	for (const char *notation : notations) {
		for (const Color &pick : picks) {
			const String written = lang_format_color(pick, notation);
			Color back;
			REQUIRE_MESSAGE(StylesheetVariables::parse_color_text(written, back), vformat("%s as %s reads back", pick.to_html(), written).utf8().get_data());
			// 8 bit channels for most, a hair more for the 1 decimal of lab() and lch().
			const float tolerance = String(notation).begins_with("l") || String(notation).begins_with("hs") || String(notation).begins_with("hw") ? 0.012f : 0.004f;
			const CharString message = vformat("%s as %s reads back as %s", pick.to_html(), written, back.to_html()).utf8();
			if (!colors_near(back, pick, tolerance)) {
				print_line(message.get_data());
			}
			CHECK(colors_near(back, pick, tolerance));
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools][Colors] WCAG contrast: the ratio, and a warning at the text colour of a rule that is too close to its background") {
	CHECK_EQ(lang_contrast_ratio(Color(0, 0, 0), Color(1, 1, 1)), doctest::Approx(21.0).epsilon(0.001));
	CHECK_EQ(lang_contrast_ratio(Color(1, 1, 1), Color(1, 1, 1)), doctest::Approx(1.0).epsilon(0.001));
	CHECK_EQ(lang_contrast_ratio(rgb8(0x77, 0x77, 0x77), Color(1, 1, 1)), doctest::Approx(4.48).epsilon(0.002)); // The well known #777 on white.
	CHECK_EQ(lang_contrast_ratio(rgb8(0x76, 0x76, 0x76), Color(1, 1, 1)), doctest::Approx(4.54).epsilon(0.002));
	CHECK_EQ(lang_contrast_ratio(Color(1, 1, 1), rgb8(0x77, 0x77, 0x77)), lang_contrast_ratio(rgb8(0x77, 0x77, 0x77), Color(1, 1, 1)));
	CHECK_EQ(lang_contrast_threshold(false), 4.5);
	CHECK_EQ(lang_contrast_threshold(true), 3.0);

	const String css =
			":root { --ink: #888; --paper: #999; }\n"
			".a { color: #777; background: #fff }\n"
			".b { color: #767676; background-color: #fff }\n"
			".c { color: #777; background: #fff; font-size: 24px }\n"
			".d { color: #777; background: #fff; font-size: 19px; font-weight: bold }\n"
			".e { color: #777 }\n"
			".f { color: #fff; background: rgb(0 0 0 / 0.5) }\n"
			".g { color: var(--ink); background: var(--paper) }\n"
			".h { background: #fff; color: red; color: #ccc }\n"
			".i { color: #777; background: linear-gradient(#fff, #eee) }\n"
			".j { color: rgb(0 0 0 / 0.5); background: #fff }\n"
			".k { color: #777; background: #fff; font-size: 18px; font-weight: bold }\n";
	Ref<LangDocument> doc;
	const Vector<LangColorSpan> spans = colors_of("res://t.css", css, Vector<StylesheetFileScan>(), &doc);
	const Vector<LangDiagnostic> problems = lang_find_contrast_problems(**doc, spans);
	Vector<String> where;
	for (const LangDiagnostic &d : problems) {
		CHECK_EQ(d.code, String("css.low-contrast"));
		CHECK_EQ(d.severity, SEVERITY_WARNING);
		CHECK_EQ(d.property, String("color"));
		CHECK_EQ(doc->get_text_in(d.range), d.value);
		where.push_back(d.selector + " " + d.value);
	}
	// .a, .g (through var()), .h (the later colour wins), .j (half transparent text over white) and .k (18px bold is not large) fail; large
	// text (.c, .d), a pass (.b), one colour only (.e), a background that is not opaque (.f) and a gradient (.i) do not.
	CHECK_EQ(String(",").join(where), String(".a #777,.g var(--ink),.h #ccc,.j rgb(0 0 0 / 0.5),.k #777"));
	CHECK(problems[0].message.contains("4.47:1"));
	CHECK(problems[0].message.contains("4.5:1"));
	CHECK_FALSE(problems[0].message.contains("large"));
	// A style attribute is a rule too.
	const Ref<LangDocument> page = LangDocument::analyse("res://t.html", "<p style=\"color: #aaa; background: #fff\">x</p><p style=\"color: #000; background: #fff\">y</p>");
	const StylesheetVariableIndex index = index_of(page);
	const Vector<LangColorSpan> page_spans = lang_find_colors(**page, &index);
	const Vector<LangDiagnostic> page_problems = lang_find_contrast_problems(**page, page_spans);
	REQUIRE_EQ(page_problems.size(), 1);
	CHECK_EQ(page->get_text_in(page_problems[0].range), String("#aaa"));
}

static Vector<String> cascade_problems(const String &p_path, const String &p_text, Vector<String> *r_per_rule = nullptr) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	const StylesheetVariableIndex index = index_of(doc);
	const Vector<LangColorSpan> spans = lang_find_colors(**doc, &index);
	const Vector<LangDiagnostic> known = lang_find_contrast_problems(**doc, spans);
	if (r_per_rule) {
		for (const LangDiagnostic &d : known) {
			r_per_rule->push_back(d.value);
		}
	}
	Vector<String> out;
	for (const LangDiagnostic &d : lang_find_cascade_contrast_problems(**doc, spans, known)) {
		CHECK_EQ(d.code, String("css.low-contrast"));
		CHECK_EQ(doc->get_text_in(d.range), d.value);
		out.push_back(d.selector + " " + d.value);
	}
	return out;
}

TEST_CASE("[HtmlUI][EditorTools][Colors] contrast across the cascade: the text colour of one rule on the background of another, or of an ancestor") {
	const String head = "<style>\n.hero { background-color: #ffffff; }\n.hero p { color: #888888; }\n.fine { color: #000000; }\n</style>\n";
	// A text colour of one rule on a background another rule gives the parent.
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", head + "<div class=\"hero\"><p>Hello</p></div>")), String(".hero p #888888"));
	// No element has both: nothing to say. An element with no text of its own shows no colour either.
	CHECK(cascade_problems("res://t.html", head + "<div class=\"hero\"><span class=\"fine\">ok</span></div>").is_empty());
	CHECK(cascade_problems("res://t.html", head + "<div class=\"hero\"><p></p></div>").is_empty());
	CHECK(cascade_problems("res://t.html", head + "<p>Hello</p>").is_empty());
	// The colour is inherited from an ancestor, the background too.
	const String inherited = "<style>\nbody { color: #999999; }\n.panel { background: #ffffff; }\n</style>\n<body><div class=\"panel\"><section><b>text</b></section></div></body>";
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", inherited)), String("body #999999"));
	// The winner is by specificity, then by order: a more specific black beats the grey that comes later.
	const String specific = "<style>\n.hero { background: #fff; }\n.hero p { color: #000; }\np { color: #888; }\n#x { color: #888 }\n</style>\n";
	CHECK(cascade_problems("res://t.html", specific + "<div class=\"hero\"><p>a</p></div>").is_empty());
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", specific + "<div class=\"hero\"><p id=\"x\">a</p></div>")), String("#x #888"));
	// A background that is not opaque says nothing about what is below it; a rule that has both is the per-rule check's, not repeated.
	CHECK(cascade_problems("res://t.html", "<style>.hero { background: rgb(255 255 255 / 0.5); }\np { color: #888; }</style><div class=\"hero\"><p>a</p></div>").is_empty());
	Vector<String> per_rule;
	CHECK(cascade_problems("res://t.html", "<style>p { color: #888; background: #fff; }</style><p>a</p>", &per_rule).is_empty());
	CHECK_EQ(per_rule.size(), 1);
	// A rule inside an at-rule whose condition nobody knows here is not looked at (@supports, @container, @layer), and a style sheet has
	// no elements.
	CHECK(cascade_problems("res://t.html", "<style>.hero { background: #fff; }\n@supports (display: grid) { p { color: #888; } }</style><div class=\"hero\"><p>a</p></div>").is_empty());
	CHECK(cascade_problems("res://t.html", "<style>.hero { background: #fff; }\n@layer base { p { color: #888; } }</style><div class=\"hero\"><p>a</p></div>").is_empty());
	CHECK(cascade_problems("res://t.css", ".hero { background: #fff; }\n.hero p { color: #888; }").is_empty());
	// The warning is one per text colour, however many elements it fails on, and says whose background it is.
	const Vector<String> many = cascade_problems("res://t.html", head + "<div class=\"hero\"><p>a</p><p>b</p><p>c</p></div>");
	CHECK_EQ(many.size(), 1);
}

// The page's warnings with the style sheets it links (path -> text) analysed as the editor does; r_messages gets each message, r_ranges
// the text each warning sits on.
static Vector<String> linked_cascade_problems(const String &p_page_path, const String &p_page, const HashMap<String, String> &p_files, Vector<String> *r_messages = nullptr, Vector<String> *r_ranges = nullptr) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_page_path, p_page);
	const StylesheetVariableIndex index = index_of(doc);
	const Vector<LangColorSpan> spans = lang_find_colors(**doc, &index);
	const Vector<LangDiagnostic> known = lang_find_contrast_problems(**doc, spans);
	Vector<LangLinkedSheet> linked;
	for (const LangSheetLink &link : lang_find_sheet_links(**doc)) {
		const String *text = p_files.getptr(link.path);
		if (!text) {
			continue;
		}
		LangLinkedSheet sheet;
		sheet.link = link;
		sheet.document = LangDocument::analyse(link.path, *text);
		const StylesheetVariableIndex linked_index = index_of(sheet.document);
		sheet.colors = lang_find_colors(**sheet.document, &linked_index);
		linked.push_back(sheet);
	}
	Vector<String> out;
	for (const LangDiagnostic &d : lang_find_cascade_contrast_problems(**doc, spans, known, linked)) {
		CHECK_EQ(d.code, String("css.low-contrast"));
		CHECK_EQ(doc->get_text_in(d.range), d.value);
		out.push_back(d.selector + " " + d.value);
		if (r_messages) {
			r_messages->push_back(d.message);
		}
		if (r_ranges) {
			r_ranges->push_back(doc->get_text_in(d.range));
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][EditorTools][Colors] contrast across the cascade: rules inside @media are asked in the environments a page opens in") {
	const String hero = "<style>\n.hero { background: #ffffff; }\n";
	const String body = "</style>\n<div class=\"hero\"><p>Hello</p></div>";
	// A condition that holds in the default window (1280 wide, light): the rule is in the cascade.
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", hero + "@media (min-width: 600px) { p { color: #888888; } }\n" + body)), String("p #888888"));
	CHECK(cascade_problems("res://t.html", hero + "@media (min-width: 5000px) { p { color: #888888; } }\n" + body).is_empty());
	CHECK(cascade_problems("res://t.html", hero + "@media print { p { color: #888888; } }\n" + body).is_empty());
	// @media inside @media, both holding.
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", hero + "@media screen { @media (min-width: 600px) { p { color: #888888; } } }\n" + body)), String("p #888888"));
	CHECK(cascade_problems("res://t.html", hero + "@media screen { @media (min-width: 5000px) { p { color: #888888; } } }\n" + body).is_empty());
	// A later rule in an @media that holds beats the earlier one outside it: the media rule is not only an add-on. It does not hold on a
	// narrow screen, where the grey wins, and the warning says where.
	{
		Vector<String> messages;
		CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", hero + "p { color: #888888; }\n@media (min-width: 600px) { p { color: #000000; } }\n" + body, HashMap<String, String>(), &messages)), String("p #888888"));
		REQUIRE_EQ(messages.size(), 1);
		CHECK(messages[0].contains("on a narrow screen"));
	}
	CHECK_EQ(String(",").join(cascade_problems("res://t.html", hero + "p { color: #000000; }\n@media (min-width: 600px) { p { color: #888888; } }\n" + body)), String("p #888888"));
	// Only dark mode: a dark background that the text colour of the default does not suit, and the warning says so.
	const String dark = "<style>\nbody { background: #ffffff; color: #222222; }\n@media (prefers-color-scheme: dark) { body { background: #1a1a1a; } }\n</style>\n<body><p>Hello</p></body>";
	{
		const Ref<LangDocument> doc = LangDocument::analyse("res://t.html", dark);
		const StylesheetVariableIndex index = index_of(doc);
		const Vector<LangColorSpan> spans = lang_find_colors(**doc, &index);
		const Vector<LangDiagnostic> found = lang_find_cascade_contrast_problems(**doc, spans, lang_find_contrast_problems(**doc, spans));
		// body has both colours in one rule; the dark rule has only a background, so the pair across the cascade is the dark one.
		REQUIRE_EQ(found.size(), 1);
		CHECK(found[0].message.contains("in dark mode"));
		CHECK(found[0].message.contains("#222222 text on the #1a1a1a background"));
		CHECK_EQ(doc->get_text_in(found[0].range), String("#222222"));
	}
	// Only on a narrow screen.
	{
		const String narrow = "<style>\np { color: #666666; }\n.hero { background: #ffffff; }\n@media (max-width: 500px) { .hero { background: #555555; } }\n</style>\n<div class=\"hero\"><p>Hello</p></div>";
		Vector<String> found = cascade_problems("res://t.html", narrow);
		CHECK_EQ(String(",").join(found), String("p #666666"));
	}
	// A pair that fails in every environment is said once, with no environment named.
	{
		const Ref<LangDocument> doc = LangDocument::analyse("res://t.html", hero + "p { color: #aaaaaa; }\n@media (prefers-color-scheme: dark) { .hero { background: #fefefe; } }\n" + body);
		const StylesheetVariableIndex index = index_of(doc);
		const Vector<LangColorSpan> spans = lang_find_colors(**doc, &index);
		const Vector<LangDiagnostic> found = lang_find_cascade_contrast_problems(**doc, spans, lang_find_contrast_problems(**doc, spans));
		REQUIRE_EQ(found.size(), 1);
		CHECK_FALSE(found[0].message.contains("dark mode"));
	}
}

TEST_CASE("[HtmlUI][EditorTools][Colors] contrast across linked style sheets") {
	HashMap<String, String> files;
	files["res://css/site.css"] = ".hero { background: #ffffff; }\n.hero p { color: #888888; }\n";
	files["res://css/bg.css"] = ".hero { background: #ffffff; }\n";
	files["res://css/ink.css"] = "p { color: #000000; }\n";
	const String link = "<link rel=\"stylesheet\" href=\"css/site.css\">\n";
	const String page = "<div class=\"hero\"><p>Hello</p></div>";

	// The text colour is in the linked sheet: the warning is on the link, and says where the colour is.
	Vector<String> messages;
	Vector<String> ranges;
	CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", link + page, files, &messages, &ranges)), String(".hero p css/site.css"));
	REQUIRE_EQ(ranges.size(), 1);
	CHECK_EQ(ranges[0], String("css/site.css"));
	CHECK(messages[0].contains("#888888 text on the #ffffff background of .hero"));
	CHECK(messages[0].contains("site.css, line 2"));
	// Without the linked sheets given, the page alone has nothing to compare.
	CHECK(cascade_problems("res://t.html", link + page).is_empty());

	// The background is in the linked sheet and the text colour in the page: the warning is on the page's colour.
	messages.clear();
	ranges.clear();
	CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", "<link rel=\"stylesheet\" href=\"css/bg.css\">\n<style>p { color: #888888; }</style>\n" + page, files, &messages, &ranges)), String("p #888888"));
	CHECK_EQ(ranges[0], String("#888888"));
	CHECK(messages[0].contains("of .hero in bg.css"));

	// Document order decides: a linked sheet after the page's own <style> wins on equal specificity, one before it loses.
	const String own = "<style>.hero { background: #ffffff; }\np { color: #888888; }</style>\n";
	CHECK(linked_cascade_problems("res://t.html", own + "<link rel=\"stylesheet\" href=\"css/ink.css\">\n" + page, files).is_empty());
	CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", "<link rel=\"stylesheet\" href=\"css/ink.css\">\n" + own + page, files)), String("p #888888"));

	// @import of a sheet in a <style>: the imported rules come before the importing sheet's own.
	CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", "<style>@import \"css/ink.css\";\n.hero { background: #ffffff; }\np { color: #888888; }</style>\n" + page, files)), String("p #888888"));
	CHECK(linked_cascade_problems("res://t.html", "<style>@import \"css/ink.css\";\n.hero { background: #ffffff; }\n</style>\n" + page, files).is_empty());
	Vector<String> ranges2;
	CHECK_EQ(String(",").join(linked_cascade_problems("res://t.html", "<style>@import \"css/site.css\";</style>\n" + page, files, nullptr, &ranges2)), String(".hero p css/site.css"));
	CHECK_EQ(ranges2[0], String("css/site.css"));

	// What is not a link to a sheet of the project.
	const Ref<LangDocument> doc = LangDocument::analyse("res://pages/t.html",
			"<link rel=\"stylesheet\" href=\"../css/a.css\"><link rel=\"stylesheet\" href=\"https://x.test/b.css\"><link rel=\"stylesheet\" media=\"print\" href=\"c.css\">"
			"<link rel=\"icon\" href=\"d.css\"><link rel=\"alternate stylesheet\" href=\"e.css\"><link rel=\"stylesheet\" href=\"f.txt\">"
			"<style>@import url(g.css) screen; @import url(h.css) layer(x); @import url(\"i.css\");</style>");
	Vector<String> paths;
	for (const LangSheetLink &l : lang_find_sheet_links(**doc)) {
		paths.push_back(l.path + (l.imported ? "!" : ""));
	}
	CHECK_EQ(String(",").join(paths), String("res://css/a.css,res://pages/i.css!"));
	CHECK(lang_find_sheet_links(**LangDocument::analyse("res://t.css", "@import \"a.css\";")).is_empty());
}

// ---- The editor ----

static CodeEdit *make_edit(const String &p_path, const String &p_text) {
	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	return edit;
}

// Shows the edit the way the editor does: in the tree with a size, drawn once, the analysis done.
static void show_edit(CodeEdit *p_edit) {
	SceneTree::get_singleton()->get_root()->add_child(p_edit);
	p_edit->set_size(Size2(700, 300));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(p_edit);
	REQUIRE(editor);
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(editor->is_document_current());
	p_edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
}

[[maybe_unused]] static void redraw(CodeEdit *p_edit) {
	p_edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
}

static void close_edit(CodeEdit *p_edit) {
	SceneTree::get_singleton()->get_root()->remove_child(p_edit);
	memdelete(p_edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] the editor has a swatch at the end of the line for every colour, and a gutter swatch for the first") {
	const String css = ".a { color: #3366ff; background: red; }\n.b { margin: 0 }\n.c { border: 1px solid rgb(10 20 30); }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_EQ(colors->get_colors().size(), 3);
	CHECK_EQ(colors->get_colors()[1].text, String("red"));

	// The swatches of a line follow its text, left to right; a line without colours has none.
	const Rect2 first = colors->get_swatch_rect(0);
	const Rect2 second = colors->get_swatch_rect(1);
	const Rect2 third = colors->get_swatch_rect(2);
	const Rect2i line0_end = edit->get_rect_at_line_column(0, edit->get_line(0).length());
	CHECK_GT(first.size.x, 4);
	CHECK_GT(first.position.x, line0_end.position.x - 2);
	CHECK_GT(second.position.x, first.position.x + first.size.x);
	CHECK_EQ(second.position.y, first.position.y);
	CHECK_GT(third.position.y, second.position.y);
	CHECK_GT(third.position.x, 0);
	// The gutter is there, wide enough, and its first swatch is that of the first colour of the line.
	REQUIRE_GE(edit->get_gutter_count(), 1);
	int gutter = -1;
	for (int i = 0; i < edit->get_gutter_count(); i++) {
		if (edit->get_gutter_name(i) == "html_colors") {
			gutter = i;
		}
	}
	REQUIRE_GE(gutter, 0);
	CHECK_GT(edit->get_gutter_width(gutter), 8);
	CHECK(edit->is_gutter_clickable(gutter));
	CHECK_GT(colors->get_gutter_swatch_rect(0).size.x, 0);
	CHECK_EQ(colors->get_gutter_swatch_rect(1).position.x, -1.0f); // .b has no colour.
	CHECK_EQ(colors->find_color_at(0, 13), 0);
	CHECK_EQ(colors->find_color_at(0, 3), -1);
	close_edit(edit);

	// A file with no colours takes no room, and a language that is not ours gets nothing.
	CodeEdit *plain = make_edit("res://t.css", ".a { margin: 0 }\n");
	show_edit(plain);
	HtmlCodeColors *none = HtmlCodeColors::get_for(plain);
	REQUIRE(none);
	CHECK_EQ(none->get_colors().size(), 0);
	for (int i = 0; i < plain->get_gutter_count(); i++) {
		CHECK_NE(plain->get_gutter_name(i), String("html_colors"));
	}
	close_edit(plain);
	CodeEdit *text = make_edit("res://t.txt", "color: #fff\n");
	SceneTree::get_singleton()->get_root()->add_child(text);
	text->set_size(Size2(300, 100));
	MessageQueue::get_singleton()->flush();
	CHECK_EQ(HtmlCodeColors::get_for(text)->get_colors().size(), 0);
	close_edit(text);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] a click on a swatch opens the picker, and what is picked is written in the notation of the colour, as one undo step") {
	const String css = ".a { color: rgb(10 20 30); background: #3366ff; }\n.b { border-color: hsl(120, 50%, 50%); }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_EQ(colors->get_colors().size(), 3);
	REQUIRE_GT(colors->get_swatch_rect(1).size.x, 0);

	// A real click, on the second swatch of line 0.
	CHECK_FALSE(colors->is_picking());
	const Point2 click = edit->get_global_position() + colors->get_swatch_rect(1).get_center();
	SEND_GUI_MOUSE_BUTTON_EVENT(click, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(click, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	REQUIRE(colors->is_picking());
	ColorPicker *picker = colors->get_picker();
	REQUIRE(picker);
	CHECK(colors_near(picker->get_pick_color(), rgb8(0x33, 0x66, 0xff)));
	CHECK_EQ(edit->get_text(), css); // Opening writes nothing.

	// The picker's own signal is what writes, and a drag writes again and again over the same place.
	picker->emit_signal(SNAME("color_changed"), Color(1, 0, 0));
	CHECK_EQ(edit->get_line(0), String(".a { color: rgb(10 20 30); background: #ff0000; }"));
	picker->emit_signal(SNAME("color_changed"), rgb8(0x12, 0x34, 0x56));
	CHECK_EQ(edit->get_line(0), String(".a { color: rgb(10 20 30); background: #123456; }"));
	colors->close_picker();
	CHECK_FALSE(colors->is_picking());
	CHECK_EQ(edit->get_line(1), String(".b { border-color: hsl(120, 50%, 50%); }"));
	// Everything picked while the picker was open is one step.
	edit->undo();
	CHECK_EQ(edit->get_text(), css);
	edit->redo();
	CHECK_EQ(edit->get_line(0), String(".a { color: rgb(10 20 30); background: #123456; }"));
	edit->undo();

	// The other notations on the other swatches: the function, the separators.
	for (int i = 0; i < 400 && !HtmlCodeEditor::get_for(edit)->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(colors->open_picker(0));
	colors->apply_picked_color(rgb8(255, 128, 0));
	CHECK_EQ(edit->get_line(0), String(".a { color: rgb(255 128 0); background: #3366ff; }"));
	colors->close_picker();
	edit->undo();
	REQUIRE_EQ(colors->get_colors().size(), 3);
	REQUIRE(colors->open_picker(2));
	colors->apply_picked_color(rgb8(255, 0, 0, 0.5f));
	CHECK_EQ(edit->get_line(1), String(".b { border-color: hsla(0, 100%, 50%, 0.5); }"));
	colors->close_picker();
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] a var() swatch shows the variable's colour; a plain pick edits the variable, Shift+click replaces the use, a variable of the picker's list writes var(--name)") {
	const String css = ":root { --brand: #3366ff; --ink: #222; }\n.a { color: var(--brand); }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_EQ(colors->get_colors().size(), 3);
	CHECK_EQ(colors->get_colors()[2].text, String("var(--brand)"));
	CHECK_EQ(colors->get_colors()[2].variable, String("--brand"));
	CHECK(colors_near(colors->get_colors()[2].color, rgb8(0x33, 0x66, 0xff)));
	// The swatch of the variable's own declaration is a swatch too.
	CHECK_EQ(colors->get_colors()[0].text, String("#3366ff"));

	// A plain pick on the var() changes --brand, in the notation it was written in, and leaves the use as it is.
	REQUIRE(colors->open_picker(2));
	CHECK(colors_near(colors->get_picker()->get_pick_color(), rgb8(0x33, 0x66, 0xff)));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK_EQ(edit->get_line(0), String(":root { --brand: #00ff00; --ink: #222; }"));
	CHECK_EQ(edit->get_line(1), String(".a { color: var(--brand); }"));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(1, 0, 0));
	CHECK_EQ(edit->get_line(0), String(":root { --brand: #ff0000; --ink: #222; }"));
	colors->close_picker();
	edit->undo();
	CHECK_EQ(edit->get_text(), css);

	// A variable chosen in the picker comes first and says which, then the colour: this use points at it, the declarations stay.
	REQUIRE(colors->open_picker(2));
	colors->get_picker()->emit_signal(SNAME("named_color_picked"), "--ink", Variant(), Dictionary());
	colors->get_picker()->emit_signal(SNAME("color_changed"), rgb8(0x22, 0x22, 0x22));
	CHECK_EQ(edit->get_line(0), String(":root { --brand: #3366ff; --ink: #222; }"));
	CHECK_EQ(edit->get_line(1), String(".a { color: var(--ink); }"));
	// A pick that is not from the list afterwards replaces the use: a colour in the notation of the original, hex, a var() having none.
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK_EQ(edit->get_line(1), String(".a { color: #00ff00; }"));
	colors->close_picker();
	edit->undo();
	CHECK_EQ(edit->get_text(), css);

	// Shift+click: the var() itself is replaced.
	REQUIRE(colors->open_picker(2, Rect2(), true));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK_EQ(edit->get_line(0), String(":root { --brand: #3366ff; --ink: #222; }"));
	CHECK_EQ(edit->get_line(1), String(".a { color: #00ff00; }"));
	colors->close_picker();
	edit->undo();
	CHECK_EQ(edit->get_text(), css);

	// A read-only editor shows the swatches but opens no picker.
	edit->set_editable(false);
	CHECK_FALSE(colors->open_picker(2));
	edit->set_editable(true);
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] a pick follows a var() of a var() to the declaration that holds the colour, and keeps !important") {
	const String css = ":root { --base: rgb(10 20 30) !important; --alias: var(--base); --none: var(--missing); }\n.a { color: var(--alias); }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	int use = -1;
	for (int i = 0; i < colors->get_colors().size(); i++) {
		if (colors->get_colors()[i].text == "var(--alias)" && colors->get_colors()[i].range.begin > css.find("\n")) {
			use = i;
		}
	}
	REQUIRE_GE(use, 0);
	REQUIRE(colors->open_picker(use));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK_EQ(edit->get_line(0), String(":root { --base: rgb(0 255 0) !important; --alias: var(--base); --none: var(--missing); }"));
	colors->close_picker();
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] the gutter swatch opens the picker on the colour under the caret, else the first of the line") {
	const String css = ".a { color: #111111; background: #eeeeee; }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	int gutter = -1;
	for (int i = 0; i < edit->get_gutter_count(); i++) {
		if (edit->get_gutter_name(i) == "html_colors") {
			gutter = i;
		}
	}
	REQUIRE_GE(gutter, 0);
	edit->set_caret_line(0);
	edit->set_caret_column(0);
	edit->emit_signal(SNAME("gutter_clicked"), 0, gutter);
	REQUIRE(colors->is_picking());
	CHECK(colors_near(colors->get_picker()->get_pick_color(), rgb8(0x11, 0x11, 0x11)));
	colors->close_picker();
	edit->set_caret_column(css.find("#eeeeee") + 2);
	edit->emit_signal(SNAME("gutter_clicked"), 0, gutter);
	REQUIRE(colors->is_picking());
	CHECK(colors_near(colors->get_picker()->get_pick_color(), rgb8(0xee, 0xee, 0xee)));
	colors->close_picker();
	// A click in another gutter is not ours.
	edit->emit_signal(SNAME("gutter_clicked"), 0, gutter + 1);
	CHECK_FALSE(colors->is_picking());
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Colors] the editor reports a contrast problem as typing makes the document, and clears it when the colours are fixed") {
	CodeEdit *edit = make_edit("res://t.css", ".a { color: #777; background: #fff; }\n");
	show_edit(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_EQ(colors->get_contrast_problems().size(), 1);
	CHECK_EQ(colors->get_contrast_problems()[0].code, String("css.low-contrast"));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	edit->set_text(".a { color: #000; background: #fff; }\n");
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK_EQ(colors->get_contrast_problems().size(), 0);
	edit->insert_text("x", 0, 0);
	edit->select(0, 0, 0, 1);
	edit->set_text(".a { color: #777; background: #fff; }\n");
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK_EQ(colors->get_contrast_problems().size(), 1);
	close_edit(edit);
}

} // namespace TestHtmlUICodeColors

#endif // TOOLS_ENABLED
