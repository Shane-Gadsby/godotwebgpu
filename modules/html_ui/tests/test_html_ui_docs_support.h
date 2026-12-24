/**************************************************************************/
/*  test_html_ui_docs_support.h                                           */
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

#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/language/lang_docs.h"
#include "modules/html_ui/style/css_lint.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_view.h"

// The hover documentation says whether the engine supports a property, function, at-rule, selector or media feature (task 743). It
// is a table of words, so it can drift from the engine: image-set() was marked ignored for a long time after it worked. This asks
// the engine itself (the CSS parser and lint, the same decisions the cascade makes and `HtmlView.get_css_warnings()` reports) about
// every row and fails when a row and the engine disagree. Elements and attributes have no table in the engine to ask: what a tag
// does is spread over the DOM, layout and paint code, so those rows are only described, not probed.

namespace TestHtmlUIDocsSupport {

using namespace HtmlUI;

// True when the engine takes nothing from p_css: the lint has a finding, or the only rule is one the cascade drops.
static bool engine_ignores(const String &p_css) {
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_css, sheet);
	Vector<CssWarning> warnings;
	css_lint_sheet(sheet, warnings);
	if (!warnings.is_empty() || sheet.rules.is_empty()) {
		return true;
	}
	for (const CssRule &r : sheet.rules) {
		if (r.type == CSS_RULE_UNKNOWN_AT) {
			return true;
		}
	}
	return false;
}

// The flag a row should have when the engine ignores (or takes) its sample.
static void check_row(const String &p_kind, const String &p_name, LangSupport p_support, const String &p_css) {
	const bool ignored = engine_ignores(p_css);
	INFO(p_kind, " ", p_name, ": ", p_css);
	if (p_support == LANG_SUPPORT_UNSUPPORTED) {
		// A hint property (`-webkit-font-smoothing`, `text-size-adjust`) is ignored too, but without a lint finding: a reset that writes it is no finding (task 660).
		const bool hint = p_kind == "property" && css_is_ignored_hint_property(StringName(p_name));
		CHECK_MESSAGE((ignored || hint), "the row says the engine ignores it, but the engine takes it");
	} else {
		CHECK_MESSAGE(!ignored, "the row says the engine takes it, but the engine ignores it");
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] every property row says what the engine does with that property") {
	const Vector<String> rows = LangDocs::get_documented_property_rows();
	HashSet<String> seen;
	for (const String &name : rows) {
		CHECK_MESSAGE(!seen.has(name), "two rows for ", name);
		seen.insert(name);
	}
	CHECK_GT(rows.size(), 450);
	for (const String &name : rows) {
		const LangDocEntry e = LangDocs::get_property(name);
		REQUIRE(e.found);
		check_row("property", name, e.support == LANG_SUPPORT_EXTENSION ? LANG_SUPPORT_SUPPORTED : e.support, "p { " + name + ": initial }");
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] every function row says what the engine does with that function") {
	// One declaration that uses each function the way it is written; a row without one fails, so a new row cannot skip the probe.
	static const struct {
		const char *name; // Lower case, as the rows have it.
		const char *declaration;
	} samples[] = {
		{ "calc", "width: calc(1px + 2px)" },
		{ "min", "width: min(1px, 2px)" },
		{ "max", "width: max(1px, 2px)" },
		{ "clamp", "width: clamp(1px, 2px, 3px)" },
		{ "var", "width: var(--w)" },
		{ "env", "width: env(safe-area-inset-top, 0px)" },
		{ "url", "background-image: url(a.png)" },
		{ "attr", "content: attr(title)" },
		{ "calc-size", "width: calc-size(auto, size)" },
		{ "sibling-index", "order: sibling-index()" },
		{ "sibling-count", "order: sibling-count()" },
		{ "counter", "content: counter(c)" },
		{ "counters", "content: counters(c, \".\")" },
		{ "rgb", "color: rgb(1 2 3)" },
		{ "rgba", "color: rgba(1, 2, 3, 0.5)" },
		{ "hsl", "color: hsl(10 20% 30%)" },
		{ "hsla", "color: hsla(10, 20%, 30%, 0.5)" },
		{ "hwb", "color: hwb(10 20% 30%)" },
		{ "lab", "color: lab(50 10 10)" },
		{ "lch", "color: lch(50 10 10)" },
		{ "oklab", "color: oklab(0.5 0.1 0.1)" },
		{ "oklch", "color: oklch(0.5 0.1 100)" },
		{ "color-mix", "color: color-mix(in srgb, red, blue)" },
		{ "light-dark", "color: light-dark(red, blue)" },
		{ "color", "color: color(srgb 1 0 0)" },
		{ "linear-gradient", "background-image: linear-gradient(red, blue)" },
		{ "radial-gradient", "background-image: radial-gradient(red, blue)" },
		{ "conic-gradient", "background-image: conic-gradient(red, blue)" },
		{ "repeating-linear-gradient", "background-image: repeating-linear-gradient(red, blue 10px)" },
		{ "repeating-radial-gradient", "background-image: repeating-radial-gradient(red, blue 10px)" },
		{ "repeating-conic-gradient", "background-image: repeating-conic-gradient(red, blue 10deg)" },
		{ "image-set", "background-image: image-set(\"a.png\" 1x, \"b.png\" 2x)" },
		{ "translate", "transform: translate(1px, 2px)" },
		{ "translatex", "transform: translateX(1px)" },
		{ "translatey", "transform: translateY(1px)" },
		{ "translatez", "transform: translateZ(1px)" },
		{ "translate3d", "transform: translate3d(1px, 2px, 3px)" },
		{ "rotate", "transform: rotate(1deg)" },
		{ "rotatex", "transform: rotateX(1deg)" },
		{ "rotatey", "transform: rotateY(1deg)" },
		{ "rotatez", "transform: rotateZ(1deg)" },
		{ "rotate3d", "transform: rotate3d(1, 0, 0, 1deg)" },
		{ "scale", "transform: scale(1, 2)" },
		{ "scalex", "transform: scaleX(2)" },
		{ "scaley", "transform: scaleY(2)" },
		{ "scalez", "transform: scaleZ(2)" },
		{ "scale3d", "transform: scale3d(1, 2, 3)" },
		{ "skew", "transform: skew(1deg, 2deg)" },
		{ "skewx", "transform: skewX(1deg)" },
		{ "skewy", "transform: skewY(1deg)" },
		{ "matrix", "transform: matrix(1, 0, 0, 1, 0, 0)" },
		{ "matrix3d", "transform: matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)" },
		{ "perspective", "transform: perspective(100px)" },
		{ "minmax", "grid-template-columns: minmax(1px, 1fr)" },
		{ "repeat", "grid-template-columns: repeat(2, 1fr)" },
		{ "fit-content", "width: fit-content(10px)" },
		{ "cubic-bezier", "transition-timing-function: cubic-bezier(0, 0, 1, 1)" },
		{ "steps", "transition-timing-function: steps(2)" },
		{ "linear", "transition-timing-function: linear(0, 1)" },
		{ "blur", "filter: blur(1px)" },
		{ "brightness", "filter: brightness(1)" },
		{ "contrast", "filter: contrast(1)" },
		{ "drop-shadow", "filter: drop-shadow(1px 1px red)" },
		{ "grayscale", "filter: grayscale(1)" },
		{ "hue-rotate", "filter: hue-rotate(1deg)" },
		{ "invert", "filter: invert(1)" },
		{ "opacity", "filter: opacity(0.5)" },
		{ "saturate", "filter: saturate(1)" },
		{ "sepia", "filter: sepia(1)" },
		{ "circle", "clip-path: circle(10px)" },
		{ "ellipse", "clip-path: ellipse(10px 20px)" },
		{ "inset", "clip-path: inset(1px)" },
		{ "polygon", "clip-path: polygon(0 0, 10px 0, 0 10px)" },
		{ "path", "clip-path: path(\"M0 0L10 0L0 10Z\")" },
		{ "shader", "filter: shader(\"res://a.gdshader\")" },
		{ "anchor", "left: anchor(--a left)" },
		{ "anchor-size", "width: anchor-size(--a width)" },
		{ "element", "background-image: element(#e)" },
		{ "scroll", "animation-timeline: scroll()" },
		{ "view", "animation-timeline: view()" },
		{ "symbols", "list-style-type: symbols(cyclic \"a\" \"b\")" },
	};
	const Vector<String> rows = LangDocs::get_documented_functions();
	CHECK_EQ(rows.size(), (int)(sizeof(samples) / sizeof(samples[0])));
	for (const String &name : rows) {
		const char *declaration = nullptr;
		for (const auto &s : samples) {
			if (name == s.name) {
				declaration = s.declaration;
			}
		}
		INFO(name);
		REQUIRE_MESSAGE(declaration != nullptr, "a function row with no sample declaration in this test");
		check_row("function", name, LangDocs::get_function(name).support, String("p { ") + declaration + " }");
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] every at-rule row says what the engine does with that at-rule") {
	static const struct {
		const char *name;
		const char *rule;
	} samples[] = {
		{ "media", "@media (min-width: 1px) { p { color: red } }" },
		{ "container", "@container (min-width: 1px) { p { color: red } }" },
		{ "supports", "@supports (display: flex) { p { color: red } }" },
		{ "keyframes", "@keyframes k { from { opacity: 0 } to { opacity: 1 } }" },
		{ "font-face", "@font-face { font-family: f; src: url(a.ttf) }" },
		{ "import", "@import url(a.css);" },
		{ "property", "@property --x { syntax: \"<length>\"; inherits: false; initial-value: 0px }" },
		{ "layer", "@layer a { p { color: red } }" },
		{ "scope", "@scope (.a) { p { color: red } }" },
		{ "starting-style", "@starting-style { p { opacity: 0 } }" },
		{ "view-transition", "@view-transition { navigation: auto }" },
		{ "position-try", "@position-try --a { top: 1px }" },
		{ "counter-style", "@counter-style c { system: cyclic; symbols: \"a\" }" },
		{ "charset", "@charset \"utf-8\";" },
		{ "namespace", "@namespace url(http://www.w3.org/1999/xhtml);" },
		{ "page", "@page { margin: 1cm }" },
		{ "font-feature-values", "@font-feature-values Foo { @styleset { a: 1 } }" },
		{ "font-palette-values", "@font-palette-values --x { font-family: a }" },
		{ "custom-media", "@custom-media --x (min-width: 1px);" },
	};
	const Vector<String> rows = LangDocs::get_documented_at_rules();
	CHECK_EQ(rows.size(), (int)(sizeof(samples) / sizeof(samples[0])));
	for (const String &name : rows) {
		const char *rule = nullptr;
		for (const auto &s : samples) {
			if (name == s.name) {
				rule = s.rule;
			}
		}
		INFO(name);
		REQUIRE_MESSAGE(rule != nullptr, "an at-rule row with no sample in this test");
		// @charset is read where the file is decoded: the cascade never sees it, which is the ignoring the row describes.
		check_row("at-rule", name, LangDocs::get_at_rule(name).support, rule);
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] every pseudo-class and pseudo-element row is a selector the engine takes") {
	static const struct {
		const char *name;
		const char *argument;
	} functional[] = {
		{ "not", "(.a)" },
		{ "is", "(.a)" },
		{ "where", "(.a)" },
		{ "has", "(.a)" },
		{ "nth-child", "(2)" },
		{ "nth-last-child", "(2)" },
		{ "nth-of-type", "(2)" },
		{ "nth-last-of-type", "(2)" },
		{ "lang", "(en)" },
		{ "dir", "(ltr)" },
	};
	for (const String &name : LangDocs::get_documented_pseudo_classes()) {
		String selector = "p:" + name;
		for (const auto &f : functional) {
			if (name == f.name) {
				selector += f.argument;
			}
		}
		const LangSupport support = LangDocs::get_pseudo_class(name).support;
		check_row("pseudo-class", name, support, selector + " { color: red }");
	}
	for (const String &name : LangDocs::get_documented_pseudo_elements()) {
		check_row("pseudo-element", name, LangDocs::get_pseudo_element(name).support, "p::" + name + " { color: red }");
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] every media feature row is a feature the engine evaluates") {
	const Vector<String> features = LangDocs::get_documented_media_features();
	CHECK_GT(features.size(), 8);
	for (const String &name : features) {
		const LangSupport support = LangDocs::get_media_feature(name).support;
		check_row("media feature", name, support == LANG_SUPPORT_EXTENSION ? LANG_SUPPORT_SUPPORTED : support, "@media (" + name + ") { p { color: red } }");
	}
	// A feature that is not in the table is the control: the probe sees an ignored one.
	CHECK(engine_ignores("@media (video-dynamic-range: high) { p { color: red } }"));
}

TEST_CASE("[HtmlUI][EditorTools][Hover][Support] the page says the same: image-set() is taken, reading-flow is ignored") {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(200, 100));
	view->load_html_string("<style>p { background-image: image-set(\"a.png\" 1x, \"b.png\" 2x); reading-flow: normal; quotes: \"<\" \">\"; }</style><div style=\"display: none\"><p>x</p></div>", "res://support.html");
	view->update_now();
	const Array warnings = view->get_css_warnings();
	REQUIRE_EQ(warnings.size(), 1);
	CHECK_EQ(String(Dictionary(warnings[0])["property"]), String("reading-flow"));
	CHECK_NE(LangDocs::get_function("image-set").support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_NE(LangDocs::get_property("quotes").support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_EQ(LangDocs::get_property("reading-flow").support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_EQ(LangDocs::get_property("will-change").support, LANG_SUPPORT_PARTIAL);
	memdelete(view);
}

} // namespace TestHtmlUIDocsSupport

#endif // TOOLS_ENABLED
