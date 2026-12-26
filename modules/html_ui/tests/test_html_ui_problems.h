/**************************************************************************/
/*  test_html_ui_problems.h                                               */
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

#include "../editor/html_code_editor.h"
#include "../editor/html_code_problems.h"
#include "../language/lang_problems.h"
#include "../language/project_index.h"
#include "../view/css_style_sheet.h"
#include "test_html_ui_timing.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Problems while you type (task 278): what the language service finds wrong in .html and .css, from the parsers and from the
// project's index, the quick fix for each, and the editor that underlines, lists and fixes them, driven by key events.

namespace TestHtmlUIProblems {

using namespace HtmlUI;

static Ref<ProjectIndex> make_index(const Vector<Pair<String, String>> &p_files) {
	Ref<ProjectIndex> index;
	index.instantiate();
	for (const Pair<String, String> &f : p_files) {
		index->update_file(f.first, f.second);
	}
	return index;
}

static Pair<String, String> file(const String &p_path, const String &p_text) {
	return Pair<String, String>(p_path, p_text);
}

// "code@text" of every problem, one per line, in position order.
static String describe(const Ref<LangDocument> &p_doc, const Vector<LangDiagnostic> &p_problems) {
	String out;
	for (const LangDiagnostic &d : p_problems) {
		out += vformat("%s %s@'%s'\n", lang_severity_name(d.severity), d.code, p_doc->get_text_in(d.range));
	}
	return out;
}

static Vector<LangDiagnostic> find(const Ref<LangDocument> &p_doc, const Ref<ProjectIndex> &p_index, const LangProblemOptions &p_options = LangProblemOptions()) {
	const Ref<ProjectIndexSnapshot> snapshot = p_index.is_valid() ? p_index->get_snapshot() : Ref<ProjectIndexSnapshot>();
	return lang_find_problems(**p_doc, snapshot.ptr(), p_options);
}

static String problems_of(const String &p_path, const String &p_text, const Ref<ProjectIndex> &p_index = Ref<ProjectIndex>()) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	return describe(doc, find(doc, p_index));
}

static String apply_edits(const String &p_text, const Vector<SourceEdit> &p_edits) {
	Vector<SourceEdit> sorted = p_edits;
	for (int i = 0; i < sorted.size(); i++) {
		for (int j = i + 1; j < sorted.size(); j++) {
			if (sorted[j].begin > sorted[i].begin) {
				SWAP(sorted.write[i], sorted.write[j]);
			}
		}
	}
	String out = p_text;
	for (const SourceEdit &e : sorted) {
		out = out.substr(0, e.begin) + e.replacement + out.substr(e.end);
	}
	return out;
}

// The text after the quick fix whose title begins with p_title, for the first problem of p_code (the empty string when there is none).
static String fixed(const String &p_path, const String &p_text, const Ref<ProjectIndex> &p_index, const String &p_code, const String &p_title, int p_nth = 0) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	const Vector<LangDiagnostic> problems = find(doc, p_index);
	const Ref<ProjectIndexSnapshot> snapshot = p_index.is_valid() ? p_index->get_snapshot() : Ref<ProjectIndexSnapshot>();
	int seen = 0;
	for (const LangDiagnostic &d : problems) {
		if (d.code != p_code) {
			continue;
		}
		if (seen++ != p_nth) {
			continue;
		}
		for (const LangQuickFix &f : lang_quick_fixes(**doc, snapshot.ptr(), d)) {
			if (f.title.begins_with(p_title)) {
				return apply_edits(p_text, f.edits);
			}
		}
		return "<no fix titled " + p_title + ">";
	}
	return "<no problem " + p_code + ">";
}

static String fix_titles(const String &p_path, const String &p_text, const Ref<ProjectIndex> &p_index, const String &p_code) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	const Ref<ProjectIndexSnapshot> snapshot = p_index.is_valid() ? p_index->get_snapshot() : Ref<ProjectIndexSnapshot>();
	for (const LangDiagnostic &d : find(doc, p_index)) {
		if (d.code == p_code) {
			String out;
			for (const LangQuickFix &f : lang_quick_fixes(**doc, snapshot.ptr(), d)) {
				out += f.title + "|";
			}
			return out;
		}
	}
	return "<no problem " + p_code + ">";
}

TEST_CASE("[HtmlUI][EditorTools][Problems] properties: a typo, an unsupported property, a vendor prefix, a missing -godot- prefix and a bad value are told apart") {
	const String css =
			".a {\n"
			"\tcolour: red;\n"
			"\twdith: 1px;\n"
			"\tshape-margin: 0px;\n"
			"\t-moz-user-select: none;\n"
			"\tstylebox: none;\n"
			"\tmargin: 1pxx;\n"
			"\tcolor: red;\n"
			"}\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://a.css", css);
	const Vector<LangDiagnostic> problems = find(doc, Ref<ProjectIndex>());
	const String text = describe(doc, problems);
	CHECK(text.contains("warning css.unknown-property@'colour'"));
	CHECK(text.contains("warning css.unknown-property@'wdith'"));
	CHECK(text.contains("warning css.unsupported-property@'shape-margin'"));
	CHECK(text.contains("warning css.unknown-property@'-moz-user-select'"));
	CHECK(text.contains("warning css.unknown-property@'stylebox'"));
	CHECK(text.contains("warning css.invalid-value@'1pxx'"));
	CHECK_FALSE(text.contains("@'color'"));
	for (const LangDiagnostic &d : problems) {
		if (d.property == "colour") {
			CHECK(d.message.contains("Did you mean 'color'?"));
		}
		if (d.property == "shape-margin") {
			CHECK(d.message.contains("not supported yet"));
		}
		if (d.property == "stylebox") {
			CHECK(d.message.contains("-godot-stylebox"));
		}
		CHECK(d.scope.is_valid()); // Every one of these is about a whole declaration.
	}
}

TEST_CASE("[HtmlUI][EditorTools][Problems] properties: the fixes change the name, add the prefix, remove the line, and the problem is gone after each") {
	const String css = ".a {\n\tcolour: red;\n\tstylebox: none;\n\tmargin: 1pxx;\n\t-moz-user-select: none;\n\tshape-margin: 0px;\n}\n";
	const Ref<ProjectIndex> none;
	CHECK_EQ(fix_titles("res://a.css", css, none, "css.unknown-property").get_slice("|", 0), String("Change to 'color'"));
	CHECK_EQ(fixed("res://a.css", css, none, "css.unknown-property", "Change to 'color'"), String(".a {\n\tcolor: red;\n\tstylebox: none;\n\tmargin: 1pxx;\n\t-moz-user-select: none;\n\tshape-margin: 0px;\n}\n"));
	CHECK_EQ(fixed("res://a.css", css, none, "css.unknown-property", "Add the -godot- prefix", 1), String(".a {\n\tcolour: red;\n\t-godot-stylebox: none;\n\tmargin: 1pxx;\n\t-moz-user-select: none;\n\tshape-margin: 0px;\n}\n"));
	CHECK_EQ(fixed("res://a.css", css, none, "css.unknown-property", "Use 'user-select'", 2), String(".a {\n\tcolour: red;\n\tstylebox: none;\n\tmargin: 1pxx;\n\tuser-select: none;\n\tshape-margin: 0px;\n}\n"));
	CHECK_EQ(fixed("res://a.css", css, none, "css.invalid-value", "Remove the declaration"), String(".a {\n\tcolour: red;\n\tstylebox: none;\n\t-moz-user-select: none;\n\tshape-margin: 0px;\n}\n"));
	CHECK_EQ(fixed("res://a.css", css, none, "css.unsupported-property", "Remove the declaration"), String(".a {\n\tcolour: red;\n\tstylebox: none;\n\tmargin: 1pxx;\n\t-moz-user-select: none;\n}\n"));
	// Declarations on one line are taken out alone.
	CHECK_EQ(fixed("res://b.css", ".a { colour: red; margin: 0 }", none, "css.unknown-property", "Remove the declaration"), String(".a { margin: 0 }"));
	// And in a style attribute.
	CHECK_EQ(fixed("res://p.html", "<p style=\"colour: red; margin: 0\">x</p>", none, "css.unknown-property", "Change to 'color'"), String("<p style=\"color: red; margin: 0\">x</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] names: a class, id, variable, keyframes, handler, component and slot nothing declares are reported, and what script or fallback explains is not") {
	Vector<Pair<String, String>> files;
	files.push_back(file("res://style.css", ".card { color: var(--brand); }\n:root { --brand: red; }\n@keyframes spin { from { opacity: 0 } to { opacity: 1 } }\n"));
	files.push_back(file("res://hooks.gd", "func _go():\n\tpass\nfunc _setup():\n\tadd_class(\"scripted\")\n\tset_custom_property(\"--from-script\", 1)\n\tregister_component(\"made-in-code\")\n"));
	files.push_back(file("res://components/known-card.html", "<div class=\"card\"><slot name=\"body\"></slot></div>"));
	const Ref<ProjectIndex> index = make_index(files);
	const String page =
			"<div class=\"card cardd scripted\" id=\"main\" on:click=\"_go\">\n"
			"<label for=\"nobody\">a</label><a href=\"#main\">b</a>\n"
			"<p class=\"card\" on:click=\"_gone\" on:hover=\"queue_free\">c</p>\n"
			"<my-card></my-card><known-card><span slot=\"body\"></span><span slot=\"foot\"></span></known-card><made-in-code></made-in-code><godot-slot></godot-slot>\n"
			"<div style=\"color: var(--missing); background: var(--missing2, red); fill: var(--theme-Button-font_color); stroke: var(--from-script); animation: spin 1s, nope 2s\"></div>\n"
			"</div>\n";
	const String text = problems_of("res://page.html", page, index);
	CHECK(text.contains("information html.unknown-class@'cardd'"));
	CHECK_FALSE(text.contains("@'scripted'"));
	CHECK(text.contains("warning html.unknown-id@'nobody'"));
	CHECK_FALSE(text.contains("@'main'"));
	CHECK(text.contains("warning html.unknown-handler@'_gone'"));
	CHECK_FALSE(text.contains("@'_go'"));
	CHECK_FALSE(text.contains("@'queue_free'"));
	CHECK(text.contains("warning html.unknown-component@'my-card'"));
	CHECK_FALSE(text.contains("@'known-card'"));
	CHECK_FALSE(text.contains("@'made-in-code'"));
	CHECK_FALSE(text.contains("@'godot-slot'"));
	CHECK(text.contains("information html.unknown-slot@'foot'"));
	CHECK_FALSE(text.contains("@'body'"));
	CHECK(text.contains("warning css.unknown-variable@'--missing'"));
	CHECK_FALSE(text.contains("@'--missing2'"));
	CHECK_FALSE(text.contains("--theme-"));
	CHECK_FALSE(text.contains("--from-script"));
	CHECK(text.contains("warning css.unknown-keyframes@'nope'"));
	CHECK_FALSE(text.contains("@'spin'"));
	// Without the project's index nothing is called unknown: a half-read project would report every name.
	CHECK_FALSE(problems_of("res://page.html", page, Ref<ProjectIndex>()).contains("unknown-"));
	// The options turn the project checks off.
	LangProblemOptions off;
	off.unknown_names = false;
	const Ref<LangDocument> doc = LangDocument::analyse("res://page.html", page);
	CHECK_FALSE(describe(doc, find(doc, index, off)).contains("unknown-"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] handlers called on something: an autoload's method is known from its script, an engine method is trusted, a typo is not") {
	ProjectSettings::AutoloadInfo info;
	info.name = "TestGm";
	info.path = "res://gm.gd";
	info.is_singleton = true;
	ProjectSettings::get_singleton()->add_autoload(info);
	Vector<Pair<String, String>> files;
	files.push_back(file("res://gm.gd", "extends Node\nfunc load_scene(s):\n\tpass\n"));
	const Ref<ProjectIndex> index = make_index(files);
	const String page =
			"<a on:click=\"TestGm.load_scene(TestGm.scenes['game'])\">a</a>\n"
			"<a on:click=\"get_tree().quit()\">b</a><a on:click=\"items.clear()\">c</a><a on:click=\"%Menu.show()\">d</a>\n"
			"<a on:click=\"TestGm.lod_scene()\">e</a>\n";
	const String text = problems_of("res://page.html", page, index);
	CHECK_FALSE(text.contains("@'load_scene'"));
	CHECK_FALSE(text.contains("@'quit'"));
	CHECK_FALSE(text.contains("@'clear'"));
	CHECK_FALSE(text.contains("@'show'"));
	CHECK_FALSE(text.contains("@'TestGm'"));
	CHECK(text.contains("warning html.unknown-handler@'lod_scene'"));
	ProjectSettings::get_singleton()->remove_autoload("TestGm");
}

TEST_CASE("[HtmlUI][EditorTools][Problems] names: a rule in the file itself declares for the buffer, whatever the saved copy of the file says") {
	// The index holds the saved page, which has .old; the buffer being typed has .fresh in its own <style>.
	const Ref<ProjectIndex> index = make_index({ file("res://page.html", "<style>.old { color: red }</style><p class=\"old\"></p>") });
	const String typed = "<style>.fresh { color: red }</style><p class=\"fresh\"></p><p class=\"old\"></p>";
	const String text = problems_of("res://page.html", typed, index);
	CHECK_FALSE(text.contains("@'fresh'"));
	CHECK(text.contains("information html.unknown-class@'old'"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] unused rules: a class or id nothing in the project uses, judged over the whole project and the scripts") {
	Vector<Pair<String, String>> files;
	files.push_back(file("res://page.html", "<p class=\"used\" id=\"here\">x</p><i class=\"other\"></i>"));
	files.push_back(file("res://hooks.gd", "func _go():\n\tquery_selector(\".queried\")\n"));
	const Ref<ProjectIndex> index = make_index(files);
	const String css =
			".used { color: red }\n"
			".gone { color: red }\n"
			".gone:hover, .gone2 > b { color: red }\n"
			".used, .gone3 { color: red }\n"
			".used .gone4 { color: red }\n"
			"#here { color: red }\n"
			"#nope { color: red }\n"
			".queried { color: red }\n"
			"p:not(.gone5) { color: red }\n"
			"b { color: red }\n"
			".other { color: red }\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://style.css", css);
	const String text = describe(doc, find(doc, index));
	CHECK(text.contains("hint css.unused-rule@'.gone'\n"));
	CHECK(text.contains("hint css.unused-rule@'.gone:hover, .gone2 > b'"));
	CHECK(text.contains("hint css.unused-rule@'.used .gone4'"));
	CHECK(text.contains("hint css.unused-rule@'#nope'"));
	CHECK_FALSE(text.contains("@'.used'"));
	CHECK_FALSE(text.contains("@'.used, .gone3'")); // One entry is used: the rule can match.
	CHECK_FALSE(text.contains("@'#here'"));
	CHECK_FALSE(text.contains("@'.queried'")); // A script names it.
	CHECK_FALSE(text.contains("gone5"));
	CHECK_FALSE(text.contains("@'b'"));
	CHECK_FALSE(text.contains("@'.other'"));
	CHECK_EQ(fixed("res://style.css", css, index, "css.unused-rule", "Remove the unused rule"), css.replace(".gone { color: red }\n", ""));
	LangProblemOptions off;
	off.unused_rules = false;
	CHECK_FALSE(describe(doc, find(doc, index, off)).contains("unused-rule"));
	CHECK_FALSE(describe(doc, find(doc, Ref<ProjectIndex>())).contains("unused-rule"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] a class a page sets from script is told from a typo: the strings of the project's scripts are read") {
	const String css = ".toggled { color: red }\n.dead { color: red }\n";
	const Ref<ProjectIndex> without = make_index({ file("res://s.css", css), file("res://a.gd", "func _x():\n\tpass\n") });
	CHECK(problems_of("res://s.css", css, without).contains("unused-rule@'.toggled'"));
	const Ref<ProjectIndex> with = make_index({ file("res://s.css", css), file("res://a.gd", "func _x():\n\tnode.class_list.add(\"toggled shown\") # \"dead\"\n") });
	const String text = problems_of("res://s.css", css, with);
	CHECK_FALSE(text.contains("@'.toggled'"));
	CHECK(text.contains("unused-rule@'.dead'")); // A comment is not a string.
}

TEST_CASE("[HtmlUI][EditorTools][Problems] duplicates: the same value twice warns, a later value that wins is a hint") {
	const String css = "a {\n\tcolor: red;\n\tcolor: blue;\n\tmargin: 0;\n\tmargin: 0;\n\tpadding: 1px;\n}\n";
	const String text = problems_of("res://a.css", css);
	CHECK(text.contains("hint css.duplicate-property@'color'"));
	CHECK(text.contains("warning css.duplicate-property@'margin'"));
	CHECK_FALSE(text.contains("padding"));
	CHECK_EQ(fixed("res://a.css", css, Ref<ProjectIndex>(), "css.duplicate-property", "Remove the overridden declaration"), String("a {\n\tcolor: blue;\n\tmargin: 0;\n\tmargin: 0;\n\tpadding: 1px;\n}\n"));
	LangProblemOptions off;
	off.duplicate_properties = false;
	const Ref<LangDocument> doc = LangDocument::analyse("res://a.css", css);
	CHECK_FALSE(describe(doc, find(doc, Ref<ProjectIndex>(), off)).contains("duplicate"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] the parsers' own findings come with their severity: errors for what cannot be read, warnings for what is ignored") {
	const String html = "<div class=\"a\" class=\"b\" bind:txt=\"x\" on:click=\"\">\n<p>one\n</span>\n<!-- open";
	const String text = problems_of("res://p.html", html);
	CHECK(text.contains("warning html.duplicate-attribute@'class'"));
	CHECK(text.contains("warning html.unknown-binding@'bind:txt'"));
	CHECK(text.contains("warning html.empty-handler@'on:click=\"\"'"));
	CHECK(text.contains("warning html.unclosed-tag@'div'"));
	CHECK(text.contains("warning html.unexpected-end-tag@'</span>'"));
	CHECK(text.contains("error html.unterminated-comment@'<!--'"));
	CHECK(problems_of("res://a.css", ".a { color: red; } /* open").contains("error css.unclosed-comment"));
	CHECK(problems_of("res://a.css", ".a[ { color: red; }").contains("error css."));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] a comment turns codes off for the file, never an error") {
	const String css = ".a { colour: red; }\n.b { colour: red; } /* open";
	CHECK(problems_of("res://a.css", css).contains("css.unknown-property"));
	const String quiet = "/* html-ui-ignore: css.unknown-property */\n" + css;
	const String text = problems_of("res://a.css", quiet);
	CHECK_FALSE(text.contains("css.unknown-property"));
	CHECK(text.contains("error css.unclosed-comment")); // An error stays.
	CHECK_FALSE(problems_of("res://a.css", "/* html-ui-ignore: all */\n.a { colour: red; }").contains("unknown-property"));
	CHECK_FALSE(problems_of("res://p.html", "<!-- html-ui-ignore: css.unknown-property, css.unused-rule -->\n<p style=\"colour: red\">x</p>").contains("unknown-property"));
	CHECK_EQ(lang_get_ignored_codes(**LangDocument::analyse("res://a.css", "/* html-ui-ignore: css.unused-rule css.invalid-value */")).size(), 2);
	// The quick fix writes that comment, and with it the problem is gone.
	const String suppressed = fixed("res://a.css", ".a { colour: red; }\n", Ref<ProjectIndex>(), "css.unknown-property", "Ignore 'css.unknown-property'");
	CHECK_EQ(suppressed, String("/* html-ui-ignore: css.unknown-property */\n.a { colour: red; }\n"));
	CHECK_FALSE(problems_of("res://a.css", suppressed).contains("unknown-property"));
	CHECK_EQ(fixed("res://p.html", "<!DOCTYPE html>\n<p style=\"colour: red\">x</p>", Ref<ProjectIndex>(), "css.unknown-property", "Ignore 'css.unknown-property'"), String("<!DOCTYPE html>\n<!-- html-ui-ignore: css.unknown-property -->\n<p style=\"colour: red\">x</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] fixes for a variable nothing declares: a close name, or the variable added to :root where the file has one") {
	const Ref<ProjectIndex> index = make_index({ file("res://v.css", ":root { --brand-colour: red; }\n") });
	const Ref<ProjectIndex> empty = make_index(Vector<Pair<String, String>>());
	const String page = "<p style=\"color: var(--brand-color)\">x</p>";
	CHECK_EQ(fix_titles("res://p.html", page, index, "css.unknown-variable"), String("Change to '--brand-colour'|Declare '--brand-color' in :root|Ignore 'css.unknown-variable' in this file|"));
	CHECK_EQ(fixed("res://p.html", page, index, "css.unknown-variable", "Change to"), String("<p style=\"color: var(--brand-colour)\">x</p>"));
	// A .css file with a :root block on lines of its own: a line is added, level with the others.
	const String multi = ":root {\n\t--a: 1px;\n}\n.b { margin: var(--gap); }\n";
	CHECK_EQ(fixed("res://v.css", multi, empty, "css.unknown-variable", "Declare"), String(":root {\n\t--a: 1px;\n\t--gap: ;\n}\n.b { margin: var(--gap); }\n"));
	// A one line block: inside it.
	CHECK_EQ(fixed("res://v.css", ":root { --a: 1px; }\n.b { margin: var(--gap); }\n", empty, "css.unknown-variable", "Declare"), String(":root { --a: 1px;  --gap: ; }\n.b { margin: var(--gap); }\n"));
	// No :root: one is made at the end of a .css file, in the <style> of a page, or in a <style> the page gets after <head>.
	CHECK_EQ(fixed("res://v.css", ".b { margin: var(--gap); }\n", empty, "css.unknown-variable", "Declare"), String(".b { margin: var(--gap); }\n\n:root {\n\t--gap: ;\n}\n"));
	CHECK_EQ(fixed("res://p.html", "<style>\n.b { margin: var(--gap); }\n</style>\n<p class=\"b\"></p>", empty, "css.unknown-variable", "Declare"), String("<style>\n.b { margin: var(--gap); }\n:root {\n\t--gap: ;\n}\n</style>\n<p class=\"b\"></p>"));
	CHECK_EQ(fixed("res://p.html", "<html><head></head><body><p style=\"margin: var(--gap)\"></p></body></html>", empty, "css.unknown-variable", "Declare"), String("<html><head>\n<style>\n:root {\n\t--gap: ;\n}\n</style></head><body><p style=\"margin: var(--gap)\"></p></body></html>"));
	CHECK_EQ(fixed("res://p.html", "<p style=\"margin: var(--gap)\"></p>", empty, "css.unknown-variable", "Declare"), String("<style>\n:root {\n\t--gap: ;\n}\n</style>\n<p style=\"margin: var(--gap)\"></p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] fixes for a class or id nothing declares: a close name, or the rule made in the file") {
	const Ref<ProjectIndex> index = make_index({ file("res://s.css", ".button { color: red }\n.title { color: red }\n#header { color: red }\n") });
	const String page = "<h1 id=\"header\" class=\"buton\">x</h1>\n<label for=\"headr\"></label>";
	CHECK_EQ(fix_titles("res://p.html", page, index, "html.unknown-class"), String("Change to '.button'|Create the rule '.buton'|Ignore 'html.unknown-class' in this file|"));
	CHECK_EQ(fixed("res://p.html", page, index, "html.unknown-class", "Change to"), String("<h1 id=\"header\" class=\"button\">x</h1>\n<label for=\"headr\"></label>"));
	CHECK_EQ(fixed("res://p.html", page, index, "html.unknown-class", "Create the rule"), String("<style>\n.buton {\n\t\n}\n</style>\n<h1 id=\"header\" class=\"buton\">x</h1>\n<label for=\"headr\"></label>"));
	CHECK_EQ(fixed("res://p.html", page, index, "html.unknown-id", "Change to '#header'"), String("<h1 id=\"header\" class=\"buton\">x</h1>\n<label for=\"header\"></label>"));
	const String styled = "<style>\n\t.title { color: red }\n</style>\n<p class=\"titel\"></p>";
	CHECK_EQ(fixed("res://p.html", styled, index, "html.unknown-class", "Create the rule"), String("<style>\n\t.title { color: red }\n.titel {\n\t\n}\n</style>\n<p class=\"titel\"></p>"));
	CHECK_EQ(fixed("res://p.html", styled, index, "html.unknown-class", "Change to"), String("<style>\n\t.title { color: red }\n</style>\n<p class=\"title\"></p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Problems] fixes: handlers, keyframes, components, bindings, and the tags and attributes the markup got wrong") {
	const Ref<ProjectIndex> index = make_index({ file("res://a.gd", "func _on_pick():\n\tpass\n"), file("res://k.css", "@keyframes spin { from { opacity: 0 } to { opacity: 1 } }\n"), file("res://components/inventory-slot.html", "<b></b>") });
	CHECK_EQ(fixed("res://p.html", "<a on:click=\"_on_pik\">x</a>", index, "html.unknown-handler", "Change to '_on_pick'"), String("<a on:click=\"_on_pick\">x</a>"));
	CHECK_EQ(fixed("res://p.html", "<a style=\"animation: spim 1s\">x</a>", index, "css.unknown-keyframes", "Change to 'spin'"), String("<a style=\"animation: spin 1s\">x</a>"));
	CHECK(fixed("res://p.html", "<a style=\"animation: wobble 1s\">x</a>", index, "css.unknown-keyframes", "Create @keyframes").contains("@keyframes wobble {"));
	CHECK_EQ(fixed("res://p.html", "<inventory-slt></inventory-slt>", index, "html.unknown-component", "Change to '<inventory-slot'"), String("<inventory-slot></inventory-slt>"));
	CHECK_EQ(fixed("res://p.html", "<p bind:txt=\"x\">a</p>", index, "html.unknown-binding", "Change to 'bind:text'"), String("<p bind:text=\"x\">a</p>"));
	CHECK_EQ(fixed("res://p.html", "<p bind:clas.active=\"x\">a</p>", index, "html.unknown-binding", "Change to 'bind:class'"), String("<p bind:class.active=\"x\">a</p>"));
	CHECK_EQ(fixed("res://p.html", "<p class=\"a\" id=\"x\" class=\"b\">a</p>", index, "html.duplicate-attribute", "Remove"), String("<p class=\"a\" id=\"x\">a</p>"));
	CHECK_EQ(fixed("res://p.html", "<p on:click=\"\" id=\"x\">a</p>", index, "html.empty-handler", "Remove"), String("<p id=\"x\">a</p>"));
	CHECK_EQ(fixed("res://p.html", "<div>\n<p>a</p>\n</span>\n</div>", index, "html.unexpected-end-tag", "Remove"), String("<div>\n<p>a</p>\n</div>"));
	CHECK_EQ(fixed("res://p.html", "<section>\n\t<div>\n\t\t<p>a</p>\n", index, "html.unclosed-tag", "Add '</div>'", 1), String("<section>\n\t<div>\n\t\t<p>a</p>\n\t</div>\n"));
	CHECK_EQ(fixed("res://p.html", "<ul><li>a</li><b>x</ul>", index, "html.unclosed-tag", "Add '</b>'"), String("<ul><li>a</li><b>x</b></ul>"));
	CHECK_EQ(fixed("res://a.css", ".a { color: red; } /* open", index, "css.unclosed-comment", "Close the comment"), String(".a { color: red; } /* open\n*/"));
	CHECK_EQ(fixed("res://p.html", "<p>a</p>\n<!-- open", index, "html.unterminated-comment", "Close the comment"), String("<p>a</p>\n<!-- open\n-->"));
}

// ---- Cost ----

static String big_page(int p_lines) {
	String page = "<style>\n.card { color: red; background: var(--bg); }\n:root { --bg: #223; }\n</style>\n<div class=\"card\">\n";
	for (int i = 0; i < p_lines; i++) {
		switch (i % 6) {
			case 0:
				page += vformat("\t<p class=\"card item-%d\" id=\"n%d\" style=\"colour: red\">Row %d</p>\n", i % 40, i, i);
				break;
			case 1:
				page += vformat("\t<label for=\"n%d\" bind:text=\"rows[%d].name\">x</label>\n", i - 1, i);
				break;
			case 2:
				page += "\t<button on:click=\"_missing\" class=\"card\">go</button>\n";
				break;
			case 3:
				page += "\t<span style=\"color: var(--bg); margin: var(--gap)\">x</span>\n";
				break;
			default:
				page += "\t<i>filler</i>\n";
				break;
		}
	}
	return page + "</div>\n";
}

TEST_CASE("[HtmlUI][EditorTools][Problems] cost: the problems of a 3000 line page, with a project index of 400 files") {
	Vector<Pair<String, String>> files;
	for (int i = 0; i < 400; i++) {
		files.push_back(file(vformat("res://f%d.css", i), vformat(".c%d { color: red } .d%d:hover { margin: 0 } #i%d { color: blue }\n", i, i, i)));
	}
	files.push_back(file("res://s.gd", "func a():\n\tadd_class(\"x\")\n"));
	const Ref<ProjectIndex> index = make_index(files);
	const String page = big_page(3000);
	const Ref<LangDocument> doc = LangDocument::analyse("res://big.html", page);
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangDiagnostic> problems = lang_find_problems(**doc, snapshot.ptr());
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangDiagnostic> again = lang_find_problems(**doc, snapshot.ptr());
	const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	// The fixes of every problem on one line, as Alt+Enter asks for them.
	int fixes = 0;
	for (int i = 0; i < 50; i++) {
		fixes += lang_quick_fixes(**doc, snapshot.ptr(), problems[(i * 37) % problems.size()]).size();
	}
	const uint64_t t3 = OS::get_singleton()->get_ticks_usec();
	print_line(vformat("[problems perf] %d lines, %d problems: first run (builds the scripts' words) %.1f ms, second %.1f ms; 50 quick fix sets %.1f ms", doc->get_lines().get_line_count(), problems.size(), (t1 - t0) / 1000.0, (t2 - t1) / 1000.0, (t3 - t2) / 1000.0));
	CHECK_GT(problems.size(), 1000);
	CHECK_EQ(again.size(), problems.size());
	CHECK_GT(fixes, 50);
	// Loose limits: a slip into something quadratic, not a slow machine. The work is on a worker thread in the editor. A sanitizer build
	// is 5 to 20 times slower (the second run took 452 ms under ThreadSanitizer, CI run 51337748500): the limits grow with it, and a
	// quadratic slip on 3,000 lines is still far over them.
#if defined(ASAN_ENABLED) || defined(TSAN_ENABLED) || defined(MSAN_ENABLED)
	constexpr double limit_ms = 400.0 * 20.0;
#else
	constexpr double limit_ms = 400.0;
#endif
	CHECK_LT((t2 - t1) / 1000.0, limit_ms);
	CHECK_LT((t3 - t2) / 1000.0, limit_ms);
}

// ---- The editor, through real keys ----

static void send_key_event(Key p_key, char32_t p_unicode = 0, bool p_alt = false) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode(p_key);
	event->set_physical_keycode(p_key);
	event->set_unicode(p_unicode);
	event->set_alt_pressed(p_alt);
	event->set_pressed(true);
	((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(event);
	MessageQueue::get_singleton()->flush();
}

static void send_text(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		send_key_event((Key)p_text[i], p_text[i]);
	}
}

static CodeEdit *make_focused_edit(const String &p_path, const String &p_text, const Ref<ProjectIndex> &p_index = Ref<ProjectIndex>()) {
	CodeEdit *edit = memnew(CodeEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_size(Size2(900, 400));
	edit->set_auto_brace_completion_enabled(true);
	edit->set_auto_indent_enabled(true);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	edit->grab_focus();
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	REQUIRE(problems);
	if (p_index.is_valid()) {
		problems->set_project_index(p_index);
	}
	return edit;
}

// Lets the background analysis and the problems that follow it arrive.
static void settle(CodeEdit *p_edit) {
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(p_edit);
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(p_edit);
	// Up to 30 s by the clock: a sanitizer build analyses a 3,000 line page for several seconds.
	const uint64_t give_up = OS::get_singleton()->get_ticks_msec() + 30000;
	while (!(editor->is_document_current() && problems->is_ready()) && OS::get_singleton()->get_ticks_msec() < give_up) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(editor->is_document_current());
	REQUIRE(problems->is_ready());
	p_edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
}

static void close_edit(CodeEdit *p_edit) {
	SceneTree::get_singleton()->get_root()->remove_child(p_edit);
	memdelete(p_edit);
}

static int count_of(HtmlCodeProblems *p_problems, const String &p_code) {
	int n = 0;
	for (int i = 0; i < p_problems->get_problem_count(); i++) {
		n += p_problems->get_problem(i).code == p_code ? 1 : 0;
	}
	return n;
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] typing a typo: the underline appears under it, the tooltip says what is wrong, Alt+Enter changes it") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\t\n}\n");
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	CHECK_EQ(problems->get_problem_count(), 0);
	edit->set_caret_line(1);
	edit->set_caret_column(1);
	send_text("colour: red;");
	settle(edit);
	CHECK_EQ(edit->get_text(), String(".a {\n\tcolour: red;\n}\n"));
	REQUIRE_EQ(problems->get_problem_count(), 1);
	CHECK_EQ(problems->get_problem(0).code, String("css.unknown-property"));
	CHECK_EQ(problems->get_problem_position(0), Point2i(1, 1));
	// The caret is at the end of the line, which is where the underline is not: it is drawn, level with the word.
	const Rect2 rect = problems->get_problem_rect(0);
	CHECK_GT(rect.size.x, 20);
	// It starts at the word, not at the tab before it and not further in: the glyph's rect is that of column 1 or, where the engine
	// answers one glyph early (TextEdit::get_rect_at_line_column()), of column 2.
	const float word_x = edit->get_rect_at_line_column(1, 2).position.x;
	const float tab_x = edit->get_rect_at_line_column(1, 0).position.x;
	CHECK_GT(rect.position.x, tab_x + 4);
	CHECK_LT(rect.position.x, word_x + 2);
	CHECK_GT(rect.position.x + rect.size.x, word_x + 40); // Six letters wide.
	CHECK(problems->get_problem_tooltip(0).contains("Did you mean 'color'?"));
	CHECK(problems->get_problem_tooltip(0).contains("Alt+Enter"));

	// The mouse over the word: the editor's tooltip is the message.
	Ref<InputEventMouseMotion> motion;
	motion.instantiate();
	motion->set_position(rect.position + Vector2(rect.size.x / 2, rect.size.y / 2));
	motion->set_global_position(motion->get_position());
	edit->get_viewport()->push_input(motion);
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_tooltip_text().contains("Did you mean 'color'?"));
	motion.instantiate();
	motion->set_position(Vector2(edit->get_size().x - 30, 300));
	edit->get_viewport()->push_input(motion);
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_tooltip_text().is_empty());

	// Alt+Enter on the word: the menu names the problem and offers its fixes; the first is what Enter takes.
	edit->set_caret_column(4);
	send_key_event(Key::ENTER, 0, true);
	PopupMenu *menu = problems->get_quick_fix_menu();
	REQUIRE(menu);
	CHECK(menu->is_visible());
	CHECK_EQ(menu->get_item_count(), 4); // The problem's line, Change to 'color', Remove the declaration, Ignore.
	CHECK(menu->is_item_separator(0));
	CHECK_EQ(menu->get_item_text(1), String("Change to 'color'"));
	CHECK_EQ(menu->get_item_text(2), String("Remove the declaration"));
	CHECK(menu->get_item_text(3).begins_with("Ignore"));
	send_key_event(Key::ENTER);
	CHECK_EQ(edit->get_text(), String(".a {\n\tcolor: red;\n}\n"));
	CHECK_FALSE(menu->is_visible());
	// One undo puts it back.
	edit->undo();
	CHECK_EQ(edit->get_text(), String(".a {\n\tcolour: red;\n}\n"));
	settle(edit);
	CHECK_EQ(problems->get_problem_count(), 1);
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] Alt+Enter where nothing is wrong does nothing, and where two things are lists both") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\tcolor: red;\n\tcolor: blue;\n\tmargin: 1pxx;\n}\n");
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	REQUIRE_EQ(problems->get_problem_count(), 2);
	edit->set_caret_line(4);
	edit->set_caret_column(0);
	send_key_event(Key::ENTER, 0, true);
	const bool menu_open = problems->get_quick_fix_menu() && problems->get_quick_fix_menu()->is_visible();
	CHECK_FALSE(menu_open);
	CHECK_EQ(edit->get_text(), String(".a {\n\tcolor: red;\n\tcolor: blue;\n\tmargin: 1pxx;\n}\n"));
	// On the repeated property.
	edit->set_caret_line(1);
	edit->set_caret_column(3);
	send_key_event(Key::ENTER, 0, true);
	PopupMenu *menu = problems->get_quick_fix_menu();
	REQUIRE(menu);
	CHECK(menu->is_visible());
	CHECK_EQ(menu->get_item_text(1), String("Remove the overridden declaration"));
	// Down to the last (ignore) and choose it: the comment lands at the top of the file and the hint is gone.
	send_key_event(Key::DOWN);
	send_key_event(Key::ENTER);
	CHECK(edit->get_text().begins_with("/* html-ui-ignore: css.duplicate-property */\n.a {"));
	settle(edit);
	CHECK_EQ(count_of(problems, "css.duplicate-property"), 0);
	CHECK_EQ(count_of(problems, "css.invalid-value"), 1);
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] names against the project: an unknown class is underlined, and typed away once the rule exists") {
	const Ref<ProjectIndex> index = make_index({ file("res://style.css", ".card { color: red }\n") });
	CodeEdit *edit = make_focused_edit("res://page.html", "<p class=\"card\">a</p>\n<p class=\"cardd\">b</p>\n", index);
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	REQUIRE_EQ(problems->get_problem_count(), 1);
	CHECK_EQ(problems->get_problem(0).code, String("html.unknown-class"));
	CHECK_EQ(problems->get_problem_position(0), Point2i(1, 10));
	CHECK_EQ(problems->get_problem_count_of(SEVERITY_INFORMATION), 1);
	// Alt+Enter, the first fix: the near name.
	edit->set_caret_line(1);
	edit->set_caret_column(11);
	send_key_event(Key::ENTER, 0, true);
	REQUIRE(problems->get_quick_fix_menu()->is_visible());
	CHECK_EQ(problems->get_quick_fix_menu()->get_item_text(1), String("Change to '.card'"));
	send_key_event(Key::ENTER);
	CHECK_EQ(edit->get_text(), String("<p class=\"card\">a</p>\n<p class=\"card\">b</p>\n"));
	settle(edit);
	CHECK_EQ(problems->get_problem_count(), 0);
	const bool badge_shown = problems->get_badge() && problems->get_badge()->is_visible();
	CHECK_FALSE(badge_shown);
	// The index changes under the page (a rule is deleted): the problem comes back without a keystroke.
	index->update_file("res://style.css", ".other { color: red }\n");
	problems->set_project_index(index);
	settle(edit);
	CHECK_EQ(count_of(problems, "html.unknown-class"), 2);
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] the list: counts on the badge, a row per problem, a double click goes to it") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\tcolour: red;\n\tmargin: 1pxx;\n}\n.b { color: red; color: blue }\n");
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	REQUIRE_EQ(problems->get_problem_count(), 3);
	Button *badge = problems->get_badge();
	REQUIRE(badge);
	CHECK(badge->is_visible());
	CHECK_EQ(badge->get_text(), String("2 warnings, 1 hint"));
	CHECK_FALSE(problems->is_list_visible());
	badge->emit_signal(SceneStringName(pressed));
	CHECK(problems->is_list_visible());
	Tree *list = problems->get_list();
	REQUIRE(list);
	REQUIRE_EQ(list->get_root()->get_child_count(), 3);
	CHECK_EQ(list->get_root()->get_child(0)->get_text(0), String("warning"));
	CHECK(list->get_root()->get_child(0)->get_text(1).contains("colour"));
	CHECK_EQ(list->get_root()->get_child(0)->get_text(2), String("2:2"));
	CHECK_EQ(list->get_root()->get_child(2)->get_text(0), String("hint"));
	list->set_selected(list->get_root()->get_child(1));
	list->emit_signal("item_activated");
	CHECK_EQ(edit->get_caret_line(), 2);
	CHECK_EQ(edit->get_caret_column(), 9);
	badge->emit_signal(SceneStringName(pressed));
	CHECK_FALSE(problems->is_list_visible());
	// Fixing the last problem leaves nothing to count.
	edit->set_text(".a { color: red }\n");
	settle(edit);
	CHECK_EQ(problems->get_problem_count(), 0);
	CHECK_FALSE(badge->is_visible());
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] the contrast warnings of the colours are listed and fixable beside the rest") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a { color: #888; background: #8a8a8a; colour: red }\n");
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	CHECK_EQ(count_of(problems, "css.low-contrast"), 1);
	CHECK_EQ(count_of(problems, "css.unknown-property"), 1);
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] while the new result is on its way the underlines follow their lines, and the line being typed in shows none") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\tcolour: red;\n\tcolor: red;\n\tmargin: 1pxx;\n}\n");
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	REQUIRE_EQ(problems->get_problem_count(), 2);
	const Rect2 typo = problems->get_problem_rect(0);
	const Rect2 value = problems->get_problem_rect(1);
	REQUIRE_GT(typo.size.x, 0);
	REQUIRE_GT(value.size.x, 0);
	// A character typed on the typo's line: until the result arrives that line has no underline, the other one keeps its. The result
	// comes from another thread, so the typing is repeated until a stale moment is caught; a document is stale until it arrives, and
	// never goes stale again by itself, so what is read after the stale check was true at the reads before it.
	edit->set_caret_line(1);
	edit->set_caret_column(12);
	bool caught = false;
	for (int i = 0; i < 60 && !caught; i++) {
		send_key_event((Key)'x', 'x');
		const bool typo_shown = problems->is_problem_shown(0);
		const bool value_shown = problems->is_problem_shown(1);
		const bool stale = !problems->owner_is_current();
		if (stale) {
			CHECK_FALSE(typo_shown);
			CHECK(value_shown);
			caught = true;
		}
		settle(edit);
	}
	CHECK(caught);
	edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
	CHECK_GT(problems->get_problem_rect(1).size.x, 0);
	// A line added above: the other underline moves down with its line at once, by one line.
	edit->set_caret_line(0);
	edit->set_caret_column(0);
	edit->insert_text("\n", 0, 0);
	edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
	const Rect2 moved = problems->get_problem_rect(1);
	CHECK_GT(moved.size.x, 0);
	CHECK_GT(moved.position.y, value.position.y + edit->get_line_height() / 2);
	settle(edit);
	CHECK_GT(problems->get_problem_rect(0).size.x, 0); // Back on the line when the result is there.
	CHECK_EQ(problems->get_problem_position(1), Point2i(4, 9));
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] cost: typing in a 3000 line page with problems costs the main thread what it did without them") {
	const String page = big_page(3000);
	Vector<Pair<String, String>> files;
	files.push_back(file("res://s.css", ".card { color: red }\n"));
	const Ref<ProjectIndex> index = make_index(files);
	CodeEdit *edit = make_focused_edit("res://big.html", page, index);
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	print_line(vformat("[problems perf] editor: %d problems in %d lines", problems->get_problem_count(), edit->get_line_count()));
	CHECK_GT(problems->get_problem_count(), 1000);
	// The same page with every one of those codes ignored by a comment: the same text to edit, highlight and lay out, and no problems to
	// find, underline or shift. It is typed into in the same loop, so what the machine is doing right now costs both alike.
	HashSet<String> seen;
	String codes;
	for (int i = 0; i < problems->get_problem_count(); i++) {
		const String code = problems->get_problem(i).code;
		if (!seen.has(code)) {
			seen.insert(code);
			codes += " " + code;
		}
	}
	CodeEdit *quiet = make_focused_edit("res://big2.html", "<!-- html-ui-ignore:" + codes + " -->\n" + page, index);
	settle(quiet);
	REQUIRE_LT(HtmlCodeProblems::get_for(quiet)->get_problem_count(), 10);
	CodeEdit *both[2] = { edit, quiet };
	for (CodeEdit *e : both) {
		e->set_caret_line(e == quiet ? 1501 : 1500);
		e->set_caret_column(2);
	}
	Vector<double> typing_ms[2];
	int sink = 0;
	for (int i = 0; i < 60; i++) {
		for (int which = 0; which < 2; which++) {
			CodeEdit *e = both[(i + which) % 2]; // Alternate which goes first.
			e->grab_focus();
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			send_key_event((Key)'x', 'x');
			e->queue_redraw();
			MessageQueue::get_singleton()->flush();
			sink += HtmlCodeProblems::get_for(e)->get_problem_count();
			typing_ms[e == quiet ? 1 : 0].push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
			OS::get_singleton()->delay_usec(6000);
		}
	}
	const double with_problems = TestHtmlUITiming::median(typing_ms[0]);
	const double without_problems = TestHtmlUITiming::median(typing_ms[1]);
	// Each keystroke with the problems against the one without them that was typed next to it in time: the machine's mood cancels out in
	// the ratio. The check runs on another thread and its result lands in whichever keystroke comes next, so the median wandered between
	// 0.8 and 2; typing that waits for the problems, or pays for each of the thousands of them, does so in every keystroke, so the
	// cheaper quarter of the pairs tells the two apart.
	Vector<double> ratios;
	for (int i = 0; i < typing_ms[0].size(); i++) {
		ratios.push_back(typing_ms[0][i] / typing_ms[1][i]);
	}
	ratios.sort();
	const double ratio = ratios[ratios.size() / 4];
	print_line(vformat("[problems perf] one typed character, main thread, median: %.2f ms with the problems running, %.2f ms without any; the pairs' ratios: lower quartile %.2f, median %.2f", with_problems, without_problems, ratio, ratios[ratios.size() / 2]));
	CHECK(sink > 0);
	CHECK_MESSAGE(ratio < 1.75, vformat("typing with %d problems costs %.2f times typing without them", problems->get_problem_count(), ratio));
	settle(edit);
	settle(quiet);
	close_edit(quiet);
	close_edit(edit);
}

// A misplaced @import (task 312): the parser drops it, the language service still sees the file it names and says why it is ignored.
TEST_CASE("[HtmlUI][EditorTools][Problems] a misplaced @import is a problem at its line, still a use of its file, and can be moved to the top") {
	const String css =
			"@charset \"utf-8\";\n"
			"@import \"a.css\";\n"
			".x { color: red; }\n"
			"@import url(\"b.css\");\n"
			"@import \"c.css\" layer(base);\n"
			".y { color: blue; }\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://main.css", css);
	const Vector<LangDiagnostic> problems = find(doc, Ref<ProjectIndex>());
	int misplaced = 0;
	for (const LangDiagnostic &d : problems) {
		if (d.code == "css.syntax" && d.message.begins_with("@import must come before")) {
			misplaced++;
			CHECK(d.severity == SEVERITY_ERROR);
			CHECK(doc->get_text_in(d.range) == "@import");
			CHECK(d.range.begin >= css.find(".x"));
		}
	}
	CHECK(misplaced == 2);
	// The files are still found: go to file, links, and the project index's uses.
	int paths = 0;
	for (const LangSymbol &sym : doc->get_symbols()) {
		if (sym.kind == SYMBOL_PATH && sym.role == ROLE_USAGE && (sym.name == "a.css" || sym.name == "b.css" || sym.name == "c.css")) {
			paths++;
			CHECK(doc->get_text_in(sym.range) == sym.name);
		}
	}
	CHECK(paths == 3);
	const LangSymbol *at_b = doc->get_symbol_at(css.find("b.css") + 1);
	REQUIRE(at_b != nullptr);
	CHECK(at_b->kind == SYMBOL_PATH);
	// The fix: out of where it is, after the leading @charset and @import rules, in the order they were written.
	CHECK(fixed("res://main.css", css, Ref<ProjectIndex>(), "css.syntax", "Move @import to the top", 0) ==
			"@charset \"utf-8\";\n"
			"@import \"a.css\";\n"
			"@import url(\"b.css\");\n"
			".x { color: red; }\n"
			"@import \"c.css\" layer(base);\n"
			".y { color: blue; }\n");
	// With no leading rule, the import goes to the very start, and in an HTML file's <style> it goes to the start of that sheet.
	CHECK(fixed("res://n.css", ".x { color: red; }\n@import \"m.css\";\n", Ref<ProjectIndex>(), "css.syntax", "Move @import to the top") == "@import \"m.css\";\n.x { color: red; }\n");
	const String html = "<html><head><style>\n  .x { color: red; }\n  @import \"m.css\";\n</style></head></html>";
	CHECK(fixed("res://p.html", html, Ref<ProjectIndex>(), "css.syntax", "Move @import to the top") == "<html><head><style>\n  @import \"m.css\";\n  .x { color: red; }\n</style></head></html>");
	// A well placed import has no problem, and the quick fix is not offered for other syntax errors.
	CHECK_FALSE(problems_of("res://ok.css", "@import \"a.css\";\n.x { color: red; }\n").contains("css.syntax"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Problems] what a Theme could not make of its style sheet is listed with the file's own problems, and goes when the sheet is fixed") {
	const String css = "Button { color: red; }\nPanel { background: conic-gradient(red, blue); }\n";
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(css);
	sheet->set_path("res://theme_problem_test.css");
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	REQUIRE(theme->get_stylesheet_warnings().size() >= 1);

	CodeEdit *edit = make_focused_edit("res://theme_problem_test.css", css);
	HtmlCodeProblems *problems = HtmlCodeProblems::get_for(edit);
	settle(edit);
	REQUIRE_EQ(count_of(problems, "css.theme-sheet"), 1);
	for (int i = 0; i < problems->get_problem_count(); i++) {
		if (problems->get_problem(i).code == "css.theme-sheet") {
			CHECK_EQ(problems->get_problem(i).severity, SEVERITY_WARNING);
			CHECK(problems->get_problem(i).message.contains("conic-gradient()"));
			CHECK_EQ(problems->get_problem_position(i).x, 1); // the second line, the rule's declaration
		}
	}

	// Another file of the same text is not the Theme's sheet.
	CodeEdit *other = make_focused_edit("res://some_other.css", css);
	settle(other);
	CHECK_EQ(count_of(HtmlCodeProblems::get_for(other), "css.theme-sheet"), 0);
	close_edit(other);

	// The sheet fixed on disk (here: in its resource): the Theme reads it again and the warning is gone.
	sheet->set_source("Button { color: red; }\nPanel { background: #202020; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(theme->get_stylesheet_warnings().is_empty());
	CHECK_EQ(count_of(problems, "css.theme-sheet"), 0);
	close_edit(edit);
	theme.unref();
	sheet.unref();
}

} // namespace TestHtmlUIProblems

#endif // TOOLS_ENABLED
