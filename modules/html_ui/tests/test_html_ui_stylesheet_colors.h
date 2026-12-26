/**************************************************************************/
/*  test_html_ui_stylesheet_colors.h                                      */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/editor_html_language.h"
#include "modules/html_ui/editor/html_code_colors.h"
#include "modules/html_ui/editor/html_code_editor.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/stylesheet_colors.h"
#include "modules/html_ui/language/lang_colors.h"
#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/stylesheet_variables.h"
#include "modules/html_ui/view/html_view.h"

#include <atomic>

// The colour variables of style sheets: the scan (files, <style> blocks, lines), the resolution of var() chains, cycles and
// invalid values, the index changing with its files, the editor's source and the picker section it feeds, and picking a variable
// in the Styles pane writing var(--name).

namespace TestHtmlUIStylesheetColors {

using namespace HtmlUI;

static const char *VARIABLES_CSS = ":root {\n"
								   "\t--brand: #3366ff;\n"
								   "\t--brand-dark: color-mix(in srgb, var(--brand) 50%, black);\n"
								   "\t--alias: var(--brand);\n"
								   "\t--alias-of-alias: var( --alias );\n"
								   "\t--light: light-dark(#ffffff, #000000);\n"
								   "\t--gap: 8px;\n"
								   "\t--cur: currentcolor;\n"
								   "\t--mix-cur: color-mix(in srgb, currentcolor, red);\n"
								   "\t--missing-use: var(--missing);\n"
								   "\t--fallback: var(--missing, red);\n"
								   "\t--a: var(--b);\n"
								   "\t--b: var(--a);\n"
								   "\t--self: var(--self);\n"
								   "\t--through-cycle: var(--a);\n"
								   "\t--cycle-with-fallback: var(--cycle-with-fallback, red);\n"
								   "\t--trans: transparent;\n"
								   "\t--named: rebeccapurple;\n"
								   "\t--alpha: rgb(0 0 0 / 50%);\n"
								   "\t--nonsense: #12;\n"
								   "\t--two: red blue;\n"
								   "\t--empty:;\n"
								   "}\n"
								   ".dark {\n"
								   "\t--brand: #ff0000;\n"
								   "\t--on-dark: var(--brand);\n"
								   "}\n"
								   "@media (min-width: 600px) {\n"
								   "\t.wide { --in-media: #00ff00 !important; }\n"
								   "}\n";

class Recorder : public Object {
	GDCLASS(Recorder, Object);

public:
	Vector<String> order;
	Color last;
	bool changed = false;
	int variables_changed = 0;
	void on_variables_changed() { variables_changed++; }
	void on_named(const String &p_name, const Variant &p_source, const Dictionary &p_entry) { order.push_back("named:" + p_name); }
	void on_color(const Color &p_color) {
		order.push_back("color");
		last = p_color;
	}
	void on_changed() { changed = true; }
};

static const StylesheetVariable *find(const StylesheetFileScan &p_scan, const String &p_name, int p_nth = 0) {
	for (const StylesheetVariable &v : p_scan.variables) {
		if (v.name == p_name && p_nth-- == 0) {
			return &v;
		}
	}
	return nullptr;
}

static bool close(const Color &p_a, const Color &p_b) {
	return Math::abs(p_a.r - p_b.r) < 0.01f && Math::abs(p_a.g - p_b.g) < 0.01f && Math::abs(p_a.b - p_b.b) < 0.01f && Math::abs(p_a.a - p_b.a) < 0.01f;
}

static void write_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static String test_dir() {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_stylesheet_colors"));
	return "user://html_ui_stylesheet_colors";
}

TEST_CASE("[HtmlUI][StylesheetColors] a style sheet's custom properties are found with their lines and rules, colours resolved through var() chains") {
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(VARIABLES_CSS, "res://vars.css"));
	index.resolve();
	const StylesheetFileScan &scan = index.get_files()[0];

	// Every custom property is listed, the colour or not, with where it is.
	const StylesheetVariable *brand = find(scan, "--brand");
	REQUIRE(brand);
	CHECK(brand->line == 2);
	CHECK(brand->column == 2);
	CHECK(brand->selector == ":root");
	CHECK(brand->root_scope);
	CHECK(String(VARIABLES_CSS).substr(brand->offset, brand->end_offset - brand->offset) == "--brand: #3366ff;");
	const StylesheetVariable *dark_brand = find(scan, "--brand", 1);
	REQUIRE(dark_brand);
	CHECK(dark_brand->selector == ".dark");
	CHECK_FALSE(dark_brand->root_scope);
	CHECK(dark_brand->line == 25);
	CHECK(find(scan, "--in-media"));
	CHECK(find(scan, "--in-media")->selector == ".wide");
	CHECK(find(scan, "--in-media")->value_text == "#00ff00");

	// Colours: literal, mixed, aliased through one and two var()s, light-dark (the light one), keywords, alpha.
	CHECK(brand->is_color);
	CHECK(close(brand->color, Color(0.2, 0.4, 1.0)));
	CHECK(close(find(scan, "--brand-dark")->color, Color(0.1, 0.2, 0.5)));
	CHECK(close(find(scan, "--alias")->color, Color(0.2, 0.4, 1.0)));
	CHECK(close(find(scan, "--alias-of-alias")->color, Color(0.2, 0.4, 1.0)));
	CHECK(close(find(scan, "--light")->color, Color(1, 1, 1)));
	CHECK(close(find(scan, "--trans")->color, Color(0, 0, 0, 0)));
	CHECK(close(find(scan, "--named")->color, Color::html("#663399")));
	CHECK(close(find(scan, "--alpha")->color, Color(0, 0, 0, 0.5)));
	CHECK(close(find(scan, "--fallback")->color, Color(1, 0, 0)));
	CHECK(close(find(scan, "--in-media")->color, Color(0, 1, 0)));

	// A var() in the rule of a variable sees the rule's own declaration first: .dark's --brand.
	CHECK(close(find(scan, "--on-dark")->color, Color(1, 0, 0)));

	// Not colours, each with its reason.
	const char *not_colours[][2] = {
		{ "--gap", "not a colour" },
		{ "--cur", "not a colour" },
		{ "--mix-cur", "not a colour" },
		{ "--missing-use", "unresolved var()" },
		{ "--a", "cycle" },
		{ "--b", "cycle" },
		{ "--self", "cycle" },
		{ "--cycle-with-fallback", "cycle" },
		{ "--through-cycle", "unresolved var()" },
		{ "--nonsense", "not a colour" },
		{ "--two", "not a colour" },
		{ "--empty", "not a colour" },
	};
	for (const auto &c : not_colours) {
		const StylesheetVariable *v = find(scan, c[0]);
		INFO(c[0]);
		REQUIRE(v);
		CHECK_FALSE(v->is_color);
		CHECK(v->problem == c[1]);
	}

	// The list a picker shows: the colours alone, in file order.
	Vector<String> names;
	for (const StylesheetVariable &v : index.get_color_variables()) {
		names.push_back(v.name);
	}
	CHECK(names[0] == "--brand");
	CHECK(names.has("--on-dark"));
	CHECK(names.has("--in-media"));
	CHECK_FALSE(names.has("--gap"));
	CHECK_FALSE(names.has("--a"));
}

TEST_CASE("[HtmlUI][StylesheetColors] the <style> elements of an HTML file are scanned with the lines of the file") {
	const String html = "<!DOCTYPE html>\n"
						"<html>\n"
						"<head>\n"
						"<style>\n"
						"\t:root { --h1: #123456; }\n"
						"</style>\n"
						"</head>\n"
						"<body>\n"
						"<style>\n"
						".x {\n"
						"\t--h2: var(--h1);\n"
						"}\n"
						"</style>\n"
						"<p style=\"--not-a-sheet: red\">hi</p>\n"
						"</body>\n"
						"</html>\n";
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(html, "res://page.html"));
	index.resolve();
	const StylesheetFileScan &scan = index.get_files()[0];
	REQUIRE(scan.variables.size() == 2);
	CHECK(scan.variables[0].name == "--h1");
	CHECK(scan.variables[0].line == 5);
	CHECK(html.substr(scan.variables[0].offset, scan.variables[0].end_offset - scan.variables[0].offset) == "--h1: #123456;");
	CHECK(scan.variables[1].name == "--h2");
	CHECK(scan.variables[1].line == 11);
	CHECK(scan.variables[1].selector == ".x");
	// Across the two <style> elements.
	CHECK(scan.variables[1].is_color);
	CHECK(close(scan.variables[1].color, Color::html("#123456")));
}

TEST_CASE("[HtmlUI][StylesheetColors] var() looks a name up in the rule, then the root rules of the file, then of the other files") {
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(":root { --p: red; } .m { --r: var(--p); }", "res://a.css"));
	index.set_file(StylesheetVariables::scan_text(":root { --p: blue; } .m { --r: var(--p); } .n { --p: lime; --s: var(--p); }", "res://b.css"));
	index.set_file(StylesheetVariables::scan_text(".k { --q: var(--p); --only-here: var(--only-in-d); }", "res://c.css"));
	index.set_file(StylesheetVariables::scan_text(".d { --only-in-d: yellow; }", "res://d.css"));
	index.resolve();
	CHECK(index.get_paths()[0] == "res://a.css");
	CHECK(index.get_paths()[3] == "res://d.css");
	Color c;
	// The same file's root rule.
	REQUIRE(index.resolve_color("--r", "res://a.css", c));
	CHECK(close(c, Color(1, 0, 0)));
	const StylesheetVariable *b_r = index.find_variable("--r", "res://b.css");
	REQUIRE(b_r);
	CHECK(close(b_r->color, Color(0, 0, 1)));
	// The rule's own declaration first.
	const StylesheetVariable *s = index.find_variable("--s", "res://b.css");
	REQUIRE(s);
	CHECK(close(s->color, Color(0, 1, 0)));
	// No root rule in the file: the root rules of the other files, the last one by path (b.css).
	const StylesheetVariable *q = index.find_variable("--q", "res://c.css");
	REQUIRE(q);
	CHECK(close(q->color, Color(0, 0, 1)));
	// A rule that is not a root rule, in another file, is the last resort.
	const StylesheetVariable *only = index.find_variable("--only-here", "res://c.css");
	REQUIRE(only);
	CHECK(close(only->color, Color(1, 1, 0)));
	CHECK_FALSE(index.resolve_color("--nothing", "res://c.css", c));

	// A value written somewhere else is substituted the same way.
	CssTokenList value;
	css_tokenize("var(--p)", value);
	CssTokenList out;
	REQUIRE(index.substitute(value, "res://a.css", out));
	Color from_text;
	CHECK(StylesheetVariables::parse_color(out, from_text));
	CHECK(close(from_text, Color(1, 0, 0)));
	css_tokenize("var(--nothing)", value);
	CHECK_FALSE(index.substitute(value, "res://a.css", out));
}

TEST_CASE("[HtmlUI][StylesheetColors] the index follows its files: a file replaced, removed, and what refers to it") {
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(":root { --base: red; }", "res://base.css"));
	index.set_file(StylesheetVariables::scan_text(":root { --use: var(--base); }", "res://use.css"));
	index.resolve();
	Color c;
	REQUIRE(index.resolve_color("--use", "res://use.css", c));
	CHECK(close(c, Color(1, 0, 0)));
	CHECK(index.get_color_variables().size() == 2);

	index.set_file(StylesheetVariables::scan_text(":root { --base: blue; }", "res://base.css"));
	index.resolve();
	REQUIRE(index.resolve_color("--use", "res://use.css", c));
	CHECK(close(c, Color(0, 0, 1)));
	CHECK(index.get_files().size() == 2);

	index.remove_file("res://base.css");
	index.resolve();
	CHECK_FALSE(index.resolve_color("--use", "res://use.css", c));
	CHECK(index.find_variable("--use", "res://use.css")->problem == "unresolved var()");
	CHECK(index.get_color_variables().size() == 0);

	index.clear();
	CHECK(index.get_variable_count() == 0);
}

TEST_CASE("[HtmlUI][StylesheetColors] variables inside @layer, @scope, @starting-style, @media and nested rules are all listed, with the line of their own declaration") {
	const String css = "@layer base {\n\t:root { --in-layer: #111111; }\n\t@layer inner { .a { --in-inner: #222222; } }\n}\n"
					   "@scope (.card) to (.slot) {\n\t:scope { --in-scope: #333333; }\n\t.b { --in-scope-rule: #343434; }\n}\n"
					   "@scope {\n\t--bare-scope: #353535;\n}\n"
					   "@starting-style {\n\t.c { --in-starting: #444444; }\n}\n"
					   "@media (min-width: 1px) { @supports (display: grid) { .d { --in-media: #555555; } } }\n"
					   ".e { --outer: #666666; &:hover { --nested: #777777; } }\n"
					   "@layer order, here;\n";
	const StylesheetFileScan scan = StylesheetVariables::scan_text(css, "res://nest.css");
	const char *names[] = { "--in-layer", "--in-inner", "--in-scope", "--in-scope-rule", "--bare-scope", "--in-starting", "--in-media", "--outer", "--nested" };
	for (const char *name : names) {
		INFO(name);
		const StylesheetVariable *v = find(scan, name);
		REQUIRE(v);
		// The line is the one the declaration is on, whatever block holds it.
		CHECK(css.get_slice("\n", v->line - 1).contains(name));
		CHECK(v->value_text.begins_with("#"));
	}
	CHECK(scan.variables.size() == 9);
	StylesheetVariableIndex index;
	index.set_file(scan);
	index.resolve();
	CHECK(index.get_color_variables().size() == 9);
}

TEST_CASE("[HtmlUI][StylesheetColors] an @property's initial-value is a variable, which any declaration of the name beats") {
	const String registered = "@property --glow {\n\tsyntax: '<color>';\n\tinherits: false;\n\tinitial-value: #00ffaa;\n}\n"
							  "@property --size {\n\tsyntax: '<length>';\n\tinherits: false;\n\tinitial-value: 4px;\n}\n"
							  "@property --no-default {\n\tsyntax: '<color>';\n\tinherits: false;\n}\n"
							  ".use { --copy: var(--glow); }\n";
	const StylesheetFileScan scan = StylesheetVariables::scan_text(registered, "res://reg.css");
	const StylesheetVariable *glow = find(scan, "--glow");
	REQUIRE(glow);
	CHECK(glow->initial_value);
	CHECK(glow->selector == "@property --glow");
	CHECK(glow->line == 4);
	CHECK(glow->value_text == "#00ffaa");
	CHECK(find(scan, "--size"));
	// No initial-value, nothing to list.
	CHECK(find(scan, "--no-default") == nullptr);

	StylesheetVariableIndex index;
	index.set_file(scan);
	index.resolve();
	Color c;
	REQUIRE(index.resolve_color("--glow", "res://reg.css", c));
	CHECK(close(c, Color::html("#00ffaa")));
	// A variable that reads it gets its colour.
	REQUIRE(index.resolve_color("--copy", "res://reg.css", c));
	CHECK(close(c, Color::html("#00ffaa")));
	CHECK_FALSE(index.find_variable("--size", "res://reg.css")->is_color);
	CHECK(index.get_color_variables().size() == 2);

	// A declaration of the name, in any rule of any file, is the answer instead; the default stays listed.
	index.set_file(StylesheetVariables::scan_text(".dark { --glow: #ff0000; }\n", "res://other.css"));
	index.resolve();
	REQUIRE(index.resolve_color("--glow", "res://reg.css", c));
	CHECK(close(c, Color(1, 0, 0)));
	REQUIRE(index.resolve_color("--copy", "res://reg.css", c));
	CHECK(close(c, Color(1, 0, 0)));
	CHECK(index.get_color_variables().size() == 3);
}

TEST_CASE("[HtmlUI][StylesheetColors] a declaration's value gives the colour inside a shorthand and writes a pick back as it was written") {
	Color c;
	int begin = 0;
	int end = 0;
	// The whole value is one colour: as before.
	REQUIRE(EditorStylesheetColors::find_color_in_value("color", "  red ", "", c, begin, end));
	CHECK(close(c, Color(1, 0, 0)));
	CHECK(begin == 2);
	CHECK(end == 5);
	// A shorthand: the colour among its parts.
	REQUIRE(EditorStylesheetColors::find_color_in_value("border", "1px solid #3366ff", "", c, begin, end));
	CHECK(close(c, Color::html("#3366ff")));
	CHECK(begin == 10);
	CHECK(end == 17);
	REQUIRE(EditorStylesheetColors::find_color_in_value("box-shadow", "0 0 4px rgb(0 0 0 / 50%), 1px 1px blue", "", c, begin, end));
	CHECK(close(c, Color(0, 0, 0, 0.5)));
	CHECK(begin == 8);
	CHECK(end == 24);
	REQUIRE(EditorStylesheetColors::find_color_in_value("background", "url(a.png) no-repeat, linear-gradient(red, blue)", "", c, begin, end));
	CHECK(close(c, Color(1, 0, 0)));
	// Not colours: a name is only a colour where the property takes one, lengths and keywords never.
	CHECK_FALSE(EditorStylesheetColors::find_color_in_value("margin", "1px 2px", "", c, begin, end));
	CHECK_FALSE(EditorStylesheetColors::find_color_in_value("font-family", "red, sans-serif", "", c, begin, end));
	CHECK_FALSE(EditorStylesheetColors::find_color_in_value("border", "1px solid", "", c, begin, end));
	// With a var() inside, the colour is the variable's.
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	source->set_language(language);
	const String dir = test_dir();
	write_file(dir + "/shorthand.css", ":root { --brand: #3366ff; }\n");
	Vector<String> files;
	files.push_back(dir + "/shorthand.css");
	source->scan_files_now(files);
	// value_to_color and find_color_in_value read the editor's singleton, which this test does not have; the index is the source's.
	StylesheetVariableIndex index = source->get_index();
	const Vector<LangColorSpan> spans = lang_find_value_colors("border", "2px dashed var(--brand)", dir + "/shorthand.css", &index);
	REQUIRE(spans.size() == 1);
	CHECK(close(spans[0].color, Color::html("#3366ff")));
	CHECK(spans[0].notation == COLOR_NOTATION_VAR);
	CHECK(spans[0].range.begin == 11);
	CHECK(spans[0].range.end == 23);
	memdelete(language);

	// Writing: the notation of the text replaced stays.
	CHECK(EditorStylesheetColors::write_color_in_value("1px solid red", 10, 13, Color(0, 1, 0), "") == "1px solid lime");
	CHECK(EditorStylesheetColors::write_color_in_value("1px solid red", 10, 13, Color::html("#123456"), "") == "1px solid #123456");
	CHECK(EditorStylesheetColors::write_color_in_value("1px solid #AABBCC", 10, 17, Color::html("#abcdef"), "") == "1px solid #ABCDEF");
	CHECK(EditorStylesheetColors::write_color_in_value("rgb(10, 20, 30)", 0, 15, Color(0, 1, 0), "") == "rgb(0, 255, 0)");
	CHECK(EditorStylesheetColors::write_color_in_value("rgb(10 20 30 / 50%)", 0, 19, Color(0, 1, 0, 0.5), "") == "rgb(0 255 0 / 50%)");
	CHECK(EditorStylesheetColors::write_color_in_value("hsl(200deg 50% 50%)", 0, 19, Color(0, 1, 0), "") == "hsl(120deg 100% 50%)");
	CHECK(EditorStylesheetColors::write_color_in_value("0 0 4px var(--brand) inset", 8, 20, Color::html("#123456"), "") == "0 0 4px #123456 inset");
	CHECK(EditorStylesheetColors::write_color_in_value("1px solid red", 10, 13, Color(0, 1, 0), "--brand") == "1px solid var(--brand)");
}

TEST_CASE("[HtmlUI][StylesheetColors][EditorTools] the editor's source lists the project's colour variables by file and follows a changed file") {
	const String dir = test_dir();
	const String theme = dir + "/theme.css";
	const String page = dir + "/page.html";
	const String dull = dir + "/dull.css";
	write_file(theme, ":root {\n\t--brand: #3366ff;\n\t--gap: 4px;\n}\n.dark {\n\t--brand: #112233;\n}\n");
	write_file(page, "<html><head><style>\n:root { --page-bg: var(--brand); }\n</style></head><body></body></html>\n");
	write_file(dull, "p { color: red; }\n");
	Vector<String> files;
	files.push_back(theme);
	files.push_back(page);
	files.push_back(dull);

	// The source reads the language service's index: a service of its own, not the editor's.
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	source->scan_files_now(files);
	TypedArray<Dictionary> groups = source->get_groups();
	// A file without a colour variable has no group.
	REQUIRE(groups.size() == 2);
	// In path order.
	const Dictionary page_group = groups[0];
	const Dictionary theme_group = groups[1];
	CHECK(String(theme_group["tooltip"]) == theme);
	const Array theme_colors = theme_group["colors"];
	REQUIRE(theme_colors.size() == 2);
	const Dictionary first = theme_colors[0];
	CHECK(String(first["name"]) == "--brand");
	CHECK(close(first["color"], Color::html("#3366ff")));
	// The same name twice in a file: the selector tells them apart.
	CHECK(String(first["label"]) == "--brand  (:root)");
	CHECK(String(Dictionary(theme_colors[1])["label"]) == "--brand  (.dark)");
	CHECK(String(first["tooltip"]).contains(theme + ":2"));
	CHECK(String(first["tooltip"]).contains("#3366ff"));
	const Dictionary meta = first["metadata"];
	CHECK(int(meta["line"]) == 2);
	CHECK(String(meta["file"]) == theme);
	CHECK(PackedStringArray(first["actions"]).size() == 1);
	// A variable of an HTML file, resolved against another file's.
	const Array page_colors = page_group["colors"];
	REQUIRE(page_colors.size() == 1);
	CHECK(String(Dictionary(page_colors[0])["name"]) == "--page-bg");
	CHECK(close(Dictionary(page_colors[0])["color"], Color::html("#3366ff")));
	CHECK(int(Dictionary(Dictionary(page_colors[0])["metadata"])["line"]) == 2);

	// A file changes (the modification time has a resolution of a second): the new text is read, the file that depends on it follows.
	OS::get_singleton()->delay_usec(1100000);
	write_file(theme, ":root { --brand: #00ff00; }\n");
	source->scan_files_now(files);
	groups = source->get_groups();
	REQUIRE(groups.size() == 2);
	const Dictionary changed_first = Array(Dictionary(groups[1])["colors"])[0];
	CHECK(close(changed_first["color"], Color(0, 1, 0)));
	CHECK(Array(Dictionary(groups[1])["colors"]).size() == 1);
	CHECK(close(Dictionary(Array(Dictionary(groups[0])["colors"])[0])["color"], Color(0, 1, 0)));

	// A file removed from the project goes with its variables.
	Vector<String> fewer;
	fewer.push_back(page);
	source->scan_files_now(fewer);
	groups = source->get_groups();
	REQUIRE(groups.size() == 0);

	// The scan on the worker thread gives the same answer, and `changed` says so.
	Recorder *recorder = memnew(Recorder);
	source->connect("changed", callable_mp(recorder, &Recorder::on_changed));
	source->scan_files_async(files);
	for (int i = 0; i < 2000 && source->is_scanning(); i++) {
		OS::get_singleton()->delay_usec(2000);
		MessageQueue::get_singleton()->flush();
	}
	CHECK_FALSE(source->is_scanning());
	CHECK(recorder->changed);
	CHECK(source->get_groups().size() == 2);
	memdelete(recorder);
	memdelete(language);
}

TEST_CASE("[HtmlUI][StylesheetColors][EditorTools] a length or font variable that changes says variables_changed, though no colour moved") {
	const String dir = test_dir();
	const String sheet = dir + "/lengths.css";
	write_file(sheet, ":root { --gap: 5px; --accent: #3366ff; }\n@font-face { font-family: Face; src: url(a.ttf); }\n");
	Vector<String> files;
	files.push_back(sheet);
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	Recorder *recorder = memnew(Recorder);
	source->connect("changed", callable_mp(recorder, &Recorder::on_changed));
	source->connect("variables_changed", callable_mp(recorder, &Recorder::on_variables_changed));
	source->scan_files_now(files);
	CHECK(recorder->variables_changed == 1);
	recorder->changed = false;

	OS::get_singleton()->delay_usec(1100000); // modification times are whole seconds
	write_file(sheet, ":root { --gap: 9px; --accent: #3366ff; }\n@font-face { font-family: Face; src: url(a.ttf); }\n");
	source->scan_files_now(files);
	CHECK(recorder->variables_changed == 2); // the length moved
	CHECK_FALSE(recorder->changed); // the colours did not

	OS::get_singleton()->delay_usec(1100000);
	write_file(sheet, ":root { --gap: 9px; --accent: #3366ff; }\n@font-face { font-family: Face; src: url(b.ttf); }\n");
	source->scan_files_now(files);
	CHECK(recorder->variables_changed == 3); // a font face moved
	source->scan_files_now(files);
	CHECK(recorder->variables_changed == 3); // nothing moved: nothing said
	memdelete(recorder);
	memdelete(language);
}

TEST_CASE("[HtmlUI][StylesheetColors][EditorTools] a file changed or removed by another program is seen without EditorFileSystem") {
	const String dir = test_dir();
	const String theme = dir + "/external.css";
	const String other = dir + "/external_other.css";
	write_file(theme, ":root { --ext: #3366ff; }\n");
	write_file(other, ":root { --other: #112233; }\n");
	Vector<String> files;
	files.push_back(theme);
	files.push_back(other);
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	source->scan_files_now(files);
	REQUIRE(source->get_groups().size() == 2);
	CHECK_FALSE(language->poll_external_edits()); // nothing changed: nothing is read

	auto wait_scan = [&]() {
		for (int i = 0; i < 2000 && language->is_scanning(); i++) {
			OS::get_singleton()->delay_usec(2000);
			MessageQueue::get_singleton()->flush();
		}
		CHECK_FALSE(language->is_scanning());
	};
	// The modification time has a resolution of a second.
	OS::get_singleton()->delay_usec(1100000);
	write_file(theme, ":root { --ext: #00ff00; }\n");
	CHECK(language->poll_external_edits());
	wait_scan();
	bool found_green = false;
	for (int g = 0; g < source->get_groups().size(); g++) {
		for (const Variant &c : Array(Dictionary(source->get_groups()[g])["colors"])) {
			found_green = found_green || (String(Dictionary(c)["name"]) == "--ext" && close(Dictionary(c)["color"], Color(0, 1, 0)));
		}
	}
	CHECK(found_green);
	CHECK_FALSE(language->poll_external_edits()); // seen: the next look finds nothing

	DirAccess::remove_absolute(other);
	CHECK(language->poll_external_edits());
	wait_scan();
	CHECK(source->get_groups().size() == 1);
	memdelete(language);
}

TEST_CASE("[HtmlUI][StylesheetColors][EditorTools] an unsaved buffer's variables are listed at once, survive a scan, and go when the editor lets go of it") {
	const String dir = test_dir();
	const String theme = dir + "/buffer.css";
	write_file(theme, ":root { --saved: #3366ff; }\n");
	Vector<String> files;
	files.push_back(theme);

	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	language->set_buffer_delay(0.0);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	Recorder *recorder = memnew(Recorder);
	source->connect("changed", callable_mp(recorder, &Recorder::on_changed));
	source->scan_files_now(files);
	REQUIRE(source->get_groups().size() == 1);
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 1);

	// The user types a variable and has not saved: the code editor hands its analysed text over.
	const String typed = ":root { --saved: #3366ff; --typed: #ff00ff; }\n";
	const Ref<LangDocument> buffer = EditorHtmlLanguage::analyse_buffer(theme, typed, 5);
	recorder->changed = false;
	language->update_buffer_document(buffer, true);
	CHECK(recorder->changed);
	TypedArray<Dictionary> groups = source->get_groups();
	REQUIRE(groups.size() == 1);
	const Array colors = Dictionary(groups[0])["colors"];
	REQUIRE(colors.size() == 2);
	CHECK(String(Dictionary(colors[1])["name"]) == "--typed");
	CHECK(close(Dictionary(colors[1])["color"], Color::html("#ff00ff")));
	// The same text again changes nothing.
	recorder->changed = false;
	language->update_buffer_document(buffer, true);
	CHECK_FALSE(recorder->changed);

	// A scan reads the file from disk, which has no such variable: the buffer is newer than the file and stays.
	source->scan_files_now(files);
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 2);
	// An unrelated file changing does not touch the pickers' lists.
	recorder->changed = false;
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(dir + "/unrelated.html", "<p class=\"x\">hi</p>", 1), true);
	CHECK_FALSE(recorder->changed);
	language->forget_buffer(dir + "/unrelated.html");

	// The editor closes the buffer without saving: the file's own variables come back with the next scan.
	language->forget_buffer(theme);
	source->scan_files_now(files);
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 1);

	// Saved: the editor says the text is the file's, so the index follows the file again.
	language->update_buffer_document(buffer, true);
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 2);
	language->update_buffer_document(buffer, false);
	source->scan_files_now(files);
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 1);

	memdelete(recorder);
	memdelete(language);
}

TEST_CASE("[HtmlUI][StylesheetColors][EditorTools] two editors on one file: each keeps its own unsaved text, and one letting go leaves the other's in the index") {
	const String dir = test_dir();
	const String theme = dir + "/two_editors.css";
	write_file(theme, ":root { --saved: #3366ff; }\n");
	Vector<String> files;
	files.push_back(theme);
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	language->set_buffer_delay(0.0);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	source->scan_files_now(files);

	const auto names = [&]() {
		String out;
		for (const Variant &c : Array(Dictionary(source->get_groups()[0])["colors"])) {
			out += String(Dictionary(c)["name"]) + " ";
		}
		return out;
	};
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --saved: #3366ff; --first: #ff0000; }\n", 2), true, 11);
	CHECK_EQ(names(), String("--saved --first "));
	// A second editor on the file, with other text; the one that changed last is the index's.
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --saved: #3366ff; --second: #00ff00; }\n", 2), true, 22);
	CHECK_EQ(names(), String("--saved --second "));
	source->scan_files_now(files);
	CHECK_EQ(names(), String("--saved --second "));
	// The second one closes: the first one's text is still unsaved, and the index goes back to it, not to the file.
	language->forget_buffer(theme, 22);
	CHECK_EQ(names(), String("--saved --first "));
	source->scan_files_now(files);
	CHECK_EQ(names(), String("--saved --first "));
	// The first one saves: the file is the truth again.
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --saved: #3366ff; --first: #ff0000; }\n", 3), false, 11);
	source->scan_files_now(files);
	CHECK_EQ(names(), String("--saved "));
	// One that never held a buffer letting go changes nothing.
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --saved: #3366ff; --first: #ff0000; }\n", 4), true, 11);
	language->forget_buffer(theme, 33);
	CHECK_EQ(names(), String("--saved --first "));
	language->forget_buffer(theme, 11);
	source->scan_files_now(files);
	CHECK_EQ(names(), String("--saved "));
	memdelete(language);
}

TEST_CASE("[SceneTree][HtmlUI][StylesheetColors][EditorTools] a pick on a var() whose variable is declared in another file writes that file, and not the use") {
	const String dir = test_dir();
	const String theme = dir + "/pick_theme.css";
	const String page = dir + "/pick_use.css";
	write_file(theme, ":root {\n\t--brand: #3366ff;\n}\n");
	const String use = ".a { color: var(--brand); }\n";
	EditorStylesheetColors::create();
	REQUIRE(EditorStylesheetColors::get_singleton());
	Vector<String> files;
	files.push_back(theme);
	EditorStylesheetColors::get_singleton()->scan_files_now(files);

	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor::attach(edit, page);
	edit->set_text(use);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_size(Size2(700, 300));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	REQUIRE(editor);
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_EQ(colors->get_colors().size(), 1);
	CHECK_EQ(colors->get_colors()[0].text, String("var(--brand)"));
	REQUIRE(colors->open_picker(0));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK_EQ(FileAccess::get_file_as_string(theme), String(":root {\n\t--brand: #00ff00;\n}\n"));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(0, 0, 1));
	CHECK_EQ(FileAccess::get_file_as_string(theme), String(":root {\n\t--brand: #0000ff;\n}\n"));
	CHECK_EQ(edit->get_text(), use);
	// Shift+click: this use only.
	colors->close_picker();
	REQUIRE(colors->open_picker(0, Rect2(), true));
	colors->get_picker()->emit_signal(SNAME("color_changed"), Color(1, 0, 0));
	CHECK_EQ(FileAccess::get_file_as_string(theme), String(":root {\n\t--brand: #0000ff;\n}\n"));
	CHECK_EQ(edit->get_line(0), String(".a { color: #ff0000; }"));
	colors->close_picker();

	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
	EditorStylesheetColors::destroy();
	EditorHtmlLanguage::destroy();
}

TEST_CASE("[SceneTree][HtmlUI][StylesheetColors][EditorTools] typing coalesces: a buffer waits for a pause before it is patched into the index") {
	const String dir = test_dir();
	const String theme = dir + "/typing.css";
	write_file(theme, ":root { --saved: #3366ff; }\n");
	Vector<String> files;
	files.push_back(theme);
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	language->set_buffer_delay(30.0); // Far longer than the test: only flush_buffers() puts it in.
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	source->scan_files_now(files);

	for (int i = 0; i < 5; i++) {
		language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, vformat(":root { --saved: #3366ff; --typed%d: #ff00ff; }\n", i), i + 1), true);
	}
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 1);
	language->flush_buffers();
	// One patch, with the last text.
	const Array colors = Dictionary(source->get_groups()[0])["colors"];
	REQUIRE(colors.size() == 2);
	CHECK(String(Dictionary(colors[1])["name"]) == "--typed4");

	// Saved while it waited: the file stays the truth.
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --other: #00ff00; }\n", 9), true);
	language->update_buffer_document(EditorHtmlLanguage::analyse_buffer(theme, ":root { --other: #00ff00; }\n", 9), false);
	language->flush_buffers();
	CHECK(Array(Dictionary(source->get_groups()[0])["colors"]).size() == 2);
	language->forget_buffer(theme);
	memdelete(language);
}

// ---- The picker ----

class TestColorSource : public NamedColorSource {
	GDCLASS(TestColorSource, NamedColorSource);

public:
	TypedArray<Dictionary> groups;
	Vector<String> performed;
	virtual String get_title() const override { return "Team colours"; }
	virtual TypedArray<Dictionary> get_groups() const override { return groups; }
	virtual void perform_action(const Dictionary &p_entry, const String &p_action) override { performed.push_back(String(p_entry["name"]) + ":" + p_action); }
};

static Dictionary entry(const String &p_name, const Color &p_color) {
	Dictionary d;
	d["name"] = p_name;
	d["color"] = p_color;
	return d;
}

static Dictionary group(const String &p_title, const Array &p_colors) {
	Dictionary d;
	d["title"] = p_title;
	d["colors"] = p_colors;
	return d;
}

static void collect_named(::Node *p_node, Vector<ColorPresetButton *> &r_swatches, Vector<Button *> &r_headers, Vector<LineEdit *> &r_filters) {
	for (int i = 0; i < p_node->get_child_count(true); i++) {
		::Node *child = p_node->get_child(i, true);
		if (ColorPresetButton *swatch = Object::cast_to<ColorPresetButton>(child)) {
			if (!swatch->is_toggle_mode()) {
				r_swatches.push_back(swatch);
			}
		} else if (Button *button = Object::cast_to<Button>(child)) {
			if (button->is_toggle_mode() && button->get_text().contains("(")) {
				r_headers.push_back(button);
			}
		} else if (LineEdit *edit = Object::cast_to<LineEdit>(child)) {
			if (edit->get_placeholder() == "Filter") {
				r_filters.push_back(edit);
			}
		}
		collect_named(child, r_swatches, r_headers, r_filters);
	}
}

static int visible_swatches(ColorPicker *p_picker) {
	Vector<ColorPresetButton *> swatches;
	Vector<Button *> headers;
	Vector<LineEdit *> filters;
	collect_named(p_picker, swatches, headers, filters);
	int n = 0;
	for (ColorPresetButton *s : swatches) {
		if (s->is_visible_in_tree()) {
			n++;
		}
	}
	return n;
}

TEST_CASE("[SceneTree][ColorPicker][StylesheetColors] a picker lists the entries of its named colour sources, filters them and picks one") {
	Ref<TestColorSource> source;
	source.instantiate();
	Array reds;
	reds.push_back(entry("--red", Color(1, 0, 0)));
	reds.push_back(entry("--dark-red", Color(0.5, 0, 0)));
	Array blues;
	blues.push_back(entry("--blue", Color(0, 0, 1)));
	source->groups.push_back(group("theme.css", reds));
	source->groups.push_back(group("other.css", blues));

	ColorPicker *picker = memnew(ColorPicker);
	picker->set_use_global_named_color_sources(false);
	picker->add_named_color_source(source);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	MessageQueue::get_singleton()->flush();

	Vector<ColorPresetButton *> swatches;
	Vector<Button *> headers;
	Vector<LineEdit *> filters;
	collect_named(picker, swatches, headers, filters);
	REQUIRE(headers.size() == 1);
	CHECK(headers[0]->get_text() == "Team colours (3)");
	REQUIRE(swatches.size() == 3);
	REQUIRE(filters.size() == 1);
	// Folded until the user opens it.
	CHECK(visible_swatches(picker) == 0);
	headers[0]->set_pressed(true);
	CHECK(visible_swatches(picker) == 3);

	// The filter hides what does not match, by name or file.
	filters[0]->set_text("dark");
	filters[0]->emit_signal("text_changed", "dark");
	CHECK(visible_swatches(picker) == 1);
	filters[0]->set_text("other");
	filters[0]->emit_signal("text_changed", "other");
	CHECK(visible_swatches(picker) == 1);
	filters[0]->set_text("");
	filters[0]->emit_signal("text_changed", "");
	CHECK(visible_swatches(picker) == 3);

	// A pick says its name first, then changes the colour.
	Recorder *recorder = memnew(Recorder);
	picker->connect("named_color_picked", callable_mp(recorder, &Recorder::on_named));
	picker->connect("color_changed", callable_mp(recorder, &Recorder::on_color));
	swatches[2]->emit_signal("pressed");
	REQUIRE(recorder->order.size() == 2);
	CHECK(recorder->order[0] == "named:--blue");
	CHECK(recorder->order[1] == "color");
	CHECK(close(recorder->last, Color(0, 0, 1)));
	memdelete(recorder);
	CHECK(close(picker->get_pick_color(), Color(0, 0, 1)));

	// A source that changes is asked again.
	Array more = reds.duplicate();
	more.push_back(entry("--pink", Color(1, 0.5, 0.5)));
	source->groups[0] = group("theme.css", more);
	source->notify_changed();
	MessageQueue::get_singleton()->flush();
	CHECK(visible_swatches(picker) == 4);

	// Sources can be taken away again.
	picker->remove_named_color_source(source);
	MessageQueue::get_singleton()->flush();
	CHECK(visible_swatches(picker) == 0);

	memdelete(picker);
}

TEST_CASE("[SceneTree][ColorPicker][StylesheetColors] global named colour sources reach every picker unless it opts out") {
	Ref<TestColorSource> source;
	source.instantiate();
	Array colors;
	colors.push_back(entry("--g", Color(0, 1, 0)));
	source->groups.push_back(group("global.css", colors));
	ColorPicker::add_global_named_color_source(source);

	ColorPicker *with = memnew(ColorPicker);
	ColorPicker *without = memnew(ColorPicker);
	without->set_use_global_named_color_sources(false);
	SceneTree::get_singleton()->get_root()->add_child(with);
	SceneTree::get_singleton()->get_root()->add_child(without);
	MessageQueue::get_singleton()->flush();
	Vector<ColorPresetButton *> swatches;
	Vector<Button *> headers;
	Vector<LineEdit *> filters;
	collect_named(with, swatches, headers, filters);
	CHECK(headers.size() == 1);
	headers.clear();
	collect_named(without, swatches, headers, filters);
	CHECK(headers.size() == 0);
	CHECK(ColorPicker::get_global_named_color_sources().size() == 1);

	ColorPicker::remove_global_named_color_source(source);
	CHECK(ColorPicker::get_global_named_color_sources().size() == 0);
	memdelete(with);
	memdelete(without);
}

TEST_CASE("[SceneTree][ColorPicker][StylesheetColors][EditorTools] an open picker follows the files its source reads") {
	const String dir = test_dir();
	const String css = dir + "/follow.css";
	write_file(css, ":root { --one: #ff0000; --two: #00ff00; }\n");
	Vector<String> files;
	files.push_back(css);
	EditorHtmlLanguage *language = memnew(EditorHtmlLanguage);
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	source->set_language(language);
	source->scan_files_now(files);

	ColorPicker *picker = memnew(ColorPicker);
	picker->set_use_global_named_color_sources(false);
	picker->add_named_color_source(source);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	MessageQueue::get_singleton()->flush();
	Vector<ColorPresetButton *> swatches;
	Vector<Button *> headers;
	Vector<LineEdit *> filters;
	collect_named(picker, swatches, headers, filters);
	REQUIRE(headers.size() == 1);
	CHECK(headers[0]->get_text() == "Stylesheet variables (2)");
	headers[0]->set_pressed(true);
	CHECK(visible_swatches(picker) == 2);

	OS::get_singleton()->delay_usec(1100000);
	write_file(css, ":root { --one: #0000ff; --two: #00ff00; --three: #ffffff; }\n");
	source->scan_files_now(files);
	MessageQueue::get_singleton()->flush();
	swatches.clear();
	headers.clear();
	filters.clear();
	collect_named(picker, swatches, headers, filters);
	REQUIRE(headers.size() == 1);
	CHECK(headers[0]->get_text() == "Stylesheet variables (3)");
	CHECK(visible_swatches(picker) == 3);
	REQUIRE(swatches.size() == 3);
	CHECK(close(swatches[0]->get_preset_color(), Color(0, 0, 1)));

	// Every colour taken out of the files: the section goes.
	OS::get_singleton()->delay_usec(1100000);
	write_file(css, "p { color: red; }\n");
	source->scan_files_now(files);
	MessageQueue::get_singleton()->flush();
	headers.clear();
	swatches.clear();
	collect_named(picker, swatches, headers, filters);
	CHECK(headers.size() == 0);
	memdelete(picker);
	memdelete(language);
}

// ---- The Styles pane ----

static const char *PICK_PAGE = "<!DOCTYPE html>\n"
							   "<html>\n"
							   "<head>\n"
							   "<link rel=\"stylesheet\" href=\"pick_colors.css\">\n"
							   "</head>\n"
							   "<body>\n"
							   "<div id=\"box\" class=\"card\">Hello</div>\n"
							   "</body>\n"
							   "</html>\n";

static const char *PICK_CSS = ":root {\n"
							  "\t--brand: #3366ff;\n"
							  "\t--accent: #ff8800;\n"
							  "}\n"
							  ".card {\n"
							  "\tcolor: red;\n"
							  "\tmargin: 1px;\n"
							  "\tbackground: var(--accent) !important;\n"
							  "}\n";

TEST_CASE("[SceneTree][HtmlUI][StylesheetColors][EditorTools] the Styles pane's colour swatch writes a colour, or var(--name) for a stylesheet variable") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String dir = test_dir();
	const String css_path = dir + "/pick_colors.css";
	const String page_path = dir + "/pick_page.html";
	write_file(css_path, PICK_CSS);
	write_file(page_path, PICK_PAGE);

	EditorStylesheetColors::create();
	REQUIRE(EditorStylesheetColors::get_singleton());
	Vector<String> files;
	files.push_back(css_path);
	EditorStylesheetColors::get_singleton()->scan_files_now(files);

	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	HtmlUIStylesPane *pane = editor->get_styles_pane();
	REQUIRE(pane != nullptr);
	const HtmlSourceTree &tree = editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	int box = -1;
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "box") {
			box = n;
		}
	}
	REQUIRE(box > 0);
	editor->test_select_node(box);

	// Colour values have a swatch, others do not; a var() that resolves to a colour has one in that colour.
	Color c;
	REQUIRE(pane->test_get_swatch(".card", "color", c));
	CHECK(close(c, Color(1, 0, 0)));
	CHECK_FALSE(pane->test_get_swatch(".card", "margin", c));
	REQUIRE(pane->test_get_swatch(".card", "background", c));
	CHECK(close(c, Color::html("#ff8800")));

	// A free colour is written as the value it replaces was: a name stays a name when the colour has one, a hex colour otherwise.
	REQUIRE(pane->test_pick_color(".card", "color", Color(0, 1, 0)));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PICK_CSS).replace("color: red;", "color: lime;"));
	REQUIRE(pane->test_pick_color(".card", "color", Color::html("#123456")));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PICK_CSS).replace("color: red;", "color: #123456;"));
	REQUIRE(pane->test_pick_color(".card", "color", Color(0, 1, 0)));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PICK_CSS).replace("color: red;", "color: #00ff00;"));

	// A variable: var(--name), and the swatch shows what it resolves to.
	REQUIRE(pane->test_pick_color(".card", "color", Color::html("#3366ff"), "--brand"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PICK_CSS).replace("color: red;", "color: var(--brand);"));
	REQUIRE(pane->test_get_swatch(".card", "color", c));
	CHECK(close(c, Color::html("#3366ff")));

	// Once more on the rebuilt pane, and !important stays.
	REQUIRE(pane->test_pick_color(".card", "background", Color::html("#3366ff"), "--brand"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PICK_CSS).replace("color: red;", "color: var(--brand);").replace("var(--accent) !important", "var(--brand) !important"));

	editor->clear_document();
	memdelete(editor);
	EditorStylesheetColors::destroy();
	EditorHtmlLanguage::destroy();
}

static const char *EDGE_CSS = ":root {\n"
							  "\t--brand: #3366ff;\n"
							  "\t--accent: #ff8800;\n"
							  "}\n"
							  ".card {\n"
							  "\tborder: 1px solid var(--brand);\n"
							  "\toutline-color: rgb(10, 20, 30);\n"
							  "\tbox-shadow: 0 0 4px red !important;\n"
							  "\ttext-shadow: 1px 1px red, 2px 2px rgb(0 0 255);\n"
							  "\tbackground-image: linear-gradient(to right, #00ff00, var(--accent) 50%, blue);\n"
							  "\tmargin: 1px 2px;\n"
							  "}\n";

TEST_CASE("[SceneTree][HtmlUI][StylesheetColors][EditorTools] a colour inside a shorthand has a swatch, and a pick keeps the notation of the colour it replaces") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String dir = test_dir();
	const String css_path = dir + "/edge_colors.css";
	const String page_path = dir + "/edge_page.html";
	write_file(css_path, EDGE_CSS);
	write_file(page_path, String(PICK_PAGE).replace("pick_colors.css", "edge_colors.css"));

	EditorStylesheetColors::create();
	REQUIRE(EditorStylesheetColors::get_singleton());
	Vector<String> files;
	files.push_back(css_path);
	EditorStylesheetColors::get_singleton()->scan_files_now(files);

	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	HtmlUIStylesPane *pane = editor->get_styles_pane();
	REQUIRE(pane != nullptr);
	const HtmlSourceTree &tree = editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	int box = -1;
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "box") {
			box = n;
		}
	}
	REQUIRE(box > 0);
	editor->test_select_node(box);

	Color c;
	// The colour of `border: 1px solid var(--brand)`, which is no colour as a whole.
	REQUIRE(pane->test_get_swatch(".card", "border", c));
	CHECK(close(c, Color::html("#3366ff")));
	REQUIRE(pane->test_get_swatch(".card", "outline-color", c));
	CHECK(close(c, Color(10 / 255.0f, 20 / 255.0f, 30 / 255.0f)));
	REQUIRE(pane->test_get_swatch(".card", "box-shadow", c));
	CHECK(close(c, Color(1, 0, 0)));
	CHECK_FALSE(pane->test_get_swatch(".card", "margin", c));

	// One swatch for each colour of a list or a gradient, each picking its own part of the value.
	CHECK_EQ(pane->test_get_swatch_count(".card", "text-shadow"), 2);
	CHECK_EQ(pane->test_get_swatch_count(".card", "background-image"), 3);
	CHECK_EQ(pane->test_get_swatch_count(".card", "border"), 1);
	CHECK_EQ(pane->test_get_swatch_count(".card", "margin"), 0);
	REQUIRE(pane->test_get_swatch(".card", "text-shadow", c, 1));
	CHECK(close(c, Color(0, 0, 1)));
	REQUIRE(pane->test_get_swatch(".card", "background-image", c, 1));
	CHECK(close(c, Color::html("#ff8800")));
	CHECK_FALSE(pane->test_get_swatch(".card", "text-shadow", c, 2));
	// A variable replaces the colour part only.
	REQUIRE(pane->test_pick_color(".card", "border", Color::html("#ff8800"), "--accent"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(EDGE_CSS).replace("1px solid var(--brand)", "1px solid var(--accent)"));
	// A free colour over a var() is a hex colour; over rgb(), rgb(); over a name, a name; !important stays.
	REQUIRE(pane->test_pick_color(".card", "border", Color(0, 1, 0)));
	CHECK(FileAccess::get_file_as_string(css_path) == String(EDGE_CSS).replace("1px solid var(--brand)", "1px solid #00ff00"));
	REQUIRE(pane->test_pick_color(".card", "outline-color", Color(0, 1, 0)));
	CHECK(FileAccess::get_file_as_string(css_path) == String(EDGE_CSS).replace("1px solid var(--brand)", "1px solid #00ff00").replace("rgb(10, 20, 30)", "rgb(0, 255, 0)"));
	REQUIRE(pane->test_pick_color(".card", "box-shadow", Color(0, 0, 1)));
	CHECK(FileAccess::get_file_as_string(css_path) == String(EDGE_CSS).replace("1px solid var(--brand)", "1px solid #00ff00").replace("rgb(10, 20, 30)", "rgb(0, 255, 0)").replace("4px red !important", "4px blue !important"));

	// Each swatch of a list picks its own part, whatever the others hold.
	const String settled = String(EDGE_CSS).replace("1px solid var(--brand)", "1px solid #00ff00").replace("rgb(10, 20, 30)", "rgb(0, 255, 0)").replace("4px red !important", "4px blue !important");
	REQUIRE(pane->test_pick_color(".card", "text-shadow", Color(0, 1, 0), String(), 1));
	CHECK(FileAccess::get_file_as_string(css_path) == settled.replace("2px 2px rgb(0 0 255)", "2px 2px rgb(0 255 0)"));
	REQUIRE(pane->test_pick_color(".card", "background-image", Color::html("#3366ff"), "--brand", 2));
	CHECK(FileAccess::get_file_as_string(css_path) == settled.replace("2px 2px rgb(0 0 255)", "2px 2px rgb(0 255 0)").replace("50%, blue)", "50%, var(--brand))"));
	REQUIRE(pane->test_pick_color(".card", "text-shadow", Color(0, 0, 1), String(), 0));
	CHECK(FileAccess::get_file_as_string(css_path) == settled.replace("2px 2px rgb(0 0 255)", "2px 2px rgb(0 255 0)").replace("50%, blue)", "50%, var(--brand))").replace("1px 1px red", "1px 1px blue"));

	editor->clear_document();
	memdelete(editor);
	EditorStylesheetColors::destroy();
	EditorHtmlLanguage::destroy();
}

// The language service analyses files on worker threads while the main thread styles a page: the tables both build on first use must
// be built once, whoever asks first. The tables are built by the first call of the process, so this case is only a test of that when
// it runs alone (`--test-case="*first lookups*"`); after another case has used them it checks the answers only.
struct ThreadJob {
	std::atomic<bool> *go = nullptr;
	Thread thread;
	int wrong = 0;
};

static void thread_job(void *p_job) {
	ThreadJob *job = static_cast<ThreadJob *>(p_job);
	while (!job->go->load()) {
	}
	const Vector<StringName> names = css_get_supported_properties();
	for (const StringName &name : names) {
		if (css_property_from_name(name) == CSS_PROP_INVALID) {
			job->wrong++;
		}
	}
	if (css_property_from_name(StringName("no-such-property")) != CSS_PROP_INVALID) {
		job->wrong++;
	}
	if (css_initial_style().border_width[0] != 3.0f || css_initial_style().grid().grid_auto_columns.size() != 1) {
		job->wrong++;
	}
	int count = 0;
	const uint16_t *order = css_property_apply_order(count);
	if (count != CSS_PROP_LONGHAND_COUNT || order[0] != CSS_PROP_DIRECTION) {
		job->wrong++;
	}
	// The whole analysis: parser, lint, variables.
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.css", ":root { --a: #fff; }\n.card { color: var(--a); margin: 1px; nonsense: 2; }\n@property --b { syntax: '<color>'; inherits: false; initial-value: red; }\n", 1);
	if (doc.is_null() || doc->get_variables().variables.size() != 2) {
		job->wrong++;
	}
}

TEST_CASE("[HtmlUI][Language][Threads] the first lookups of the property table and the initial style are safe from many threads at once") {
	std::atomic<bool> go(false);
	Vector<ThreadJob *> jobs;
	for (int i = 0; i < 12; i++) {
		ThreadJob *job = memnew(ThreadJob);
		job->go = &go;
		job->thread.start(thread_job, job);
		jobs.push_back(job);
	}
	go.store(true);
	int wrong = 0;
	for (ThreadJob *job : jobs) {
		job->thread.wait_to_finish();
		wrong += job->wrong;
		memdelete(job);
	}
	CHECK(wrong == 0);
}

} // namespace TestHtmlUIStylesheetColors

#endif // TOOLS_ENABLED
