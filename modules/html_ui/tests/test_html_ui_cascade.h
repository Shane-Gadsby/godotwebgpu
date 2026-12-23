/**************************************************************************/
/*  test_html_ui_cascade.h                                                */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Cascade layers, scoping and starting styles: @layer (named, anonymous, nested, ordered by a statement, imported into a layer, the
// order of !important reversed), @scope (root, limit, :scope, proximity), @starting-style (the first style of an element, display
// none to a box), and the invalidation of a scope's root.

namespace TestHtmlUICascade {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

static String color_of(Page &p, const String &p_id) {
	return p.computed(p_id, "color");
}

static const char *RED = "rgb(255, 0, 0)";
static const char *BLUE = "rgb(0, 0, 255)";
static const char *GREEN = "rgb(0, 128, 0)";

TEST_CASE("[HtmlUI][Cascade] layers: a later layer wins whatever the specificity, unlayered wins over all") {
	const String html = "<p id='x' class='c'>t</p>";
	{
		Page p(html, "@layer base, theme; @layer theme { p { color: blue } } @layer base { p { color: red } }");
		CHECK(color_of(p, "x") == BLUE); // the statement fixed the order: theme is after base
	}
	{
		Page p(html, "@layer theme { p { color: blue } } @layer base { p { color: red } } @layer base, theme;");
		CHECK(color_of(p, "x") == RED); // theme came first, so the later statement changes nothing: base is the later layer
	}
	{
		Page p(html, "@layer a, b; @layer b { p { color: blue } } @layer a { #x.c { color: red } }");
		CHECK(color_of(p, "x") == BLUE); // an id and a class do not beat the later layer
	}
	{
		Page p(html, "@layer a { #x { color: red } } p { color: green }");
		CHECK(color_of(p, "x") == GREEN); // unlayered beats a layer, however weak its selector
		Page q(html, "p { color: green } @layer a { #x { color: red } }");
		CHECK(color_of(q, "x") == GREEN); // ... and whatever the order
	}
	{
		Page p(html, "@layer a { p { color: red } } @layer a { p { color: blue } }");
		CHECK(color_of(p, "x") == BLUE); // the same layer again: source order inside it
	}
}

TEST_CASE("[HtmlUI][Cascade] layers: nested, dotted, anonymous, inside @media") {
	const String html = "<p id='x'>t</p>";
	{
		Page p(html, "@layer outer { @layer inner { p { color: red } } p { color: blue } }");
		CHECK(color_of(p, "x") == BLUE); // the layer's own rules come after its sub-layers
	}
	{
		Page p(html, "@layer outer.inner { p { color: red } } @layer outer { p { color: blue } }");
		CHECK(color_of(p, "x") == BLUE);
		Page q(html, "@layer outer { p { color: blue } } @layer outer.inner { p { color: red } }");
		CHECK(color_of(q, "x") == BLUE); // dotted names reach into the same layer
	}
	{
		Page p(html, "@layer { p { color: red } } @layer { p { color: blue } }");
		CHECK(color_of(p, "x") == BLUE); // anonymous layers are each their own, in order
		Page q(html, "@layer { p { color: red } } p { color: blue }");
		CHECK(color_of(q, "x") == BLUE);
	}
	{
		Page p(html, "@layer a, b; @media (min-width: 100px) { @layer a { p { color: red } } } @layer b { p { color: blue } }");
		CHECK(color_of(p, "x") == BLUE);
		Page q(html, "@layer a, b; @layer b { @media (min-width: 100px) { p { color: blue } } } @layer a { p { color: red } }");
		CHECK(color_of(q, "x") == BLUE);
	}
	{
		// Layers a.x, a.y, a, b, c: a nested layer sits where its parent does.
		Page p(html, "@layer a { @layer x, y; } @layer b, c; @layer c { p { color: red } } @layer a.y { p { color: blue } } @layer b { p { color: green } }");
		CHECK(color_of(p, "x") == RED);
	}
}

TEST_CASE("[HtmlUI][Cascade] layers: !important reverses the order, and an inline style keeps its place") {
	const String html = "<p id='x' style='color: green'>t</p><p id='y'>t</p>";
	{
		Page p(html, "@layer a, b; @layer a { #y { color: red !important } } @layer b { #y { color: blue !important } } #y { color: green !important }");
		CHECK(color_of(p, "y") == RED); // the earliest layer's important wins; unlayered important loses to every layer's
	}
	{
		Page p(html, "@layer a, b; @layer a { #y { color: red } } @layer b { #y { color: blue } } #y { color: green }");
		CHECK(color_of(p, "y") == GREEN);
	}
	{
		// A normal declaration of a later layer does not beat an important one of an earlier layer.
		Page p(html, "@layer a, b; @layer a { #y { color: red !important } } @layer b { #y { color: blue } }");
		CHECK(color_of(p, "y") == RED);
	}
	{
		Page p(html, "@layer a { #x { color: red !important } }");
		CHECK(color_of(p, "x") == RED); // important in a layer beats a normal inline style
		Page q(html, "@layer a { #x { color: red } }");
		CHECK(color_of(q, "x") == GREEN); // the inline style beats layers
	}
}

TEST_CASE("[HtmlUI][Cascade] layers: a presentational hint is below every author layer, a sheet imported into a layer") {
	{
		Page p("<table id='t' bgcolor='#ff0000'><tr><td>x</td></tr></table>", "@layer x { table { background-color: #0000ff } }");
		CHECK(p.computed("t", "background-color") == BLUE);
	}
	// The view resolves @import and hands the engine an entry per imported sheet with the layer it asked for.
	CssStyleSheetData lib, own;
	css_parse_stylesheet("p { color: red }", lib);
	css_parse_stylesheet("p { color: blue }", own);
	auto run = [&](bool p_layered, const char *p_layer) {
		Dom dom;
		html_parse_document("<html><body><p id='x'>t</p></body></html>", dom);
		StyleEngine engine;
		StyleResult result;
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry a;
		a.sheet = &lib;
		a.in_layer = p_layered;
		a.layer = p_layer;
		sheets.push_back(a);
		StyleSheetEntry b;
		b.sheet = &own;
		sheets.push_back(b);
		engine.set_sheets(sheets);
		engine.update(dom, result, true);
		return engine.get_computed_value_text(dom, result, dom.get_element_by_id("x"), "color");
	};
	CHECK(run(false, "") == BLUE); // later in source order
	CHECK(run(true, "lib") == BLUE); // in a layer: unlayered wins
	CHECK(run(true, "") == BLUE); // an anonymous layer too
	// Two imports into layers: the order of the imports.
	Dom dom;
	html_parse_document("<html><body><p id='x'>t</p></body></html>", dom);
	StyleEngine engine;
	StyleResult result;
	Vector<StyleSheetEntry> sheets;
	StyleSheetEntry first, second;
	first.sheet = &own;
	first.in_layer = true;
	first.layer = "b";
	second.sheet = &lib;
	second.in_layer = true;
	second.layer = "a";
	sheets.push_back(first);
	sheets.push_back(second);
	engine.set_sheets(sheets);
	engine.update(dom, result, true);
	CHECK(engine.get_computed_value_text(dom, result, dom.get_element_by_id("x"), "color") == RED); // layer a came second
}

TEST_CASE("[HtmlUI][Cascade] layers and @import parse") {
	CssStyleSheetData sheet;
	// An @import comes before every rule but an @layer statement (the statements before the first import, as Chrome has it).
	css_parse_stylesheet("@layer reset, base.theme;@import url(x.css) layer(lib.core);@import 'y.css' layer;@import 'z.css';@layer { a { color: red } }@layer fw { a { color: red } }@layer 9bad;", sheet);
	REQUIRE(sheet.top_level.size() == 6);
	const CssRule &stmt = sheet.rules[sheet.top_level[0]];
	CHECK(stmt.type == CSS_RULE_LAYER);
	REQUIRE(stmt.at().layer_names.size() == 2);
	CHECK(stmt.at().layer_names[1] == "base.theme");
	const CssRule &imp = sheet.rules[sheet.top_level[1]];
	CHECK(imp.type == CSS_RULE_IMPORT);
	CHECK(imp.at().import_has_layer);
	CHECK(imp.at().import_layer == "lib.core");
	CHECK(sheet.rules[sheet.top_level[2]].at().import_has_layer);
	CHECK(sheet.rules[sheet.top_level[2]].at().import_layer.is_empty());
	CHECK_FALSE(sheet.rules[sheet.top_level[3]].at().import_has_layer);
	CHECK(sheet.rules[sheet.top_level[4]].at().name.is_empty());
	CHECK(sheet.rules[sheet.top_level[4]].at().child_rules.size() == 1);
	CHECK(sheet.rules[sheet.top_level[5]].at().name == "fw");
	CHECK(sheet.errors.size() == 1); // the invalid name
	// After a layer block, or an @layer statement that follows an import, an @import is dropped with an error.
	CssStyleSheetData late;
	css_parse_stylesheet("@layer a { }@import 'x.css';", late);
	CHECK(late.top_level.size() == 1);
	CssStyleSheetData after_import;
	css_parse_stylesheet("@layer a;@import 'x.css';@layer b;@import 'y.css';", after_import);
	CHECK(after_import.top_level.size() == 3);
}

// A temp file of this test run only: two runs at the same moment (another worktree's, say) must not write one another's sheets.
static String unique_temp_path(const String &p_name) {
	return TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_" + p_name);
}

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

TEST_CASE("[HtmlUI][Cascade] the view resolves @import, into a layer or not, and nested") {
	const String lib = unique_temp_path("html_ui_import_lib.css");
	const String sub = unique_temp_path("html_ui_import_sub.css");
	write_text(sub, "p { color: green }");
	write_text(lib, "@import url('" + sub + "') layer(sub); p { color: red }");
	auto color_with = [&](const String &p_css) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(300, 200));
		PackedStringArray roots; // the temp folder is outside the default res:// and user://
		roots.push_back(lib.get_base_dir());
		view->set_allowed_roots(roots);
		view->load_html_string("<p id='x'>t</p>");
		view->add_stylesheet_string(p_css);
		view->update_now();
		const String c = view->get_element_by_id("x")->get_computed_style("color");
		memdelete(view);
		return c;
	};
	// Imported without a layer: the importing sheet's own rule is later.
	CHECK(color_with("@import url('" + lib + "'); p { color: blue }") == BLUE);
	// The import comes first, so the later layer's rule wins over it; unlayered ones win over the imported layer.
	CHECK(color_with("@import '" + lib + "' layer(lib); @layer other { p { color: blue } }") == BLUE);
	CHECK(color_with("@layer other, lib; @import '" + lib + "' layer(lib); @layer other { p { color: blue } }") == RED); // lib is the later layer
	CHECK(color_with("@import '" + lib + "' layer(lib); p { color: blue }") == BLUE);
	// lib's own p rule is in layer lib, its import of sub in lib.sub: the layer's own rules come after its sub-layers.
	CHECK(color_with("@import '" + lib + "' layer(lib);") == RED);
	CHECK(color_with("@import '" + lib + "' layer;") == RED);
	CHECK(color_with("@import '" + lib + "';") == RED);
	DirAccess::remove_file_or_error(lib);
	DirAccess::remove_file_or_error(sub);
}

TEST_CASE("[HtmlUI][Cascade] @import conditions: supports() and a media query list, checked as the view changes") {
	const String sheet = unique_temp_path("html_ui_import_cond.css");
	const String nested = unique_temp_path("html_ui_import_cond_nested.css");
	write_text(nested, "#n { color: green }");
	write_text(sheet, "@import url('" + nested + "') (max-width: 100px); #x { color: red }");
	auto make = [&](const String &p_css) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(300, 200));
		PackedStringArray roots;
		roots.push_back(sheet.get_base_dir());
		view->set_allowed_roots(roots);
		view->load_html_string("<p id='x'>t</p><p id='n'>t</p>");
		view->add_stylesheet_string(p_css);
		view->update_now();
		return view;
	};
	auto color = [](HtmlView *p_view, const String &p_id) { return p_view->get_element_by_id(p_id)->get_computed_style("color"); };
	HtmlView *plain_view = make("");
	const String plain = color(plain_view, "x");
	memdelete(plain_view);
	CHECK(plain != RED);
	HtmlView *view = make("@import url('" + sheet + "') supports(display: grid) (min-width: 250px);");
	CHECK(color(view, "x") == RED);
	CHECK(color(view, "n") != GREEN); // the nested import has a condition of its own
	view->set_size(Size2(200, 200)); // the media query list follows the view's width
	view->update_now();
	CHECK(color(view, "x") != RED);
	view->set_size(Size2(300, 200));
	view->update_now();
	CHECK(color(view, "x") == RED);
	memdelete(view);
	view = make("@import url('" + sheet + "') supports(display: bogus);");
	CHECK(color(view, "x") != RED);
	memdelete(view);
	view = make("@import url('" + sheet + "') layer(l) supports((display: grid) and (not (bogus: 1))) screen;");
	CHECK(color(view, "x") == RED);
	memdelete(view);
	view = make("@import url('" + sheet + "') supports((display: grid) and (not (bogus: 1))) layer(l) screen;"); // layer() comes first in Chrome: this is a bad media query
	CHECK(color(view, "x") != RED);
	memdelete(view);
	// A condition on the import above makes the nested one conditional on both: it applies once both hold.
	view = make("@import url('" + sheet + "') (min-width: 250px);");
	view->set_size(Size2(90, 200));
	view->update_now();
	CHECK(color(view, "n") != GREEN); // the outer condition fails
	memdelete(view);
	DirAccess::remove_file_or_error(sheet);
	DirAccess::remove_file_or_error(nested);
}

TEST_CASE("[HtmlUI][Cascade] @import grammar as Chrome 159 reads it: the order of layer, supports and media, and where an import may sit") {
	const String sheet = unique_temp_path("html_ui_import_grammar.css");
	write_text(sheet, "#x { color: red }");
	auto applied = [&](const String &p_css) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(300, 200));
		PackedStringArray roots;
		roots.push_back(sheet.get_base_dir());
		view->set_allowed_roots(roots);
		view->load_html_string("<p id='x'>t</p>");
		view->add_stylesheet_string(p_css);
		view->update_now();
		const bool red = view->get_element_by_id("x")->get_computed_style("color") == RED;
		memdelete(view);
		return red;
	};
	const String url = "url('" + sheet + "')";
	CHECK(applied("@import " + url + " layer(a.b) supports(display: grid) screen;"));
	CHECK(applied("@import " + url + " LAYER(x) SUPPORTS(display: grid) SCREEN;"));
	CHECK(applied("@import " + url + " supports(display: grid !important);")); // the !important is ignored
	CHECK(applied("@import " + url + " (400px <= width <= 900px);") == false); // the view is 300 px wide
	CHECK(applied("@import " + url + " (200px <= width <= 900px);"));
	CHECK_FALSE(applied("@import " + url + " layer(1x);")); // an invalid layer name drops the rule
	CHECK_FALSE(applied("@import " + url + " layer(x) layer(y);")); // the second is an invalid media query
	CHECK_FALSE(applied("@import " + url + " supports(display: grid) layer;")); // layer comes before supports()
	CHECK_FALSE(applied("@import " + url + " supports(display: grid) supports(display: flex);"));
	CHECK_FALSE(applied("@import " + url + " supports();"));
	CHECK_FALSE(applied("@import " + url + " garbage garbage;"));
	// Only before every other rule (an @layer statement does not count): a later one is dropped.
	CHECK(applied("@layer base; @import " + url + ";"));
	CHECK(applied("@import 'nothing.css'; @import " + url + ";"));
	CHECK_FALSE(applied("@import 'nothing.css'; @layer base; @import " + url + ";")); // a statement after an import ends the place for imports
	CHECK_FALSE(applied("p { margin: 0 } @import " + url + ";"));
	CHECK_FALSE(applied("@font-face { font-family: X; src: url(x.woff2) } @import " + url + ";"));
	CHECK_FALSE(applied("@layer base { p { margin: 0 } } @import " + url + ";"));
	CHECK_FALSE(applied("@media screen { @import " + url + "; }"));
	DirAccess::remove_file_or_error(sheet);
}

// ---- @scope ----

TEST_CASE("[HtmlUI][Cascade] @scope: the root, the limit, :scope and &") {
	const String html = "<p id='out'>t</p><div class='card' id='c'><p id='in'>t</p><div class='inner' id='i'><p id='deep'>t</p></div></div>";
	{
		Page p(html, "@scope (.card) { p { color: red } }");
		CHECK(color_of(p, "out") != RED);
		CHECK(color_of(p, "in") == RED);
		CHECK(color_of(p, "deep") == RED);
	}
	{
		Page p(html, "@scope (.card) to (.inner) { p { color: red } }");
		CHECK(color_of(p, "in") == RED);
		CHECK(color_of(p, "deep") != RED); // inside the limit
	}
	{
		Page p(html, "@scope (.card) to (.inner) { :scope { color: red } p { color: blue } & > p { width: 7px } }");
		CHECK(color_of(p, "c") == RED); // :scope is the root itself
		CHECK(color_of(p, "in") == BLUE);
		CHECK(p.computed("in", "width") == "7px"); // & is the root
		CHECK(p.computed("deep", "width") == "auto");
	}
	{
		// Declarations straight in the body style the root.
		Page p(html, "@scope (.card) { color: green; }");
		CHECK(color_of(p, "c") == GREEN);
		CHECK(color_of(p, "out") != GREEN);
	}
	{
		// The limit is only a limit below the root: `to (.card)` on the root itself.
		Page p(html, "@scope (.card) to (.card) { p { color: red } }");
		CHECK(color_of(p, "in") == RED);
	}
}

TEST_CASE("[HtmlUI][Cascade] @scope: the nearer root wins, specificity of the root counts for nothing") {
	const String html = "<div class='a'><div class='b'><p id='x'>t</p></div></div><div class='b'><div class='a'><p id='y'>t</p></div></div>";
	// Same specificity: the declaration whose root is closer wins, not the later one.
	Page p(html, "@scope (.a) { p { color: red } } @scope (.b) { p { color: blue } }");
	CHECK(color_of(p, "x") == BLUE); // .b is the nearer root of #x
	CHECK(color_of(p, "y") == RED); // .a is the nearer root of #y
	Page q(html, "@scope (.b) { p { color: blue } } @scope (.a) { p { color: red } }");
	CHECK(color_of(q, "x") == BLUE);
	CHECK(color_of(q, "y") == RED);
	// Specificity beats proximity, and a scoped rule beats an unscoped one of the same specificity that comes later.
	Page r(html, "@scope (.b) { p { color: blue } } .a p { color: red }");
	CHECK(color_of(r, "x") == RED); // (0,1,1) against (0,0,1): specificity first
	Page t(html, "@scope (.b) { p { color: blue } } p { color: red }");
	CHECK(color_of(t, "x") == BLUE);
	// The root's specificity is not added: a scoped `p` does not outweigh `.z`.
	Page u("<div class='a'><p id='x' class='z'>t</p></div>", "@scope (.a) { p { color: blue } } .z { color: red }");
	CHECK(color_of(u, "x") == RED);
}

TEST_CASE("[HtmlUI][Cascade] @scope: a class on the root moves its subtree in and out of the scope") {
	Page p("<div id='r'><p id='x'>t</p><div class='stop' id='s'><p id='y'>t</p></div></div>", "@scope (.on) to (.stop) { p { color: red } }");
	CHECK(color_of(p, "x") != RED);
	p.set_attr("r", "class", "on");
	CHECK(color_of(p, "x") == RED);
	CHECK(color_of(p, "y") != RED);
	p.set_attr("s", "class", "");
	CHECK(color_of(p, "y") == RED); // the limit went
	p.set_attr("s", "class", "stop");
	CHECK(color_of(p, "y") != RED);
	p.set_attr("r", "class", "");
	CHECK(color_of(p, "x") != RED);
}

// ---- Random pages: layers and scopes, incremental against full, sharing on against off ----

static String rnd_compound(RandomPCG &p_rng) {
	static const char *simple[] = { ".a", ".b", ".c", "span", "div", "li", "p", "[data-k]", ".a:first-child", ":not(.b)", ":is(.a, .c)", "div > span", ".a .b" };
	return simple[p_rng.rand() % (sizeof(simple) / sizeof(simple[0]))];
}

static String rnd_rules(RandomPCG &p_rng, int p_depth) {
	String css;
	const int count = 1 + p_rng.rand() % 4;
	for (int i = 0; i < count; i++) {
		const int kind = p_rng.rand() % (p_depth > 1 ? 4 : 7);
		const String decl = vformat("%s: %s", p_rng.rand() % 2 ? "color" : "width", p_rng.rand() % 2 ? vformat("#%06x", p_rng.rand() & 0xffffff) : vformat("%dpx", 1 + p_rng.rand() % 50)) + (p_rng.rand() % 4 == 0 ? " !important" : "");
		if (kind < 4) {
			css += vformat("%s { %s }\n", rnd_compound(p_rng), decl);
		} else if (kind == 4) {
			static const char *names[] = { "a", "b", "a.x", "c", "" };
			css += vformat("@layer %s { %s }\n", names[p_rng.rand() % 5], rnd_rules(p_rng, p_depth + 1));
		} else if (kind == 5) {
			css += vformat("@scope (%s)%s { %s }\n", rnd_compound(p_rng), p_rng.rand() % 3 == 0 ? vformat(" to (%s)", rnd_compound(p_rng)) : String(), rnd_rules(p_rng, p_depth + 1));
		} else {
			css += vformat("@layer %s;\n", p_rng.rand() % 2 ? "a, b" : "c, a.x");
		}
	}
	return css;
}

TEST_CASE("[HtmlUI][Cascade] random layers and scopes: the incremental restyle equals a full one, sharing on equals off") {
	using TestHtmlUIStyleSharing::compare_rigs;
	using TestHtmlUIStyleSharing::Rig;
	for (int page = 0; page < 120; page++) {
		RandomPCG rng(9100 + page);
		Vector<String> templates;
		int id = 0;
		for (int t = 0; t < 3; t++) {
			templates.push_back(TestHtmlUIStyleSharing::fz_element(rng, 2, id, Vector<String>()));
		}
		const String html = TestHtmlUIStyleSharing::fz_element(rng, 0, id, templates) + TestHtmlUIStyleSharing::fz_element(rng, 0, id, templates);
		const String css = rnd_rules(rng, 0) + rnd_rules(rng, 0);
		Rig incremental(html, css, true);
		Rig full(html, css, false);
		incremental.update(true);
		full.update(true);
		String diff = compare_rigs(incremental, full);
		REQUIRE_MESSAGE(diff.is_empty(), "page ", page, ": ", diff, "\nhtml: ", html, "\ncss: ", css);
		for (int e = 0; e < 8; e++) {
			TestHtmlUIStyleSharing::fz_edit(rng, incremental, full);
			incremental.update();
			full.update(true);
			diff = compare_rigs(incremental, full);
			REQUIRE_MESSAGE(diff.is_empty(), "page ", page, " edit ", e, ": ", diff, "\nhtml: ", html, "\ncss: ", css);
		}
	}
}

// ---- @starting-style ----

TEST_CASE("[HtmlUI][Cascade] @starting-style: an element's first style transitions from the starting style") {
	Page p("<div id='a'></div>", ".card { opacity: 1; transition: opacity 1s linear } @starting-style { .card { opacity: 0 } }");
	p.engine.animate(p.dom, p.result, 0.0);
	NodeId n = p.dom.create_element("div");
	p.dom.set_attribute(n, "id", "n");
	p.dom.set_attribute(n, "class", "card");
	p.dom.append_child(p.dom.get_body(), n);
	p.update();
	TestHtmlUIStyle::Page &q = p;
	CHECK(q.computed("n", "opacity") == "0");
	CHECK(p.engine.animate(p.dom, p.result, 0.25));
	CHECK(q.computed("n", "opacity") == "0.25");
	p.engine.animate(p.dom, p.result, 0.75);
	CHECK(q.computed("n", "opacity") == "0.75");
	CHECK_FALSE(p.engine.animate(p.dom, p.result, 1.5));
	CHECK(q.computed("n", "opacity") == "1");
	// An element that already had its first style is not started again by a later change of the cascade.
	p.dom.set_attribute(n, "class", "card other");
	p.update();
	CHECK_FALSE(p.engine.has_active_animations());
	CHECK(q.computed("n", "opacity") == "1");
}

TEST_CASE("[HtmlUI][Cascade] @starting-style: nested in the rule, and on the first style of the page") {
	Page p("<div id='a' class='card'></div>", ".card { opacity: 1; width: 100px; transition: opacity 1s linear, width 2s linear; @starting-style { opacity: 0; width: 20px } }");
	CHECK(p.computed("a", "opacity") == "0");
	CHECK(p.computed("a", "width") == "20px");
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.computed("a", "opacity") == "0.5");
	CHECK(p.computed("a", "width") == "40px");
	p.engine.animate(p.dom, p.result, 2.5);
	CHECK(p.computed("a", "opacity") == "1");
	CHECK(p.computed("a", "width") == "100px");
	// A full restyle (a new sheet, a viewport change) does not play the entry again.
	p.update();
	p.engine.update(p.dom, p.result, true);
	CHECK_FALSE(p.engine.has_active_animations());
	CHECK(p.computed("a", "opacity") == "1");
}

TEST_CASE("[HtmlUI][Cascade] @starting-style: display none to a box, and back with transition-behavior: allow-discrete") {
	const String css = ".m { display: none; opacity: 0; transition: opacity 1s linear, display 1s allow-discrete }"
					   ".m.open { display: block; opacity: 1 } @starting-style { .m.open { opacity: 0 } }";
	Page p("<div id='m' class='m'></div>", css);
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.computed("m", "display") == "none");
	p.set_attr("m", "class", "m open");
	// The box is there at once, and fades in from the starting style.
	CHECK(p.computed("m", "display") == "block");
	CHECK(p.computed("m", "opacity") == "0");
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.computed("m", "display") == "block");
	CHECK(p.computed("m", "opacity") == "0.5");
	p.engine.animate(p.dom, p.result, 1.2);
	CHECK(p.computed("m", "opacity") == "1");
	// Closing: the box stays until the fade is over.
	p.set_attr("m", "class", "m");
	p.engine.animate(p.dom, p.result, 1.7);
	CHECK(p.computed("m", "display") == "block");
	CHECK(p.computed("m", "opacity") == "0.5");
	p.engine.animate(p.dom, p.result, 2.5);
	CHECK(p.computed("m", "display") == "none");
	CHECK(p.computed("m", "opacity") == "0");
}

TEST_CASE("[HtmlUI][Cascade] @starting-style rules are not part of the ordinary cascade") {
	Page p("<div id='a' class='x'></div>", ".x { width: 10px } @starting-style { .x { width: 99px } }");
	p.engine.animate(p.dom, p.result, 10.0);
	CHECK(p.computed("a", "width") == "10px"); // no transition defined: nothing ever shows the starting value
	const Vector<MatchedDeclaration> m = p.engine.get_matched_declarations(p.dom, p.id("a"));
	int own = 0;
	for (const MatchedDeclaration &d : m) {
		own += d.sheet == &p.sheet ? 1 : 0;
	}
	CHECK(own == 1); // the starting-style declaration is not among the ones the inspector shows
}

TEST_CASE("[HtmlUI][Cascade] revert-layer rolls the value back to the layer below, not to the user agent") {
	const String html = "<p id='x'>t</p><p id='y' style='color: revert-layer'>t</p>";
	{
		// From a layer: the next lower layer's value; from unlayered style: the highest layer's.
		Page p(html, "@layer base, theme, utils; @layer base { #x { color: red } } @layer theme { #x { color: blue } } @layer utils { #x { color: revert-layer } }");
		CHECK(color_of(p, "x") == BLUE);
		Page q(html, "@layer base, theme; @layer base { #x { color: red } } @layer theme { #x { color: blue } } #x { color: revert-layer }");
		CHECK(color_of(q, "x") == BLUE);
	}
	{
		// A chain of them reaches through every layer that rolls back.
		Page p(html, "@layer a, b, c; @layer a { #x { color: red } } @layer b { #x { color: revert-layer } } @layer c { #x { color: revert-layer } }");
		CHECK(color_of(p, "x") == RED);
		// Nothing lower, not even the user agent: the property is unset (colour inherits).
		Page q(html, "@layer a { #x { color: revert-layer } } body { color: green }");
		CHECK(color_of(q, "x") == GREEN);
	}
	{
		// What revert-layer left out is a different set per element, so elements with the same winner do not share a style.
		Page p("<p id='x' class='k'>t</p><p id='y' class='k' data-low='1'>t</p>",
				"@layer a, b; @layer a { .k { color: red } [data-low] { color: blue } } @layer b { .k { color: revert-layer } }");
		CHECK(color_of(p, "x") == RED);
		CHECK(color_of(p, "y") == BLUE);
	}
	{
		// Style attribute: it is in the unlayered layer, so it rolls back to the layers.
		Page p(html, "@layer a { p { color: red } }");
		CHECK(color_of(p, "y") == RED);
	}
	{
		// !important reverses the layers: rolling back from an important declaration goes to the layers that came after it.
		Page p(html, "@layer a, b; @layer a { #x { color: red !important } } @layer b { #x { color: blue !important } #x { color: green } }");
		CHECK(color_of(p, "x") == RED);
		Page q(html, "@layer a, b; @layer a { #x { color: revert-layer !important } } @layer b { #x { color: blue !important } }");
		CHECK(color_of(q, "x") == BLUE);
	}
	{
		// A shorthand rolls back its longhands one by one.
		Page p("<div id='x'>t</div>", "@layer a { #x { margin-left: 5px; margin-top: 9px } } #x { margin: revert-layer; margin-top: 2px }");
		CHECK(p.computed("x", "margin-left") == "5px");
		CHECK(p.computed("x", "margin-top") == "2px");
	}
}

TEST_CASE("[HtmlUI][Cascade] @scope nested in a style rule: the prelude is relative to the rule, & is the rule") {
	const String html = "<div class='in' id='out'><div class='card' id='c'><p id='a'>t</p><div class='in' id='i'><p id='b'>t</p></div></div></div>";
	{
		// `.in` means `.card .in`: the .in outside the card is no scope root.
		Page p(html, ".card { @scope (.in) { p { color: red } } }");
		CHECK(color_of(p, "a") != RED);
		CHECK(color_of(p, "b") == RED);
	}
	{
		// `(&)`: the rule itself is the root; :scope in the body is it.
		Page p(html, ".card { @scope (&) { :scope > p { color: red } } }");
		CHECK(color_of(p, "a") == RED);
		CHECK(color_of(p, "b") != RED);
	}
	{
		// The limit is relative too, and declarations directly in the block go to the root.
		Page p(html, ".card { @scope (&) to (.in) { p { color: red } } }");
		CHECK(color_of(p, "a") == RED);
		CHECK(color_of(p, "b") != RED);
		Page q(html, ".card { @scope (.in) { color: blue } }");
		CHECK(color_of(q, "i") == BLUE);
		CHECK(color_of(q, "c") != BLUE);
	}
	{
		// Without a prelude, Chrome 159 gives a @scope in a style rule no root: nothing matches.
		Page p(html, ".card { @scope { p { color: red } :scope { color: red } } }");
		CHECK(color_of(p, "a") != RED);
		CHECK(color_of(p, "c") != RED);
	}
}

} // namespace TestHtmlUICascade
