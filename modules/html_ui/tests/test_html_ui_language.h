/**************************************************************************/
/*  test_html_ui_language.h                                               */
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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/editor/editor_html_language.h"
#include "modules/html_ui/language/lang_catalog.h"
#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_expression.h"
#include "modules/html_ui/language/lang_script.h"
#include "modules/html_ui/language/project_index.h"

// The HTML/CSS language service: tokens with exact ranges, regions, symbols, diagnostics, position queries, and the project index
// that keeps them current as files change. Everything runs on text, so nothing here needs a window.

namespace TestHtmlUILanguage {

using namespace HtmlUI;

// The offset of the n-th occurrence of p_needle in p_text, -1 when there is none.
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

static Ref<LangDocument> analyse(const String &p_path, const String &p_text) {
	return LangDocument::analyse(p_path, p_text);
}

// "kind begin-end 'text'" per token: what a failing check prints.
static String describe(const Ref<LangDocument> &p_doc) {
	String out;
	for (const LangToken &t : p_doc->get_tokens()) {
		out += vformat("%s %d-%d '%s'\n", lang_token_kind_name(t.kind), t.begin, t.end, p_doc->get_text_in(t.range()));
	}
	return out;
}

// The token that starts exactly at an offset, null for none.
static const LangToken *token_starting(const Ref<LangDocument> &p_doc, int p_offset) {
	for (const LangToken &t : p_doc->get_tokens()) {
		if (t.begin == p_offset) {
			return &t;
		}
	}
	return nullptr;
}

// "kind:text" of the token that starts at the first occurrence of p_needle (the n-th with p_nth).
static String token_at(const Ref<LangDocument> &p_doc, const String &p_needle, int p_nth = 0) {
	const int offset = at(p_doc->get_text(), p_needle, p_nth);
	const LangToken *t = offset < 0 ? nullptr : token_starting(p_doc, offset);
	if (!t) {
		return "<no token at '" + p_needle + "'>";
	}
	return String(lang_token_kind_name(t->kind)) + ":" + p_doc->get_text_in(t->range());
}

// The rules every token list must keep, for any input: sorted, never overlapping, inside the text, text is exactly what the
// range says, and the only characters no token covers are white space.
static void check_invariants(const Ref<LangDocument> &p_doc, const String &p_what) {
	const String &text = p_doc->get_text();
	int prev_end = 0;
	bool sorted = true;
	bool inside = true;
	bool gaps_are_space = true;
	String first_problem;
	for (const LangToken &t : p_doc->get_tokens()) {
		if (t.begin < prev_end || t.end <= t.begin) {
			sorted = false;
			if (first_problem.is_empty()) {
				first_problem = vformat("order at %d-%d", t.begin, t.end);
			}
		}
		if (t.begin < 0 || t.end > text.length()) {
			inside = false;
			continue;
		}
		for (int i = MAX(prev_end, 0); i < t.begin; i++) {
			if (!lang_is_space(text[i])) {
				gaps_are_space = false;
				if (first_problem.is_empty()) {
					first_problem = vformat("uncovered '%s' at %d", String::chr(text[i]), i);
				}
			}
		}
		prev_end = MAX(prev_end, t.end);
	}
	for (int i = prev_end; i < text.length(); i++) {
		if (!lang_is_space(text[i])) {
			gaps_are_space = false;
			if (first_problem.is_empty()) {
				first_problem = vformat("uncovered '%s' at %d (after the last token)", String::chr(text[i]), i);
			}
		}
	}
	INFO(p_what, " ", first_problem, "\n", describe(p_doc));
	CHECK(sorted);
	CHECK(inside);
	CHECK(gaps_are_space);
}

// "text|more": the text without the bar, and the offset of the bar.
static Ref<LangDocument> doc_with_caret(const String &p_path, const String &p_marked, int &r_offset) {
	r_offset = p_marked.find("|");
	return analyse(p_path, p_marked.replace("|", ""));
}

static const LangSymbol *find_symbol(const Ref<LangDocument> &p_doc, LangSymbolKind p_kind, LangSymbolRole p_role, const String &p_name, int p_nth = 0) {
	int seen = 0;
	for (const LangSymbol &s : p_doc->get_symbols()) {
		if (s.kind == p_kind && s.role == p_role && s.name == p_name) {
			if (seen == p_nth) {
				return &s;
			}
			seen++;
		}
	}
	return nullptr;
}

static int count_symbols(const Ref<LangDocument> &p_doc, LangSymbolKind p_kind, LangSymbolRole p_role, const String &p_name) {
	int n = 0;
	for (const LangSymbol &s : p_doc->get_symbols()) {
		if (s.kind == p_kind && s.role == p_role && s.name == p_name) {
			n++;
		}
	}
	return n;
}

static const LangDiagnostic *find_diagnostic(const Ref<LangDocument> &p_doc, const String &p_code, int p_nth = 0) {
	int seen = 0;
	for (const LangDiagnostic &d : p_doc->get_diagnostics()) {
		if (d.code == p_code) {
			if (seen == p_nth) {
				return &d;
			}
			seen++;
		}
	}
	return nullptr;
}

static String ranged(const Ref<LangDocument> &p_doc, const LangRange &p_range) {
	return p_doc->get_text_in(p_range);
}

// Applies edits (from get_rename_edits: per file, last offset first) to a text.
static String apply_edits(const String &p_text, const String &p_file, const Vector<LangEdit> &p_edits) {
	String text = p_text;
	for (const LangEdit &e : p_edits) {
		if (e.file == p_file) {
			text = text.substr(0, e.range.begin) + e.new_text + text.substr(e.range.end);
		}
	}
	return text;
}

// ---- Tokens ----

static const char *CSS_TRICKY = R"LANG(/* header */
@media (min-width: 600px) {
	.card:hover > b#main::before, [data-x="1"] {
		color: red !important;
		--gap: calc(var(--a, 4px) * 2);
		background: #3366ff url(img/bg.png);
		content: "a;b}c\"d";
	}
}
@keyframes fade { from { opacity: 0 } 50% { opacity: .5 } to { opacity: 1 } }
)LANG";

TEST_CASE("[HtmlUI][Language] CSS tokens: kinds and exact ranges through nested at-rules, comments, strings and functions") {
	const Ref<LangDocument> doc = analyse("res://t.css", CSS_TRICKY);
	check_invariants(doc, "tricky css");
	INFO(describe(doc));

	CHECK(token_at(doc, "/* header */") == "css.comment:/* header */");
	CHECK(token_at(doc, "@media") == "css.at.keyword:@media");
	CHECK(token_at(doc, "min-width") == "css.property:min-width");
	CHECK(token_at(doc, ".card") == "css.selector.class:.card");
	CHECK(token_at(doc, ":hover") == "css.selector.pseudo::hover");
	CHECK(token_at(doc, ">") == "css.selector.combinator:>");
	CHECK(token_at(doc, "b#main") == "css.selector.tag:b");
	CHECK(token_at(doc, "#main") == "css.selector.id:#main");
	CHECK(token_at(doc, "::before") == "css.selector.pseudo:::before");
	CHECK(token_at(doc, "data-x") == "css.selector.attribute:data-x");
	CHECK(token_at(doc, "\"1\"") == "css.value.string:\"1\"");
	CHECK(token_at(doc, "color") == "css.property:color");
	CHECK(token_at(doc, "red") == "css.value.keyword:red");
	CHECK(token_at(doc, "!important") == "css.important:!important");
	CHECK(token_at(doc, "--gap") == "css.property.custom:--gap");
	CHECK(token_at(doc, "calc(") == "css.value.function:calc(");
	CHECK(token_at(doc, "var(") == "css.value.function:var(");
	CHECK(token_at(doc, "--a") == "css.var.name:--a");
	CHECK(token_at(doc, "4px") == "css.value.number:4px");
	CHECK(token_at(doc, "#3366ff") == "css.value.color:#3366ff");
	CHECK(token_at(doc, "url(img/bg.png)") == "css.value.url:url(img/bg.png)");
	// The string with an escaped quote and a ';' and '}' inside is one token.
	CHECK(token_at(doc, "\"a;b}c\\\"d\"") == "css.value.string:\"a;b}c\\\"d\"");
	CHECK(token_at(doc, "@keyframes") == "css.at.keyword:@keyframes");
	CHECK(token_at(doc, "fade") == "css.at.name:fade");
	CHECK(token_at(doc, "from") == "css.keyframe.selector:from");
	CHECK(token_at(doc, "50%") == "css.keyframe.selector:50%");
	CHECK(token_at(doc, "to {") == "css.keyframe.selector:to");
	CHECK(token_at(doc, "opacity") == "css.property:opacity");
	CHECK(token_at(doc, ".5") == "css.value.number:.5");
}

TEST_CASE("[HtmlUI][Language] CSS tokens: comments between and inside tokens, escapes, and text that never closes") {
	{
		const Ref<LangDocument> doc = analyse("res://c.css", ".a /* x */ { color: /* y */ red; /* z */ }\n");
		check_invariants(doc, "comments");
		CHECK(token_at(doc, "/* x */") == "css.comment:/* x */");
		CHECK(token_at(doc, "/* y */") == "css.comment:/* y */");
		CHECK(token_at(doc, "/* z */") == "css.comment:/* z */");
		CHECK(token_at(doc, "red") == "css.value.keyword:red");
		CHECK(doc->get_diagnostics().is_empty());
	}
	{
		// A comment that does not close takes the rest of the text, and says so.
		const Ref<LangDocument> doc = analyse("res://c.css", ".a { color: red }\n/* never closed\n.b { }");
		check_invariants(doc, "unclosed comment");
		const LangDiagnostic *d = find_diagnostic(doc, "css.unclosed-comment");
		REQUIRE(d != nullptr);
		CHECK(d->severity == SEVERITY_ERROR);
		CHECK(ranged(doc, d->range) == "/*");
		CHECK(token_at(doc, "/* never closed").begins_with("css.comment:/* never closed"));
		// The selector inside the comment is not a class of the file.
		CHECK(find_symbol(doc, SYMBOL_CLASS, ROLE_DECLARATION, "b") == nullptr);
	}
	{
		// A class with an escaped character: the symbol's range is the identifier as written.
		const Ref<LangDocument> doc = analyse("res://c.css", ".w-1\\/2 { width: 50% }\n.a\\:b { }\n");
		check_invariants(doc, "escapes");
		CHECK(token_at(doc, ".w-1\\/2") == "css.selector.class:.w-1\\/2");
		const LangSymbol *s = find_symbol(doc, SYMBOL_CLASS, ROLE_DECLARATION, "w-1/2");
		REQUIRE(s != nullptr);
		CHECK(ranged(doc, s->range) == "w-1\\/2");
		CHECK(find_symbol(doc, SYMBOL_CLASS, ROLE_DECLARATION, "a:b") != nullptr);
	}
	{
		// Blocks that never close: still tokens for everything, and one syntax finding.
		const Vector<String> inputs = {
			".a { color: red;",
			".a { color: ",
			".a { color",
			".a {",
			".a",
			"@media (x { .a {} ",
			"@media screen { .a { color: red",
			".a { background: url(foo",
			".a { content: \"never",
			"}}} ;;; {{{",
			"",
		};
		for (const String &input : inputs) {
			const Ref<LangDocument> doc = analyse("res://u.css", input);
			check_invariants(doc, "unclosed: " + input);
		}
		const Ref<LangDocument> doc = analyse("res://u.css", ".a { color: red;");
		const LangDiagnostic *d = find_diagnostic(doc, "css.syntax");
		REQUIRE(d != nullptr);
		CHECK(d->message.contains("unclosed"));
		CHECK(d->range.length() >= 1);
		CHECK(d->range.end <= doc->get_text().length());
	}
}

TEST_CASE("[HtmlUI][Language] CSS tokens: a rule the parser drops is still coloured, and nested rules and at-rules in rules are classified") {
	const String css = ".a:bogus-nonsense::: { color: red; background: var(--x) }\n.b { &:hover { color: blue } @media (x: 1) { color: green } }\n";
	const Ref<LangDocument> doc = analyse("res://d.css", css);
	check_invariants(doc, "dropped and nested");
	CHECK(token_at(doc, "color: red") == "css.property:color");
	CHECK(token_at(doc, "var(") == "css.value.function:var(");
	CHECK(token_at(doc, "--x") == "css.var.name:--x");
	CHECK(count_symbols(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, "--x") == 1);
	CHECK(token_at(doc, "&") == "css.selector.nesting:&");
	CHECK(token_at(doc, ":hover") == "css.selector.pseudo::hover");
	CHECK(token_at(doc, "@media") == "css.at.keyword:@media");
	CHECK(token_at(doc, "color: blue") == "css.property:color");
	CHECK(token_at(doc, "color: green") == "css.property:color");
	// The dropped rule is a finding with the selector's range, not just a position.
	const LangDiagnostic *d = find_diagnostic(doc, "css.invalid-selector");
	REQUIRE(d != nullptr);
	CHECK(ranged(doc, d->range) == ".a:bogus-nonsense:::");
}

static const char *PAGE_HTML = R"LANG(<!DOCTYPE html>
<html>
<head><style>.a { color: red }</style><script>var x = 1;</script></head>
<body>
<!-- note -->
<div id="main" class="card big" style="color: red; --x: 1px" bind:class.active="isOn" on:click="_on_pick(item)" data-x=plain>
Hello {{ name }} and {{ items[0].title }}!
<my-card title="{{ t }}"/>
<input disabled>
</div>
</body></html>
)LANG";

TEST_CASE("[HtmlUI][Language] HTML tokens: tags, attributes, embedded style, script, bind:, on: and {{ }} each in their own kind") {
	const Ref<LangDocument> doc = analyse("res://page.html", PAGE_HTML);
	check_invariants(doc, "page");
	INFO(describe(doc));
	CHECK(token_at(doc, "<!DOCTYPE html>") == "html.directive:<!DOCTYPE html>");
	CHECK(token_at(doc, "<html") == "html.tag.punct:<");
	CHECK(token_at(doc, "html>\n<head") == "html.tag.name:html");
	CHECK(token_at(doc, "<!-- note -->") == "html.comment:<!-- note -->");
	CHECK(token_at(doc, "div ") == "html.tag.name:div");
	CHECK(token_at(doc, "id=") == "html.attribute.name:id");
	CHECK(token_at(doc, "=\"main\"") == "html.attribute.eq:=");
	CHECK(token_at(doc, "\"main\"") == "html.attribute.value:\"");
	CHECK(token_at(doc, "main\"") == "html.attribute.value:main");
	CHECK(token_at(doc, "card") == "html.class:card");
	CHECK(token_at(doc, "big") == "html.class:big");
	// style="": declarations in their own language.
	CHECK(token_at(doc, "color: red;") == "css.property:color");
	CHECK(token_at(doc, "--x") == "css.property.custom:--x");
	CHECK(token_at(doc, "1px") == "css.value.number:1px");
	CHECK(token_at(doc, "bind:class.active") == "html.attribute.bind:bind:class.active");
	CHECK(token_at(doc, "isOn") == "expr.ident:isOn");
	CHECK(token_at(doc, "on:click") == "html.attribute.on:on:click");
	CHECK(token_at(doc, "_on_pick") == "expr.ident:_on_pick");
	CHECK(token_at(doc, "item)") == "expr.ident:item");
	CHECK(token_at(doc, "data-x") == "html.attribute.name:data-x");
	CHECK(token_at(doc, "plain") == "html.attribute.value:plain");
	CHECK(token_at(doc, "Hello") == "html.text:Hello");
	CHECK(token_at(doc, "{{ name") == "expr.delimiter:{{");
	CHECK(token_at(doc, "name }}") == "expr.ident:name");
	CHECK(token_at(doc, "}} and") == "expr.delimiter:}}");
	CHECK(token_at(doc, "items") == "expr.ident:items");
	CHECK(token_at(doc, "0]") == "expr.number:0");
	CHECK(token_at(doc, "my-card") == "html.tag.name:my-card");
	CHECK(token_at(doc, "/>") == "html.tag.punct:/>");
	CHECK(token_at(doc, "disabled") == "html.attribute.name:disabled");
	// The <style> and <script> elements.
	CHECK(token_at(doc, "color: red }") == "css.property:color");
	CHECK(token_at(doc, "var x = 1;") == "script.keyword:var");
	CHECK(token_at(doc, "x = 1;") == "script.text:x");
	CHECK(token_at(doc, "= 1;") == "script.punct:=");
	CHECK(token_at(doc, "1;</script>") == "script.number:1");
	CHECK(token_at(doc, "</div>") == "html.tag.punct:</");
	CHECK(token_at(doc, "div>\n</body>") == "html.tag.name:div");

	// Regions: the file, the sheet, the script, the style attribute, one binding, one handler, three interpolations.
	int kinds[8] = {};
	for (const LangRegion &r : doc->get_regions()) {
		kinds[r.kind]++;
	}
	CHECK(kinds[REGION_HTML] == 1);
	CHECK(kinds[REGION_CSS_SHEET] == 1);
	CHECK(kinds[REGION_SCRIPT] == 1);
	CHECK(kinds[REGION_CSS_DECLARATIONS] == 1);
	CHECK(kinds[REGION_BINDING] == 1);
	CHECK(kinds[REGION_HANDLER] == 1);
	CHECK(kinds[REGION_INTERPOLATION] == 3);
	for (const LangRegion &r : doc->get_regions()) {
		if (r.kind == REGION_CSS_SHEET) {
			CHECK(ranged(doc, r.range) == ".a { color: red }");
		} else if (r.kind == REGION_CSS_DECLARATIONS) {
			CHECK(ranged(doc, r.range) == "color: red; --x: 1px");
		} else if (r.kind == REGION_HANDLER) {
			CHECK(ranged(doc, r.range) == "_on_pick(item)");
		}
	}
}

TEST_CASE("[HtmlUI][Language] HTML tokens: broken markup still gets tokens for everything") {
	const Vector<String> inputs = {
		"<div class=\"a",
		"<div class=\"a\" id=",
		"<div",
		"<",
		"</",
		"<div></span></div>",
		"<!-- never closed",
		"<p>a < b and c > d",
		"<a href=x/>",
		"<script>var a = '</div>';",
		"<style>.a { color: red",
		"<div style=\"color: red",
		"<p>{{ never closed",
		"<p>{{}}</p>",
		"<ul><li>a<li>b</ul>",
		"<input value='it''s'>",
		"<div bind:text=\"a +\" on:click=\"\" bind:=\"x\">",
		"",
	};
	for (const String &input : inputs) {
		const Ref<LangDocument> doc = analyse("res://b.html", input);
		check_invariants(doc, "broken: " + input);
	}
	{
		const Ref<LangDocument> doc = analyse("res://b.html", "<a href=x/>y");
		CHECK(token_at(doc, "x/") == "html.attribute.value:x/");
		CHECK(token_at(doc, ">y") == "html.tag.punct:>");
	}
}

TEST_CASE("[HtmlUI][Language] a handler called on something: the method is the handler, an autoload, a singleton or a unique node is no model name") {
	ProjectSettings::AutoloadInfo info;
	info.name = "TestGm";
	info.path = "res://gm.gd";
	info.is_singleton = true;
	ProjectSettings::get_singleton()->add_autoload(info);
	const Ref<LangDocument> doc = LangDocument::analyse("res://p.html",
			"<a on:click=\"TestGm.load_scene(TestGm.scenes[pick], 1)\">a</a>"
			"<a on:click=\"get_tree().quit()\">b</a><a on:click=\"%Menu.open(Input.is_key_pressed(4))\">c</a>"
			"<a on:click=\"go(count % size)\">d</a><i bind:text=\"TestGm.score\"></i>");
	const LangSymbol *load = find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "load_scene");
	REQUIRE(load != nullptr);
	CHECK(ranged(doc, load->range) == "load_scene");
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "quit") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "open") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "go") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "TestGm") == nullptr);
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "get_tree") == nullptr);
	CHECK(count_symbols(doc, SYMBOL_MODEL, ROLE_USAGE, "TestGm") == 0);
	CHECK(count_symbols(doc, SYMBOL_MODEL, ROLE_USAGE, "Input") == 0);
	CHECK(count_symbols(doc, SYMBOL_MODEL, ROLE_USAGE, "Menu") == 0);
	CHECK(count_symbols(doc, SYMBOL_MODEL, ROLE_USAGE, "pick") == 1); // a model name inside the receiver's index
	CHECK(count_symbols(doc, SYMBOL_MODEL, ROLE_USAGE, "size") == 1); // `%` as modulo leaves the name a model name
	ProjectSettings::get_singleton()->remove_autoload("TestGm");
}

TEST_CASE("[HtmlUI][Language] the HTML ranges agree with the engine's own parser on a well formed page") {
	const String text = PAGE_HTML;
	const Ref<LangDocument> doc = analyse("res://page.html", text);
	Dom dom;
	REQUIRE(html_parse_document(text, dom) == OK);
	const HtmlSourceTree engine = HtmlSourceTree::from_dom(dom);
	Vector<int> mine;
	Vector<int> theirs;
	doc->get_tree().get_elements(mine);
	engine.get_elements(theirs);
	REQUIRE(mine.size() == theirs.size());
	for (int i = 0; i < mine.size(); i++) {
		const HtmlSourceNode &a = doc->get_tree().get(mine[i]);
		const HtmlSourceNode &b = engine.get(theirs[i]);
		INFO("element ", a.tag);
		CHECK(a.tag == b.tag);
		CHECK(a.start_tag_span.begin == b.start_tag_span.begin);
		CHECK(a.start_tag_span.end == b.start_tag_span.end);
		CHECK(a.attributes.size() == b.attributes.size());
		for (int k = 0; k < a.attributes.size() && k < b.attributes.size(); k++) {
			CHECK(a.attributes[k].name == b.attributes[k].name);
			CHECK(a.attributes[k].span.begin == b.attributes[k].span.begin);
			CHECK(a.attributes[k].value_span.begin == b.attributes[k].value_span.begin);
			CHECK(a.attributes[k].value_span.end == b.attributes[k].value_span.end);
			// The name range is the name as written.
			CHECK(ranged(doc, LangRange::from_span(a.attributes[k].name_span)).to_lower() == a.attributes[k].name);
		}
		CHECK(ranged(doc, LangRange::from_span(a.name_span)).to_lower() == a.tag);
		if (a.end_tag_span.is_valid()) {
			CHECK(ranged(doc, LangRange::from_span(a.end_tag_span)).to_lower() == "</" + a.tag + ">");
			CHECK(a.end_tag_span.end == b.span.end);
		}
	}
}

// ---- Symbols ----

TEST_CASE("[HtmlUI][Language] symbols: what a document declares and uses, with the name's own range") {
	const String css = R"LANG(@import "more.css";
:root { --brand: #36f; }
.card .big:not(.hidden), #main > my-card { color: var(--brand, red); animation: pulse 1s infinite alternate; }
.menu { animation-name: slide, pulse; font-family: "Fancy Font", Arial, sans-serif; background: url("img/a.png") }
@keyframes pulse { to { opacity: 0 } }
@font-face { font-family: "Fancy Font"; src: url(fonts/f.ttf) }
@property --size { syntax: "<length>"; inherits: false; initial-value: 0px }
)LANG";
	const Ref<LangDocument> doc = analyse("res://s.css", css);
	check_invariants(doc, "symbols css");
	for (const char *name : { "card", "big", "hidden" }) {
		const LangSymbol *s = find_symbol(doc, SYMBOL_CLASS, ROLE_DECLARATION, name);
		REQUIRE(s != nullptr);
		CHECK(ranged(doc, s->range) == name);
		CHECK(s->site == SITE_CSS_SELECTOR);
	}
	const LangSymbol *id = find_symbol(doc, SYMBOL_ID, ROLE_USAGE, "main");
	REQUIRE(id != nullptr);
	CHECK(ranged(doc, id->range) == "main");
	CHECK(count_symbols(doc, SYMBOL_COMPONENT, ROLE_USAGE, "my-card") == 1);
	const LangSymbol *brand = find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, "--brand");
	REQUIRE(brand != nullptr);
	CHECK(brand->detail == "#36f");
	CHECK(ranged(doc, brand->range) == "--brand");
	const LangSymbol *use = find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, "--brand");
	REQUIRE(use != nullptr);
	CHECK(use->site == SITE_CSS_VALUE);
	CHECK(find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, "--size") != nullptr);
	CHECK(count_symbols(doc, SYMBOL_KEYFRAMES, ROLE_DECLARATION, "pulse") == 1);
	CHECK(count_symbols(doc, SYMBOL_KEYFRAMES, ROLE_USAGE, "pulse") == 2); // animation: and animation-name:
	CHECK(count_symbols(doc, SYMBOL_KEYFRAMES, ROLE_USAGE, "slide") == 1);
	CHECK(count_symbols(doc, SYMBOL_KEYFRAMES, ROLE_USAGE, "infinite") == 0);
	CHECK(count_symbols(doc, SYMBOL_KEYFRAMES, ROLE_USAGE, "alternate") == 0);
	// Fonts: the string's text without the quotes; generic families are not fonts of the project.
	const LangSymbol *face = find_symbol(doc, SYMBOL_FONT_FAMILY, ROLE_DECLARATION, "Fancy Font");
	REQUIRE(face != nullptr);
	CHECK(ranged(doc, face->range) == "Fancy Font");
	CHECK(count_symbols(doc, SYMBOL_FONT_FAMILY, ROLE_USAGE, "Fancy Font") == 1);
	CHECK(count_symbols(doc, SYMBOL_FONT_FAMILY, ROLE_USAGE, "Arial") == 1);
	CHECK(count_symbols(doc, SYMBOL_FONT_FAMILY, ROLE_USAGE, "sans-serif") == 0);
	// Paths.
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "img/a.png") == 1);
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "fonts/f.ttf") == 1);
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "more.css") == 1);
	// Sorted by position.
	for (int i = 1; i < doc->get_symbols().size(); i++) {
		CHECK(doc->get_symbols()[i - 1].range.begin <= doc->get_symbols()[i].range.begin);
	}
}

TEST_CASE("[HtmlUI][Language] symbols in HTML: ids, classes, components, handlers, model paths, slots, paths") {
	const String html = R"LANG(<div id="hero" class="a b" bind:class.active="on" for-x="1">
<label for="hero">x</label><a href="#hero">top</a><a href="https://example.com/">out</a><a href="next.html">n</a>
<img src="img/a.png" slot="icon" aria-labelledby="hero other">
<inventory-slot count="3" on:click="_on_pick(chosen, $index)" bind:text="player.stats[0].name + suffix"></inventory-slot>
<template bind:for="item, i in inventory.items"><span bind:text="item.name + i" on:mouseover="_hover">{{ item.name }} {{ total }}</span></template>
<slot name="icon"></slot><slot></slot>
</div>
)LANG";
	const Ref<LangDocument> doc = analyse("res://components/x-y.html", html);
	check_invariants(doc, "symbols html");
	const LangSymbol *hero = find_symbol(doc, SYMBOL_ID, ROLE_DECLARATION, "hero");
	REQUIRE(hero != nullptr);
	CHECK(ranged(doc, hero->range) == "hero");
	CHECK(count_symbols(doc, SYMBOL_ID, ROLE_USAGE, "hero") == 3); // for=, href="#", aria-labelledby
	CHECK(count_symbols(doc, SYMBOL_ID, ROLE_USAGE, "other") == 1);
	for (const char *name : { "a", "b", "active" }) {
		const LangSymbol *s = find_symbol(doc, SYMBOL_CLASS, ROLE_USAGE, name);
		REQUIRE(s != nullptr);
		CHECK(ranged(doc, s->range) == name);
	}
	CHECK(count_symbols(doc, SYMBOL_COMPONENT, ROLE_USAGE, "inventory-slot") == 2); // the start tag and the end tag
	const LangSymbol *handler = find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "_on_pick");
	REQUIRE(handler != nullptr);
	CHECK(ranged(doc, handler->range) == "_on_pick");
	CHECK(handler->detail == "on:click");
	CHECK(find_symbol(doc, SYMBOL_HANDLER, ROLE_USAGE, "_hover") != nullptr);
	// Model paths: the root names, each with its whole path; row variables and $index are not model names.
	const LangSymbol *player = find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "player");
	REQUIRE(player != nullptr);
	CHECK(player->detail == "player.stats[0].name");
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "suffix") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "inventory") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "total") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "on") != nullptr); // bind:class.active="on"
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "chosen") != nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "item") == nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "i") == nullptr);
	CHECK(find_symbol(doc, SYMBOL_MODEL, ROLE_USAGE, "$index") == nullptr);
	// Slots and paths.
	CHECK(count_symbols(doc, SYMBOL_SLOT, ROLE_DECLARATION, "icon") == 1);
	CHECK(count_symbols(doc, SYMBOL_SLOT, ROLE_USAGE, "icon") == 1);
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "img/a.png") == 1);
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "next.html") == 1);
	CHECK(count_symbols(doc, SYMBOL_PATH, ROLE_USAGE, "https://example.com/") == 0);
}

TEST_CASE("[HtmlUI][Language] symbols in a style attribute and a <style> element are at the file's offsets") {
	const String html = "<style>\n.card { --pad: 4px }\n</style>\n<div class=\"card\" style=\"padding: var(--pad); --local: 1\"></div>\n";
	const Ref<LangDocument> doc = analyse("res://p.html", html);
	check_invariants(doc, "style offsets");
	const LangSymbol *decl = find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, "--pad");
	REQUIRE(decl != nullptr);
	CHECK(decl->range.begin == at(html, "--pad"));
	CHECK(ranged(doc, decl->range) == "--pad");
	const LangSymbol *use = find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, "--pad");
	REQUIRE(use != nullptr);
	CHECK(use->range.begin == at(html, "--pad", 1));
	CHECK(ranged(doc, use->range) == "--pad");
	const LangSymbol *local = find_symbol(doc, SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, "--local");
	REQUIRE(local != nullptr);
	CHECK(ranged(doc, local->range) == "--local");
	// 261's variable scan: the <style> element's variable, with the lines of the file; the attribute's is not a sheet variable.
	REQUIRE(doc->get_variables().variables.size() == 1);
	CHECK(doc->get_variables().variables[0].name == "--pad");
	CHECK(doc->get_variables().variables[0].line == 2);
	CHECK(doc->get_variables().variables[0].offset == at(html, "--pad"));
}

TEST_CASE("[HtmlUI][Language] script files: the declarations a page can name, and the attributes a component reads") {
	const String gd = "extends HtmlComponent\n\n@export var label := \"\"\nvar count: int = 3 # how many\nconst MAX = 9\nsignal picked(index)\nenum Mode { A, B }\n\nfunc _ready(el: HtmlElement) -> void:\n\tvar c = el.get_attribute(\"count\")\n\tvar d = el.has_attribute('icon')\n\nstatic func helper(a, b = 2):\n\tpass\n\nfunc _attribute_changed(name: String, old_value: String, new_value: String) -> void:\n\tif name == \"count\":\n\t\tvar nested = 1\n\nfunc _on_pick(event: HtmlEvent) -> void:\n\tpass\n";
	const Ref<LangDocument> doc = analyse("res://components/inv-slot.gd", gd);
	LangScriptInfo info = doc->get_script_info();
	Vector<String> names;
	for (const LangScriptItem &item : info.items) {
		names.push_back(item.name);
	}
	CHECK(names == Vector<String>({ "label", "count", "MAX", "picked", "Mode", "_ready", "helper", "_attribute_changed", "_on_pick" }));
	CHECK(info.items[0].is_exported);
	CHECK(info.items[1].detail == ": int = 3");
	CHECK(info.items[5].detail == "el: HtmlElement");
	CHECK(info.items[6].is_static);
	CHECK(info.attribute_reads == Vector<String>({ "count", "icon" }));
	CHECK(count_symbols(doc, SYMBOL_HANDLER, ROLE_DECLARATION, "_on_pick") == 1);
	CHECK(count_symbols(doc, SYMBOL_MEMBER, ROLE_DECLARATION, "label") == 1);
	CHECK(count_symbols(doc, SYMBOL_MEMBER, ROLE_DECLARATION, "nested") == 0); // indented: not top level
	const LangSymbol *s = find_symbol(doc, SYMBOL_HANDLER, ROLE_DECLARATION, "_on_pick");
	REQUIRE(s != nullptr);
	CHECK(ranged(doc, s->range) == "_on_pick");
	CHECK(s->detail == "event: HtmlEvent");
}

// ---- Diagnostics ----

TEST_CASE("[HtmlUI][Language] diagnostics: what css_lint finds, with the range of what is wrong") {
	const String css = ".a { colour: red; width: red; color: blue }\n.b:nope(1) { color: red }\n@foo bar { }\n";
	const Ref<LangDocument> doc = analyse("res://d.css", css);
	const LangDiagnostic *unknown = find_diagnostic(doc, "css.unknown-property");
	REQUIRE(unknown != nullptr);
	CHECK(unknown->severity == SEVERITY_WARNING);
	CHECK(ranged(doc, unknown->range) == "colour");
	CHECK(unknown->property == "colour");
	CHECK(unknown->selector == ".a");
	const LangDiagnostic *invalid = find_diagnostic(doc, "css.invalid-value");
	REQUIRE(invalid != nullptr);
	CHECK(ranged(doc, invalid->range) == "red");
	CHECK(invalid->range.begin == at(css, "width: red") + 7);
	CHECK(invalid->property == "width");
	CHECK(invalid->value == "red");
	const LangDiagnostic *selector = find_diagnostic(doc, "css.invalid-selector");
	REQUIRE(selector != nullptr);
	CHECK(selector->severity == SEVERITY_ERROR);
	CHECK(ranged(doc, selector->range) == ".b:nope(1)");
	const LangDiagnostic *at_rule = find_diagnostic(doc, "css.unsupported-at-rule");
	REQUIRE(at_rule != nullptr);
	CHECK(ranged(doc, at_rule->range) == "@foo");
	// The same property is fine where it is valid.
	CHECK(doc->get_diagnostics_in(LangRange(at(css, "color: blue"), at(css, "color: blue") + 11)).is_empty());
}

TEST_CASE("[HtmlUI][Language] diagnostics: CSS in a <style> element and a style attribute is placed in the file") {
	const String html = "<style>\n.a { colour: red }\n</style>\n<div style=\"colour: red; width: red\"></div>\n";
	const Ref<LangDocument> doc = analyse("res://p.html", html);
	const LangDiagnostic *first = find_diagnostic(doc, "css.unknown-property", 0);
	const LangDiagnostic *second = find_diagnostic(doc, "css.unknown-property", 1);
	REQUIRE(first != nullptr);
	REQUIRE(second != nullptr);
	CHECK(first->range.begin == at(html, "colour"));
	CHECK(ranged(doc, first->range) == "colour");
	CHECK(second->range.begin == at(html, "colour", 1));
	CHECK(ranged(doc, second->range) == "colour");
	CHECK(second->selector.is_empty()); // the attribute is not a rule
	const LangDiagnostic *invalid = find_diagnostic(doc, "css.invalid-value");
	REQUIRE(invalid != nullptr);
	CHECK(ranged(doc, invalid->range) == "red");
	CHECK(invalid->range.begin == at(html, "width: red") + 7);
	CHECK(doc->get_diagnostics().size() == 3);
}

TEST_CASE("[HtmlUI][Language] diagnostics: :host and :host() are valid selectors in a component and in a page (they match nothing in a page); :host-context() is still reported") {
	const String html = "<style>:host { display: block; } :host(:hover), :host(.on) { color: red; } :host-context(.x) { color: blue; } .a:host { color: green; }</style><div></div>";
	const Ref<LangDocument> component = analyse("res://components/ui-bar.html", html);
	int in_component = 0;
	for (const LangDiagnostic &d : component->get_diagnostics()) {
		if (d.code == "css.invalid-selector") {
			in_component++;
			const String text = ranged(component, d.range);
			const bool expected = text.begins_with(":host-context");
			CHECK_MESSAGE(expected, text);
		}
	}
	CHECK_EQ(in_component, 1); // :host-context() is still reported (a rule on `.a:host` is valid, as in Chrome, and matches nothing)
	int in_page = 0;
	const Ref<LangDocument> page = analyse("res://page.html", html);
	for (const LangDiagnostic &d : page->get_diagnostics()) {
		if (d.code == "css.invalid-selector") {
			in_page++;
		}
	}
	CHECK_EQ(in_page, 1); // a page's `:host { }` is valid too (Tailwind 4 and Pico write `:root, :host`); only :host-context() is not understood
}

TEST_CASE("[HtmlUI][Language] diagnostics: markup problems") {
	{
		const String html = "<div><span>text</div>\n</p>\n<input disabled disabled>\n<p bind:wat=\"x\" on:click=\"\"></p>\n";
		const Ref<LangDocument> doc = analyse("res://m.html", html);
		const LangDiagnostic *unclosed = find_diagnostic(doc, "html.unclosed-tag");
		REQUIRE(unclosed != nullptr);
		CHECK(ranged(doc, unclosed->range) == "span");
		const LangDiagnostic *stray = find_diagnostic(doc, "html.unexpected-end-tag");
		REQUIRE(stray != nullptr);
		CHECK(ranged(doc, stray->range) == "</p>");
		const LangDiagnostic *dup = find_diagnostic(doc, "html.duplicate-attribute");
		REQUIRE(dup != nullptr);
		CHECK(dup->range.begin == at(html, "disabled", 1));
		const LangDiagnostic *binding = find_diagnostic(doc, "html.unknown-binding");
		REQUIRE(binding != nullptr);
		CHECK(ranged(doc, binding->range) == "bind:wat");
		const LangDiagnostic *empty = find_diagnostic(doc, "html.empty-handler");
		REQUIRE(empty != nullptr);
		CHECK(ranged(doc, empty->range) == "on:click=\"\"");
		// The kinds that go beside bind:for are known (bind:virtual was once reported as a typo).
		const Ref<LangDocument> beside_for = analyse("res://m.html", "<ul><template bind:for=\"i in items\" bind:key=\"i\" bind:virtual=\"48px\" bind:overscan=\"6\" bind:move=\"1s\" bind:leave=\"1s\"><li>{{ i }}</li></template></ul>");
		CHECK(find_diagnostic(beside_for, "html.unknown-binding") == nullptr);
		// A <p> and <li> need no end tag.
		CHECK(find_diagnostic(analyse("res://m.html", "<ul><li>a<li>b</ul><p>x"), "html.unclosed-tag") == nullptr);
	}
	{
		const String html = "<div class=\"a\n";
		const Ref<LangDocument> doc = analyse("res://m.html", html);
		const LangDiagnostic *d = find_diagnostic(doc, "html.unterminated-attribute");
		REQUIRE(d != nullptr);
		CHECK(d->severity == SEVERITY_ERROR);
		CHECK(find_diagnostic(doc, "html.unterminated-tag") != nullptr);
	}
	{
		const String html = "<p>a</p><!-- never";
		const Ref<LangDocument> doc = analyse("res://m.html", html);
		const LangDiagnostic *d = find_diagnostic(doc, "html.unterminated-comment");
		REQUIRE(d != nullptr);
		CHECK(ranged(doc, d->range) == "<!--");
	}
	{
		const String html = "<p>{{ open </p>\n<p>{{ }}</p>\n<p>{{ ok }}</p>\n";
		const Ref<LangDocument> doc = analyse("res://m.html", html);
		const LangDiagnostic *open = find_diagnostic(doc, "html.interpolation-unclosed");
		REQUIRE(open != nullptr);
		CHECK(ranged(doc, open->range) == "{{");
		CHECK(open->range.begin == at(html, "{{ open"));
		const LangDiagnostic *empty = find_diagnostic(doc, "html.interpolation-empty");
		REQUIRE(empty != nullptr);
		CHECK(ranged(doc, empty->range) == "{{ }}");
		CHECK(doc->get_diagnostics().size() == 2);
	}
}

// ---- Position queries ----

TEST_CASE("[HtmlUI][Language] position queries in HTML: tag, attribute, text and the element around") {
	int caret = 0;
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div><di|v></div>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_TAG_NAME);
		CHECK(info.tag == "div");
		CHECK(info.prefix == "di");
		CHECK(info.token_text == "div");
		CHECK(info.ancestors == Vector<String>({ "div" }));
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<ul><li><p |>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_TAG_SPACE);
		CHECK(info.tag == "p");
		CHECK(info.ancestors == Vector<String>({ "ul", "li" }));
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div cl|ass=\"x y\">", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_ATTRIBUTE_NAME);
		CHECK(info.attribute == "class");
		CHECK(info.prefix == "cl");
		CHECK(ranged(doc, info.attribute_range) == "class=\"x y\"");
		CHECK(ranged(doc, info.attribute_value_range) == "x y");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div class=\"x |y\">", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_ATTRIBUTE_VALUE);
		CHECK(info.attribute == "class");
		CHECK(info.value_offset == 2);
		CHECK(info.has_symbol);
		CHECK(info.symbol.kind == SYMBOL_CLASS);
		CHECK(info.symbol.name == "y");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div>te|xt</div>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_TEXT);
		CHECK(info.tag == "div");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div></|div>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_END_TAG_NAME);
		CHECK(info.tag == "div");
	}
	{
		// `<` typed inside an element that is still open.
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<ul><li>a</li>\n<|", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_TAG_NAME);
		CHECK(info.prefix.is_empty());
		CHECK(info.tag == "ul");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<!-- he|llo -->", caret);
		CHECK(doc->query_position(caret).context == CONTEXT_HTML_COMMENT);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<p>a</p>|", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_TEXT);
		CHECK(info.tag.is_empty());
	}
}

TEST_CASE("[HtmlUI][Language] position queries in bind:, on: and {{ }}") {
	int caret = 0;
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<p on:click=\"_on_p|ick\"></p>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_HANDLER);
		CHECK(info.attribute == "on:click");
		CHECK(info.has_symbol);
		CHECK(info.symbol.kind == SYMBOL_HANDLER);
		CHECK(info.symbol.name == "_on_pick");
		CHECK(info.prefix == "_on_p");
		CHECK(info.expression == "_on_pick");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<p bind:text=\"user.stats[0].na|me + 1\"></p>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_BINDING);
		CHECK(info.expression == "user.stats[0].name + 1");
		CHECK(info.expression_path == "user.stats[0].name");
		CHECK(info.expression_owner == "user.stats[0]");
		CHECK(info.prefix == "na");
		CHECK(ranged(doc, info.expression_path_range) == "user.stats[0].name");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<p>{{ items[0].ti|tle }}</p>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_INTERPOLATION);
		CHECK(info.expression_path == "items[0].title");
		CHECK(info.expression_owner == "items[0]");
	}
	{
		// Right after a dot: the path so far is what is to the left of it, the member is still empty.
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<p>{{ player.| }}</p>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_INTERPOLATION);
		CHECK(info.expression_path == "player");
		CHECK(info.expression_owner == "player");
		CHECK(info.prefix.is_empty());
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<img alt=\"a {{ ti|tle }} b\">", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_INTERPOLATION);
		CHECK(info.attribute == "alt");
	}
}

TEST_CASE("[HtmlUI][Language] position queries in CSS: selector, property, value, var(), at-rules, blocks") {
	int caret = 0;
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".ca|rd:hover > b { color: red }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_SELECTOR);
		CHECK(info.selector == ".card:hover > b");
		CHECK(info.has_symbol);
		CHECK(info.symbol.kind == SYMBOL_CLASS);
		CHECK(info.symbol.name == "card");
		CHECK(info.prefix == ".ca");
		CHECK(ranged(doc, info.rule_range) == ".card:hover > b { color: red }");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { col| }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_PROPERTY_NAME);
		CHECK(info.prefix == "col");
		CHECK(info.property == "col");
		CHECK(info.selector == ".a");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: | }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.property == "color");
		CHECK(info.value.is_empty());
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { margin: 1px 2|px; color: red }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.property == "margin");
		CHECK(info.value == "1px 2px");
		CHECK(ranged(doc, info.value_range) == "1px 2px");
		CHECK(ranged(doc, info.property_range) == "margin");
		CHECK(ranged(doc, info.declaration_range) == "margin: 1px 2px;");
		CHECK(info.function.is_empty());
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { width: calc(1px + var(--|a)); }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.function == "var");
		CHECK(info.in_var_function);
		CHECK(info.var_name == "--a");
		CHECK(info.has_symbol);
		CHECK(info.symbol.kind == SYMBOL_CUSTOM_PROPERTY);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { width: calc(1px + |2px); }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.function == "calc");
		CHECK(!info.in_var_function);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: var(--x, |red); }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.function == "var");
		CHECK(!info.in_var_function); // the fallback, after the comma
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { |}", caret);
		CHECK(doc->query_position(caret).context == CONTEXT_CSS_BLOCK);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: red; | }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_BLOCK);
		CHECK(info.property.is_empty());
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { }\n|\n.b { }", caret);
		CHECK(doc->query_position(caret).context == CONTEXT_CSS_TOP_LEVEL);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@me|dia (min-width: 1px) { .a { } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_AT_RULE_NAME);
		CHECK(info.at_rule == "media");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@media (min-wi|dth: 1px) { .a { } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_AT_RULE_PRELUDE);
		CHECK(info.at_rule == "media");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@media (min-width: 1px) { @supports (x: y) { .a| { color: red } } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_SELECTOR);
		CHECK(info.at_rule_path == Vector<String>({ "media", "supports" }));
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@media (min-width: 1px) { | }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_TOP_LEVEL);
		CHECK(info.at_rule_path == Vector<String>({ "media" }));
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@keyframes f { fr|om { opacity: 0 } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_KEYFRAME_SELECTOR);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "@keyframes f { from { opa| } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_PROPERTY_NAME);
		CHECK(info.prefix == "opa");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", "/* he|llo */ .a { }", caret);
		CHECK(doc->query_position(caret).context == CONTEXT_CSS_COMMENT);
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: red; &:ho|ver { color: blue } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_SELECTOR);
		CHECK(info.selector == "&:hover");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: red; &:hover { c| } }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_PROPERTY_NAME);
		CHECK(info.selector == "&:hover");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { color: red !imp|ortant }", caret);
		CHECK(doc->query_position(caret).context == CONTEXT_CSS_IMPORTANT);
	}
	{
		// A value in a rule the parser dropped is still a value.
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a:nope(1) { color: re| }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.property == "color");
	}
	{
		// A custom property keeps its case, a standard one does not.
		const Ref<LangDocument> doc = doc_with_caret("res://q.css", ".a { --Brand-Color: |; COLOR: red }", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.property == "--Brand-Color");
	}
}

TEST_CASE("[HtmlUI][Language] position queries in embedded CSS: <style> and style=\"\"") {
	int caret = 0;
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<style>\n.a { col| }\n</style>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.region_kind == REGION_CSS_SHEET);
		CHECK(info.context == CONTEXT_CSS_PROPERTY_NAME);
		CHECK(info.prefix == "col");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div style=\"color: re|d\"></div>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.region_kind == REGION_CSS_DECLARATIONS);
		CHECK(info.context == CONTEXT_CSS_VALUE);
		CHECK(info.property == "color");
		CHECK(info.value == "red");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div style=\"|\"></div>", caret);
		// An empty attribute value has no region of its own: the caret is in the tag.
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_HTML_ATTRIBUTE_VALUE);
		CHECK(info.attribute == "style");
	}
	{
		const Ref<LangDocument> doc = doc_with_caret("res://q.html", "<div style=\"color: red; wid|\"></div>", caret);
		const LangPositionInfo info = doc->query_position(caret);
		CHECK(info.context == CONTEXT_CSS_PROPERTY_NAME);
		CHECK(info.prefix == "wid");
	}
}

TEST_CASE("[HtmlUI][Language] positions: lines and columns convert both ways, in code points and in UTF-16") {
	const String text = U"ab\r\ncd\n\nef\rg\U0001F600h";
	const LineIndex lines(text);
	CHECK(lines.get_line_count() == 5);
	CHECK(lines.position_at(0) == LangPosition{ 0, 0 });
	CHECK(lines.position_at(2) == LangPosition{ 0, 2 });
	CHECK(lines.position_at(4) == LangPosition{ 1, 0 });
	CHECK(lines.position_at(7) == LangPosition{ 2, 0 });
	CHECK(lines.position_at(8) == LangPosition{ 3, 0 });
	CHECK(lines.position_at(11) == LangPosition{ 4, 0 });
	CHECK(lines.offset_at(LangPosition{ 1, 1 }, text) == 5);
	CHECK(lines.offset_at(LangPosition{ 1, 99 }, text) == 6); // past the end of the line: the end of the line
	CHECK(lines.offset_at(LangPosition{ 99, 0 }, text) == text.length());
	for (int i = 0; i <= text.length(); i++) {
		if (i == 3) {
			continue; // The "\n" of "\r\n" is not a place a caret can be.
		}
		CHECK(lines.offset_at(lines.position_at(i), text) == i);
	}
	// The emoji is one code point and two UTF-16 units.
	const int emoji = text.find(String::chr(0x1F600));
	const int h = emoji + 1;
	CHECK(lines.position_at(h).column - lines.position_at(emoji).column == 1);
	CHECK(LineIndex::utf16_column(text, lines.get_line_start(4), h) == 1 + 2);
	CHECK(lines.offset_from_utf16(text, 4, 3) == h);
}

TEST_CASE("[HtmlUI][Language] the token at a caret: inside wins, then the one before it, or the one after on request") {
	const Ref<LangDocument> doc = analyse("res://q.css", ".a { color: red; }");
	const int red = at(doc->get_text(), "red");
	const int ti_inside = doc->get_token_index_at(red + 1);
	REQUIRE(ti_inside >= 0);
	CHECK(doc->get_text_in(doc->get_tokens()[ti_inside].range()) == "red");
	// Between "red" and ";" the caret touches both.
	const int between = red + 3;
	CHECK(doc->get_text_in(doc->get_tokens()[doc->get_token_index_at(between, true)].range()) == "red");
	CHECK(doc->get_text_in(doc->get_tokens()[doc->get_token_index_at(between, false)].range()) == ";");
	// In white space: none.
	const Ref<LangDocument> spaced = analyse("res://q.css", ".a   { color: red }");
	CHECK(spaced->get_token_index_at(3) == -1);
	CHECK(spaced->get_token_index_at(2) >= 0);
	CHECK(spaced->get_token_index_at(5) >= 0);
	CHECK(doc->get_token_index_at(0, true) >= 0);
	CHECK(doc->get_token_index_at(doc->get_text().length()) >= 0);
	// The catalog the diagnostics and completion share.
	CHECK(LangCatalog::is_known_binding("text"));
	CHECK(LangCatalog::is_known_binding("class"));
	CHECK(LangCatalog::is_known_binding("class.active"));
	CHECK(LangCatalog::is_known_binding("attr.title"));
	CHECK(LangCatalog::is_known_binding("style.width.px"));
	CHECK(!LangCatalog::is_known_binding("attr"));
	CHECK(!LangCatalog::is_known_binding("style"));
	CHECK(!LangCatalog::is_known_binding("text.x"));
	CHECK(!LangCatalog::is_known_binding("wat"));
	CHECK(LangCatalog::get_binding_kinds().size() == 16);
}

// ---- The index ----

struct Project {
	Ref<ProjectIndex> index;
	HashMap<String, String> files;

	void put(const String &p_path, const String &p_text) {
		files[p_path] = p_text;
		index->update_file(p_path, p_text);
	}
};

static Project make_project() {
	Project p;
	p.index.instantiate();
	Vector<Ref<LangDocument>> docs;
	const Vector<Pair<String, String>> sources = {
		{ "res://components/inventory-slot.html", "<div class=\"slot\" on:click=\"_on_pick\"><slot name=\"icon\"></slot><slot></slot><span bind:text=\"label\"></span></div>\n" },
		{ "res://components/inventory-slot.gd", "extends HtmlComponent\n\nvar label := \"\"\n\nfunc _ready(el):\n\tvar c = el.get_attribute(\"count\")\n\nfunc _attribute_changed(name, old_value, new_value):\n\tif name == \"count\":\n\t\tpass\n\nfunc _on_pick(event: HtmlEvent) -> void:\n\tpass\n" },
		{ "res://page.html", "<style>.local { margin: 0 }</style>\n<inventory-slot count=\"3\"><img slot=\"icon\" src=\"img/a.png\"></inventory-slot>\n<p class=\"title unknown local\" id=\"hero\" style=\"color: var(--brand)\">x</p>\n<button on:click=\"_on_play\" bind:text=\"score\">Play</button>\n" },
		{ "res://theme.css", ":root { --brand: #3366ff; --unused: 1px }\n.title { color: var(--brand) }\n.btn { animation: pulse 1s infinite; font-family: \"Fancy Font\", sans-serif }\n@keyframes pulse { to { opacity: 0 } }\n@font-face { font-family: \"Fancy Font\"; src: url(fonts/f.ttf) }\n#hero { margin: 0 }\n" },
		{ "res://screen.gd", "extends Control\n\nvar score := 0\n\nfunc _on_play():\n\tpass\n" },
	};
	for (const Pair<String, String> &s : sources) {
		p.files[s.first] = s.second;
		docs.push_back(LangDocument::analyse(s.first, s.second));
	}
	p.index->update_documents(docs);
	return p;
}

static Vector<String> files_of(const Vector<LangSymbolLocation> &p_locations) {
	Vector<String> files;
	for (const LangSymbolLocation &l : p_locations) {
		files.push_back(l.file);
	}
	files.sort();
	return files;
}

TEST_CASE("[HtmlUI][Language][Index] the project index answers: where each name is declared and used") {
	Project p = make_project();
	const Ref<ProjectIndexSnapshot> s = p.index->get_snapshot();
	CHECK(s->get_document_count() == 5);

	// Classes: declared by selectors (the page's <style> and the sheet), used by class="".
	CHECK(files_of(s->find_declarations(SYMBOL_CLASS, "title")) == Vector<String>({ "res://theme.css" }));
	CHECK(files_of(s->find_usages(SYMBOL_CLASS, "title")) == Vector<String>({ "res://page.html" }));
	CHECK(files_of(s->find_declarations(SYMBOL_CLASS, "local")) == Vector<String>({ "res://page.html" }));
	CHECK(files_of(s->find_all(SYMBOL_CLASS, "local")) == Vector<String>({ "res://page.html", "res://page.html" }));
	CHECK(s->is_declared(SYMBOL_CLASS, "slot") == false); // a component's own class is used, never declared by a sheet
	CHECK(s->is_declared(SYMBOL_ID, "hero"));
	CHECK(files_of(s->find_usages(SYMBOL_ID, "hero")) == Vector<String>({ "res://theme.css" }));

	// Custom properties and the variable index 261 reads.
	CHECK(files_of(s->find_declarations(SYMBOL_CUSTOM_PROPERTY, "--brand")) == Vector<String>({ "res://theme.css" }));
	CHECK(files_of(s->find_usages(SYMBOL_CUSTOM_PROPERTY, "--brand")) == Vector<String>({ "res://page.html", "res://theme.css" }));
	Color brand;
	CHECK(s->get_variable_index().resolve_color("--brand", "res://page.html", brand));
	CHECK(brand.is_equal_approx(Color::html("#3366ff")));

	// Keyframes and fonts (a font family matches whatever its case).
	CHECK(s->find_declarations(SYMBOL_KEYFRAMES, "pulse").size() == 1);
	CHECK(s->find_usages(SYMBOL_KEYFRAMES, "pulse").size() == 1);
	CHECK(s->find_declarations(SYMBOL_FONT_FAMILY, "fancy font").size() == 1);
	CHECK(s->find_usages(SYMBOL_FONT_FAMILY, "FANCY FONT").size() == 1);

	// Components: the file declares the tag; the page uses it twice (start and end tag).
	CHECK(s->find_declarations(SYMBOL_COMPONENT, "inventory-slot").size() == 1);
	CHECK(s->find_usages(SYMBOL_COMPONENT, "inventory-slot").size() == 2);
	const LangComponentInfo *c = s->find_component("inventory-slot");
	REQUIRE(c != nullptr);
	CHECK(c->html_path == "res://components/inventory-slot.html");
	CHECK(c->script_path == "res://components/inventory-slot.gd");
	CHECK(c->props == Vector<String>({ "count" }));
	CHECK(c->slots == Vector<String>({ "", "icon" }));
	CHECK(c->handlers == Vector<String>({ "_ready", "_attribute_changed", "_on_pick" }));
	CHECK(c->members == Vector<String>({ "label" }));

	// Handlers and model members.
	CHECK(files_of(s->find_declarations(SYMBOL_HANDLER, "_on_pick")) == Vector<String>({ "res://components/inventory-slot.gd" }));
	CHECK(files_of(s->find_usages(SYMBOL_HANDLER, "_on_play")) == Vector<String>({ "res://page.html" }));
	const Vector<LangSymbolLocation> candidates = s->get_handler_candidates("res://components/inventory-slot.html");
	REQUIRE(candidates.size() >= 4);
	CHECK(candidates[0].file == "res://components/inventory-slot.gd"); // the component's own script first
	CHECK(candidates[candidates.size() - 1].symbol.name == "_on_play");
	const Vector<LangSymbolLocation> members = s->get_member_candidates("res://page.html");
	CHECK(members.size() == 2);
	CHECK(members[0].symbol.name == "label");

	// Names for completion: sorted, with how often each is declared and used.
	const Vector<LangNameInfo> classes = s->get_names(SYMBOL_CLASS);
	Vector<String> class_names;
	for (const LangNameInfo &n : classes) {
		class_names.push_back(n.name);
	}
	CHECK(class_names == Vector<String>({ "btn", "local", "slot", "title", "unknown" }));
	for (const LangNameInfo &n : classes) {
		if (n.name == "title") {
			CHECK(n.declarations == 1);
			CHECK(n.usages == 1);
			CHECK(n.detail == ".title");
			CHECK(n.file == "res://theme.css");
		}
	}
	CHECK(s->get_names(SYMBOL_CLASS, "TI").size() == 1);
	const Vector<LangNameInfo> vars = s->get_names(SYMBOL_CUSTOM_PROPERTY);
	REQUIRE(vars.size() == 2);
	CHECK(vars[0].name == "--brand");
	CHECK(vars[0].detail == "#3366ff");

	// What nothing declares: the Problems feature's unknown-name findings.
	Vector<String> unresolved;
	for (const LangSymbol &u : s->get_unresolved_usages("res://page.html")) {
		unresolved.push_back(String(u.kind == SYMBOL_CLASS ? "class " : "other ") + u.name);
	}
	CHECK(unresolved.has("class unknown"));
	CHECK(unresolved.has("class slot") == false);
	CHECK(!unresolved.has("class title"));
	CHECK(!unresolved.has("other --brand"));
	CHECK(!unresolved.has("other _on_play"));
	CHECK(!unresolved.has("other inventory-slot"));
}

TEST_CASE("[HtmlUI][Language][Index] the index follows its files: added, changed, removed and renamed") {
	Project p = make_project();
	const Ref<ProjectIndexSnapshot> before = p.index->get_snapshot();
	const uint64_t generation = before->get_generation();

	// A changed file: the class is no longer used, and a snapshot taken before still says it is.
	p.put("res://page.html", "<p class=\"unknown\">x</p>\n");
	Ref<ProjectIndexSnapshot> s = p.index->get_snapshot();
	CHECK(s->get_generation() > generation);
	CHECK(s->find_usages(SYMBOL_CLASS, "title").is_empty());
	CHECK(s->find_usages(SYMBOL_COMPONENT, "inventory-slot").is_empty());
	CHECK(s->find_declarations(SYMBOL_CLASS, "local").is_empty());
	CHECK(s->get_document_count() == 5);
	CHECK(before->find_usages(SYMBOL_CLASS, "title").size() == 1);
	CHECK(before->find_usages(SYMBOL_COMPONENT, "inventory-slot").size() == 2);

	// A new file brings its classes at once.
	p.put("res://extra.css", ".fresh { color: red }\n:root { --extra: 2px }\n");
	s = p.index->get_snapshot();
	CHECK(s->get_document_count() == 6);
	CHECK(s->find_declarations(SYMBOL_CLASS, "fresh").size() == 1);
	CHECK(s->get_variable_index().find_variable("--extra", "res://extra.css") != nullptr);

	// The same file edited: the old declaration goes, the new one comes.
	p.put("res://extra.css", ".fresher { color: red }\n");
	s = p.index->get_snapshot();
	CHECK(s->find_declarations(SYMBOL_CLASS, "fresh").is_empty());
	CHECK(s->find_declarations(SYMBOL_CLASS, "fresher").size() == 1);
	CHECK(s->get_variable_index().find_variable("--extra", "res://extra.css") == nullptr);

	// A removed file takes everything with it.
	p.index->remove_file("res://theme.css");
	s = p.index->get_snapshot();
	CHECK(s->get_document_count() == 5);
	CHECK(s->find_declarations(SYMBOL_CLASS, "title").is_empty());
	CHECK(s->find_declarations(SYMBOL_KEYFRAMES, "pulse").is_empty());
	CHECK(s->find_declarations(SYMBOL_CUSTOM_PROPERTY, "--brand").is_empty());
	CHECK(s->get_variable_index().find_variable("--brand", "res://page.html") == nullptr);
	CHECK(!s->get_names(SYMBOL_CLASS).is_empty()); // the other files' classes are still there
	CHECK(!s->has_document("res://theme.css"));

	// A component renamed: its tag follows the file name, and the script beside it no longer belongs to it.
	p.index->rename_file("res://components/inventory-slot.html", "res://components/item-slot.html", p.files["res://components/inventory-slot.html"]);
	s = p.index->get_snapshot();
	CHECK(s->find_component("inventory-slot") == nullptr);
	const LangComponentInfo *renamed = s->find_component("item-slot");
	REQUIRE(renamed != nullptr);
	CHECK(renamed->script_path.is_empty());
	CHECK(s->find_declarations(SYMBOL_COMPONENT, "inventory-slot").is_empty());
	CHECK(s->find_declarations(SYMBOL_COMPONENT, "item-slot").size() == 1);

	// The components folder is a setting: change it and no file is a component.
	ProjectIndexConfig config;
	config.components_folder = "res://ui/";
	p.index->set_config(config);
	s = p.index->get_snapshot();
	CHECK(s->get_components().is_empty());
	CHECK(s->find_declarations(SYMBOL_COMPONENT, "item-slot").is_empty());
	CHECK(s->get_document_count() == 5);
	config.components_folder = "res://components";
	p.index->set_config(config);
	CHECK(p.index->get_snapshot()->find_component("item-slot") != nullptr);

	// Every generation is higher than the last.
	CHECK(p.index->get_generation() > s->get_generation());
}

TEST_CASE("[HtmlUI][Language][Index] rename edits change every declaration and use, and refuse names that would break") {
	Project p = make_project();
	const Ref<ProjectIndexSnapshot> s = p.index->get_snapshot();
	String error;

	const Vector<LangEdit> edits = s->get_rename_edits(SYMBOL_CLASS, "title", "heading", &error);
	CHECK(error.is_empty());
	CHECK(edits.size() == 2);
	for (const KeyValue<String, String> &kv : p.files) {
		p.files[kv.key] = apply_edits(kv.value, kv.key, edits);
	}
	CHECK(p.files["res://page.html"].contains("class=\"heading unknown local\""));
	CHECK(p.files["res://theme.css"].contains(".heading { color: var(--brand) }"));
	for (const KeyValue<String, String> &kv : p.files) {
		p.index->update_file(kv.key, kv.value);
	}
	const Ref<ProjectIndexSnapshot> after = p.index->get_snapshot();
	CHECK(after->find_all(SYMBOL_CLASS, "title").is_empty());
	CHECK(after->find_declarations(SYMBOL_CLASS, "heading").size() == 1);
	CHECK(after->find_usages(SYMBOL_CLASS, "heading").size() == 1);

	// Several edits in one file apply last first.
	const Vector<LangEdit> brand = after->get_rename_edits(SYMBOL_CUSTOM_PROPERTY, "--brand", "--accent", &error);
	CHECK(brand.size() == 3);
	for (int i = 1; i < brand.size(); i++) {
		if (brand[i].file == brand[i - 1].file) {
			CHECK(brand[i].range.begin < brand[i - 1].range.begin);
		}
	}
	// ids: href="#hero" and the selector change, the hash stays.
	const Vector<LangEdit> id = after->get_rename_edits(SYMBOL_ID, "hero", "main", &error);
	CHECK(id.size() == 2);

	// Refused.
	CHECK(after->get_rename_edits(SYMBOL_CUSTOM_PROPERTY, "--brand", "accent", &error).is_empty());
	CHECK(!error.is_empty());
	error = String();
	CHECK(after->get_rename_edits(SYMBOL_CLASS, "heading", "two words", &error).is_empty());
	CHECK(!error.is_empty());
	error = String();
	CHECK(after->get_rename_edits(SYMBOL_CLASS, "heading", "", &error).is_empty());
	CHECK(!error.is_empty());
	error = String();
	// A component's tag is renamed (with its file, see the navigation tests) to a valid tag only.
	CHECK(after->get_rename_edits(SYMBOL_COMPONENT, "inventory-slot", "slot", &error).is_empty());
	CHECK(!error.is_empty());
	CHECK(!ProjectIndexSnapshot::is_valid_name(SYMBOL_HANDLER, "has-dash"));
	CHECK(ProjectIndexSnapshot::is_valid_name(SYMBOL_HANDLER, "_on_other"));
}

class ChangeRecorder : public Object {
	GDCLASS(ChangeRecorder, Object);

public:
	int changes = 0;
	void on_changed() { changes++; }
};

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

TEST_CASE("[HtmlUI][Language][EditorTools] the editor's language service reads the project's files, follows a changed one and takes an unsaved buffer") {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_language"));
	const String dir = "user://html_ui_language";
	const String css = dir + "/theme.css";
	const String html = dir + "/page.html";
	const String gd = dir + "/screen.gd";
	write_text(css, ".card { color: red }\n:root { --brand: #36f }\n");
	write_text(html, "<p class=\"card extra\" on:click=\"_go\">x</p>\n");
	write_text(gd, "func _go():\n\tpass\n");
	Vector<String> files;
	files.push_back(css);
	files.push_back(html);
	files.push_back(gd);

	EditorHtmlLanguage *service = memnew(EditorHtmlLanguage);
	ChangeRecorder *recorder = memnew(ChangeRecorder);
	service->connect("index_changed", callable_mp(recorder, &ChangeRecorder::on_changed));
	service->scan_files_now(files);
	CHECK(recorder->changes == 1);
	CHECK(service->has_scanned());
	Ref<ProjectIndexSnapshot> s = service->get_snapshot();
	CHECK(s->get_document_count() == 3);
	CHECK(s->find_declarations(SYMBOL_CLASS, "card").size() == 1);
	CHECK(s->find_usages(SYMBOL_CLASS, "card").size() == 1);
	CHECK(s->find_declarations(SYMBOL_HANDLER, "_go").size() == 1);
	CHECK(s->find_usages(SYMBOL_HANDLER, "_go").size() == 1);
	CHECK(s->get_unresolved_usages(html).size() == 1); // "extra"

	// A file changes (the modification time has a resolution of a second) and one is dropped from the project.
	OS::get_singleton()->delay_usec(1100000);
	write_text(css, ".card { color: red }\n.extra { color: blue }\n");
	Vector<String> fewer;
	fewer.push_back(css);
	fewer.push_back(html);
	service->scan_files_now(fewer);
	CHECK(recorder->changes == 2);
	s = service->get_snapshot();
	CHECK(s->get_document_count() == 2);
	CHECK(s->find_declarations(SYMBOL_CLASS, "extra").size() == 1);
	CHECK(s->get_unresolved_usages(html).is_empty() == false); // the handler's script is gone
	CHECK(s->find_declarations(SYMBOL_HANDLER, "_go").is_empty());

	// An unsaved buffer is in the index at once, and the next scan reads the saved file again.
	service->update_buffer(css, ".card { color: red }\n.typed { color: blue }\n");
	CHECK(recorder->changes == 3);
	CHECK(service->get_snapshot()->find_declarations(SYMBOL_CLASS, "typed").size() == 1);
	CHECK(service->get_snapshot()->find_declarations(SYMBOL_CLASS, "extra").is_empty());
	service->scan_files_now(fewer);
	CHECK(service->get_snapshot()->find_declarations(SYMBOL_CLASS, "typed").is_empty());
	CHECK(service->get_snapshot()->find_declarations(SYMBOL_CLASS, "extra").size() == 1);
	// A buffer analysed alone touches nothing.
	const Ref<LangDocument> alone = EditorHtmlLanguage::analyse_buffer(css, ".solo { }");
	CHECK(alone->get_symbols().size() == 1);
	CHECK(service->get_snapshot()->find_declarations(SYMBOL_CLASS, "solo").is_empty());

	memdelete(recorder);
	memdelete(service);
}

// Updates from one thread while another reads: every snapshot read is whole.
class IndexWriter {
public:
	Ref<ProjectIndex> index;
	int rounds = 0;
	static void run(void *p_self) {
		IndexWriter *self = static_cast<IndexWriter *>(p_self);
		for (int i = 0; i < self->rounds; i++) {
			self->index->update_file("res://t.css", vformat(".gen-%d { color: red }\n.shared { color: blue }\n", i));
			self->index->update_file(vformat("res://f%d.html", i % 4), vformat("<p class=\"shared gen-%d\">x</p>\n", i));
			if (i % 7 == 0) {
				self->index->remove_file("res://t.css");
			}
		}
	}
};

TEST_CASE("[HtmlUI][Language][Index] one thread updates while another reads: snapshots are consistent and generations only grow") {
	Project p = make_project();
	IndexWriter writer;
	writer.index = p.index;
	writer.rounds = 150;
	Thread thread;
	thread.start(&IndexWriter::run, &writer);
	uint64_t last = 0;
	int reads = 0;
	bool grew = true;
	bool consistent = true;
	for (int i = 0; i < 400; i++) {
		const Ref<ProjectIndexSnapshot> s = p.index->get_snapshot();
		if (s->get_generation() < last) {
			grew = false;
		}
		last = s->get_generation();
		// Within one snapshot a name is declared by the sheet that is in it, and every location points at a document it holds.
		for (const LangSymbolLocation &loc : s->find_all(SYMBOL_CLASS, "shared")) {
			if (!s->has_document(loc.file)) {
				consistent = false;
			}
		}
		if (s->find_declarations(SYMBOL_CLASS, "title").size() != 1) {
			consistent = false; // theme.css is never touched
		}
		reads++;
	}
	thread.wait_to_finish();
	CHECK(grew);
	CHECK(consistent);
	CHECK(reads == 400);
	CHECK(p.index->get_snapshot()->find_declarations(SYMBOL_CLASS, "title").size() == 1);
}

// ---- A screen's scripts come from the scenes that show it ----

TEST_CASE("[HtmlUI][Language][Index] a page's handler and member candidates start with the scripts of the scenes that show it") {
	const String scene = "[gd_scene load_steps=4 format=3 uid=\"uid://abc\"]\n\n"
						 "[ext_resource type=\"Script\" uid=\"uid://s1\" path=\"res://menu/menu_root.gd\" id=\"1_aaa\"]\n"
						 "[ext_resource type=\"HtmlDocument\" path=\"res://menu/menu.html\" id=\"2_bbb\"]\n"
						 "[ext_resource type=\"Script\" path=\"res://menu/menu_view.gd\" id=\"3_ccc\"]\n"
						 "[ext_resource type=\"HtmlDocument\" path=\"res://hud/hud.html\" id=\"4_ddd\"]\n\n"
						 "[node name=\"Menu\" type=\"Control\"]\n"
						 "layout_mode = 3\n"
						 "script = ExtResource(\"1_aaa\")\n\n"
						 "[node name=\"View\" type=\"HtmlView\" parent=\".\"]\n"
						 "layout_mode = 1\n"
						 "script = ExtResource(\"3_ccc\")\n"
						 "document = ExtResource(\"2_bbb\")\n\n"
						 "[node name=\"Hud\" type=\"HtmlView\" parent=\".\"]\n"
						 "document = ExtResource(\"4_ddd\")\n";
	Vector<LangSceneScreen> screens;
	lang_scan_scene_screens(scene, screens);
	REQUIRE(screens.size() == 2);
	CHECK(screens[0].html_path == "res://menu/menu.html");
	CHECK(screens[0].view_script == "res://menu/menu_view.gd");
	CHECK(screens[0].owner_script == "res://menu/menu_root.gd");
	CHECK(screens[1].html_path == "res://hud/hud.html");
	CHECK(screens[1].view_script == "");
	CHECK(screens[1].owner_script == "res://menu/menu_root.gd");
	// A scene without a page, or a page that is not a .html, gives nothing.
	screens.clear();
	lang_scan_scene_screens("[gd_scene]\n[node name=\"A\" type=\"Control\"]\n", screens);
	CHECK(screens.is_empty());
	lang_scan_scene_screens("[gd_scene]\n[ext_resource type=\"X\" path=\"res://a.txt\" id=\"1\"]\n[node name=\"A\" type=\"Control\"]\ndocument = ExtResource(\"1\")\n", screens);
	CHECK(screens.is_empty());

	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://menu/menu.tscn", scene));
	docs.push_back(LangDocument::analyse("res://menu/menu.html", "<button on:click=\"_start\">Go</button>\n"));
	docs.push_back(LangDocument::analyse("res://hud/hud.html", "<p>{{ score }}</p>\n"));
	docs.push_back(LangDocument::analyse("res://menu/menu_view.gd", "extends HtmlView\nvar view_state := 1\nfunc _start() -> void:\n\tpass\n"));
	docs.push_back(LangDocument::analyse("res://menu/menu_root.gd", "extends Control\nvar score := 0\nfunc _quit() -> void:\n\tpass\n"));
	docs.push_back(LangDocument::analyse("res://other/a_other.gd", "extends Node\nvar other_member := 0\nfunc _other() -> void:\n\tpass\n"));
	index->update_documents(docs);
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();

	CHECK(s->get_screen_scripts("res://menu/menu.html") == Vector<String>({ "res://menu/menu_view.gd", "res://menu/menu_root.gd" }));
	CHECK(s->get_screen_scripts("res://hud/hud.html") == Vector<String>({ "res://menu/menu_root.gd" }));
	CHECK(s->get_screen_scripts("res://none.html").is_empty());

	// The scenes' scripts come before the rest; the rest is still offered (a page can be loaded from code).
	const Vector<LangSymbolLocation> handlers = s->get_handler_candidates("res://menu/menu.html");
	REQUIRE(handlers.size() == 3);
	CHECK(handlers[0].symbol.name == "_start");
	CHECK(handlers[1].symbol.name == "_quit");
	CHECK(handlers[2].symbol.name == "_other");
	const Vector<LangSymbolLocation> members = s->get_member_candidates("res://hud/hud.html");
	REQUIRE(members.size() == 3);
	CHECK(members[0].symbol.name == "score");
	// A page no scene shows: every script, in path order, as before.
	const Vector<LangSymbolLocation> plain = s->get_handler_candidates("res://none.html");
	REQUIRE(plain.size() == 3);
	CHECK(plain[0].symbol.name == "_quit"); // path order: menu_root.gd before menu_view.gd before the others

	// Editing the scene (the page moves to another view script) follows.
	index->update_file("res://menu/menu.tscn", String(scene).replace("res://menu/menu_view.gd", "res://other/a_other.gd"));
	CHECK(index->get_snapshot()->get_screen_scripts("res://menu/menu.html") == Vector<String>({ "res://other/a_other.gd", "res://menu/menu_root.gd" }));
	index->remove_file("res://menu/menu.tscn");
	CHECK(index->get_snapshot()->get_screen_scripts("res://menu/menu.html").is_empty());
}

// ---- Cost ----

// A project of p_html + p_css + p_scripts files that looks like a real one: pages of nested elements with classes, ids,
// bindings and handlers, sheets with a few hundred rules each, scripts with a dozen functions.
static String make_html(int p_seed, int p_elements) {
	String html = "<!DOCTYPE html>\n<html>\n<head><style>\n";
	for (int r = 0; r < 12; r++) {
		html += vformat(".page%d-box%d { padding: %dpx; color: var(--c%d, #333); }\n.page%d-box%d:hover > span { opacity: .%d }\n", p_seed, r, r, r % 5, p_seed, r, r % 9);
	}
	html += "</style></head>\n<body>\n";
	for (int e = 0; e < p_elements; e++) {
		html += vformat("<div id=\"el-%d-%d\" class=\"card box%d shared-%d\" style=\"margin: %dpx\" on:click=\"_on_%d\">\n\t<span bind:text=\"model.items[%d].name\" bind:class.active=\"flag%d\">{{ title%d }}</span>\n\t<my-card-%d label=\"x\"></my-card-%d>\n</div>\n", p_seed, e, e % 7, e % 11, e % 16, e % 13, e % 10, e % 4, e % 6, e % 5, e % 5);
	}
	html += "</body></html>\n";
	return html;
}

static String make_css(int p_seed, int p_rules) {
	String css = ":root {\n";
	for (int v = 0; v < 12; v++) {
		css += vformat("\t--var%d-%d: #%06x;\n", p_seed, v, (p_seed * 977 + v * 4093) & 0xffffff);
	}
	css += "}\n";
	for (int r = 0; r < p_rules; r++) {
		css += vformat(".c%d-r%d .inner:hover, #id%d-%d > b::before { color: var(--var%d-%d); margin: %dpx %dpx; border: 1px solid rgb(0 0 0 / .%d); font-family: \"Face %d\", sans-serif; animation: spin%d 1s infinite; }\n", p_seed, r, p_seed, r, p_seed, r % 12, r % 17, r % 5, r % 9, r % 6, r % 8);
		if (r % 20 == 0) {
			css += vformat("@keyframes spin%d { from { transform: rotate(0) } to { transform: rotate(360deg) } }\n@media (min-width: %dpx) { .c%d-r%d { display: none } }\n", r % 8, 300 + r, p_seed, r);
		}
	}
	return css;
}

static String make_script(int p_seed, int p_funcs) {
	String gd = "extends Control\n\nvar score := 0\nvar items: Array = []\n\n";
	for (int f = 0; f < p_funcs; f++) {
		gd += vformat("func _on_%d(event: HtmlEvent) -> void:\n\tvar x = %d + %d\n\tprint(x)\n\n", f, p_seed, f);
	}
	return gd;
}

// A design-system sized project: many files of custom properties, as the colour pickers and the code editor's swatches read them. The
// code editor hands the index its text after every analysis of an unsaved buffer, so a single-file patch is what typing costs.
static String make_tokens(int p_seed, int p_vars) {
	String css = ":root {\n";
	for (int v = 0; v < p_vars; v++) {
		if (v % 3 == 0) {
			css += vformat("\t--t%d-%d: #%06x;\n", p_seed, v, (p_seed * 977 + v * 4093) & 0xffffff);
		} else if (v % 3 == 1) {
			css += vformat("\t--t%d-%d: var(--t%d-%d);\n", p_seed, v, p_seed, v - 1);
		} else {
			css += vformat("\t--t%d-%d: color-mix(in srgb, var(--t%d-%d) 40%%, white);\n", p_seed, v, p_seed, v - 2);
		}
	}
	css += "}\n";
	return css;
}

TEST_CASE("[HtmlUI][Language][Index] cost of patching one file of a project with many custom properties") {
	// 30 files of 300 custom properties: 9,000, a third of them colour mixes through var() chains.
	Vector<String> paths;
	Vector<String> texts;
	Vector<Ref<LangDocument>> docs;
	for (int i = 0; i < 30; i++) {
		paths.push_back(vformat("res://tokens/t%d.css", i));
		texts.push_back(make_tokens(i, 300));
		docs.push_back(LangDocument::analyse(paths[i], texts[i]));
	}
	for (int i = 0; i < 40; i++) {
		paths.push_back(vformat("res://pages/page%d.html", i));
		texts.push_back(make_html(i, 40));
		docs.push_back(LangDocument::analyse(paths[paths.size() - 1], texts[texts.size() - 1]));
	}
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_documents(docs);

	Vector<double> analyse_ms;
	Vector<double> patch_ms;
	for (int i = 0; i < 20; i++) {
		const int which = i % 30;
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		const Ref<LangDocument> doc = LangDocument::analyse(paths[which], texts[which] + vformat("\n/* %d */\n", i));
		const uint64_t b = OS::get_singleton()->get_ticks_usec();
		index->update_documents(Vector<Ref<LangDocument>>{ doc });
		const uint64_t c = OS::get_singleton()->get_ticks_usec();
		analyse_ms.push_back((b - a) / 1000.0);
		patch_ms.push_back((c - b) / 1000.0);
	}
	analyse_ms.sort();
	patch_ms.sort();
	// What resolving every variable costs (the first scan of a project, or a file that comes or goes).
	StylesheetVariableIndex copy;
	for (const StylesheetFileScan &scan : index->get_snapshot()->get_variable_index().get_files()) {
		copy.set_file(scan);
	}
	const uint64_t r0 = OS::get_singleton()->get_ticks_usec();
	copy.resolve();
	const double resolve_ms = (OS::get_singleton()->get_ticks_usec() - r0) / 1000.0;
	print_line(vformat("[language perf] %d custom properties in %d files: analyse one file median %.2f ms, patch the index median %.2f ms (worst %.2f), of which resolving every variable %.2f ms", copy.get_variable_count(), copy.get_files().size(), analyse_ms[analyse_ms.size() / 2], patch_ms[patch_ms.size() / 2], patch_ms[patch_ms.size() - 1], resolve_ms));
	// A bound that holds on a loaded machine, not the target: the number printed above is the one to read.
	CHECK(patch_ms[patch_ms.size() / 2] < 500.0);

	// The edits that change what the index holds, as typing in a style sheet does: a value changed, a declaration inserted above
	// every other one (every index shifts), a declaration appended, and a page of the project edited.
	const char *edit_names[] = { "one value changed", "a declaration inserted at the top", "a declaration appended", "a page's text edited" };
	for (int edit = 0; edit < 4; edit++) {
		Vector<double> ms;
		for (int i = 0; i < 20; i++) {
			const int which = edit == 3 ? 30 + i % 40 : i % 30;
			String text = texts[which];
			if (edit == 0) {
				const int at = text.find(vformat("--t%d-3: #", which));
				REQUIRE(at >= 0);
				text = text.substr(0, at) + vformat("--t%d-3: #%06x", which, 0x100000 + i) + text.substr(text.find(";", at));
			} else if (edit == 1) {
				text = text.replace(":root {\n", vformat(":root {\n\t--added-%d: #123456;\n", i));
			} else if (edit == 2) {
				text = text.replace("}\n", vformat("\t--added-%d: var(--t%d-4);\n}\n", i, which));
			} else {
				text += vformat("<!-- %d -->", i);
			}
			const Ref<LangDocument> doc = LangDocument::analyse(paths[which], text);
			const uint64_t b = OS::get_singleton()->get_ticks_usec();
			index->update_documents(Vector<Ref<LangDocument>>{ doc });
			ms.push_back((OS::get_singleton()->get_ticks_usec() - b) / 1000.0);
			// Back to the original, so every round starts from the same text (not timed).
			index->update_documents(Vector<Ref<LangDocument>>{ LangDocument::analyse(paths[which], texts[which]) });
		}
		ms.sort();
		print_line(vformat("[language perf] patch the index, %s: median %.2f ms (worst %.2f)", edit_names[edit], ms[ms.size() / 2], ms[ms.size() - 1]));
	}
}

namespace {

// A tiny generator for the model-based test below: the same sequence on every run.
struct IndexTestRandom {
	uint32_t state = 2463534242u;
	uint32_t next() {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return state;
	}
	int below(int p_n) { return int(next() % uint32_t(p_n)); }
};

struct IndexTestDeclaration {
	String name;
	String value;
};

struct IndexTestRule {
	String selector;
	Vector<IndexTestDeclaration> declarations;
};

String index_test_value(IndexTestRandom &p_random, const Vector<String> &p_names) {
	const String &a = p_names[p_random.below(p_names.size())];
	const String &b = p_names[p_random.below(p_names.size())];
	switch (p_random.below(8)) {
		case 0:
			return vformat("#%06x", p_random.next() & 0xffffff);
		case 1:
			return vformat("var(%s)", a);
		case 2:
			return vformat("var(%s, #336699)", a);
		case 3:
			return vformat("color-mix(in srgb, var(%s) 40%%, var(%s))", a, b);
		case 4:
			return vformat("var(%s, var(%s))", a, b);
		case 5:
			return "12px";
		case 6:
			return vformat("rgb(%d 20 30)", p_random.below(256));
		default:
			return vformat("var(%s) var(%s)", a, b);
	}
}

String index_test_sheet(const Vector<IndexTestRule> &p_rules, int p_comments) {
	String css;
	for (int c = 0; c < p_comments; c++) {
		css += "/* a comment */\n";
	}
	for (const IndexTestRule &rule : p_rules) {
		css += rule.selector + " {\n";
		for (const IndexTestDeclaration &d : rule.declarations) {
			if (d.name == "@initial") {
				css += "\tinitial-value: " + d.value + ";\n";
			} else {
				css += vformat("\t%s: %s;\n", d.name, d.value);
			}
		}
		css += "}\n";
	}
	return css;
}

} // namespace

TEST_CASE("[HtmlUI][Language][Index] resolving only what an edit changed gives what resolving every variable gives") {
	// Files of custom properties that read each other (across files and in cycles, with fallbacks, a registered default and
	// declarations in several rules) are edited at random: a value, a rule's declarations, text above them. After each edit the index
	// that patched itself must hold exactly what an index made from the same files in one go holds.
	IndexTestRandom random;
	Vector<String> names;
	for (int i = 0; i < 14; i++) {
		names.push_back(vformat("--n%d", i));
	}
	const char *file_paths[] = { "res://a.css", "res://b.css", "res://c.html", "res://d.css" };
	const int file_count = 4;
	Vector<IndexTestRule> rules[4];
	int comments[4] = { 0, 0, 0, 0 };
	bool present[4] = { true, true, true, true };
	const char *selectors[] = { ":root", ".dark", "body", ".card", "@property" };
	for (int f = 0; f < file_count; f++) {
		for (int r = 0; r < 3; r++) {
			IndexTestRule rule;
			rule.selector = selectors[r];
			for (int d = 0; d < 4; d++) {
				IndexTestDeclaration decl;
				decl.name = names[random.below(names.size())];
				decl.value = index_test_value(random, names);
				rule.declarations.push_back(decl);
			}
			rules[f].push_back(rule);
		}
	}
	auto text_of = [&](int f) {
		String css;
		for (int r = 0; r < rules[f].size(); r++) {
			IndexTestRule rule = rules[f][r];
			if (rule.selector == "@property") {
				// One @property rule per name: the first declaration's.
				if (rule.declarations.is_empty()) {
					continue;
				}
				css += vformat("@property %s { syntax: '*'; inherits: true; initial-value: %s; }\n", rule.declarations[0].name, rule.declarations[0].value);
				continue;
			}
			css += index_test_sheet(Vector<IndexTestRule>{ rule }, 0);
		}
		String comment_text;
		for (int c = 0; c < comments[f]; c++) {
			comment_text += "/* above */\n";
		}
		css = comment_text + css;
		return String(file_paths[f]).ends_with(".html") ? vformat("<html><head><style>\n%s</style></head><body></body></html>", css) : css;
	};
	auto same_index = [&](const StylesheetVariableIndex &p_a, const StylesheetVariableIndex &p_b, int p_step) {
		INFO("after edit ", p_step);
		REQUIRE(p_a.get_files().size() == p_b.get_files().size());
		for (int f = 0; f < p_a.get_files().size(); f++) {
			const StylesheetFileScan &fa = p_a.get_files()[f];
			const StylesheetFileScan &fb = p_b.get_files()[f];
			REQUIRE(fa.path == fb.path);
			REQUIRE(fa.variables.size() == fb.variables.size());
			for (int v = 0; v < fa.variables.size(); v++) {
				const StylesheetVariable &va = fa.variables[v];
				const StylesheetVariable &vb = fb.variables[v];
				INFO(fa.path, " ", va.name, " line ", va.line);
				REQUIRE(va.name == vb.name);
				REQUIRE(va.is_color == vb.is_color);
				REQUIRE(va.problem == vb.problem);
				REQUIRE(va.line == vb.line);
				if (va.is_color) {
					REQUIRE(va.color == vb.color);
				}
			}
		}
		for (const String &name : names) {
			for (int f = -1; f < file_count; f++) {
				const String from = f < 0 ? String() : String(file_paths[f]);
				Color ca;
				Color cb;
				const bool oka = p_a.resolve_color(name, from, ca);
				const bool okb = p_b.resolve_color(name, from, cb);
				INFO(name, " from ", from);
				REQUIRE(oka == okb);
				if (oka) {
					REQUIRE(ca == cb);
				}
				CssTokenList ta;
				CssTokenList tb;
				const bool toka = p_a.resolve_tokens(name, from, ta);
				const bool tokb = p_b.resolve_tokens(name, from, tb);
				REQUIRE(toka == tokb);
				REQUIRE(css_serialize_tokens(ta) == css_serialize_tokens(tb));
			}
		}
	};

	StylesheetVariableIndex patched;
	for (int f = 0; f < file_count; f++) {
		patched.set_file(StylesheetVariables::scan_text(text_of(f), file_paths[f]));
	}
	patched.resolve();
	int full_resolves_expected = 0;
	for (int step = 0; step < 400; step++) {
		const int f = random.below(file_count);
		IndexTestRule &rule = rules[f].write[random.below(rules[f].size())];
		switch (random.below(9)) {
			case 0:
			case 1:
			case 2:
				if (!rule.declarations.is_empty()) {
					rule.declarations.write[random.below(rule.declarations.size())].value = index_test_value(random, names);
				}
				break;
			case 3: {
				IndexTestDeclaration decl;
				decl.name = names[random.below(names.size())];
				decl.value = index_test_value(random, names);
				rule.declarations.insert(random.below(rule.declarations.size() + 1), decl);
			} break;
			case 4:
				if (!rule.declarations.is_empty()) {
					rule.declarations.remove_at(random.below(rule.declarations.size()));
				}
				break;
			case 5:
				comments[f] = random.below(3);
				break;
			case 6:
				if (!rule.declarations.is_empty()) {
					rule.declarations.write[random.below(rule.declarations.size())].name = names[random.below(names.size())];
				}
				break;
			case 7: {
				IndexTestRule added;
				added.selector = selectors[random.below(5)];
				IndexTestDeclaration decl;
				decl.name = names[random.below(names.size())];
				decl.value = index_test_value(random, names);
				added.declarations.push_back(decl);
				rules[f].insert(random.below(rules[f].size() + 1), added);
			} break;
			default:
				if (rules[f].size() > 1 && random.below(2) == 0) {
					rules[f].remove_at(random.below(rules[f].size()));
				} else if (random.below(6) == 0) {
					// A file comes or goes: the one case that resolves everything.
					present[f] = !present[f];
					full_resolves_expected++;
				}
				break;
		}
		if (present[f]) {
			patched.set_file(StylesheetVariables::scan_text(text_of(f), file_paths[f]));
		} else {
			patched.remove_file(file_paths[f]);
		}
		patched.resolve();

		StylesheetVariableIndex fresh;
		for (int g = 0; g < file_count; g++) {
			if (present[g]) {
				fresh.set_file(StylesheetVariables::scan_text(text_of(g), file_paths[g]));
			}
		}
		fresh.resolve();
		same_index(patched, fresh, step);
	}
	CHECK(full_resolves_expected > 0);
}

TEST_CASE("[HtmlUI][Language][Index] a snapshot taken before an edit does not see it (shared tables are copied on write)") {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://tokens.css", ":root { --brand: #ff0000; --accent: var(--brand); }\n.card { color: var(--accent); }");
	index->update_file("res://page.html", "<div class=\"card hero\" style=\"color: var(--brand)\"></div>");
	const Ref<ProjectIndexSnapshot> before = index->get_snapshot();
	const int usages_before = before->find_usages(SYMBOL_CUSTOM_PROPERTY, "--brand").size();
	const Vector<LangNameInfo> classes_before = before->get_names(SYMBOL_CLASS);
	Color accent_before;
	REQUIRE(before->get_variable_index().resolve_color("--accent", "res://tokens.css", accent_before));
	CHECK(accent_before == Color(1, 0, 0));

	index->update_file("res://tokens.css", ":root { --brand: #00ff00; --accent: var(--brand); }\n.card { color: var(--accent); }\n.extra { color: var(--brand); }");
	index->update_file("res://page.html", "<div class=\"card extra\"></div>");
	const Ref<ProjectIndexSnapshot> after = index->get_snapshot();
	CHECK(before->find_usages(SYMBOL_CUSTOM_PROPERTY, "--brand").size() == usages_before);
	CHECK(before->get_names(SYMBOL_CLASS).size() == classes_before.size());
	CHECK(before->is_declared(SYMBOL_CLASS, "card"));
	CHECK_FALSE(before->is_declared(SYMBOL_CLASS, "extra"));
	CHECK(after->is_declared(SYMBOL_CLASS, "extra"));
	Color accent;
	REQUIRE(before->get_variable_index().resolve_color("--accent", "res://tokens.css", accent));
	CHECK(accent == Color(1, 0, 0));
	REQUIRE(after->get_variable_index().resolve_color("--accent", "res://tokens.css", accent));
	CHECK(accent == Color(0, 1, 0));
	int usages_after_in_page = 0;
	int usages_before_in_page = 0;
	for (const LangSymbolLocation &loc : after->find_usages(SYMBOL_CUSTOM_PROPERTY, "--brand")) {
		usages_after_in_page += loc.file == "res://page.html" ? 1 : 0;
	}
	for (const LangSymbolLocation &loc : before->find_usages(SYMBOL_CUSTOM_PROPERTY, "--brand")) {
		usages_before_in_page += loc.file == "res://page.html" ? 1 : 0;
	}
	CHECK(usages_before_in_page == 1);
	CHECK(usages_after_in_page == 0);
}

TEST_CASE_TIMING("[HtmlUI][Language][Index] cost: a 200 file project is indexed in one batch, one changed file is patched, a query takes microseconds") {
	// 90 pages of 40 elements, 70 sheets of 150 rules, 40 scripts of 12 functions: 200 files.
	Vector<String> paths;
	Vector<String> texts;
	for (int i = 0; i < 90; i++) {
		paths.push_back(vformat("res://pages/page%d.html", i));
		texts.push_back(make_html(i, 40));
	}
	for (int i = 0; i < 70; i++) {
		paths.push_back(vformat("res://css/sheet%d.css", i));
		texts.push_back(make_css(i, 150));
	}
	for (int i = 0; i < 40; i++) {
		paths.push_back(vformat("res://scripts/s%d.gd", i));
		texts.push_back(make_script(i, 12));
	}
	int64_t total_chars = 0;
	for (const String &t : texts) {
		total_chars += t.length();
	}

	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Vector<Ref<LangDocument>> docs;
	for (int i = 0; i < paths.size(); i++) {
		docs.push_back(LangDocument::analyse(paths[i], texts[i]));
	}
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_documents(docs);
	const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	CHECK(snapshot->get_document_count() == 200);

	// One file changed: analyse it and patch the tables.
	Vector<double> patch_ms;
	for (int i = 0; i < 20; i++) {
		const int which = (i * 13) % 160;
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		index->update_file(paths[which], texts[which] + vformat("\n/* %d */\n", i));
		patch_ms.push_back((OS::get_singleton()->get_ticks_usec() - a) / 1000.0);
	}
	patch_ms.sort();

	// Queries.
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://pages/page7.html");
	const Ref<LangDocument> sheet = s->get_document("res://css/sheet3.css");
	REQUIRE(page.is_valid());
	REQUIRE(sheet.is_valid());
	const int iterations = 2000;
	const uint64_t q0 = OS::get_singleton()->get_ticks_usec();
	int sink = 0;
	for (int i = 0; i < iterations; i++) {
		sink += page->query_position((i * 7919) % page->get_text().length()).context;
		sink += sheet->query_position((i * 7919) % sheet->get_text().length()).context;
	}
	const uint64_t q1 = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < iterations; i++) {
		sink += s->find_all(SYMBOL_CLASS, vformat("shared-%d", i % 11)).size();
		sink += s->find_usages(SYMBOL_CUSTOM_PROPERTY, vformat("--var%d-%d", i % 70, i % 12)).size();
	}
	const uint64_t q2 = OS::get_singleton()->get_ticks_usec();
	const uint64_t n0 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangNameInfo> names = s->get_names(SYMBOL_CLASS);
	const uint64_t n1 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangNameInfo> prefixed = s->get_names(SYMBOL_CLASS, "c1");
	const uint64_t n2 = OS::get_singleton()->get_ticks_usec();
	CHECK(sink != 0);

	const double analyse_ms = (t1 - t0) / 1000.0;
	const double batch_ms = (t2 - t1) / 1000.0;
	const double query_us = (q1 - q0) / double(iterations * 2);
	const double lookup_us = (q2 - q1) / double(iterations * 2);
	print_line(vformat("[language perf] %d files, %d characters, %d symbols in the index", paths.size(), total_chars, int(snapshot->get_names(SYMBOL_CLASS).size() + snapshot->get_names(SYMBOL_ID).size())));
	print_line(vformat("[language perf] analysing every file: %.1f ms (%.2f ms a file); one batch into the index: %.1f ms", analyse_ms, analyse_ms / paths.size(), batch_ms));
	print_line(vformat("[language perf] one changed file, analyse and patch: median %.2f ms, worst %.2f ms", patch_ms[patch_ms.size() / 2], patch_ms[patch_ms.size() - 1]));
	print_line(vformat("[language perf] query_position: %.1f us each; find_all / find_usages: %.2f us each", query_us, lookup_us));
	print_line(vformat("[language perf] get_names(class): %d names in %.2f ms; with a prefix: %d names in %.2f ms", names.size(), (n1 - n0) / 1000.0, prefixed.size(), (n2 - n1) / 1000.0));

	// Loose limits: they fail on a slip into something quadratic, not on a slow machine.
	CHECK(analyse_ms < 20000.0);
	CHECK(patch_ms[patch_ms.size() / 2] < 500.0);
	CHECK(query_us < 5000.0);
	CHECK(lookup_us < 1000.0);
}

} // namespace TestHtmlUILanguage

#endif // TOOLS_ENABLED
