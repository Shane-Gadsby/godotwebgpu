/**************************************************************************/
/*  test_html_ui_hover.h                                                  */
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

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/language/lang_catalog.h"
#include "modules/html_ui/language/lang_dialect.h"
#include "modules/html_ui/language/lang_docs.h"
#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_hover.h"
#include "modules/html_ui/language/lang_media.h"
#include "modules/html_ui/language/lang_values.h"
#include "modules/html_ui/language/project_index.h"
#include "modules/html_ui/style/style_engine.h"

// Hover documentation (task 280): the words for every property, value, selector, element and attribute, and the card the language
// service builds for what is under the mouse or the caret. The editor's popup is tested in test_html_ui_hover_editor.h.

namespace TestHtmlUIHover {

using namespace HtmlUI;

static int at(const String &p_text, const String &p_needle, int p_nth = 0) {
	int from = 0;
	int found = -1;
	for (int i = 0; i <= p_nth; i++) {
		found = p_text.find(p_needle, from);
		if (found < 0) {
			return -1;
		}
		from = found + 1;
	}
	return found;
}

// The card for the first character of the p_nth occurrence of p_needle (plus p_shift characters), the way the mouse reads it.
static LangHoverCard hover(const String &p_path, const String &p_text, const String &p_needle, int p_nth = 0, int p_shift = 0, const LangHoverContext &p_context = LangHoverContext()) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	const int offset = at(p_text, p_needle, p_nth);
	REQUIRE_MESSAGE(offset >= 0, vformat("'%s' is in the text", p_needle));
	return LangHover::at_character(doc, offset + p_shift, p_context);
}

static LangHoverContext context_of(const HashMap<String, String> &p_files, Ref<ProjectIndex> &r_index) {
	r_index.instantiate();
	for (const KeyValue<String, String> &kv : p_files) {
		r_index->update_file(kv.key, kv.value);
	}
	LangHoverContext context;
	context.snapshot = r_index->get_snapshot();
	return context;
}

// ---- The words ----

TEST_CASE("[HtmlUI][EditorTools][Hover] every property of properties.json has words, a syntax and a status") {
	int checked = 0;
	for (const StringName &n : css_get_supported_properties()) {
		const String name = n;
		const LangDocEntry e = LangDocs::get_property(name);
		INFO(name);
		REQUIRE(e.found);
		CHECK_FALSE(e.description.is_empty());
		CHECK_FALSE(e.syntax.is_empty());
		CHECK_FALSE(e.doc_url.is_empty());
		CHECK_NE(e.support, LANG_SUPPORT_UNSUPPORTED);
		CHECK_EQ(e.support == LANG_SUPPORT_EXTENSION, name.begins_with("-godot-"));
		LangDialect::PropertyFacts facts;
		REQUIRE(LangDialect::get_property_facts(name, facts));
		CHECK_EQ(e.initial, facts.initial);
		CHECK_EQ(e.is_shorthand, facts.is_shorthand);
		if (e.is_shorthand) {
			CHECK_FALSE(e.longhands.is_empty());
		}
		checked++;
	}
	CHECK_GT(checked, 400);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] an alias says what it stands for, a dialect property reads LangCatalog's words, an ignored property says so") {
	const LangDocEntry alias = LangDocs::get_property("word-wrap");
	REQUIRE(alias.found);
	CHECK_EQ(alias.name, String("overflow-wrap"));
	CHECK_EQ(alias.alias_of, String("overflow-wrap"));
	CHECK_EQ(LangDocs::get_property("overflow-wrap").alias_of, String());

	const LangDocEntry godot = LangDocs::get_property("-godot-stylebox");
	REQUIRE(godot.found);
	CHECK_EQ(godot.support, LANG_SUPPORT_EXTENSION);
	CHECK_EQ(godot.description, LangCatalog::get_css_doc(LANG_CSS_PROPERTY, "-godot-stylebox").description);
	// Every dialect property has words from the catalog, not a placeholder.
	for (const StringName &n : css_get_supported_properties()) {
		const String name = n;
		if (name.begins_with("-godot-")) {
			CHECK_FALSE_MESSAGE(LangCatalog::get_css_doc(LANG_CSS_PROPERTY, name).description.is_empty(), name);
		}
	}

	const LangDocEntry ignored = LangDocs::get_property("reading-flow");
	REQUIRE(ignored.found);
	CHECK_EQ(ignored.support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_FALSE(ignored.support_note.is_empty());
	const LangDocEntry partial = LangDocs::get_property("-webkit-line-clamp");
	CHECK_EQ(partial.support, LANG_SUPPORT_PARTIAL);
	CHECK_FALSE(partial.support_note.is_empty());
	CHECK_FALSE(LangDocs::get_property("not-a-property").found);
	// Every documented property that the engine has not is one an author could mistake for supported.
	for (const String &name : LangDocs::get_documented_properties()) {
		CHECK(LangDocs::get_property(name).found);
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover] every pseudo-class, pseudo-element, at-rule, element and function the engine has is described") {
	for (const String &name : css_get_pseudo_class_names()) {
		const LangDocEntry e = LangDocs::get_pseudo_class(name.begins_with(":") ? name.substr(1) : name);
		INFO(name);
		CHECK(e.found);
		CHECK_FALSE(e.description.is_empty());
	}
	for (const char *name : { "not", "is", "where", "has", "nth-child", "nth-last-child", "nth-of-type", "nth-last-of-type", "lang", "dir", "-godot-device" }) {
		INFO(name);
		CHECK_FALSE(LangDocs::get_pseudo_class(name).description.is_empty());
	}
	const LangDialect dialect = LangDialect::build(Ref<ProjectIndexSnapshot>());
	for (const LangDialectCssItem &p : dialect.pseudo_elements) {
		INFO(p.name);
		CHECK_FALSE(LangDocs::get_pseudo_element(p.name.begins_with("::") ? p.name.substr(2) : p.name).description.is_empty());
	}
	for (const char *name : { "before", "after", "placeholder", "selection", "marker", "first-line", "first-letter", "backdrop", "-webkit-scrollbar", "-webkit-scrollbar-thumb" }) {
		INFO(name);
		CHECK_FALSE(LangDocs::get_pseudo_element(name).description.is_empty());
	}
	for (const char *name : { "media", "container", "supports", "keyframes", "font-face", "import", "property", "layer", "scope", "starting-style", "view-transition", "position-try", "counter-style", "page", "charset" }) {
		INFO(name);
		const LangDocEntry e = LangDocs::get_at_rule(name);
		CHECK(e.found);
		CHECK_FALSE(e.syntax.is_empty());
	}
	CHECK_EQ(LangDocs::get_at_rule("container").support, LANG_SUPPORT_PARTIAL);
	CHECK_EQ(LangDocs::get_at_rule("page").support, LANG_SUPPORT_UNSUPPORTED);
	for (const LangElementInfo &element : LangCatalog::get_elements()) {
		const LangDocEntry e = LangDocs::get_element(element.name);
		CHECK_EQ(e.description, element.description);
		CHECK_EQ(e.support, LANG_SUPPORT_EXTENSION);
	}
	for (const char *tag : { "div", "span", "a", "img", "button", "input", "ul", "li", "table", "h1", "section", "dialog", "details" }) {
		INFO(tag);
		CHECK_FALSE(LangDocs::get_element(tag).description.is_empty());
	}
	CHECK_EQ(LangDocs::get_element("canvas").support, LANG_SUPPORT_PARTIAL); // shows what a script hands it, no getContext()
	for (const char *unit : { "px", "em", "rem", "%", "vw", "vh", "fr", "deg", "turn", "s", "ms", "cqw", "ch", "lh" }) {
		INFO(unit);
		CHECK_FALSE(LangDocs::get_unit(unit).description.is_empty());
	}
	for (const char *fn : { "calc", "min", "max", "clamp", "var", "url", "rgb", "hsl", "oklch", "color-mix", "light-dark", "linear-gradient", "translateX", "rotate", "minmax", "repeat", "cubic-bezier", "blur" }) {
		INFO(fn);
		CHECK_FALSE(LangDocs::get_function(fn).description.is_empty());
	}
	CHECK_EQ(LangDocs::get_function("image-set").support, LANG_SUPPORT_SUPPORTED); // css_gradient.cpp parses it (task 743)
	CHECK_EQ(LangDocs::get_function("element").support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_FALSE(LangDocs::get_attribute("div", "class").description.is_empty());
	CHECK_FALSE(LangDocs::get_attribute("div", "data-score").description.is_empty());
	CHECK_EQ(LangDocs::get_attribute("godot-slot", "name").support, LANG_SUPPORT_EXTENSION);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] a keyword means what its property says, before what the word says everywhere") {
	CHECK_EQ(LangDocs::get_keyword("display", "flex").description, String("A block level flex container: its children are laid out as flex items in a row or column."));
	CHECK(LangDocs::get_keyword("display", "none").description.contains("not rendered"));
	CHECK(LangDocs::get_keyword("pointer-events", "none").description.contains("pointer"));
	CHECK(LangDocs::get_keyword("background-size", "cover").found);
	// With a property that has no row of its own for the word, the general one answers.
	CHECK(LangDocs::get_keyword("width", "auto").found);
	CHECK(LangDocs::get_keyword("width", "inherit").found);
	// An alias shares its target's words.
	CHECK(LangDocs::get_keyword("word-wrap", "anywhere").found);
	CHECK_FALSE(LangDocs::get_keyword("display", "no-such-keyword").found);
}

// ---- The cards ----

TEST_CASE("[HtmlUI][EditorTools][Hover] a property card: words, syntax, initial value, inheritance, animation, status and the wiki page") {
	const String css = ".a { display: flex; margin: 0 auto; word-wrap: normal; reading-flow: normal; -godot-stylebox: none; -webkit-line-clamp: 2; }\n";
	const LangHoverCard display = hover("res://t.css", css, "display");
	REQUIRE_EQ(display.kind, LANG_HOVER_PROPERTY);
	CHECK_EQ(display.title, String("display"));
	CHECK_EQ(display.kind_label, String("CSS property"));
	CHECK(display.syntax.contains("flex"));
	CHECK_FALSE(display.description.is_empty());
	CHECK_EQ(display.get_fact("Initial value"), String("`inline`"));
	CHECK_EQ(display.get_fact("Inherited"), String("no"));
	CHECK_FALSE(display.get_fact("Animation").is_empty());
	CHECK(display.has_support);
	CHECK_EQ(display.support, LANG_SUPPORT_SUPPORTED);
	CHECK(display.doc_url.contains("/tutorials/ui/html_ui/supported_css.html"));
	CHECK_EQ(display.range, LangRange(at(css, "display"), at(css, "display") + 7));
	CHECK(display.to_plain().contains("Initial value: `inline`"));
	CHECK(display.to_bbcode().contains("[b]display[/b]"));
	CHECK(display.to_bbcode().contains("[url=" + display.doc_url + "]"));

	const LangHoverCard margin = hover("res://t.css", css, "margin");
	CHECK_EQ(margin.kind_label, String("CSS shorthand property"));
	CHECK(margin.get_fact("Sets").contains("margin-top"));
	CHECK_EQ(hover("res://t.css", css, "word-wrap").get_fact("Alias of"), String("`overflow-wrap`"));

	const LangHoverCard will_change = hover("res://t.css", css, "reading-flow");
	CHECK_EQ(will_change.support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_FALSE(will_change.support_note.is_empty());
	const LangHoverCard godot = hover("res://t.css", css, "-godot-stylebox");
	CHECK_EQ(godot.support, LANG_SUPPORT_EXTENSION);
	CHECK_EQ(godot.kind_label, String("Godot property"));
	CHECK_EQ(godot.description, LangCatalog::get_css_doc(LANG_CSS_PROPERTY, "-godot-stylebox").description);
	const LangHoverCard clamp = hover("res://t.css", css, "-webkit-line-clamp");
	CHECK_EQ(clamp.support, LANG_SUPPORT_PARTIAL);
	CHECK(clamp.to_plain().contains(clamp.support_note));

	// A name the engine does not know says that, and what the linter found.
	const LangHoverCard unknown = hover("res://t.css", ".a { colour: red }\n", "colour");
	REQUIRE_EQ(unknown.kind, LANG_HOVER_PROPERTY);
	CHECK_EQ(unknown.support, LANG_SUPPORT_UNSUPPORTED);
	CHECK_FALSE(unknown.problem.is_empty());
	// The same property in a style attribute and in a <style> element of an HTML file.
	CHECK_EQ(hover("res://t.html", "<div style=\"display: grid\"></div>", "display").kind, LANG_HOVER_PROPERTY);
	CHECK_EQ(hover("res://t.html", "<style>a { gap: 4px }</style>", "gap").title, String("gap"));
	// Mixed case is the same property.
	CHECK_EQ(hover("res://t.css", ".a { DISPLAY: block }", "DISPLAY").title, String("display"));
}

TEST_CASE("[HtmlUI][EditorTools][Hover] a value card: keyword of its property, global keyword, colour, unit, function, !important") {
	const String css = ".a { display: flex; width: auto; color: red; background: #3366ff; margin: 10px; height: 50%; transition: all 2s; width: calc(1px + 2px); z-index: inherit; color: blue !important; flex: 1 }\n";
	const LangHoverCard flex = hover("res://t.css", css, "flex;");
	REQUIRE_EQ(flex.kind, LANG_HOVER_VALUE);
	CHECK_EQ(flex.title, String("flex"));
	CHECK_EQ(flex.kind_label, String("Value of display"));
	CHECK(flex.description.contains("flex container"));
	CHECK(flex.syntax.contains("flex"));

	const LangHoverCard autov = hover("res://t.css", css, "auto");
	REQUIRE_EQ(autov.kind, LANG_HOVER_VALUE);
	CHECK_EQ(autov.kind_label, String("Value of width"));

	const LangHoverCard inherit = hover("res://t.css", css, "inherit");
	REQUIRE_EQ(inherit.kind, LANG_HOVER_VALUE);
	CHECK_EQ(inherit.kind_label, String("Keyword of every property"));

	const LangHoverCard red = hover("res://t.css", css, "red");
	REQUIRE_EQ(red.kind, LANG_HOVER_COLOR);
	CHECK_EQ(red.get_fact("Value"), String("`#ff0000`"));
	const LangHoverCard hex = hover("res://t.css", css, "#3366ff");
	REQUIRE_EQ(hex.kind, LANG_HOVER_COLOR);
	CHECK_EQ(hex.get_fact("Value"), String("`#3366ff`"));

	const LangHoverCard px = hover("res://t.css", css, "10px");
	REQUIRE_EQ(px.kind, LANG_HOVER_UNIT);
	CHECK_EQ(px.title, String("10px"));
	CHECK(px.description.contains("pixel"));
	const LangHoverCard pct = hover("res://t.css", css, "50%");
	REQUIRE_EQ(pct.kind, LANG_HOVER_UNIT);
	CHECK_EQ(pct.kind_label, String("Percentage"));
	CHECK_EQ(hover("res://t.css", css, "2s").kind, LANG_HOVER_UNIT);
	// A bare number says nothing.
	CHECK_EQ(hover("res://t.css", css, "1 }").kind, LANG_HOVER_NONE);

	const LangHoverCard calc = hover("res://t.css", css, "calc");
	REQUIRE_EQ(calc.kind, LANG_HOVER_FUNCTION);
	CHECK_EQ(calc.title, String("calc()"));
	CHECK(calc.syntax.contains("calc("));

	const LangHoverCard important = hover("res://t.css", css, "!important");
	CHECK_EQ(important.kind, LANG_HOVER_IMPORTANT);
	// A value no rule of the property knows says which property it was written for, and the linter's word on it.
	const LangHoverCard wrong = hover("res://t.css", ".a { display: sideways }\n", "sideways");
	REQUIRE_EQ(wrong.kind, LANG_HOVER_VALUE);
	CHECK(wrong.description.contains("display"));
	CHECK_FALSE(wrong.problem.is_empty());
	CHECK_FALSE(wrong.has_support); // A value that is ignored is not "supported" because its property is.
}

TEST_CASE("[HtmlUI][EditorTools][Hover] a selector card: specificity of the whole selector, usage of a class or id, the type, pseudo-class and pseudo-element, combinators and nesting") {
	HashMap<String, String> files;
	files["res://a.css"] = ".card { color: red }\n#main .card > a:hover::before, .other { color: blue }\n.btn { &:hover { color: green } }\n";
	files["res://page.html"] = "<div id=\"main\" class=\"card\"><a class=\"card x\">x</a></div>\n";
	Ref<ProjectIndex> index;
	const LangHoverContext context = context_of(files, index);
	const String css = files["res://a.css"];

	const LangHoverCard card = hover("res://a.css", css, ".card", 1, 0, context);
	REQUIRE_EQ(card.kind, LANG_HOVER_CLASS);
	CHECK_EQ(card.title, String(".card"));
	CHECK_EQ(card.get_fact("Specificity"), String("(1, 2, 2)  (ids, classes and attributes, types)"));
	CHECK_EQ(card.get_fact("Selector"), String("`#main .card > a:hover::before`"));
	CHECK(card.get_fact("Declared").contains("res://a.css:1"));
	CHECK_EQ(card.get_fact("Used"), String("2 places in 1 file"));
	CHECK_EQ(card.places.size(), 2);
	CHECK(card.places[0].begins_with("res://page.html:1"));
	// The second selector of the list has its own specificity.
	CHECK_EQ(hover("res://a.css", css, ".other", 0, 0, context).get_fact("Specificity"), String("(0, 1, 0)  (ids, classes and attributes, types)"));

	const LangHoverCard id = hover("res://a.css", css, "#main", 0, 0, context);
	REQUIRE_EQ(id.kind, LANG_HOVER_ID);
	CHECK_EQ(id.get_fact("Declared").substr(0, 15), String("res://page.html"));
	CHECK(id.get_fact("Specificity").begins_with("(1, 2, 2)"));
	// A class nobody styles says so.
	const LangHoverCard unused = hover("res://page.html", files["res://page.html"], "x\"", 0, 0, context);
	REQUIRE_EQ(unused.kind, LANG_HOVER_CLASS);
	CHECK(unused.get_fact("Declared").begins_with("nowhere"));
	CHECK_EQ(hover("res://page.html", files["res://page.html"], "id=\"main\"", 0, 4, context).kind, LANG_HOVER_ID);

	const LangHoverCard tag = hover("res://a.css", css, "a:hover", 0, 0, context);
	REQUIRE_EQ(tag.kind, LANG_HOVER_TYPE_SELECTOR);
	CHECK(tag.description.contains("<a>"));
	const LangHoverCard pseudo = hover("res://a.css", css, ":hover", 0, 1, context);
	REQUIRE_EQ(pseudo.kind, LANG_HOVER_PSEUDO_CLASS);
	CHECK_EQ(pseudo.title, String(":hover"));
	CHECK(pseudo.description.contains("pointer"));
	CHECK_EQ(pseudo.support, LANG_SUPPORT_SUPPORTED);
	const LangHoverCard before = hover("res://a.css", css, "::before", 0, 0, context);
	REQUIRE_EQ(before.kind, LANG_HOVER_PSEUDO_ELEMENT);
	CHECK_EQ(before.title, String("::before"));
	CHECK(before.get_fact("Specificity").begins_with("(1, 2, 2)"));
	const LangHoverCard child = hover("res://a.css", css, ">", 0, 0, context);
	REQUIRE_EQ(child.kind, LANG_HOVER_COMBINATOR);
	CHECK_EQ(child.title, String("child combinator"));
	const LangHoverCard nesting = hover("res://a.css", css, "&", 0, 0, context);
	CHECK_EQ(nesting.kind, LANG_HOVER_NESTING);
	// A pseudo-class the engine does not know says the rule is dropped.
	const LangHoverCard bad = hover("res://a.css", ".a:no-such { color: red }\n", ":no-such");
	REQUIRE_EQ(bad.kind, LANG_HOVER_PSEUDO_CLASS);
	CHECK_EQ(bad.support, LANG_SUPPORT_UNSUPPORTED);
	const LangHoverCard attribute = hover("res://a.css", "a[href^=\"http\"] { color: red }\n", "href");
	CHECK_EQ(attribute.kind, LANG_HOVER_ATTRIBUTE_SELECTOR);
	// :-godot-gamepad is the engine's, with the catalog's words.
	const LangHoverCard gamepad = hover("res://a.css", "a:-godot-gamepad { color: red }\n", ":-godot-gamepad");
	CHECK_EQ(gamepad.support, LANG_SUPPORT_EXTENSION);
	CHECK_EQ(gamepad.description, LangCatalog::get_css_doc(LANG_CSS_PSEUDO_CLASS, "-godot-gamepad").description);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] specificity: ids, classes and attributes and pseudo-classes, types and pseudo-elements; :where adds nothing") {
	int s[3] = {};
	REQUIRE(LangHover::get_specificity("#a .b.c [d] :hover e::before", s));
	CHECK_EQ(LangHover::format_specificity(s), String("(1, 4, 2)"));
	REQUIRE(LangHover::get_specificity("*", s));
	CHECK_EQ(LangHover::format_specificity(s), String("(0, 0, 0)"));
	REQUIRE(LangHover::get_specificity(":where(.a, #b) p", s));
	CHECK_EQ(LangHover::format_specificity(s), String("(0, 0, 1)"));
	REQUIRE(LangHover::get_specificity(":is(.a, #b) p", s));
	CHECK_EQ(LangHover::format_specificity(s), String("(1, 0, 1)"));
	CHECK_FALSE(LangHover::get_specificity("a[", s));
}

TEST_CASE("[HtmlUI][EditorTools][Hover] a custom property card shows the value var() resolves to and where it comes from") {
	HashMap<String, String> files;
	files["res://theme.css"] = ":root { --brand: #3366ff; --pad: 8px; --accent: var(--brand); }\n";
	files["res://a.css"] = ".a { color: var(--accent); padding: var(--pad); border: 1px solid var(--missing); }\n";
	Ref<ProjectIndex> index;
	const LangHoverContext context = context_of(files, index);
	const String css = files["res://a.css"];

	const LangHoverCard accent = hover("res://a.css", css, "--accent", 0, 0, context);
	REQUIRE_EQ(accent.kind, LANG_HOVER_CUSTOM_PROPERTY);
	CHECK_EQ(accent.title, String("--accent"));
	CHECK_EQ(accent.get_fact("Value"), String("`var(--brand)`  in `:root`"));
	CHECK_EQ(accent.get_fact("Colour"), String("`#3366ff`"));
	CHECK(accent.get_fact("Declared").contains("res://theme.css:1"));
	CHECK_EQ(accent.get_fact("Used"), String("1 place in 1 file"));
	const LangHoverCard pad = hover("res://a.css", css, "--pad", 0, 0, context);
	CHECK_EQ(pad.get_fact("Value"), String("`8px`  in `:root`"));
	CHECK(pad.get_fact("Colour").is_empty());
	const LangHoverCard missing = hover("res://a.css", css, "--missing", 0, 0, context);
	REQUIRE_EQ(missing.kind, LANG_HOVER_CUSTOM_PROPERTY);
	CHECK(missing.get_fact("Declared").begins_with("nowhere"));
	// The declaration itself.
	const LangHoverCard declared = hover("res://theme.css", files["res://theme.css"], "--brand", 0, 0, context);
	REQUIRE_EQ(declared.kind, LANG_HOVER_CUSTOM_PROPERTY);
	CHECK_EQ(declared.get_fact("Value"), String("`#3366ff`  in `:root`"));
	CHECK_EQ(declared.get_fact("Used"), String("1 place in 1 file"));
	// A document's own variables, with no project at all.
	const LangHoverCard alone = hover("res://x.css", ":root { --x: 4px } .a { margin: var(--x) }\n", "--x", 1);
	REQUIRE_EQ(alone.kind, LANG_HOVER_CUSTOM_PROPERTY);
	// A --theme-* name is the theme's.
	const LangHoverCard theme = hover("res://x.css", ".a { color: var(--theme-Button-font_color) }\n", "--theme-Button-font_color");
	CHECK_EQ(theme.kind_label, String("Theme variable"));
}

TEST_CASE("[HtmlUI][EditorTools][Hover] at-rules, media features and keyframes") {
	const String css = "@media (min-width: 600px) { .a { color: red } }\n@keyframes spin { from { opacity: 0 } 50% { opacity: .5 } to { opacity: 1 } }\n.b { animation: spin 1s; }\n@page { margin: 1cm }\n@container (width > 300px) { .c { color: red } }\n";
	const LangHoverCard media = hover("res://t.css", css, "@media");
	REQUIRE_EQ(media.kind, LANG_HOVER_AT_RULE);
	CHECK_EQ(media.title, String("@media"));
	CHECK_FALSE(media.syntax.is_empty());
	CHECK_EQ(media.support, LANG_SUPPORT_SUPPORTED);
	CHECK_EQ(hover("res://t.css", css, "@page").support, LANG_SUPPORT_UNSUPPORTED);
	const LangHoverCard container = hover("res://t.css", css, "@container");
	CHECK_EQ(container.support, LANG_SUPPORT_PARTIAL);
	CHECK(container.support_note.contains("style"));
	const LangHoverCard feature = hover("res://t.css", css, "min-width");
	REQUIRE_EQ(feature.kind, LANG_HOVER_MEDIA_FEATURE);
	CHECK(feature.description.contains("min-"));
	const LangHoverCard keyframes = hover("res://t.css", css, "spin", 0);
	REQUIRE_EQ(keyframes.kind, LANG_HOVER_KEYFRAMES);
	CHECK(keyframes.get_fact("Declared").contains("res://t.css:2"));
	CHECK_EQ(keyframes.get_fact("Used"), String("1 place in 1 file"));
	CHECK_EQ(hover("res://t.css", css, "spin", 1).kind, LANG_HOVER_KEYFRAMES);
	CHECK_EQ(hover("res://t.css", css, "from").kind, LANG_HOVER_KEYFRAME_SELECTOR);
	CHECK(hover("res://t.css", css, "to {").description.contains("100%"));
}

TEST_CASE("[HtmlUI][EditorTools][Hover] HTML: elements, components, attributes, bindings, events and handlers") {
	HashMap<String, String> files;
	files["res://components/inventory-slot.html"] = "<div class=\"slot\"><slot name=\"icon\"></slot><slot></slot></div>\n";
	files["res://components/inventory-slot.gd"] = "extends Node\nfunc _on_pick(item):\n\tpass\nvar items = []\n";
	files["res://page.html"] = "<godot-slot name=\"hud\"></godot-slot>\n<inventory-slot count=\"3\" hold-duration=\"0.8s\" on:click=\"_on_pick\" bind:text=\"label\" bind:attr.title=\"tip\"></inventory-slot>\n<canvas id=\"c\" hidden></canvas>\n<p title=\"x\" class=\"one\">hi</p>\n";
	Ref<ProjectIndex> index;
	const LangHoverContext context = context_of(files, index);
	const String html = files["res://page.html"];

	const LangHoverCard div = hover("res://t.html", "<div class=\"a\">x</div>", "div");
	REQUIRE_EQ(div.kind, LANG_HOVER_ELEMENT);
	CHECK_EQ(div.title, String("<div>"));
	CHECK_EQ(div.kind_label, String("HTML element"));
	CHECK_FALSE(div.description.is_empty());
	// Also the end tag.
	CHECK_EQ(hover("res://t.html", "<div class=\"a\">x</div>", "div", 1).kind, LANG_HOVER_ELEMENT);
	const LangHoverCard slot = hover("res://page.html", html, "godot-slot", 0, 0, context);
	CHECK_EQ(slot.kind_label, String("Godot element"));
	CHECK_EQ(slot.support, LANG_SUPPORT_EXTENSION);
	CHECK(slot.get_fact("Attributes").contains("name"));
	const LangHoverCard component = hover("res://page.html", html, "inventory-slot", 0, 0, context);
	REQUIRE_EQ(component.kind, LANG_HOVER_COMPONENT);
	CHECK_EQ(component.get_fact("Template"), String("res://components/inventory-slot.html"));
	CHECK_EQ(component.get_fact("Script"), String("res://components/inventory-slot.gd"));
	CHECK_EQ(component.get_fact("Slots"), String("`(default)`, `icon`"));
	CHECK_EQ(hover("res://page.html", html, "canvas", 0, 0, context).support, LANG_SUPPORT_PARTIAL);
	// A tag the engine and the project do not know.
	CHECK(hover("res://t.html", "<foo-bar></foo-bar>", "foo-bar").description.contains("component"));

	const LangHoverCard hidden = hover("res://page.html", html, "hidden", 0, 0, context);
	REQUIRE_EQ(hidden.kind, LANG_HOVER_ATTRIBUTE);
	CHECK_FALSE(hidden.description.is_empty());
	const LangHoverCard hold = hover("res://page.html", html, "hold-duration", 0, 0, context);
	CHECK_EQ(hold.kind_label, String("Godot attribute"));
	CHECK_EQ(hold.support, LANG_SUPPORT_EXTENSION);
	const LangHoverCard bind = hover("res://page.html", html, "bind:text", 0, 0, context);
	REQUIRE_EQ(bind.kind, LANG_HOVER_BINDING);
	CHECK_EQ(bind.syntax, String()); // The syntax is the title: not said twice.
	CHECK_EQ(hover("res://page.html", html, "bind:attr.title", 0, 0, context).syntax, String("bind:attr.<name>"));
	const LangHoverCard click = hover("res://page.html", html, "on:click", 0, 0, context);
	REQUIRE_EQ(click.kind, LANG_HOVER_EVENT);
	CHECK_EQ(click.description, LangCatalog::get_event_description("click"));
	const LangHoverCard handler = hover("res://page.html", html, "_on_pick", 0, 0, context);
	REQUIRE_EQ(handler.kind, LANG_HOVER_HANDLER);
	CHECK(handler.get_fact("Declared").contains("res://components/inventory-slot.gd:2"));
	CHECK_EQ(handler.get_fact("Used"), String("1 place in 1 file"));
	const LangHoverCard one = hover("res://page.html", html, "one", 0, 0, context);
	CHECK_EQ(one.kind, LANG_HOVER_CLASS);
	// White space and text say nothing.
	CHECK_EQ(hover("res://page.html", html, ">hi<", 0, 1, context).kind, LANG_HOVER_NONE);
	CHECK_EQ(hover("res://t.html", "<div  class=\"a\">", "  ", 0, 0).kind, LANG_HOVER_NONE);
	// A .gd file is not read.
	CHECK_EQ(hover("res://s.gd", "func a():\n\tpass\n", "func").kind, LANG_HOVER_NONE);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] the mouse reads the character, the caret the token it is in or touches") {
	const String css = ".a { color: red; margin: 10px }\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.css", css);
	const int color = at(css, "color");
	const int end = color + 5; // just after the last letter.
	CHECK_EQ(LangHover::at_character(doc, color, LangHoverContext()).title, String("color"));
	CHECK_EQ(LangHover::at_character(doc, end - 1, LangHoverContext()).title, String("color"));
	// The character after `color` is the colon: nothing to say.
	CHECK_EQ(LangHover::at_character(doc, end, LangHoverContext()).kind, LANG_HOVER_NONE);
	// A caret at the end of the word, as typed, still asks about the word.
	CHECK_EQ(LangHover::at_caret(doc, end, LangHoverContext()).title, String("color"));
	CHECK_EQ(LangHover::at_caret(doc, color, LangHoverContext()).title, String("color"));
	CHECK_EQ(LangHover::at_caret(doc, color + 2, LangHoverContext()).title, String("color"));
	// Off the end of the text.
	CHECK_EQ(LangHover::at_character(doc, css.length() + 4, LangHoverContext()).kind, LANG_HOVER_NONE);
	CHECK_EQ(LangHover::at_character(doc, -1, LangHoverContext()).kind, LANG_HOVER_NONE);
	CHECK_EQ(LangHover::at_character(Ref<LangDocument>(), 0, LangHoverContext()).kind, LANG_HOVER_NONE);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] the markup escapes the brackets of a syntax, and the card reads the same as plain text") {
	const LangHoverCard card = hover("res://t.css", ".a { font: 12px serif }\n", "font");
	const String markup = card.to_bbcode();
	// The syntax of `font` is full of brackets: none may reach the label as markup.
	CHECK(markup.contains("[lb]"));
	CHECK(markup.contains("[rb]"));
	int open = 0;
	for (const String &part : markup.split("[")) {
		if (part.begins_with("lb]") || part.begins_with("rb]") || part.begins_with("b]") || part.begins_with("/b]") || part.begins_with("code]") || part.begins_with("/code]") || part.begins_with("color=") || part.begins_with("/color]") || part.begins_with("url=") || part.begins_with("/url]")) {
			open++;
		} else if (!part.is_empty() && part != markup.split("[")[0]) {
			FAIL(vformat("stray markup near '%s'", part.left(12)));
		}
	}
	CHECK_GT(open, 4);
	CHECK(card.to_plain().contains(card.syntax));
}

// ---- Task 317: partial notes, media query values, <script> bodies ----

TEST_CASE("[HtmlUI][EditorTools][Hover] a property the engine reads in part says what is missing") {
	// Each of these is known to be incomplete (the layout, paint or style code says so): its card says "Partly supported" and what.
	const char *partial[] = { "-webkit-line-clamp", "-webkit-box-orient", "column-span", "filter", "clip-path", "cursor" };
	for (const char *name : partial) {
		const LangDocEntry e = LangDocs::get_property(name);
		INFO(name);
		REQUIRE(e.found);
		CHECK_EQ(e.support, LANG_SUPPORT_PARTIAL);
		CHECK_GT(e.support_note.length(), 20);
	}
	// And the card shows it.
	const LangHoverCard card = hover("res://t.css", ".a { cursor: url(x.png), pointer }\n", "cursor");
	REQUIRE_EQ(card.kind, LANG_HOVER_PROPERTY);
	CHECK(card.has_support);
	CHECK_EQ(card.support, LANG_SUPPORT_PARTIAL);
	CHECK(card.to_plain().contains("Partly supported"));
	CHECK(card.to_plain().contains("url()"));
	// Every row that is partial has a note, everywhere (property, at-rule, element ...).
	for (const String &name : LangDocs::get_documented_properties()) {
		const LangDocEntry e = LangDocs::get_property(name);
		if (e.support == LANG_SUPPORT_PARTIAL || e.support == LANG_SUPPORT_UNSUPPORTED) {
			CHECK_MESSAGE(!e.support_note.is_empty(), name);
		}
	}
	for (const String &name : LangDocs::get_documented_at_rules()) {
		const LangDocEntry e = LangDocs::get_at_rule(name);
		if (e.support == LANG_SUPPORT_PARTIAL || e.support == LANG_SUPPORT_UNSUPPORTED) {
			CHECK_MESSAGE(!e.support_note.is_empty(), name);
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover] the values of a media query have cards: numbers, keywords of a feature, types and operators") {
	const String css = "@media screen and (min-width: 600px) and (orientation: landscape), not print { .a { color: red } }\n@media (prefers-color-scheme: dark) and (-godot-input: gamepad) { .b { color: red } }\n@media (prefers-contrast: more) { .c { color: red } }\n";
	const LangHoverCard number = hover("res://t.css", css, "600px");
	REQUIRE_EQ(number.kind, LANG_HOVER_UNIT);
	CHECK_EQ(number.title, String("600px"));
	const LangHoverCard landscape = hover("res://t.css", css, "landscape");
	REQUIRE_EQ(landscape.kind, LANG_HOVER_MEDIA_VALUE);
	CHECK_EQ(landscape.title, String("landscape"));
	CHECK_EQ(landscape.get_fact("Feature"), String("`orientation`"));
	CHECK(landscape.description.contains("wider"));
	const LangHoverCard dark = hover("res://t.css", css, "dark");
	REQUIRE_EQ(dark.kind, LANG_HOVER_MEDIA_VALUE);
	CHECK_EQ(dark.get_fact("Feature"), String("`prefers-color-scheme`"));
	CHECK_EQ(hover("res://t.css", css, "gamepad").kind, LANG_HOVER_MEDIA_VALUE);
	CHECK_EQ(hover("res://t.css", css, "more").kind, LANG_HOVER_MEDIA_VALUE);
	// A media type and the operators.
	const LangHoverCard screen = hover("res://t.css", css, "screen");
	REQUIRE_EQ(screen.kind, LANG_HOVER_MEDIA_WORD);
	CHECK_EQ(screen.kind_label, String("Media type"));
	const LangHoverCard op = hover("res://t.css", css, "and");
	REQUIRE_EQ(op.kind, LANG_HOVER_MEDIA_WORD);
	CHECK_EQ(op.kind_label, String("Media query operator"));
	CHECK_EQ(hover("res://t.css", css, "not").kind, LANG_HOVER_MEDIA_WORD);
	CHECK(hover("res://t.css", css, "print").description.contains("never"));
	// A feature without a row of its own in the documentation is still described, by what the engine evaluates.
	const LangHoverCard contrast = hover("res://t.css", css, "prefers-contrast");
	REQUIRE_EQ(contrast.kind, LANG_HOVER_MEDIA_FEATURE);
	CHECK_FALSE(contrast.description.is_empty());
	CHECK_EQ(hover("res://t.css", css, "-godot-input").kind, LANG_HOVER_MEDIA_FEATURE);
	CHECK_EQ(hover("res://t.css", css, "-godot-input").support, LANG_SUPPORT_EXTENSION);
	// A word that is nothing of these has no card, and a declaration's value is not mistaken for a query's.
	CHECK(hover("res://t.css", ".a { color: red }\n", "red").kind != LANG_HOVER_MEDIA_WORD);
	// Every value a feature's row lists for the engine's own features has words.
	for (const String &feature : { String("orientation"), String("prefers-color-scheme"), String("prefers-reduced-motion"), String("hover"), String("pointer") }) {
		INFO(feature);
		for (const String &value : String(LangMedia::find_feature(feature)->syntax).split("|", false)) {
			CHECK_MESSAGE(LangDocs::get_media_value(feature, value.strip_edges()).found, value);
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools][Hover] text inside a <script> element says it is not run; a comment in it has no card") {
	const String html = "<div>\n<script>\nfunction go() { return \"x\" + 12; }\n// note\n</script>\n</div>\n";
	const LangHoverCard keyword = hover("res://p.html", html, "function");
	REQUIRE_EQ(keyword.kind, LANG_HOVER_SCRIPT_TEXT);
	CHECK_EQ(keyword.support, LANG_SUPPORT_UNSUPPORTED);
	CHECK(keyword.description.contains("not run"));
	CHECK(keyword.to_plain().contains("on:click"));
	CHECK_EQ(hover("res://p.html", html, "\"x\"").kind, LANG_HOVER_SCRIPT_TEXT);
	CHECK_EQ(hover("res://p.html", html, "12").kind, LANG_HOVER_SCRIPT_TEXT);
	CHECK_EQ(hover("res://p.html", html, "// note").kind, LANG_HOVER_NONE);
	// The caret reads it too (Ctrl+F1).
	const Ref<LangDocument> doc = LangDocument::analyse("res://p.html", html);
	CHECK_EQ(LangHover::at_caret(doc, at(html, "return") + 2).kind, LANG_HOVER_SCRIPT_TEXT);
	// The element itself is the element's card, unchanged.
	CHECK_EQ(hover("res://p.html", html, "script").kind, LANG_HOVER_ELEMENT);
}

TEST_CASE("[HtmlUI][EditorTools][Hover] almost every keyword the engine takes for a property has words of its own") {
	int total = 0;
	String missing;
	int missing_count = 0;
	for (const StringName &n : css_get_supported_properties()) {
		const String name = n;
		const LangPropertyValues &values = LangValues::get_property(name);
		for (const String &keyword : values.keywords) {
			total++;
			const LangDocEntry e = LangDocs::get_keyword(name, keyword);
			if (!e.found) {
				missing_count++;
				if (missing_count <= 12) {
					missing += name + ":" + keyword + " ";
				}
			}
		}
	}
	INFO(missing);
	CHECK_GT(total, 1500);
	// The rest are keywords whose words would only repeat the property's (a one off): a change that adds keywords adds their rows.
	CHECK_LT(missing_count, 10);
	// The wording of a few that vary by property.
	CHECK(LangDocs::get_keyword("cursor", "ns-resize").description.contains("north and south"));
	CHECK(LangDocs::get_keyword("mix-blend-mode", "darken").found);
	CHECK(LangDocs::get_keyword("border-top-style", "groove").found);
	CHECK(LangDocs::get_keyword("break-before", "always").description.contains("breaks"));
	CHECK(LangDocs::get_keyword("position-visibility", "always").description.contains("shown"));
	CHECK(LangDocs::get_keyword("font-size", "xx-large").found);
	CHECK(LangDocs::get_keyword("text-orientation", "upright").found);
	CHECK_FALSE(LangDocs::get_keyword("cursor", "darken").found);
	// A card shows it.
	const LangHoverCard card = hover("res://t.css", ".a { cursor: ns-resize; mix-blend-mode: darken }\n", "ns-resize");
	REQUIRE_EQ(card.kind, LANG_HOVER_VALUE);
	CHECK(card.description.contains("north and south"));
}

TEST_CASE("[HtmlUI][EditorTools][Hover] an attribute that sets a component's exported variable shows the variable's type and default (task 636)") {
	HashMap<String, String> files;
	files["res://components/stat-bar.html"] = "<b></b>\n";
	files["res://components/stat-bar.gd"] = "extends HtmlComponent\n@export var max_hp: int = 3\n@export var tint := Color.WHITE\n";
	files["res://page.html"] = "<stat-bar max-hp=\"5\" tint=\"red\" other=\"1\"></stat-bar>\n";
	Ref<ProjectIndex> index;
	const LangHoverContext context = context_of(files, index);
	const String html = files["res://page.html"];
	const LangHoverCard card = hover("res://page.html", html, "max-hp", 0, 0, context);
	REQUIRE_EQ(card.kind, LANG_HOVER_ATTRIBUTE);
	CHECK_EQ(card.kind_label, String("Component property"));
	CHECK_EQ(card.get_fact("Type"), String("int"));
	CHECK_EQ(card.get_fact("Default"), String("3"));
	CHECK_EQ(card.get_fact("Script"), String("res://components/stat-bar.gd"));
	CHECK(card.description.contains("max_hp"));
	CHECK_EQ(hover("res://page.html", html, "tint", 0, 0, context).get_fact("Type"), String("Color"));
	// An attribute the script does not export is as it was.
	CHECK_NE(hover("res://page.html", html, "other", 0, 0, context).kind_label, String("Component property"));
	// The component's own card lists the attributes with their types.
	const LangHoverCard component = hover("res://page.html", html, "stat-bar", 0, 0, context);
	REQUIRE_EQ(component.kind, LANG_HOVER_COMPONENT);
	CHECK(component.get_fact("Attributes").contains("max-hp: int"));
}

} // namespace TestHtmlUIHover

#endif // TOOLS_ENABLED
