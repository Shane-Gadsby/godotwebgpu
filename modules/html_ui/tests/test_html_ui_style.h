/**************************************************************************/
/*  test_html_ui_style.h                                                  */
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
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"

// Style package: values, calc(), colours, var(), cascade, inheritance, media queries, shorthands, UA defaults and
// transitions/animations at fixed times. Expected numbers follow the specifications and Chrome's getComputedStyle.

namespace TestHtmlUIStyle {

using namespace HtmlUI;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	Page(const String &p_html, const String &p_css = String(), bool p_ua = true) {
		html_parse_document(p_html, dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		engine.set_user_agent_sheet_enabled(p_ua);
		engine.update(dom, result, true);
	}
	void restyle(const String &p_css) {
		sheet = CssStyleSheetData();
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
	String computed(const String &p_id, const String &p_prop) {
		return engine.get_computed_value_text(dom, result, id(p_id), StringName(p_prop));
	}
	void update() { engine.update(dom, result); }
	void set_attr(const String &p_id, const String &p_name, const String &p_value) {
		dom.set_attribute(id(p_id), StringName(p_name), p_value);
		update();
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

// Parses one declaration's value for a longhand into a fresh style (font-size 20px, root 10px, viewport 1000x500).
static bool apply_one(const String &p_prop, const String &p_value, ComputedStyle &r_style) {
	r_style.font_size = 20.0f;
	StyleContext ctx;
	ctx.style = &r_style;
	ctx.root_font_size = 10.0f;
	ctx.viewport_w = 1000;
	ctx.viewport_h = 500;
	CssTokenList t = toks(p_value);
	CssProp p = css_property_from_name(StringName(p_prop));
	REQUIRE(p != CSS_PROP_INVALID);
	return css_apply_longhand(p, t.ptr(), t.size(), ctx);
}

static String value_of(const String &p_prop, const String &p_value) {
	ComputedStyle s;
	if (!apply_one(p_prop, p_value, s)) {
		return "<invalid>";
	}
	return css_serialize_property(css_property_from_name(StringName(p_prop)), s);
}

TEST_CASE("[HtmlUI][Style] property table is consistent") {
	CHECK(css_is_supported_property("display"));
	CHECK(css_is_supported_property("margin"));
	CHECK(css_is_supported_property("word-wrap"));
	CHECK_FALSE(css_is_supported_property("bogus"));
	CHECK(css_property_from_name("margin-inline-start") == CSS_PROP_MARGIN_INLINE_START); // logical: applied as left or right by direction
	CHECK(css_logical_to_physical(CSS_PROP_MARGIN_INLINE_START, false) == CSS_PROP_MARGIN_LEFT);
	CHECK(css_logical_to_physical(CSS_PROP_MARGIN_INLINE_START, true) == CSS_PROP_MARGIN_RIGHT);
	CHECK(css_property_from_name("margin-block-start") == CSS_PROP_MARGIN_BLOCK_START); // logical too: the side follows the writing mode
	CHECK(css_logical_to_physical(CSS_PROP_MARGIN_BLOCK_START, false) == CSS_PROP_MARGIN_TOP);
	CHECK(css_logical_to_physical(CSS_PROP_MARGIN_BLOCK_START, false, WRITING_MODE_VERTICAL_RL) == CSS_PROP_MARGIN_RIGHT);
	CHECK(css_logical_to_physical(CSS_PROP_INLINE_SIZE, false, WRITING_MODE_VERTICAL_LR) == CSS_PROP_HEIGHT);
	CHECK(css_is_inherited(CSS_PROP_COLOR));
	CHECK_FALSE(css_is_inherited(CSS_PROP_WIDTH));
	CHECK(css_is_shorthand(CSS_PROP_BORDER));
	CHECK_FALSE(css_is_shorthand(CSS_PROP_WIDTH));
	CHECK(css_get_supported_properties().size() > 180);
}

TEST_CASE("[HtmlUI][Style] every longhand's initial text computes to the initial style") {
	const ComputedStyle &init = css_initial_style();
	for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
		CssProp p = (CssProp)i;
		if (p == CSS_PROP_FONT_FAMILY || p == CSS_PROP_FONT_SIZE || p == CSS_PROP_BACKGROUND_POSITION_X || p == CSS_PROP_BACKGROUND_POSITION_Y) {
			continue; // The initial style leaves family empty (the engine's default) and font-size keyword is `medium`.
		}
		ComputedStyle s;
		CssTokenList t = toks(css_property_table[i].initial);
		StyleContext ctx;
		ctx.style = &s;
		INFO(css_property_table[i].name);
		REQUIRE(css_apply_longhand(p, t.ptr(), t.size(), ctx));
		if (p == CSS_PROP_BORDER_TOP_COLOR || p == CSS_PROP_BORDER_RIGHT_COLOR || p == CSS_PROP_BORDER_BOTTOM_COLOR || p == CSS_PROP_BORDER_LEFT_COLOR || p == CSS_PROP_OUTLINE_COLOR || p == CSS_PROP_TEXT_DECORATION_COLOR) {
			continue;
		}
		CHECK(css_serialize_property(p, s) == css_serialize_property(p, init));
	}
}

TEST_CASE("[HtmlUI][Style] lengths and units") {
	CHECK(value_of("width", "10px") == "10px");
	CHECK(value_of("width", "1in") == "96px");
	CHECK(value_of("width", "2.54cm") == "96px");
	CHECK(value_of("width", "25.4mm") == "96px");
	CHECK(value_of("width", "72pt") == "96px");
	CHECK(value_of("width", "6pc") == "96px");
	CHECK(value_of("width", "2em") == "40px");
	CHECK(value_of("width", "3rem") == "30px");
	CHECK(value_of("width", "10vw") == "100px");
	CHECK(value_of("width", "10vh") == "50px");
	CHECK(value_of("width", "10vmin") == "50px");
	CHECK(value_of("width", "10vmax") == "100px");
	CHECK(value_of("width", "10svw") == "100px");
	CHECK(value_of("width", "10dvh") == "50px");
	CHECK(value_of("width", "50%") == "50%");
	CHECK(value_of("width", "auto") == "auto");
	CHECK(value_of("width", "fit-content") == "fit-content");
	CHECK(value_of("width", "min-content") == "min-content");
	CHECK(value_of("width", "-5px") == "<invalid>");
	CHECK(value_of("width", "10") == "<invalid>");
	CHECK(value_of("width", "0") == "0px");
	CHECK(value_of("margin-left", "-5px") == "-5px");
	CHECK(value_of("max-width", "none") == "none");
	CHECK(value_of("font-size", "1.5em") == "24px"); // Relative to the parent (initial 16px).
	CHECK(value_of("font-size", "large") == "18px");
	CHECK(value_of("line-height", "1.5") == "30px");
	CHECK(value_of("line-height", "normal") == "normal");
	CHECK(value_of("letter-spacing", "2px") == "2px");
}

TEST_CASE("[HtmlUI][Style] calc, min, max, clamp") {
	CHECK(value_of("width", "calc(10px + 5px)") == "15px");
	CHECK(value_of("width", "calc(10px * 2 + 4px)") == "24px");
	CHECK(value_of("width", "calc(100px / 4)") == "25px");
	CHECK(value_of("width", "calc(2 * (3px + 1px))") == "8px");
	CHECK(value_of("width", "calc(50% + 10px)") == "calc(50% + 10px)");
	CHECK(value_of("width", "calc(50% - 10px)") == "calc(50% - 10px)");
	CHECK(value_of("width", "calc(1em + 1rem)") == "30px");
	CHECK(value_of("width", "min(10px, 20px)") == "10px");
	CHECK(value_of("width", "max(10px, 20px)") == "20px");
	CHECK(value_of("width", "clamp(10px, 50px, 30px)") == "30px");
	CHECK(value_of("width", "min(10%, 20%)") == "10%");
	CHECK(value_of("width", "calc(1px + 1)") == "<invalid>");
	CHECK(value_of("width", "calc(1px * 2px)") == "<invalid>");
	CHECK(value_of("width", "calc(1px / 0)") == "<invalid>");
	CHECK(value_of("opacity", "calc(1 / 4)") == "0.25");
	CHECK(value_of("opacity", "50%") == "0.5");
	CHECK(value_of("padding-left", "calc(-5px)") == "-5px"); // Clamped at use time.
	CHECK(value_of("padding-left", "-5px") == "<invalid>");

	// An expression that cannot reduce keeps its tree and resolves against the basis.
	ComputedStyle s;
	REQUIRE(apply_one("width", "clamp(10px, 5%, 100px)", s));
	CHECK(s.width.calc.is_valid());
	CHECK_NEAR(s.width.resolve(200), 10.0);
	CHECK_NEAR(s.width.resolve(1000), 50.0);
	CHECK_NEAR(s.width.resolve(5000), 100.0);
	ComputedStyle t;
	REQUIRE(apply_one("width", "calc(100% - 30px)", t));
	CHECK_FALSE(t.width.calc.is_valid());
	CHECK_NEAR(t.width.percent, 100.0);
	CHECK_NEAR(t.width.px, -30.0);
	CHECK_NEAR(t.width.resolve(300), 270.0);
	CHECK(t.width.resolve(-1) == -30.0f); // Indefinite basis: the percentage counts as 0.
	ComputedStyle u;
	REQUIRE(apply_one("width", "clamp(10px, 5%, 100px)", u));
	CHECK(u.width == s.width);
}

TEST_CASE("[HtmlUI][Style] colours") {
	CHECK(value_of("color", "red") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "RebeccaPurple") == "rgb(102, 51, 153)");
	CHECK(value_of("color", "#f00") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "#00ff0080") == "rgba(0, 255, 0, 0.5)");
	CHECK(value_of("color", "#abcd") == "rgba(170, 187, 204, 0.867)");
	CHECK(value_of("color", "rgb(1, 2, 3)") == "rgb(1, 2, 3)");
	CHECK(value_of("color", "rgb(1 2 3 / 50%)") == "rgba(1, 2, 3, 0.5)");
	CHECK(value_of("color", "rgba(0, 0, 0, 0.2)") == "rgba(0, 0, 0, 0.2)");
	CHECK(value_of("color", "rgb(100% 0% 0%)") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "hsl(120, 100%, 50%)") == "rgb(0, 255, 0)");
	CHECK(value_of("color", "hsl(240deg 100% 50%)") == "rgb(0, 0, 255)");
	CHECK(value_of("color", "hsla(0, 0%, 50%, 0.5)") == "rgba(128, 128, 128, 0.5)");
	CHECK(value_of("color", "hwb(0 0% 0%)") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "hwb(0 100% 100%)") == "rgb(128, 128, 128)");
	CHECK(value_of("color", "transparent") == "rgba(0, 0, 0, 0)");
	CHECK(value_of("color", "lab(54.29173% 80.8049 69.8910)") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "lab(100% 0 0)") == "rgb(255, 255, 255)");
	CHECK(value_of("color", "oklab(1 0 0)") == "rgb(255, 255, 255)");
	CHECK(value_of("color", "oklch(0.628 0.2577 29.23)") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "color(srgb 1 0 0)") == "rgb(255, 0, 0)");
	CHECK(value_of("color", "color-mix(in srgb, red, blue)") == "rgb(128, 0, 128)");
	CHECK(value_of("color", "color-mix(in srgb, red 25%, blue)") == "rgb(64, 0, 191)");
	CHECK(value_of("color", "color-mix(in srgb, white, transparent)") == "rgba(255, 255, 255, 0.5)");
	CHECK(value_of("color", "rgb(1, 2)") == "<invalid>");
	CHECK(value_of("color", "#12") == "<invalid>");
	CHECK(value_of("color", "notacolor") == "<invalid>");
	CHECK(value_of("background-color", "currentcolor") == "rgb(0, 0, 0)");
	CHECK(value_of("border-top-color", "Highlight") == "rgb(53, 132, 228)");
}

TEST_CASE("[HtmlUI][Style] var() with fallbacks, chains and cycles") {
	Page p("<div id=a><div id=b><span id=c></span></div></div>",
			"#a { --x: 10px; --y: var(--x); --z: var(--missing, 7px); width: var(--y) }"
			"#b { --x: 20px; width: var(--y, 1px); height: var(--z); margin-left: var(--nope, 3px) }"
			"#c { --a: var(--b); --b: var(--a); width: var(--a, 99px); height: var(--q var(--bad)); padding-left: var(--c-undefined) }");
	CHECK(p.computed("a", "width") == "10px");
	CHECK(p.computed("a", "--y") == "10px");
	CHECK(p.computed("a", "--z") == "7px");
	// --y was resolved on #a with --x: 10px, and inherits as a value (not re-substituted).
	CHECK(p.computed("b", "width") == "10px");
	CHECK(p.computed("b", "height") == "7px");
	CHECK(p.computed("b", "margin-left") == "3px");
	CHECK(p.computed("b", "--x") == "20px");
	// Cycle: both custom properties are invalid, so the fallback is used.
	CHECK(p.computed("c", "--a") == "");
	CHECK(p.computed("c", "--b") == "");
	CHECK(p.computed("c", "width") == "99px");
	// Invalid at computed-value time: padding falls back to its initial value, height to initial (auto).
	CHECK(p.computed("c", "padding-left") == "0px");
	CHECK(p.computed("c", "height") == "auto");
}

TEST_CASE("[HtmlUI][Style] var() inside shorthands and with CSS-wide keywords") {
	Page p("<div id=a></div><div id=b></div>",
			"#a { --m: 4px 8px; --w: 2px; margin: var(--m); border: var(--w) solid red }"
			"#b { margin: var(--none) }");
	CHECK(p.computed("a", "margin-top") == "4px");
	CHECK(p.computed("a", "margin-right") == "8px");
	CHECK(p.computed("a", "margin-left") == "8px");
	CHECK(p.computed("a", "border-top-width") == "2px");
	CHECK(p.computed("a", "border-left-color") == "rgb(255, 0, 0)");
	CHECK(p.computed("b", "margin-top") == "0px");
}

TEST_CASE("[HtmlUI][Style] cascade: specificity, order, importance, origins") {
	Page p("<div id=a class=c style='width: 5px'></div><p id=p></p><div id=x class=c></div>",
			"div { width: 1px; height: 1px }"
			".c { width: 2px; height: 2px !important }"
			"#a { height: 3px }"
			"div.c { width: 4px }"
			"#a { width: 6px }"
			"p { margin-top: 1px !important }"
			"#p { margin-top: 2px }"
			"#x { width: 7px } #x { width: 8px }");
	// Inline beats every normal rule; !important beats inline-free higher specificity.
	CHECK(p.computed("a", "width") == "5px");
	CHECK(p.computed("a", "height") == "2px");
	CHECK(p.computed("x", "width") == "8px"); // Same specificity, later wins.
	// Author !important beats the author normal rule; UA margin (1em) loses to author.
	CHECK(p.computed("p", "margin-top") == "1px");
	CHECK(p.computed("p", "margin-bottom") == "16px"); // UA: 1em at 16px.
	p.restyle("p { margin-bottom: 4px } #p { margin-bottom: 9px }");
	CHECK(p.computed("p", "margin-bottom") == "9px");
}

TEST_CASE("[HtmlUI][Style] cascade: inline !important and later invalid declarations") {
	Page p("<div id=a style='width: 5px !important'></div><div id=b></div>",
			"#a { width: 1px !important } #b { width: 10px; width: bogus; width: calc(1px +); height: 7px; height: 8px }");
	CHECK(p.computed("a", "width") == "5px");
	CHECK(p.computed("b", "width") == "10px"); // Invalid declarations do not take part in the cascade.
	CHECK(p.computed("b", "height") == "8px");
}

TEST_CASE("[HtmlUI][Style] inheritance and CSS-wide keywords") {
	Page p("<div id=a><div id=b><span id=c></span></div></div><div id=d></div>",
			"#a { color: red; border-top: 3px solid blue; font-size: 20px; padding-left: 7px; text-indent: 5px }"
			"#b { padding-left: inherit; color: unset; border-top-width: unset }"
			"#c { color: initial; font-size: 1.5em; width: 50%; --k: v }"
			"#d { color: green; margin-top: 5px }");
	CHECK(p.computed("b", "color") == "rgb(255, 0, 0)"); // Inherited.
	CHECK(p.computed("c", "color") == "rgb(0, 0, 0)"); // initial
	CHECK(p.computed("b", "border-top-style") == "none"); // Not inherited.
	CHECK(p.computed("b", "border-top-width") == "0px");
	CHECK(p.computed("b", "padding-left") == "7px"); // Explicit inherit.
	CHECK(p.computed("c", "padding-left") == "0px");
	CHECK(p.computed("c", "font-size") == "30px"); // 1.5em of the parent's 20px.
	CHECK(p.computed("c", "text-indent") == "5px");
	CHECK(p.computed("c", "width") == "50%");
	CHECK(p.computed("c", "--k") == "v");
	CHECK(p.computed("b", "--k") == "");
	CHECK(p.computed("d", "color") == "rgb(0, 128, 0)");
}

TEST_CASE("[HtmlUI][Style] relative units resolve at computed time") {
	Page p("<div id=a><div id=b></div></div>",
			"html { font-size: 10px } #a { font-size: 2rem; width: 5em; padding: 1rem } #b { font-size: 50%; width: 10em; margin-left: 3ex }"
			"#a { height: 10vw }");
	CHECK(p.computed("a", "font-size") == "20px");
	CHECK(p.computed("a", "width") == "100px");
	CHECK(p.computed("a", "padding-top") == "10px");
	CHECK(p.computed("b", "font-size") == "10px");
	CHECK(p.computed("b", "width") == "100px");
	CHECK(p.computed("a", "height") == "128px"); // 10vw of the default 1280px viewport.
	MediaEnvironment env = p.engine.get_environment();
	env.viewport_size = Vector2(500, 400);
	p.engine.set_environment(env);
	p.update();
	CHECK(p.computed("a", "height") == "50px");
}

TEST_CASE("[HtmlUI][Style] UA stylesheet defaults match Chrome") {
	Page p("<body><div id=d></div><span id=s></span><h1 id=h1>t</h1><h2 id=h2></h2><h3 id=h3></h3><p id=p></p>"
		   "<ul id=ul><li id=li></li></ul><pre id=pre></pre><code id=code></code><b id=b></b><em id=em></em>"
		   "<a id=a href='x'></a><a id=na></a><span id=hid hidden></span><button id=btn></button><godot-slot id=slot></godot-slot>"
		   "<hr id=hr><img id=img><input id=in></body>");
	CHECK(p.computed("d", "display") == "block");
	CHECK(p.computed("s", "display") == "inline");
	CHECK(p.computed("hid", "display") == "none");
	CHECK(p.computed("slot", "display") == "block");
	CHECK(p.style("d").margin[0].px == 0.0f);
	NodeId body = p.dom.get_body();
	const ComputedStyle *bs = p.result.get(p.dom, body);
	REQUIRE(bs);
	CHECK(bs->margin[0].px == 8.0f);
	CHECK(bs->margin[3].px == 8.0f);
	CHECK(bs->display == DISPLAY_BLOCK);
	CHECK(p.computed("h1", "font-size") == "32px");
	CHECK(p.computed("h1", "margin-top") == "21.44px");
	CHECK(p.computed("h1", "font-weight") == "700");
	CHECK(p.computed("h2", "font-size") == "24px");
	CHECK(p.computed("h2", "margin-top") == "19.92px");
	CHECK(p.computed("h3", "font-size") == "18.72px");
	CHECK(p.computed("p", "margin-top") == "16px");
	CHECK(p.computed("p", "margin-bottom") == "16px");
	CHECK(p.computed("p", "margin-left") == "0px");
	CHECK(p.computed("ul", "padding-left") == "40px");
	CHECK(p.computed("ul", "list-style-type") == "disc");
	CHECK(p.computed("li", "display") == "list-item");
	CHECK(p.computed("pre", "font-family") == "monospace");
	CHECK(p.computed("pre", "font-size") == "13px");
	CHECK(p.computed("pre", "white-space") == "pre");
	CHECK(p.computed("code", "font-size") == "13px");
	CHECK(p.computed("b", "font-weight") == "700");
	CHECK(p.computed("em", "font-style") == "italic");
	CHECK(p.computed("a", "color") == "rgb(0, 0, 238)");
	CHECK(p.computed("a", "text-decoration-line") == "underline");
	CHECK(p.computed("a", "cursor") == "pointer");
	CHECK(p.computed("na", "text-decoration-line") == "none");
	CHECK(p.computed("btn", "display") == "inline-block");
	CHECK(p.computed("btn", "padding-left") == "6px");
	CHECK(p.computed("btn", "font-size") == "13.3333px");
	CHECK(p.computed("hr", "display") == "block");
	CHECK(p.computed("hr", "border-top-width") == "1px");
	CHECK(p.computed("hr", "border-top-style") == "inset");
	CHECK(p.computed("in", "display") == "inline-block");
	CHECK(p.computed("img", "display") == "inline");
	// Without the UA sheet nothing is applied.
	Page q("<body><h1 id=h1>t</h1></body>", "", false);
	CHECK(q.computed("h1", "font-size") == "16px");
	CHECK(q.computed("h1", "display") == "inline");
}

TEST_CASE("[HtmlUI][Style] keyword font sizes under monospace and blockification") {
	Page p("<div id=a style='font-family: monospace'><span id=b></span></div><div id=c style='font-family: monospace; font-size: 16px'></div>"
		   "<div id=d style='font-family: monospace, serif'></div><div id=e style='font-size: large; font-family: monospace'></div>"
		   "<div style='display: flex'><span id=f></span></div><span id=g style='float: left'></span>"
		   "<span id=h style='position: absolute; display: inline-block'></span>");
	CHECK(p.computed("a", "font-size") == "13px");
	CHECK(p.computed("b", "font-size") == "13px");
	CHECK(p.computed("c", "font-size") == "16px");
	CHECK(p.computed("d", "font-size") == "16px");
	CHECK(p.computed("e", "font-size") == "16px");
	CHECK(p.computed("f", "display") == "block");
	CHECK(p.computed("g", "display") == "block");
	CHECK(p.computed("h", "display") == "block");
}

TEST_CASE("[HtmlUI][Style] shorthands") {
	Page p("<div id=a></div>",
			"#a { margin: 1px 2px 3px; padding: 4px 5px; border: 2px dashed #123; border-radius: 4px 8px / 2px;"
			"background: url(a.png) no-repeat center / cover, linear-gradient(red, blue) #ff0; font: italic bold 12px/20px Arial, sans-serif;"
			"flex: 2 3 10px; flex-flow: column wrap; gap: 3px 6px; place-items: center start; overflow: hidden auto;"
			"white-space: pre-wrap; list-style: square inside; text-decoration: underline wavy red; inset: 0 auto }");
	const ComputedStyle &s = p.style("a");
	CHECK(s.margin[0].px == 1.0f);
	CHECK(s.margin[1].px == 2.0f);
	CHECK(s.margin[2].px == 3.0f);
	CHECK(s.margin[3].px == 2.0f);
	CHECK(s.padding[0].px == 4.0f);
	CHECK(s.padding[1].px == 5.0f);
	CHECK(s.padding[2].px == 4.0f);
	CHECK(s.padding[3].px == 5.0f);
	CHECK(p.computed("a", "margin") == "1px 2px 3px");
	CHECK(p.computed("a", "padding") == "4px 5px");
	CHECK(p.computed("a", "border-top-width") == "2px");
	CHECK(p.computed("a", "border-left-style") == "dashed");
	CHECK(p.computed("a", "border-bottom-color") == "rgb(17, 34, 51)");
	CHECK(p.computed("a", "border") == "2px dashed rgb(17, 34, 51)");
	CHECK(s.border_radius[0].horizontal.px == 4.0f);
	CHECK(s.border_radius[0].vertical.px == 2.0f);
	CHECK(s.border_radius[1].horizontal.px == 8.0f);
	CHECK(s.border_radius[2].horizontal.px == 4.0f);
	REQUIRE(s.background_layers.size() == 2);
	CHECK(s.background_layers[0].image_kind == BackgroundLayer::IMAGE_URL);
	CHECK(s.background_layers[0].repeat_x == 1);
	CHECK(s.background_layers[0].size_keyword == 1);
	CHECK(s.background_layers[0].position[0].percent == 50.0f);
	CHECK(s.background_layers[1].image_kind == BackgroundLayer::IMAGE_GRADIENT);
	CHECK(s.background_layers[1].gradient.stops.size() == 2);
	CHECK(s.background_layers[1].repeat_x == 0);
	CHECK(p.computed("a", "background-color") == "rgb(255, 255, 0)");
	CHECK(s.font_style == FONT_STYLE_ITALIC);
	CHECK(s.font_weight == 700);
	CHECK(s.font_size == 12.0f);
	CHECK(s.line_height.kind == LineHeight::LENGTH);
	CHECK(s.line_height.value == 20.0f);
	REQUIRE(s.font_family.size() == 2);
	CHECK(s.font_family[0] == "Arial");
	CHECK(s.font_family[1] == "sans-serif");
	CHECK(s.flex_grow == 2.0f);
	CHECK(s.flex_shrink == 3.0f);
	CHECK(s.flex_basis.px == 10.0f);
	CHECK(s.flex_direction == FLEX_COLUMN);
	CHECK(s.flex_wrap == FLEX_WRAP);
	CHECK(s.row_gap.px == 3.0f);
	CHECK(s.column_gap.px == 6.0f);
	CHECK(s.align_items.value == ALIGN_CENTER);
	CHECK(s.justify_items.value == ALIGN_START);
	CHECK(s.overflow_x == OVERFLOW_HIDDEN);
	CHECK(s.overflow_y == OVERFLOW_AUTO);
	CHECK(s.white_space_collapse == WS_PRESERVE);
	CHECK(s.text_wrap_mode == TEXT_WRAP);
	CHECK(s.list_style_type == 2);
	CHECK(s.list_style_position == 1);
	CHECK(s.text_decoration_line == TEXT_DECORATION_UNDERLINE);
	CHECK(s.text_decoration_color == Color(1, 0, 0));
	CHECK(s.inset[0].px == 0.0f);
	CHECK(s.inset[1].kind == Length::AUTO);
	CHECK(s.inset[2].px == 0.0f);
	CHECK(s.inset[3].kind == Length::AUTO);
}

TEST_CASE("[HtmlUI][Style] flex shorthand forms and white-space keywords") {
	Page p("<div id=a></div><div id=b></div><div id=c></div><div id=d></div><div id=e></div>",
			"#a { flex: 1 } #b { flex: none } #c { flex: auto } #d { flex: 10px } #e { white-space: nowrap }");
	CHECK(p.style("a").flex_grow == 1.0f);
	CHECK(p.style("a").flex_shrink == 1.0f);
	CHECK(p.computed("a", "flex-basis") == "0px");
	CHECK(p.style("b").flex_grow == 0.0f);
	CHECK(p.style("b").flex_shrink == 0.0f);
	CHECK(p.computed("b", "flex-basis") == "auto");
	CHECK(p.style("c").flex_grow == 1.0f);
	CHECK(p.computed("c", "flex-basis") == "auto");
	CHECK(p.style("d").flex_grow == 1.0f);
	CHECK(p.computed("d", "flex-basis") == "10px");
	CHECK(p.style("e").text_wrap_mode == TEXT_NOWRAP);
	CHECK(p.style("e").white_space_collapse == WS_COLLAPSE);
}

TEST_CASE("[HtmlUI][Style] grid values") {
	Page p("<div id=a></div>",
			"#a { display: grid; grid-template-columns: [a] 100px repeat(2, 1fr) minmax(10px, 2fr); grid-template-rows: repeat(auto-fill, 50px);"
			"grid-template-areas: 'h h' 'm s'; grid-area: 1 / 2 / span 2 / auto; grid-auto-flow: column dense; grid-auto-rows: 20px 30px }");
	const ComputedStyle &s = p.style("a");
	CHECK(s.display == DISPLAY_GRID);
	REQUIRE(s.grid().grid_template_columns.tracks.size() == 4);
	CHECK(s.grid().grid_template_columns.tracks[0].size.min.px == 100.0f);
	CHECK(s.grid().grid_template_columns.tracks[0].line_names_before.size() == 1);
	CHECK(s.grid().grid_template_columns.tracks[1].size.kind == GridTrackSize::FLEX);
	CHECK(s.grid().grid_template_columns.tracks[3].size.kind == GridTrackSize::MINMAX);
	CHECK(s.grid().grid_template_columns.tracks[3].size.max_is_fr);
	REQUIRE(s.grid().grid_template_rows.repeats.size() == 1);
	CHECK(s.grid().grid_template_rows.repeats[0].kind == GridRepeat::AUTO_FILL);
	CHECK(s.grid().grid_template_areas.rows == 2);
	CHECK(s.grid().grid_template_areas.columns == 2);
	CHECK(s.grid().grid_template_areas.cells[2] == StringName("m"));
	CHECK(s.grid_row_start.kind == GridLine::LINE);
	CHECK(s.grid_row_start.value == 1);
	CHECK(s.grid_column_start.value == 2);
	CHECK(s.grid_row_end.kind == GridLine::SPAN);
	CHECK(s.grid_row_end.value == 2);
	CHECK(s.grid_column_end.kind == GridLine::AUTO);
	CHECK(s.grid().grid_auto_flow == (GRID_AUTO_FLOW_COLUMN | GRID_AUTO_FLOW_DENSE));
	CHECK(s.grid().grid_auto_rows.size() == 2);
}

TEST_CASE("[HtmlUI][Style] media queries") {
	MediaEnvironment env;
	env.viewport_size = Vector2(800, 600);
	auto q = [&](const String &text) { return css_media_query_matches(toks(text), env); };
	CHECK(q("screen"));
	CHECK(q("all"));
	CHECK_FALSE(q("print"));
	CHECK(q("(min-width: 600px)"));
	CHECK_FALSE(q("(min-width: 801px)"));
	CHECK(q("(max-width: 800px)"));
	CHECK(q("(width: 800px)"));
	CHECK(q("screen and (min-width: 700px) and (max-width: 900px)"));
	CHECK(q("print, (min-height: 500px)"));
	CHECK(q("not print"));
	CHECK_FALSE(q("not screen"));
	CHECK(q("not (min-width: 1000px)"));
	CHECK(q("(width >= 800px)"));
	CHECK_FALSE(q("(width > 800px)"));
	CHECK(q("(400px <= width <= 800px)"));
	CHECK_FALSE(q("(400px < width < 800px)"));
	CHECK(q("(600px > height)") == false);
	CHECK(q("(height <= 600px)"));
	CHECK(q("(orientation: landscape)"));
	CHECK_FALSE(q("(orientation: portrait)"));
	CHECK(q("(min-aspect-ratio: 4/3)"));
	CHECK(q("(aspect-ratio: 4/3)"));
	CHECK(q("(min-width: 40em)")); // 640px.
	CHECK_FALSE(q("(prefers-color-scheme: dark)"));
	CHECK(q("(prefers-color-scheme: light)"));
	CHECK(q("(prefers-reduced-motion: no-preference)"));
	CHECK(q("(hover: hover) and (pointer: fine)"));
	CHECK_FALSE(q("(input: gamepad)"));
	CHECK_FALSE(q("(-godot-input: gamepad)"));
	CHECK(q("(min-resolution: 1dppx)"));
	CHECK_FALSE(q("(min-resolution: 2dppx)"));
	CHECK_FALSE(q("(unknown-feature: 1)"));
	CHECK(q("(not (unknown-feature: 1)) or screen") == false);
	env.prefers_dark = true;
	env.input_gamepad = true;
	env.hover = false;
	env.pointer_fine = false;
	env.device_pixel_ratio = 2.0f;
	CHECK(q("(prefers-color-scheme: dark)"));
	CHECK(q("(input: gamepad)"));
	CHECK(q("(-godot-input: gamepad)"));
	CHECK(q("(hover: none) and (pointer: coarse)"));
	CHECK(q("(min-resolution: 2dppx)"));
	CHECK(q("(-webkit-min-device-pixel-ratio: 2)") == false);
}

TEST_CASE("[HtmlUI][Style] @media in sheets follows the environment") {
	Page p("<div id=a></div>", "#a { width: 1px } @media (min-width: 600px) { #a { width: 2px } } @media (max-width: 500px) { #a { width: 3px } }"
							   "@media (input: gamepad) { #a { height: 4px } } @container (min-width: 1px) { #a { height: 9px } }");
	CHECK(p.computed("a", "width") == "2px");
	CHECK(p.computed("a", "height") == "auto"); // No query container above it: @container never matches.
	MediaEnvironment env = p.engine.get_environment();
	env.viewport_size = Vector2(400, 300);
	env.input_gamepad = true;
	p.engine.set_environment(env);
	p.update();
	CHECK(p.computed("a", "width") == "3px");
	CHECK(p.computed("a", "height") == "4px");
}

TEST_CASE("[HtmlUI][Style] @supports") {
	CHECK(css_supports_condition_matches(toks("(display: grid)")));
	CHECK_FALSE(css_supports_condition_matches(toks("(display: bogus)")));
	CHECK_FALSE(css_supports_condition_matches(toks("(bogus: 1)")));
	CHECK(css_supports_condition_matches(toks("not (bogus: 1)")));
	CHECK(css_supports_condition_matches(toks("(display: flex) and (gap: 1px)")));
	CHECK(css_supports_condition_matches(toks("(bogus: 1) or (color: red)")));
	CHECK(css_supports_condition_matches(toks("(--custom: anything)")));
}

TEST_CASE("[HtmlUI][Style] pseudo-elements and content") {
	Page p("<div id=a title='hi'></div><div id=b></div>",
			"#a::before { content: 'x' attr(title) ; color: red } #a::after { content: '' } #b::before { color: red }");
	const ComputedStyle *before = p.result.get_pseudo(p.id("a"), PSEUDO_ELEMENT_BEFORE);
	REQUIRE(before);
	CHECK_FALSE(before->content_none);
	CHECK(before->content_text == "xhi");
	CHECK(before->color == Color(1, 0, 0));
	CHECK(p.result.get_pseudo(p.id("a"), PSEUDO_ELEMENT_AFTER) != nullptr);
	CHECK(p.result.get_pseudo(p.id("b"), PSEUDO_ELEMENT_BEFORE) == nullptr); // No content: no box.
	CHECK(p.result.get_pseudo(p.id("b"), PSEUDO_ELEMENT_AFTER) == nullptr);
}

TEST_CASE("[HtmlUI][Style] incremental restyle and dirty flags") {
	Page p("<div id=a class=x><span id=b></span></div><div id=c></div>",
			".x { color: red } .y { color: blue } .y span { width: 10px } .x:hover { height: 5px } #c { opacity: 0.5 }");
	NodeId a = p.id("a"), c = p.id("c");
	// Clear what the first full update left behind.
	for (uint32_t i = 0; i < p.dom.size(); i++) {
		p.dom.get_mut(i).dirty = 0;
	}
	CHECK(p.computed("b", "color") == "rgb(255, 0, 0)");
	int c_slot = p.dom.get(c).style_index;
	p.dom.set_attribute(a, "class", "y");
	CHECK((p.dom.get(a).dirty & DIRTY_STYLE) != 0);
	CHECK(p.engine.update(p.dom, p.result));
	CHECK(p.computed("a", "color") == "rgb(0, 0, 255)");
	CHECK(p.computed("b", "color") == "rgb(0, 0, 255)"); // Inherited change.
	CHECK(p.computed("b", "width") == "10px"); // Descendant selector re-evaluated.
	CHECK((p.dom.get(a).dirty & (DIRTY_STYLE | DIRTY_CHILD_STYLE)) == 0);
	CHECK((p.dom.get(a).dirty & DIRTY_PAINT) != 0);
	CHECK(p.dom.get(c).style_index == c_slot);
	CHECK((p.dom.get(c).dirty & DIRTY_LAYOUT) == 0); // Untouched.
	// A paint-only change sets paint but not layout.
	p.dom.get_mut(a).dirty = 0;
	p.dom.get_mut(p.id("b")).dirty = 0;
	p.dom.set_attribute(c, "style", "opacity: 0.25");
	p.dom.get_mut(c).dirty &= ~(DIRTY_LAYOUT | DIRTY_PAINT);
	p.engine.update(p.dom, p.result);
	CHECK((p.dom.get(c).dirty & DIRTY_PAINT) != 0);
	CHECK((p.dom.get(c).dirty & DIRTY_LAYOUT) == 0);
	CHECK(p.style("c").opacity == 0.25f);
	// A layout change.
	p.dom.set_attribute(c, "style", "opacity: 0.25; width: 33px");
	p.dom.get_mut(c).dirty &= ~(DIRTY_LAYOUT | DIRTY_PAINT);
	p.engine.update(p.dom, p.result);
	CHECK((p.dom.get(c).dirty & DIRTY_LAYOUT) != 0);
	// No change at all: update reports nothing.
	for (uint32_t i = 0; i < p.dom.size(); i++) {
		p.dom.get_mut(i).dirty = 0;
	}
	p.dom.set_attribute(c, "style", "opacity: 0.25; width: 33px");
	CHECK_FALSE(p.engine.update(p.dom, p.result));
	// State pseudo-classes.
	p.dom.set_state(p.id("a"), STATE_HOVER, true);
	p.update();
	p.dom.set_attribute(a, "class", "x");
	p.dom.set_state(a, STATE_HOVER, true);
	p.update();
	CHECK(p.computed("a", "height") == "5px");
	p.dom.set_state(a, STATE_HOVER, false);
	p.update();
	CHECK(p.computed("a", "height") == "auto");
}

TEST_CASE("[HtmlUI][Style] new and removed elements") {
	Page p("<div id=a></div>", "div { width: 7px } :first-child { height: 3px }");
	NodeId a = p.id("a");
	NodeId n = p.dom.create_element("div");
	p.dom.set_attribute(n, "id", "n");
	p.dom.append_child(p.dom.get_body(), n);
	p.update();
	CHECK(p.computed("n", "width") == "7px");
	NodeId first = p.dom.create_element("div");
	p.dom.set_attribute(first, "id", "f");
	p.dom.insert_before(p.dom.get_body(), first, a);
	p.update();
	CHECK(p.computed("f", "height") == "3px");
	CHECK(p.computed("a", "height") == "auto"); // No longer the first child.
}

TEST_CASE("[HtmlUI][Style] inline style API and matched declarations") {
	Page p("<div id=a style='width: 5px; color: red'></div>", "div { width: 1px; height: 2px } #a { height: 3px }");
	NodeId a = p.id("a");
	CHECK(p.engine.get_inline_property(p.dom, a, "width") == "5px");
	p.engine.set_inline_property(p.dom, a, "width", "9px");
	p.engine.set_inline_property(p.dom, a, "margin", "1px 2px");
	p.engine.set_inline_property(p.dom, a, "height", "bogus"); // Ignored.
	p.update();
	CHECK(p.computed("a", "width") == "9px");
	CHECK(p.computed("a", "margin-right") == "2px");
	CHECK(p.computed("a", "height") == "3px");
	CHECK(p.engine.get_inline_property(p.dom, a, "color") == "red");
	p.engine.set_inline_property(p.dom, a, "color", "");
	p.update();
	CHECK(p.engine.get_inline_property(p.dom, a, "color") == "");
	CHECK(p.computed("a", "color") == "rgb(0, 0, 0)");
	Vector<MatchedDeclaration> m = p.engine.get_matched_declarations(p.dom, a);
	int overridden = 0, winners = 0;
	for (const MatchedDeclaration &d : m) {
		(d.overridden ? overridden : winners)++;
	}
	CHECK(overridden >= 2); // div { width }, div { height } lose.
	CHECK(winners >= 3);
	CHECK(m[0].sheet == nullptr); // The style attribute ranks first.
}

// set_inline_property() leaves the inline cache holding the declarations it wrote, so the next update does not parse the attribute
// again (task 203). Whatever it leaves must be what parsing the attribute gives: a page made from the final attribute text is the
// reference.
TEST_CASE("[HtmlUI][Style] set_inline_property: the cache it leaves equals a parse of the attribute") {
	const String css = "div { width: 1px; height: 2px } #a { padding-left: 4px }";
	Page p("<div id=a style='color: red; width: 5px'></div>", css);
	const NodeId a = p.id("a");
	const char *props[] = { "width", "height", "margin-top", "margin-right", "margin-left", "color", "padding-left", "opacity", "--x", "background-color" };
	auto check_same = [&](const String &p_what) {
		p.update();
		const String *attr = p.dom.get_attribute(a, StringName("style"));
		Page q(String("<div id=a") + (attr ? " style=\"" + attr->replace("\"", "&quot;") + "\"" : String()) + "></div>", css);
		for (const char *prop : props) {
			CHECK_MESSAGE(p.computed("a", prop) == q.computed("a", prop), p_what, ": ", prop, " is ", p.computed("a", prop), ", a fresh parse gives ", q.computed("a", prop));
		}
	};
	check_same("start");
	p.engine.set_inline_property(p.dom, a, "width", "9px"); // replaces
	check_same("replace");
	CHECK(p.computed("a", "width") == "9px");
	p.engine.set_inline_property(p.dom, a, "margin", "1px 2px"); // a shorthand
	check_same("shorthand");
	CHECK(p.computed("a", "margin-right") == "2px");
	p.engine.set_inline_property(p.dom, a, "color", "blue !important");
	check_same("important");
	p.engine.set_inline_property(p.dom, a, "--x", "7px"); // a custom property keeps its case and value
	p.engine.set_inline_property(p.dom, a, "padding-left", "var(--x)");
	check_same("var");
	CHECK(p.computed("a", "padding-left") == "7px");
	p.engine.set_inline_property(p.dom, a, "height", "bogus"); // ignored
	check_same("invalid");
	CHECK(p.computed("a", "height") == "2px");
	p.engine.set_inline_property(p.dom, a, "width", ""); // removed
	check_same("remove one");
	CHECK(p.computed("a", "width") == "1px");
	// The attribute written by something else: the cache must not be believed.
	p.dom.set_attribute(a, StringName("style"), "color: green; opacity: 0.5");
	p.engine.set_inline_property(p.dom, a, "width", "3px");
	check_same("foreign write");
	CHECK(p.computed("a", "opacity") == "0.5");
	CHECK(p.computed("a", "width") == "3px");
	CHECK(p.computed("a", "margin-right") == "0px"); // the earlier margin went with the attribute
	p.dom.set_attribute(a, StringName("style"), "width: 8px");
	p.update();
	CHECK(p.computed("a", "width") == "8px"); // a write made after the last property call is read as written
	p.engine.set_inline_property(p.dom, a, "width", "");
	check_same("last removed");
	CHECK(p.dom.get_attribute(a, StringName("style")) == nullptr);
	p.engine.set_inline_property(p.dom, a, "height", "6px"); // starting again from no attribute
	check_same("again");
	CHECK(p.computed("a", "height") == "6px");
}

// The built-in sheets are expanded without checking each declaration against a scratch style (task 203): every declaration of a
// property we know must therefore pass the check. (A declaration that fails it would have been left out before and is in now.)
TEST_CASE("[HtmlUI][Style] the built-in sheets hold only declarations that pass validation") {
	Page p("<div></div>"); // makes the engine parse and register both built-in sheets
	int checked = 0;
	for (int quirks = 0; quirks < 2; quirks++) {
		const CssStyleSheetData *sheet = StyleEngine::get_user_agent_sheet_for_test(quirks == 1);
		REQUIRE(sheet != nullptr);
		for (const CssRule &rule : sheet->rules) {
			for (const CssDeclaration &d : rule.declarations) {
				if (css_property_from_name(d.name) == CSS_PROP_INVALID && !String(d.name).begins_with("--")) {
					continue; // dropped on expansion either way
				}
				checked++;
				CHECK_MESSAGE(css_declaration_is_valid(d.name, d.value), String(d.name), ": ", css_serialize_tokens(d.value));
			}
		}
	}
	CHECK(checked > 200);
}

TEST_CASE("[HtmlUI][Style] easing functions") {
	EasingFunction e;
	CHECK_NEAR(css_easing_eval(e, 0.0f), 0.0);
	CHECK_NEAR(css_easing_eval(e, 1.0f), 1.0);
	CHECK_NEAR(css_easing_eval(e, 0.5f), 0.8024); // ease
	CssTokenList l1 = toks("linear");
	TokenReader r1(l1);
	StyleContext ctx;
	ComputedStyle dummy;
	ctx.style = &dummy;
	REQUIRE(css_parse_easing(r1, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.3f), 0.3);
	CssTokenList l2 = toks("cubic-bezier(0.42, 0, 1, 1)");
	TokenReader r2(l2);
	REQUIRE(css_parse_easing(r2, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.5f), 0.3153);
	CHECK(css_serialize_easing(e) == "ease-in");
	CssTokenList l3 = toks("steps(4, end)");
	TokenReader r3(l3);
	REQUIRE(css_parse_easing(r3, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.24f), 0.0);
	CHECK_NEAR(css_easing_eval(e, 0.26f), 0.25);
	CHECK_NEAR(css_easing_eval(e, 1.0f), 1.0);
	CssTokenList l4 = toks("steps(2, start)");
	TokenReader r4(l4);
	REQUIRE(css_parse_easing(r4, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.1f), 0.5);
	CssTokenList l5 = toks("step-end");
	TokenReader r5(l5);
	REQUIRE(css_parse_easing(r5, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.99f), 0.0);
	CssTokenList l6 = toks("linear(0, 0.25 75%, 1)");
	TokenReader r6(l6);
	REQUIRE(css_parse_easing(r6, ctx, e));
	CHECK_NEAR(css_easing_eval(e, 0.375f), 0.125);
	CHECK_NEAR(css_easing_eval(e, 0.75f), 0.25);
	CHECK_NEAR(css_easing_eval(e, 0.875f), 0.625);
	CssTokenList l7 = toks("cubic-bezier(2, 0, 1, 1)");
	TokenReader r7(l7);
	CHECK_FALSE(css_parse_easing(r7, ctx, e));
}

TEST_CASE("[HtmlUI][Style] transitions at fixed times") {
	Page p("<div id=a></div>", "#a { opacity: 0; width: 100px; transition: opacity 1s linear, width 2s linear 1s } #a.on { opacity: 1; width: 200px }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	// At the start the old values still show.
	CHECK_NEAR(p.style("a").opacity, 0.0);
	CHECK(p.engine.animate(p.dom, p.result, 0.25));
	CHECK_NEAR(p.style("a").opacity, 0.25);
	CHECK_NEAR(p.style("a").width.px, 100.0); // Still in its delay.
	p.engine.animate(p.dom, p.result, 0.75);
	CHECK_NEAR(p.style("a").opacity, 0.75);
	p.engine.animate(p.dom, p.result, 2.0);
	CHECK_NEAR(p.style("a").opacity, 1.0);
	CHECK_NEAR(p.style("a").width.px, 150.0); // 1s into a 2s transition after the 1s delay.
	CHECK((p.dom.get(p.id("a")).dirty & DIRTY_LAYOUT) != 0);
	Vector<StyleEvent> ev = p.engine.take_events();
	REQUIRE(ev.size() == 1);
	CHECK(ev[0].type == StringName("transitionend"));
	CHECK(ev[0].name == StringName("opacity"));
	CHECK(p.engine.animate(p.dom, p.result, 2.5));
	CHECK_FALSE(p.engine.animate(p.dom, p.result, 3.5));
	CHECK_NEAR(p.style("a").width.px, 200.0);
	ev = p.engine.take_events();
	REQUIRE(ev.size() == 1);
	CHECK(ev[0].name == StringName("width"));
	CHECK_NEAR(ev[0].elapsed_time, 2.0);
	// Colour transitions interpolate premultiplied sRGB; reversing mid-way starts from the displayed value.
	Page q("<div id=a></div>", "#a { color: #000; transition: color 1s linear } #a.on { color: #fff }");
	q.engine.animate(q.dom, q.result, 0.0);
	q.set_attr("a", "class", "on");
	q.engine.animate(q.dom, q.result, 0.5);
	CHECK(q.computed("a", "color") == "rgb(128, 128, 128)");
	q.engine.animate(q.dom, q.result, 0.5);
	q.set_attr("a", "class", "");
	q.engine.animate(q.dom, q.result, 0.75);
	CHECK(q.computed("a", "color") == "rgb(64, 64, 64)"); // Reversal: half the duration, from mid-grey back to black.
}

TEST_CASE("[HtmlUI][Style] keyframe animations at fixed times") {
	Page p("<div id=a></div>",
			"@keyframes fade { from { opacity: 0 } to { opacity: 1 } }"
			"@keyframes pulse { 0% { width: 10px } 50% { width: 30px } 100% { width: 10px } }"
			"#a { animation: fade 2s linear 1s forwards, pulse 4s linear infinite }");
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.engine.animate(p.dom, p.result, 0.5));
	CHECK_NEAR(p.style("a").opacity, 1.0); // Before the delay, no backwards fill: the base value.
	CHECK_NEAR(p.style("a").width.px, 15.0);
	p.engine.animate(p.dom, p.result, 2.0); // 1s into fade.
	CHECK_NEAR(p.style("a").opacity, 0.5);
	CHECK_NEAR(p.style("a").width.px, 30.0);
	CHECK(p.engine.take_events().size() == 0);
	p.engine.animate(p.dom, p.result, 3.5);
	CHECK_NEAR(p.style("a").opacity, 1.0);
	Vector<StyleEvent> ev = p.engine.take_events();
	REQUIRE(ev.size() == 1);
	CHECK(ev[0].type == StringName("animationend"));
	CHECK(ev[0].name == StringName("fade"));
	CHECK_NEAR(ev[0].elapsed_time, 2.0);
	p.engine.animate(p.dom, p.result, 6.0); // Pulse is 1.5 iterations in: back at the 50% keyframe.
	CHECK_NEAR(p.style("a").width.px, 30.0);
	CHECK_NEAR(p.style("a").opacity, 1.0); // fill-mode forwards keeps the end value.
}

TEST_CASE("[HtmlUI][Style] animationend event and fill modes") {
	Page p("<div id=a></div>",
			"@keyframes k { from { opacity: 0.2 } to { opacity: 0.8 } }"
			"#a { opacity: 0.5; animation: k 1s linear 1s both }");
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK_NEAR(p.style("a").opacity, 0.2); // backwards fill during the delay
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	CHECK(p.engine.take_events().is_empty());
	p.engine.animate(p.dom, p.result, 2.5);
	CHECK_NEAR(p.style("a").opacity, 0.8);
	Vector<StyleEvent> ev = p.engine.take_events();
	REQUIRE(ev.size() == 1);
	CHECK(ev[0].type == StringName("animationend"));
	CHECK(ev[0].name == StringName("k"));
	CHECK_FALSE(p.engine.animate(p.dom, p.result, 3.0));
}

TEST_CASE("[HtmlUI][Style] serialisation helpers") {
	CHECK(css_format_number(1.0) == "1");
	CHECK(css_format_number(0.5) == "0.5");
	CHECK(css_format_number(1.0 / 3.0) == "0.333333");
	CHECK(css_format_number(-0.0) == "0");
	CHECK(css_format_number(21.44) == "21.44");
	CHECK(css_serialize_color(Color(0, 0, 0, 0.333f)) == "rgba(0, 0, 0, 0.333)");
	CHECK(css_serialize_color(Color(1, 1, 1, 0.5f)) == "rgba(255, 255, 255, 0.5)");
	CHECK(css_resolve_url("a.png", "res://ui/style.css") == "res://ui/a.png");
	CHECK(css_resolve_url("../img/a.png", "res://ui/style.css") == "res://img/a.png");
	CHECK(css_resolve_url("res://x.png", "res://ui/style.css") == "res://x.png");
	CHECK(css_resolve_url("uid://abc", "res://ui/style.css") == "uid://abc");
	CHECK(css_serialize_tokens(toks("a  b ,c")) == "a b ,c");
	CHECK(value_of("transform", "translate(10px, 20px) scale(2)") == "matrix(2, 0, 0, 2, 10, 20)");
	CHECK(value_of("box-shadow", "1px 2px 3px red") == "rgb(255, 0, 0) 1px 2px 3px 0px");
	CHECK(value_of("font-family", "'Open Sans', Arial, sans-serif") == "\"Open Sans\", Arial, sans-serif");
	CHECK(value_of("background-image", "linear-gradient(to right, red 10%, blue)") == "linear-gradient(90deg, rgb(255, 0, 0) 10%, rgb(0, 0, 255))");
	CHECK(value_of("cursor", "pointer") == "pointer");
	CHECK(value_of("z-index", "-3") == "-3");
	CHECK(value_of("aspect-ratio", "16 / 9") == "1.77778");
	CHECK(value_of("justify-content", "space-between") == "space-between");
	CHECK(value_of("transition-timing-function", "cubic-bezier(0.1, 0.7, 1, 0.1)") == "cubic-bezier(0.1, 0.7, 1, 0.1)");
}

TEST_CASE("[HtmlUI][Style] text-decoration reaches the elements inside, as Chrome has it") {
	Page p("<div id=a><span id=in><b id=deep style='font-size:40px'>x</b></span><p id=p>x</p><i id=ib>x</i><i id=fl>x</i><i id=abs><b id=abs_in>x</b></i><em id=own>x</em></div>"
		   "<div id=flex><span id=item>x</span></div><div id=none><span id=none_in>x</span></div>",
			"#a, #flex { text-decoration: underline #f00; font-size: 20px } #p { font-size: 10px } #ib { display: inline-block } #fl { float: left }"
			"#abs { position: absolute } #own { text-decoration: line-through #00f } #none { text-decoration: none }");
	const auto above = [&](const char *p_id) -> int {
		const Ref<TextDecorationList> &list = p.style(p_id).decorations_above;
		return list.is_valid() ? (int)list->items.size() : 0;
	};
	CHECK(above("a") == 0); // its own is not from above
	REQUIRE(above("in") == 1);
	REQUIRE(above("deep") == 1);
	CHECK(p.style("deep").decorations_above->items[0].color == Color(1, 0, 0));
	CHECK(p.style("deep").decorations_above->items[0].font_size == 20.0f); // an inline shares the line of the box that has the decoration
	REQUIRE(above("p") == 1);
	CHECK(p.style("p").decorations_above->items[0].font_size == 10.0f); // a block draws it at its own size
	CHECK(above("ib") == 0);
	CHECK(above("fl") == 0);
	CHECK(above("abs") == 0);
	CHECK(above("abs_in") == 0);
	CHECK(above("own") == 1); // and its own beside it
	CHECK(above("item") == 1);
	CHECK(above("none_in") == 0);
}

} // namespace TestHtmlUIStyle
