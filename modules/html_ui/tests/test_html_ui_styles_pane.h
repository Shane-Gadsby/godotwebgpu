/**************************************************************************/
/*  test_html_ui_styles_pane.h                                            */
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
#include "core/io/resource.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/css_source_patcher.h"
#include "modules/html_ui/editor/html_ui_debugger.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/style_model.h"
#include "modules/html_ui/editor/style_patch.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_inspector.h"
#include "modules/html_ui/view/html_view.h"

// The Styles pane's edits as text patches (edit a value, rename, add, remove, switch off and on, a new rule), checked byte for byte
// against the file around the edit; what the pane shows for an element; and the same edits driven through the UI main screen and the
// debugger tab, with the file and the page both taking the edit. And the picker: which element a point of the preview is, and what
// the pick does.

namespace TestHtmlUIStylesPane {

using namespace HtmlUI;

// Files by path from a table, so the patch tests touch no disk.
class MapText : public StyleTextSource {
public:
	HashMap<String, String> files;
	virtual String get_text(const String &p_file) const override {
		HashMap<String, String>::ConstIterator it = files.find(p_file);
		return it ? it->value : String();
	}
};

static StylePatchResult run(const StyleSource &p_source, const StyleTarget &p_target, const StyleOp &p_op, const String &p_text) {
	MapText text;
	text.files[p_source.file] = p_text;
	return StylePatch::compute(p_source, p_target, p_op, text);
}

static StyleSource css_file(const String &p_file = "res://app.css") {
	StyleSource s;
	s.kind = StyleSource::SOURCE_FILE;
	s.file = p_file;
	return s;
}

static StyleTarget rule_target(const String &p_selector, const String &p_property, int p_rule, int p_decl) {
	StyleTarget t;
	t.selector = p_selector;
	t.property = p_property;
	t.rule_index = p_rule;
	t.declaration_index = p_decl;
	return t;
}

static const char *SHEET = "/* card */\n"
						   ".card {\n"
						   "\tcolor: red;\n"
						   "\tmargin: 4px 8px;\n"
						   "}\n"
						   "\n"
						   ".other { color: blue; }\n";

// ---- The patches ----

TEST_CASE("[HtmlUI][Tooling][EditorTools] a declaration's value and name change in place and nothing else in the file does") {
	const String sheet = SHEET;
	StylePatchResult r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("green"), sheet);
	REQUIRE(r.error.is_empty());
	CHECK(r.changed);
	CHECK(r.new_text == sheet.replace("color: red;", "color: green;"));
	CHECK(r.sheet_text == r.new_text);
	CHECK(r.edits.size() == 1);

	// The flag is part of the text the pane shows.
	r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("green !important"), sheet);
	CHECK(r.new_text == sheet.replace("color: red;", "color: green !important;"));
	// And taking it away takes it from the file.
	r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("red !important"), r.new_text);
	r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("red"), r.new_text);
	CHECK(r.new_text == sheet);

	// Setting what is there is no edit.
	r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("red"), sheet);
	CHECK_FALSE(r.changed);
	CHECK(r.new_text == sheet);

	// A rename keeps the value and the layout.
	r = run(css_file(), rule_target(".card", "margin", 0, 1), StyleOp::rename("padding"), sheet);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == sheet.replace("margin: 4px 8px;", "padding: 4px 8px;"));
	// A custom property keeps its case.
	r = run(css_file(), rule_target(".card", "margin", 0, 1), StyleOp::rename("--Gap"), sheet);
	CHECK(r.new_text == sheet.replace("margin: 4px 8px;", "--Gap: 4px 8px;"));
	// An empty name or value takes the declaration away.
	r = run(css_file(), rule_target(".card", "margin", 0, 1), StyleOp::rename(""), sheet);
	CHECK(r.new_text == sheet.replace("\tmargin: 4px 8px;\n", ""));
	r = run(css_file(), rule_target(".card", "margin", 0, 1), StyleOp::set_value(""), sheet);
	CHECK(r.new_text == sheet.replace("\tmargin: 4px 8px;\n", ""));
	// Not a name.
	r = run(css_file(), rule_target(".card", "margin", 0, 1), StyleOp::rename("two words"), sheet);
	CHECK_FALSE(r.error.is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] declarations are added and removed with the file's own layout") {
	const String sheet = SHEET;
	StylePatchResult r = run(css_file(), rule_target(".card", "", 0, -1), StyleOp::add("opacity", "0.5"), sheet);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == sheet.replace("\tmargin: 4px 8px;\n", "\tmargin: 4px 8px;\n\topacity: 0.5;\n"));
	// A one-line rule stays one line.
	r = run(css_file(), rule_target(".other", "", 1, -1), StyleOp::add("margin", "0 !important"), sheet);
	CHECK(r.new_text == sheet.replace(".other { color: blue; }", ".other { color: blue; margin: 0 !important; }"));
	// A declaration needs both.
	r = run(css_file(), rule_target(".card", "", 0, -1), StyleOp::add("opacity", ""), sheet);
	CHECK_FALSE(r.error.is_empty());

	r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::remove(), sheet);
	CHECK(r.new_text == sheet.replace("\tcolor: red;\n", ""));
	r = run(css_file(), rule_target(".other", "color", 1, 0), StyleOp::remove(), sheet);
	CHECK(r.new_text == sheet.replace(".other { color: blue; }", ".other { }"));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a declaration is switched off and on in place, and a note in a comment is not a declaration") {
	const String sheet = String(SHEET).replace("\tcolor: red;\n", "\t/* TODO: tune this; later */\n\tcolor: red;\n");
	StylePatchResult off = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::disable(), sheet);
	REQUIRE(off.error.is_empty());
	CHECK(off.new_text == sheet.replace("\tcolor: red;\n", "\t/* color: red; */\n"));

	// The commented-out declaration is found again, the note is not.
	Vector<DisabledDeclaration> found;
	StylePatch::disabled_in_sheet(off.new_text, rule_target(".card", "", 0, -1), found);
	REQUIRE(found.size() == 1);
	CHECK(found[0].name == "color");
	CHECK(found[0].value == "red");
	CHECK_FALSE(found[0].important);

	StylePatchResult on = run(css_file(), StyleTarget(), StyleOp::enable(found[0]), off.new_text);
	REQUIRE(on.error.is_empty());
	CHECK(on.new_text == sheet);

	// !important survives the round trip, and so does a one-line rule.
	StylePatchResult imp = run(css_file(), rule_target(".other", "color", 1, 0), StyleOp::set_value("blue !important"), sheet);
	StylePatchResult imp_off = run(css_file(), rule_target(".other", "color", 1, 0), StyleOp::disable(), imp.new_text);
	CHECK(imp_off.new_text.contains(".other { /* color: blue !important; */ }"));
	found.clear();
	StylePatch::disabled_in_sheet(imp_off.new_text, rule_target(".other", "", 1, -1), found);
	REQUIRE(found.size() == 1);
	CHECK(found[0].important);
	CHECK(run(css_file(), StyleTarget(), StyleOp::enable(found[0]), imp_off.new_text).new_text == imp.new_text);

	// A stale comment position is refused, not guessed.
	DisabledDeclaration stale = found[0];
	stale.begin += 3;
	CHECK_FALSE(run(css_file(), StyleTarget(), StyleOp::enable(stale), imp_off.new_text).error.is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a new rule goes to the end of the sheet, indented like the rest in a style element") {
	const String sheet = SHEET;
	StylePatchResult r = run(css_file(), StyleTarget(), StyleOp::new_rule("#box", "opacity", "0.3"), sheet);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == sheet + "\n#box {\n\topacity: 0.3;\n}\n");
	CHECK(r.sheet_text == r.new_text);
	CHECK_FALSE(run(css_file(), StyleTarget(), StyleOp::new_rule("", "a", "b"), sheet).error.is_empty());

	const String html = "<html>\n<head>\n<style>\n\t.a { color: red; }\n</style>\n</head>\n<body><p class=\"a\">x</p></body>\n</html>\n";
	StyleSource style;
	style.kind = StyleSource::SOURCE_STYLE_ELEMENT;
	style.file = "res://page.html";
	r = run(style, StyleTarget(), StyleOp::new_rule("p", "margin", "0"), html);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == html.replace("\t.a { color: red; }\n", "\t.a { color: red; }\n\n\tp {\n\t\tmargin: 0;\n\t}\n"));
	CHECK(r.sheet_text == "\n\t.a { color: red; }\n\n\tp {\n\t\tmargin: 0;\n\t}\n");

	// A declaration of that style element, and the page's own text of the sheet is what the page takes over.
	r = run(style, rule_target(".a", "color", 0, 0), StyleOp::set_value("blue"), html);
	CHECK(r.new_text == html.replace("color: red", "color: blue"));
	CHECK(r.sheet_text == "\n\t.a { color: blue; }\n");
	CHECK(r.old_sheet_text == "\n\t.a { color: red; }\n");
	style.style_index = 1;
	CHECK_FALSE(run(style, rule_target(".a", "color", 0, 0), StyleOp::set_value("blue"), html).error.is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] the style attribute is edited as a list: values, names, add, remove, switch off and on") {
	const String html = "<body>\n\t<div id=\"a\" class=\"x\" style=\"color: red; margin: 4px;\">hi</div>\n\t<p id=\"b\">text</p>\n</body>\n";
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	const int div_offset = html.find("<div");
	const int p_offset = html.find("<p ");
	CHECK(StylePatch::element_at_offset(tree, div_offset) > 0);
	CHECK(StylePatch::element_at_offset(tree, div_offset + 1) == -1);

	StyleSource src;
	src.kind = StyleSource::SOURCE_ATTRIBUTE;
	src.file = "res://page.html";
	src.element_offset = div_offset;
	StyleTarget t;
	t.where = StyleTarget::WHERE_INLINE;
	t.property = "margin";
	t.declaration_index = 1;

	StylePatchResult r = run(src, t, StyleOp::set_value("8px"), html);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == html.replace("margin: 4px;", "margin: 8px;"));
	CHECK(r.attribute_value == "color: red; margin: 8px;");
	CHECK(r.old_attribute_value == "color: red; margin: 4px;");

	r = run(src, t, StyleOp::rename("padding"), html);
	CHECK(r.new_text == html.replace("margin: 4px;", "padding: 4px;"));

	StylePatchResult off = run(src, t, StyleOp::disable(), html);
	CHECK(off.new_text == html.replace("margin: 4px;", "/* margin: 4px; */"));
	Vector<DisabledDeclaration> found;
	StylePatch::disabled_in_list(off.attribute_value, found);
	REQUIRE(found.size() == 1);
	CHECK(found[0].name == "margin");
	CHECK(run(src, StyleTarget(), StyleOp::enable(found[0]), off.new_text).new_text == html);

	t.property = "color";
	t.declaration_index = 0;
	r = run(src, t, StyleOp::remove(), html);
	CHECK(r.new_text == html.replace("color: red; ", ""));
	StyleTarget last = t;
	last.property = "margin";
	last.declaration_index = 0;
	r = run(src, last, StyleOp::remove(), r.new_text);
	CHECK(r.attribute_removed);
	CHECK(r.new_text == html.replace(" style=\"color: red; margin: 4px;\"", ""));

	r = run(src, StyleTarget(), StyleOp::add("opacity", "0.5"), html);
	CHECK(r.new_text == html.replace("margin: 4px;\"", "margin: 4px; opacity: 0.5;\""));

	// An element with no style attribute gets one.
	src.element_offset = p_offset;
	r = run(src, StyleTarget(), StyleOp::add("width", "10px"), html);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == html.replace("<p id=\"b\">", "<p id=\"b\" style=\"width: 10px;\">"));
	CHECK_FALSE(r.had_attribute);

	// The file moved under the page: refused.
	src.element_offset = div_offset + 2;
	CHECK_FALSE(run(src, t, StyleOp::remove(), html).error.is_empty());
	// The declaration is not the one the pane showed.
	src.element_offset = div_offset;
	t.property = "opacity";
	CHECK_FALSE(run(src, t, StyleOp::remove(), html).error.is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a rule is found by what the page reports, and a file that moved on is refused") {
	// The page was loaded with `.card` first; the file has a second `.card` rule above it now.
	const String moved = ".card { opacity: 1; }\n" + String(SHEET);
	StylePatchResult r = run(css_file(), rule_target(".card", "color", 0, 0), StyleOp::set_value("green"), moved);
	REQUIRE(r.error.is_empty());
	CHECK(r.new_text == moved.replace("color: red;", "color: green;")); // The rule that has the property, whatever its index.
	r = run(css_file(), rule_target(".card", "gone", 0, 0), StyleOp::set_value("green"), moved);
	CHECK(r.error.contains("changed since"));
	r = run(css_file(), rule_target(".missing", "color", 0, 0), StyleOp::set_value("green"), moved);
	CHECK_FALSE(r.error.is_empty());
	CHECK(StylePatch::selector_for_element("p", "hero", Vector<String>()) == "#hero");
	Vector<String> classes;
	classes.push_back("card");
	classes.push_back("big");
	CHECK(StylePatch::selector_for_element("div", "", classes) == ".card.big");
	CHECK(StylePatch::selector_for_element("div", "", Vector<String>()) == "div");
	CHECK(StylePatch::offset_of_line_column("ab\ncd\r\nef", 3, 2) == 8);
	CHECK(StylePatch::offset_of_line_column("ab\ncd", 9, 1) == -1);
}

// ---- What the pane shows ----

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "<link rel=\"stylesheet\" href=\"styles_test.css\">\n"
						  "<style>\n"
						  "\t#box { margin: 3px; }\n"
						  "</style>\n"
						  "</head>\n"
						  "<body>\n"
						  "<div id=\"outer\" class=\"wrap\">\n"
						  "\t<div id=\"box\" class=\"card\" style=\"padding: 2px;\">Hello</div>\n"
						  "</div>\n"
						  "</body>\n"
						  "</html>\n";

static const char *PAGE_CSS = ".wrap { color: green; font-size: 20px; }\n"
							  ".card {\n"
							  "\tcolor: red;\n"
							  "\t/* opacity: 0.5; */\n"
							  "\tmargin: 1px;\n"
							  "}\n";

static void write_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static bool rows_have(const Vector<String> &p_rows, const String &p_text) {
	for (const String &r : p_rows) {
		if (r == p_text) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the pane lists the matched rules strongest first, struck, switched off and inherited") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/page.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string(PAGE, page_path);
	view->update_now();
	Ref<HtmlElement> box = view->get_element_by_id("box");
	REQUIRE(box.is_valid());
	const Dictionary element = Inspector::serialize_element(view, box->get_node());

	MapText text;
	text.files[css_path] = PAGE_CSS;
	text.files[page_path] = PAGE;
	Dictionary context;
	context["html_file"] = page_path;
	context["inline_value"] = "padding: 2px;";
	const Array sections = StyleModel::build_sections(element["matched"], element["inherited"], context, text);

	HtmlUIStylesPane *pane = memnew(HtmlUIStylesPane);
	pane->set_sections(sections);
	const Vector<String> rows = pane->describe_rows();
	// The style attribute first, then the rules.
	REQUIRE(rows.size() >= 6);
	CHECK(rows[0] == "element.style | padding: 2px |");
	CHECK(rows_have(rows, "#box | margin: 3px |"));
	// `.card { margin: 1px }` loses to `#box { margin: 3px }`: struck. `color` of .card wins over the inherited one.
	CHECK(rows_have(rows, ".card | margin: 1px | struck"));
	CHECK(rows_have(rows, ".card | color: red |"));
	// The commented-out declaration is listed, in its place in the rule, off.
	CHECK(rows_have(rows, ".card | opacity: 0.5 | off"));
	// Inherited from the wrapper: color and font-size (inherited properties) show; what a rule of the wrapper sets that is not
	// inherited would not.
	CHECK(rows_have(rows, ".wrap | font-size: 20px |"));
	// Where each rule is.
	const Array own_rules = Dictionary(sections[0])["rules"];
	String locations;
	for (int i = 0; i < own_rules.size(); i++) {
		locations += String(Dictionary(own_rules[i]).get("location", String())) + ";";
	}
	CHECK(locations.contains("styles_test.css:2"));
	CHECK(locations.contains("page.html:6"));
	CHECK(locations.contains("style attribute"));
	CHECK(String(Dictionary(sections[1])["title"]) == "Inherited from div#outer.wrap");

	memdelete(pane);
	memdelete(view);
}

// ---- The UI main screen ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the UI tab's Styles pane saves every edit to the file as it is made and the preview takes it") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/ui_page.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);

	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	HtmlUIStylesPane *pane = editor->get_styles_pane();
	REQUIRE(pane != nullptr);

	// Select #box: by its place in the source tree.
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
	Vector<String> rows = pane->describe_rows();
	CHECK(rows_have(rows, ".card | color: red |"));

	// A value: the file changes by that declaration alone.
	REQUIRE(pane->test_set_value(".card", "color", "teal"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PAGE_CSS).replace("color: red;", "color: teal;"));
	CHECK(rows_have(pane->describe_rows(), ".card | color: teal |"));

	// A name.
	REQUIRE(pane->test_set_name(".card", "margin", "padding"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PAGE_CSS).replace("color: red;", "color: teal;").replace("margin: 1px;", "padding: 1px;"));

	// Off and on: the declaration is commented out and the page stops using it.
	REQUIRE(pane->test_toggle(".card", "color"));
	CHECK(FileAccess::get_file_as_string(css_path).contains("\t/* color: teal; */\n"));
	CHECK(rows_have(pane->describe_rows(), ".card | color: teal | off"));
	REQUIRE(pane->test_toggle(".card", "color"));
	CHECK(FileAccess::get_file_as_string(css_path).contains("\tcolor: teal;\n"));

	// Add, then remove.
	REQUIRE(pane->test_add(".card", "width", "50px"));
	CHECK(FileAccess::get_file_as_string(css_path).contains("\twidth: 50px;\n}"));
	REQUIRE(pane->test_remove(".card", "width"));
	CHECK_FALSE(FileAccess::get_file_as_string(css_path).contains("width"));

	// The inline style and a <style> rule are patched in the HTML.
	REQUIRE(pane->test_set_value("element.style", "padding", "6px"));
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE).replace("padding: 2px;", "padding: 6px;"));
	REQUIRE(pane->test_set_value("#box", "margin", "9px"));
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE).replace("padding: 2px;", "padding: 6px;").replace("margin: 3px;", "margin: 9px;"));

	// A new rule for the element: it goes where the element is styled, with the selector the dev tools pick.
	REQUIRE(pane->test_new_rule("#box", "opacity", "0.8"));
	// The strongest rule of the element is #box in the page's <style>, so the new rule goes there, indented like it.
	CHECK(FileAccess::get_file_as_string(page_path).contains("\t#box { margin: 9px; }\n\n\t#box {\n\t\topacity: 0.8;\n\t}\n</style>"));
	CHECK(rows_have(pane->describe_rows(), "#box | opacity: 0.8 |"));

	// Undo is the old text written back: the file is the original again.
	editor->set_file_text(css_path, PAGE_CSS);
	CHECK(FileAccess::get_file_as_string(css_path) == String(PAGE_CSS));

	editor->clear_document();
	memdelete(editor);
}

// ---- The debugger tab ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the debugger tab saves the Styles edits to the project's files and hands the game the same text") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/game_page.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string(PAGE, page_path);
	view->update_now();
	Ref<HtmlElement> box = view->get_element_by_id("box");
	REQUIRE(box.is_valid());

	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	HtmlUIStylesPane *pane = tab->get_styles_pane();
	CHECK(rows_have(pane->describe_rows(), ".card | color: red |"));
	CHECK(rows_have(pane->describe_rows(), ".card | opacity: 0.5 | off"));

	// The file is saved, and what the game is handed is the sheet's text: it renders with it.
	REQUIRE(pane->test_set_value(".card", "color", "blue"));
	CHECK(FileAccess::get_file_as_string(css_path) == String(PAGE_CSS).replace("color: red;", "color: blue;"));
	Dictionary live = tab->get_last_live_edit();
	CHECK(String(live["kind"]) == "sheet_text");
	Dictionary result = Inspector::apply_edit(view, box->get_node(), live);
	CHECK(bool(result["ok"]));
	CHECK(box->get_computed_style("color") == "rgb(0, 0, 255)");

	// Off: the game stops using it.
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_toggle(".card", "color"));
	CHECK(FileAccess::get_file_as_string(css_path).contains("\t/* color: blue; */\n"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	CHECK(box->get_computed_style("color") == "rgb(0, 128, 0)"); // The wrapper's green, inherited.

	// Back on, a rename and an addition.
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_toggle(".card", "color"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	CHECK(box->get_computed_style("color") == "rgb(0, 0, 255)");
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_set_name(".card", "margin", "padding"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	CHECK(FileAccess::get_file_as_string(css_path).contains("\tpadding: 1px;\n"));
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_add(".card", "line-height", "30px"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	CHECK(box->get_computed_style("line-height") == "30px");

	// The element's style attribute: the file and the page get the attribute.
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_set_value("element.style", "padding", "6px"));
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE).replace("padding: 2px;", "padding: 6px;"));
	live = tab->get_last_live_edit();
	CHECK(String(live["kind"]) == "attribute");
	CHECK(String(live["value"]) == "padding: 6px;");

	// A new rule, in the sheet the element's strongest rule is in.
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_new_rule("#box", "opacity", "0.4"));
	CHECK(FileAccess::get_file_as_string(page_path).contains("\t#box { margin: 3px; }\n\n\t#box {\n\t\topacity: 0.4;\n\t}\n</style>"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	CHECK(box->get_computed_style("opacity") == "0.4");

	memdelete(tab);
	view->get_parent()->remove_child(view);
	memdelete(view);
}

// ---- Picking ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] picking in the UI tab: the point is the element, the pick ends on a click or Esc and selects the source") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String page_path = "user://html_ui_styles/pick_page.html";
	write_file(page_path, "<body>\n<div id=\"a\" style=\"width: 200px; height: 60px; margin: 10px; padding: 4px\">\n\t<p id=\"b\" style=\"margin: 0\">Hello</p>\n</div>\n</body>\n");
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);

	const HtmlSourceTree &tree = editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	int a = -1, b = -1;
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "a") {
			a = n;
		}
		if (id && id->value == "b") {
			b = n;
		}
	}
	REQUIRE(a > 0);
	REQUIRE(b > 0);
	// Over the text of the paragraph, the paragraph; in the padding of the div around it, the div; outside both, neither.
	CHECK(editor->test_node_at(Point2(30, 26)) == b);
	CHECK(editor->test_node_at(Point2(19, 19)) == a);
	CHECK(editor->test_node_at(Point2(600, 500)) != a);

	// Hovering draws the box model with the name tag.
	editor->test_hover_node(a);
	CHECK(editor->get_overlay()->has_hover_box());
	CHECK(editor->get_overlay()->get_hover_label().begins_with("div#a  "));
	editor->test_hover_node(-1);
	CHECK_FALSE(editor->get_overlay()->has_hover_box());

	// Pick: a click selects the element, ends the pick and selects its start tag in the source.
	editor->test_set_picking(true);
	CHECK(editor->is_picking());
	editor->test_click_node(b);
	CHECK_FALSE(editor->is_picking());
	CHECK(editor->get_selected_node() == b);
	CHECK(editor->get_code_edit()->get_selected_text() == "<p id=\"b\" style=\"margin: 0\">");
	CHECK(editor->get_code_edit()->get_selection_from_line() == 2);

	// Esc ends it without selecting.
	editor->test_select_node(a);
	editor->test_set_picking(true);
	Ref<InputEventKey> esc;
	esc.instantiate();
	esc->set_keycode(Key::ESCAPE);
	esc->set_pressed(true);
	editor->input(esc);
	CHECK_FALSE(editor->is_picking());
	CHECK(editor->get_selected_node() == a);

	editor->clear_document();
	memdelete(editor);
}

} // namespace TestHtmlUIStylesPane

#endif // TOOLS_ENABLED
