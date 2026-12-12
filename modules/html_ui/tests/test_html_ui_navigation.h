/**************************************************************************/
/*  test_html_ui_navigation.h                                             */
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

#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_embedded.h"
#include "modules/html_ui/language/lang_navigation.h"
#include "modules/html_ui/language/project_index.h"

// Go to declaration, find usages and rename (task 281), on the pure part: where each kind of name is declared and used across
// .html, .css, scripts' strings and scenes, what rename changes, and what it refuses and leaves alone.

namespace TestHtmlUINavigation {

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

static const char *PAGE = R"TXT(<!DOCTYPE html>
<link rel="stylesheet" href="style.css">
<link rel="stylesheet" href="missing.css">
<style>
  /* .card is described here */
  .inline-only { color: red; }
</style>
<div id="hero" class="card big" style="color: var(--brand)">
  <inventory-slot></inventory-slot>
  <a href="#hero">top</a>
  <label for="name">Name</label><input id="name">
  <img src="res://img/logo.png">
</div>
<!-- class="card" in a comment -->
)TXT";

static const char *STYLE = R"TXT(:root { --brand: #3366ff; }
@font-face { font-family: "Fancy"; src: url(fonts/fancy.ttf); }
@keyframes pulse { from { opacity: 0 } to { opacity: 1 } }
.card { color: var(--brand); font-family: Fancy; animation: pulse 1s; }
.card:hover, .big { color: blue; }
#hero { margin: 0 }
/* .card and --brand and pulse in a comment */
)TXT";

static const char *HUD = R"TXT(extends Node
# view.query_selector(".card") in a comment
func _ready():
	var v = $View
	var el = v.query_selector(".card .big")
	v.query_selector_all("#hero > .card")
	v.get_element_by_id("hero")
	el.add_class("card")
	el.set_attribute("class", "card big")
	el.set_style("--brand", "red")
	print(".card is just a string")
	v.load_html_string("<div class='card' id=\"inner\">x</div>")
	v.add_stylesheet_string(".card { color: var(--brand) }")
	var made = v.create_element("inventory-slot")
)TXT";

static const char *SCENE = R"TXT([gd_scene load_steps=4 format=3]

[ext_resource type="HtmlDocument" path="res://page.html" id="1_a"]
[ext_resource type="CssStyleSheet" path="res://style.css" id="2_b"]

[sub_resource type="CssStyleSheet" id="CssStyleSheet_x"]
source = ".card { color: var(--brand); }
.other { color: red; }"

[node name="Root" type="Control"]
theme_override_links = {
"colors/font_color": "var(--brand)"
}
text = ".card is text here"
)TXT";

static const char *SLOT_HTML = R"TXT(<div class="slot"><slot></slot><slot name="icon"></slot></div>
)TXT";

struct Project {
	Ref<ProjectIndex> index;
	HashMap<String, String> texts;

	Project() {
		index.instantiate();
		ProjectIndexConfig config;
		config.components_folder = "res://components/";
		index->set_config(config);
		texts["res://page.html"] = PAGE;
		texts["res://style.css"] = STYLE;
		texts["res://hud.gd"] = HUD;
		texts["res://scene.tscn"] = SCENE;
		texts["res://components/inventory-slot.html"] = SLOT_HTML;
		texts["res://fonts/fancy.ttf"] = "";
		Vector<Ref<LangDocument>> docs;
		for (const KeyValue<String, String> &kv : texts) {
			docs.push_back(LangDocument::analyse(kv.key, kv.value));
		}
		index->update_documents(docs);
	}
	Ref<ProjectIndexSnapshot> snapshot() const { return index->get_snapshot(); }
};

static Vector<String> files_of(const Vector<LangPlace> &p_places) {
	Vector<String> out;
	for (const LangPlace &p : p_places) {
		if (!out.has(p.file)) {
			out.push_back(p.file);
		}
	}
	return out;
}

static int count_in(const Vector<LangPlace> &p_places, const String &p_file, LangSymbolRole p_role) {
	int n = 0;
	for (const LangPlace &p : p_places) {
		if (p.file == p_file && p.role == p_role) {
			n++;
		}
	}
	return n;
}

// The text of a file after a plan's edits (the plan is applied per file, as the editor does).
static String renamed(const Project &p_project, const LangRenamePlan &p_plan, const String &p_file) {
	Vector<LangEdit> edits;
	for (const LangRenameSite &s : p_plan.sites) {
		if (s.edit.file == p_file) {
			edits.push_back(s.edit);
		}
	}
	return lang_apply_edits(p_project.texts[p_file], edits);
}

TEST_CASE("[HtmlUI][Navigation][EditorTools] strings in scripts: only the arguments that name classes, ids and properties") {
	Vector<LangStringUse> uses;
	lang_scan_script_strings(HUD, uses);
	Vector<String> found;
	for (const LangStringUse &u : uses) {
		found.push_back(u.call + ":" + u.str.text);
	}
	CHECK(found == Vector<String>({
						   "query_selector:.card .big",
						   "query_selector_all:#hero > .card",
						   "get_element_by_id:hero",
						   "add_class:card",
						   "set_attribute:card big",
						   "set_style:--brand",
						   "load_html_string:<div class='card' id=\"inner\">x</div>",
						   "add_stylesheet_string:.card { color: var(--brand) }",
						   "create_element:inventory-slot",
				   }));
	// The comment's call and the print() string are not uses; the decoded string's escapes did not move the others.
	for (const LangStringUse &u : uses) {
		CHECK(String(HUD).substr(u.str.begin, 1) == "\"");
	}

	Vector<LangSymbol> symbols;
	for (const LangStringUse &u : uses) {
		lang_embedded_symbols(u, symbols);
	}
	int classes = 0;
	int ids = 0;
	int variables = 0;
	for (const LangSymbol &s : symbols) {
		classes += s.kind == SYMBOL_CLASS;
		ids += s.kind == SYMBOL_ID;
		variables += s.kind == SYMBOL_CUSTOM_PROPERTY;
		// Every symbol's range holds its own name in the file.
		const String text = String(HUD).substr(s.range.begin, s.range.length());
		CHECK(text == s.name);
	}
	CHECK(classes == 8); // .card .big (two), .card, card, card big (two), the html string's class and the sheet's rule
	CHECK(ids == 3); // #hero, get_element_by_id, the html string's id
	CHECK(variables == 2);
}

TEST_CASE("[HtmlUI][Navigation][EditorTools] a call of another name, a string that is not the whole argument, and a raw string") {
	const String code = String("func f():\n") +
			"\tx.query_selector(\".a\" + suffix)\n" + // Not the whole argument.
			"\tx.other(\".b\")\n" + // Not a function of ours.
			"\tx.query_selector(r\".c\")\n" + // Raw, still a selector.
			"\tx.query_selector(\n\t\t\".d\"\n\t)\n" + // Across lines.
			"\tx.get_element_by_id(name)\n" + // No string at all.
			"\tx.set_attribute(\"title\", \"card\")\n"; // Not class or id.
	Vector<LangStringUse> uses;
	lang_scan_script_strings(code, uses);
	Vector<String> found;
	for (const LangStringUse &u : uses) {
		found.push_back(u.str.text);
	}
	CHECK(found == Vector<String>({ ".c", ".d" }));
}

TEST_CASE("[HtmlUI][Navigation][EditorTools] strings in scenes: style sheet paths, inline sources and variable links only") {
	Vector<LangStringUse> uses;
	lang_scan_scene_strings(SCENE, uses);
	Vector<String> found;
	for (const LangStringUse &u : uses) {
		found.push_back(u.call + ":" + u.str.text);
	}
	CHECK(found.size() == 4);
	CHECK(found[0] == "ext_resource:res://page.html");
	CHECK(found[1] == "ext_resource:res://style.css");
	CHECK(found[2].begins_with("source:.card { color: var(--brand); }\n.other"));
	CHECK(found[3] == "theme_override_links:var(--brand)");
	// A scene with none of it costs a substring search.
	CHECK(!lang_scene_has_html_content("[gd_scene]\n[node name=\"A\" type=\"Node\"]\ntext = \".card\"\n"));
	// A string of a property that is not a source is left alone: text = ".card is text here".
	for (const LangStringUse &u : uses) {
		CHECK(!u.str.text.contains("is text here"));
	}
}

TEST_CASE("[HtmlUI][Navigation] the project index finds every use of a class across html, css, scripts and scenes") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const Vector<LangPlace> usages = lang_find_usages(**s, SYMBOL_CLASS, "card");
	CHECK(usages.size() == 10);
	CHECK(files_of(usages) == Vector<String>({ "res://hud.gd", "res://page.html", "res://scene.tscn", "res://style.css" }));
	CHECK(count_in(usages, "res://style.css", ROLE_DECLARATION) == 2);
	CHECK(count_in(usages, "res://page.html", ROLE_USAGE) == 1);
	CHECK(count_in(usages, "res://hud.gd", ROLE_USAGE) == 5);
	CHECK(count_in(usages, "res://hud.gd", ROLE_DECLARATION) == 1); // the sheet text given to add_stylesheet_string
	CHECK(count_in(usages, "res://scene.tscn", ROLE_DECLARATION) == 1);
	// A place knows its line and the text of it, for the results panel.
	for (const LangPlace &place : usages) {
		CHECK(place.line_text.substr(place.column, place.end_column - place.column) == "card");
		CHECK(place.detail.length() > 0);
	}
	// The comments (CSS, HTML and GDScript) and the unrelated strings are not uses.
	for (const LangPlace &place : usages) {
		CHECK(!place.line_text.contains("in a comment"));
		CHECK(!place.line_text.contains("is just a string"));
		CHECK(!place.line_text.contains("is text here"));
		CHECK(!place.line_text.contains("is described here"));
	}
}

TEST_CASE("[HtmlUI][Navigation] ids, custom properties, keyframes, fonts and components are found in every file type that names them") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	// Ids: id="hero", #hero in the sheet, href="#hero", and two strings of the script.
	Vector<LangPlace> hero = lang_find_usages(**s, SYMBOL_ID, "hero");
	CHECK(files_of(hero) == Vector<String>({ "res://hud.gd", "res://page.html", "res://style.css" }));
	CHECK(count_in(hero, "res://hud.gd", ROLE_USAGE) == 2);
	CHECK(count_in(hero, "res://page.html", ROLE_DECLARATION) == 1);
	CHECK(count_in(hero, "res://page.html", ROLE_USAGE) == 1);
	// Custom property: declared in the sheet, used by var() in html, css, a script's strings and a scene's source and link.
	Vector<LangPlace> brand = lang_find_usages(**s, SYMBOL_CUSTOM_PROPERTY, "--brand");
	CHECK(files_of(brand) == Vector<String>({ "res://hud.gd", "res://page.html", "res://scene.tscn", "res://style.css" }));
	CHECK(count_in(brand, "res://style.css", ROLE_DECLARATION) == 1);
	CHECK(count_in(brand, "res://scene.tscn", ROLE_USAGE) == 2); // var() in the inline sheet and the theme override link
	CHECK(count_in(brand, "res://hud.gd", ROLE_USAGE) == 2); // set_style and the sheet string's var()
	// Keyframes and font families: sheet only.
	CHECK(lang_find_usages(**s, SYMBOL_KEYFRAMES, "pulse").size() == 2);
	CHECK(lang_find_usages(**s, SYMBOL_FONT_FAMILY, "fancy").size() == 2);
	// Components: the file declares the tag; the page (twice) and the script's create_element use it.
	Vector<LangPlace> tag = lang_find_usages(**s, SYMBOL_COMPONENT, "inventory-slot");
	CHECK(count_in(tag, "res://components/inventory-slot.html", ROLE_DECLARATION) == 1);
	CHECK(count_in(tag, "res://page.html", ROLE_USAGE) == 2);
	CHECK(count_in(tag, "res://hud.gd", ROLE_USAGE) == 1);
	// Paths: the page and the sheet are named by the scene; the page names the sheet and a picture.
	const Vector<LangPlace> sheet = lang_find_path_usages(**s, "res://style.css");
	CHECK(files_of(sheet) == Vector<String>({ "res://page.html", "res://scene.tscn" }));
	CHECK(files_of(lang_find_path_usages(**s, "res://page.html")) == Vector<String>({ "res://scene.tscn" }));
	CHECK(files_of(lang_find_path_usages(**s, "res://img/logo.png")) == Vector<String>({ "res://page.html" }));
}

TEST_CASE("[HtmlUI][Navigation] go to declaration: a target at the caret, its declarations, and the one the caret is on left out") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const Ref<LangDocument> page = s->get_document("res://page.html");
	const Ref<LangDocument> style = s->get_document("res://style.css");

	// A class in class="": two rules declare .card.
	LangTarget card = lang_find_target(**page, at(PAGE, "card big") + 2);
	REQUIRE(card.valid);
	CHECK(card.kind == SYMBOL_CLASS);
	CHECK(card.name == "card");
	CHECK(!card.is_declaration());
	Vector<LangPlace> decls = lang_find_declarations(**s, card);
	CHECK(decls.size() == 4); // two rules in style.css, the scene's inline sheet and the script's sheet string
	CHECK(count_in(decls, "res://style.css", ROLE_DECLARATION) == 2);
	CHECK(decls[0].file == "res://hud.gd");
	CHECK(decls[1].line_text.contains(".card"));

	// The class under the caret in a rule: the other declarations only.
	LangTarget in_rule = lang_find_target(**style, at(STYLE, ".card {") + 2);
	REQUIRE(in_rule.valid);
	CHECK(in_rule.is_declaration());
	CHECK(lang_find_declarations(**s, in_rule).size() == 3); // the rule the caret is in is where it already is

	// An id used as #hero goes to id="hero"; a for= goes to the input's id.
	LangTarget hero = lang_find_target(**style, at(STYLE, "#hero") + 2);
	REQUIRE(hero.valid);
	Vector<LangPlace> hero_decl = lang_find_declarations(**s, hero);
	CHECK(hero_decl.size() == 1);
	CHECK(hero_decl[0].file == "res://page.html");
	CHECK(hero_decl[0].line_text.contains("id=\"hero\""));
	LangTarget name_for = lang_find_target(**page, at(PAGE, "for=\"name\"") + 6);
	REQUIRE(name_for.valid);
	CHECK(lang_find_declarations(**s, name_for).size() == 1);

	// var(--brand) goes to the custom property; animation to @keyframes; font-family to @font-face.
	LangTarget var = lang_find_target(**style, at(STYLE, "var(--brand)") + 6);
	REQUIRE(var.valid);
	CHECK(var.kind == SYMBOL_CUSTOM_PROPERTY);
	CHECK(lang_find_declarations(**s, var)[0].line == 1);
	LangTarget anim = lang_find_target(**style, at(STYLE, "pulse 1s") + 1);
	REQUIRE(anim.valid);
	CHECK(lang_find_declarations(**s, anim)[0].line == 3);
	LangTarget font = lang_find_target(**style, at(STYLE, "font-family: Fancy") + 14);
	REQUIRE(font.valid);
	CHECK(lang_find_declarations(**s, font)[0].line == 2);

	// A component tag goes to its template (the whole file); a path to its file.
	LangTarget tag = lang_find_target(**page, at(PAGE, "<inventory-slot>") + 3);
	REQUIRE(tag.valid);
	Vector<LangPlace> tag_decl = lang_find_declarations(**s, tag);
	REQUIRE(tag_decl.size() == 1);
	CHECK(tag_decl[0].file == "res://components/inventory-slot.html");
	CHECK(tag_decl[0].whole_file);
	LangTarget href = lang_find_target(**page, at(PAGE, "style.css") + 2);
	REQUIRE(href.valid);
	CHECK(href.kind == SYMBOL_PATH);
	Vector<LangPlace> file_decl = lang_find_declarations(**s, href);
	REQUIRE(file_decl.size() == 1);
	CHECK(file_decl[0].file == "res://style.css");
	CHECK(lang_find_declarations(**s, lang_find_target(**page, at(PAGE, "missing.css") + 2)).is_empty());
	CHECK(lang_find_declarations(**s, lang_find_target(**style, at(STYLE, "fonts/fancy.ttf") + 2))[0].file == "res://fonts/fancy.ttf");

	// A name nothing declares has no declaration; text that is no name has no target.
	CHECK(lang_find_declarations(**s, lang_find_target(**page, at(PAGE, "inline-only") + 2)).size() == 0); // it is the declaration itself
	CHECK(!lang_find_target(**page, at(PAGE, "Name</label>")).valid);
}

TEST_CASE("[HtmlUI][Navigation] rename: every use in html, css, scripts and scenes, nothing in comments or unrelated strings") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const LangRenamePlan plan = lang_plan_rename(**s, SYMBOL_CLASS, "card", "tile");
	REQUIRE(plan.ok);
	CHECK(plan.sites.size() == 10);
	CHECK(plan.files() == Vector<String>({ "res://hud.gd", "res://page.html", "res://scene.tscn", "res://style.css" }));

	const String page = renamed(p, plan, "res://page.html");
	CHECK(page.contains("class=\"tile big\""));
	CHECK(page.contains("/* .card is described here */")); // a comment
	CHECK(page.contains("<!-- class=\"card\" in a comment -->"));
	const String css = renamed(p, plan, "res://style.css");
	CHECK(css.contains(".tile { color: var(--brand);"));
	CHECK(css.contains(".tile:hover, .big"));
	CHECK(css.contains("/* .card and --brand and pulse in a comment */"));
	const String gd = renamed(p, plan, "res://hud.gd");
	CHECK(gd.contains("query_selector(\".tile .big\")"));
	CHECK(gd.contains("query_selector_all(\"#hero > .tile\")"));
	CHECK(gd.contains("add_class(\"tile\")"));
	CHECK(gd.contains("set_attribute(\"class\", \"tile big\")"));
	CHECK(gd.contains("<div class='tile' id=\\\"inner\\\">"));
	CHECK(gd.contains("add_stylesheet_string(\".tile { color: var(--brand) }\")"));
	CHECK(gd.contains("# view.query_selector(\".card\") in a comment"));
	CHECK(gd.contains("print(\".card is just a string\")"));
	const String scene = renamed(p, plan, "res://scene.tscn");
	CHECK(scene.contains("source = \".tile { color: var(--brand); }\n.other"));
	CHECK(scene.contains("text = \".card is text here\""));

	// Every renamed text is still analysed the same way: the new name is used where the old one was, and the old one is gone.
	for (const char *file : { "res://page.html", "res://style.css", "res://hud.gd", "res://scene.tscn" }) {
		const Ref<LangDocument> after = LangDocument::analyse(file, renamed(p, plan, file));
		bool any_old = false;
		int new_count = 0;
		for (const LangSymbol &sym : after->get_symbols()) {
			any_old = any_old || (sym.kind == SYMBOL_CLASS && sym.name == "card");
			new_count += sym.kind == SYMBOL_CLASS && sym.name == "tile";
		}
		CHECK_MESSAGE(!any_old, file);
		CHECK_MESSAGE(new_count > 0, file);
	}

	// The preview of a site: the line before and after.
	bool found = false;
	for (const LangRenameSite &site : plan.sites) {
		if (site.edit.file == "res://style.css" && site.line == 4 && site.edit.range.begin == at(STYLE, ".card {") + 1) {
			CHECK(site.before.begins_with(".card { color"));
			CHECK(site.after.begins_with(".tile { color"));
			CHECK(site.is_declaration);
			found = true;
		}
	}
	CHECK(found);
}

TEST_CASE("[HtmlUI][Navigation] rename for each other kind: ids, custom properties, keyframes, fonts, slots") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();

	LangRenamePlan id = lang_plan_rename(**s, SYMBOL_ID, "hero", "banner");
	REQUIRE(id.ok);
	CHECK(renamed(p, id, "res://page.html").contains("<div id=\"banner\" class=\"card big\""));
	CHECK(renamed(p, id, "res://page.html").contains("<a href=\"#banner\">"));
	CHECK(renamed(p, id, "res://style.css").contains("#banner { margin: 0 }"));
	CHECK(renamed(p, id, "res://hud.gd").contains("get_element_by_id(\"banner\")"));
	CHECK(renamed(p, id, "res://hud.gd").contains("(\"#banner > .card\")"));
	CHECK(renamed(p, id, "res://hud.gd").contains("id=\\\"inner\\\"")); // another id, unchanged

	LangRenamePlan var = lang_plan_rename(**s, SYMBOL_CUSTOM_PROPERTY, "--brand", "--accent");
	REQUIRE(var.ok);
	CHECK(renamed(p, var, "res://style.css").contains(":root { --accent: #3366ff; }"));
	CHECK(renamed(p, var, "res://style.css").contains("color: var(--accent);"));
	CHECK(renamed(p, var, "res://style.css").contains("/* .card and --brand and pulse in a comment */"));
	CHECK(renamed(p, var, "res://page.html").contains("style=\"color: var(--accent)\""));
	CHECK(renamed(p, var, "res://hud.gd").contains("set_style(\"--accent\", \"red\")"));
	CHECK(renamed(p, var, "res://hud.gd").contains("{ color: var(--accent) }"));
	CHECK(renamed(p, var, "res://scene.tscn").contains("\"colors/font_color\": \"var(--accent)\""));
	CHECK(renamed(p, var, "res://scene.tscn").contains("source = \".card { color: var(--accent); }"));

	LangRenamePlan frames = lang_plan_rename(**s, SYMBOL_KEYFRAMES, "pulse", "throb");
	REQUIRE(frames.ok);
	CHECK(renamed(p, frames, "res://style.css").contains("@keyframes throb {"));
	CHECK(renamed(p, frames, "res://style.css").contains("animation: throb 1s;"));

	LangRenamePlan font = lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Fancy", "Showy");
	REQUIRE(font.ok);
	CHECK(renamed(p, font, "res://style.css").contains("font-family: \"Showy\";"));
	CHECK(renamed(p, font, "res://style.css").contains("font-family: Showy;"));

	LangRenamePlan slot = lang_plan_rename(**s, SYMBOL_SLOT, "icon", "glyph");
	REQUIRE(slot.ok);
	CHECK(slot.sites.size() == 1); // only the template names it
	CHECK(renamed(p, slot, "res://components/inventory-slot.html").contains("<slot name=\"glyph\">"));
}

TEST_CASE("[HtmlUI][Navigation] rename refuses what would break: a name that exists, an invalid name, the same name, kinds that are not renamed here") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	// A name that exists: the two would merge.
	LangRenamePlan clash = lang_plan_rename(**s, SYMBOL_CLASS, "card", "big");
	CHECK(!clash.ok);
	CHECK(clash.error.contains("already exists"));
	CHECK(clash.sites.is_empty());
	CHECK(!lang_plan_rename(**s, SYMBOL_ID, "hero", "name").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_KEYFRAMES, "pulse", "pulse").ok);
	// A custom property needs its dashes; a name has no space or quote.
	CHECK(lang_plan_rename(**s, SYMBOL_CUSTOM_PROPERTY, "--brand", "accent").error.contains("--"));
	CHECK(!lang_plan_rename(**s, SYMBOL_CLASS, "card", "two words").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_CLASS, "card", "a\"b").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_CLASS, "card", "").ok);
	// Components and paths are files; a script's names are the script editor's.
	CHECK(lang_plan_rename(**s, SYMBOL_COMPONENT, "inventory-slot", "other-slot").error.contains("file"));
	CHECK(!lang_plan_rename(**s, SYMBOL_PATH, "style.css", "other.css").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_HANDLER, "_ready", "_start").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_MEMBER, "label", "text").ok);
	// A name nothing uses.
	CHECK(lang_plan_rename(**s, SYMBOL_CLASS, "nothing-uses-this", "x").error.contains("Nothing"));
}

TEST_CASE("[HtmlUI][Navigation] applying edits: any order, no overlap, nothing outside the text") {
	Vector<LangEdit> edits;
	LangEdit a;
	a.range = LangRange(0, 3);
	a.new_text = "xyz!";
	edits.push_back(a);
	LangEdit b;
	b.range = LangRange(4, 7);
	b.new_text = "";
	edits.push_back(b);
	LangEdit out;
	out.range = LangRange(90, 95);
	out.new_text = "never";
	edits.push_back(out);
	CHECK(lang_apply_edits("abc def ghi", edits) == "xyz!  ghi");
}

} // namespace TestHtmlUINavigation

#endif // TOOLS_ENABLED
