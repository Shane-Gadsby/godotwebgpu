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
#include "scene/gui/color_picker.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/stylesheet_colors.h"
#include "modules/html_ui/style/stylesheet_variables.h"
#include "modules/html_ui/view/html_view.h"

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

	Ref<EditorStylesheetColors> source;
	source.instantiate();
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
	Ref<EditorStylesheetColors> source;
	source.instantiate();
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

	// A free colour is written as hex.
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
}

} // namespace TestHtmlUIStylesheetColors

#endif // TOOLS_ENABLED
