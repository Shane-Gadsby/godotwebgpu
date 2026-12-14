/**************************************************************************/
/*  test_html_ui_devtools_panes.h                                         */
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

#include "test_html_ui_styles_pane.h"

#include "modules/html_ui/editor/computed_model.h"
#include "modules/html_ui/editor/html_ui_computed_pane.h"
#include "modules/html_ui/editor/style_tools.h"

// The leftovers of the Styles pane (task 243): a rule stays listed when nothing is left in it, a style attribute is edited from the
// "Inherited from" section of the element that holds it, the debugger tab brings the game to the file and says so when they had
// drifted apart, and the Computed pane lists each property's declarations. The undo and redo through the real EditorUndoRedoManager
// need a whole editor: tests/devtools_harness/run.sh.

namespace TestHtmlUIDevtools {

using namespace HtmlUI;
using namespace TestHtmlUIStylesPane;

static const char *DT_PAGE = "<!DOCTYPE html>\n"
							 "<html>\n"
							 "<head>\n"
							 "<link rel=\"stylesheet\" href=\"dt_test.css\">\n"
							 "</head>\n"
							 "<body>\n"
							 "<div id=\"outer\" class=\"wrap\" style=\"color: green; margin: 4px;\">\n"
							 "\t<p id=\"inner\" class=\"note\">Hello</p>\n"
							 "\t<p id=\"plain\">Plain</p>\n"
							 "</div>\n"
							 "</body>\n"
							 "</html>\n";

static const char *DT_CSS = ".wrap { font-size: 20px; }\n"
							".note {\n"
							"\tcolor: red;\n"
							"\tmargin: 1px;\n"
							"}\n"
							".zap { }\n";

static HtmlView *make_view(const String &p_html, const String &p_path, int p_width = 400) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(p_width, 300));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string(p_html, p_path);
	view->update_now();
	return view;
}

static void free_view(HtmlView *p_view) {
	p_view->get_parent()->remove_child(p_view);
	memdelete(p_view);
}

static Dictionary entry_for(const Array &p_entries, const String &p_selector, bool p_rule_only) {
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary e = p_entries[i];
		if (String(e["selector"]) == p_selector && bool(e.get("rule_only", false)) == p_rule_only) {
			return e;
		}
	}
	return Dictionary();
}

class RuleCatcher : public Object {
	GDCLASS(RuleCatcher, Object);

public:
	String requested;
	void got_rule(const String &p_key, const String &p_file, int p_line) { requested = vformat("%s|%s|%d", p_key, p_file, p_line); }
	static void _bind_methods() {}
};

static bool rules_have(const Vector<String> &p_rules, const String &p_text) {
	return rows_have(p_rules, p_text);
}

// ---- A rule with nothing left in it ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] a rule with no declaration, or only switched-off ones, is still a matched rule") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String html = "<!DOCTYPE html>\n<html><head><style>\n.a { color: red; }\n.a.b { }\n.c { /* margin: 1px; */ }\n.z { }\n</style></head>\n"
						"<body><p id=\"p\" class=\"a b c\">x</p><p id=\"q\" style=\"/* color: red; */\">y</p><p id=\"r\" style=\"\">z</p></body></html>\n";
	HtmlView *view = make_view(html, "user://html_ui_styles/dt_rules.html");
	const Array entries = view->get_matched_declarations(view->get_element_by_id("p"));
	// The rule with a declaration is listed by its declaration; the two without one by themselves, flagged, with no property.
	const Dictionary a = entry_for(entries, ".a", false);
	CHECK(String(a["property"]) == "color");
	CHECK_FALSE(bool(a.get("rule_only", false)));
	for (const char *selector : { ".a.b", ".c" }) {
		const Dictionary e = entry_for(entries, selector, true);
		INFO(selector);
		REQUIRE_FALSE(e.is_empty());
		CHECK(String(e["property"]).is_empty());
		CHECK(int(e["declaration_index"]) == -1);
		CHECK(int(e["rule_index"]) >= 0);
		CHECK(int(e["sheet_index"]) >= 0);
		CHECK(String(e["kind"]) == "style");
		CHECK(int(e["line"]) > 0);
	}
	CHECK(entry_for(entries, ".z", true).is_empty()); // It does not match this element.
	// The engine's own list: every rule that matches, and how many declarations each sets.
	Ref<HtmlElement> p = view->get_element_by_id("p");
	int with = 0, without = 0;
	for (const MatchedRule &m : view->get_style_engine().get_matched_rules(view->get_dom(), p->get_node())) {
		if (m.origin == ORIGIN_AUTHOR) { // The user agent's rules for <p> match too.
			(m.declaration_count > 0 ? with : without)++;
		}
	}
	CHECK(with == 1);
	CHECK(without == 2);
	// A style attribute that holds only a comment is the element's style rule, with nothing in it; an empty one is no rule.
	const Dictionary q = entry_for(view->get_matched_declarations(view->get_element_by_id("q")), "element.style", true);
	REQUIRE_FALSE(q.is_empty());
	CHECK(String(q["kind"]) == "inline");
	CHECK(String(q["property"]).is_empty());
	CHECK(entry_for(view->get_matched_declarations(view->get_element_by_id("r")), "element.style", true).is_empty());

	// Take every declaration out of `.a` at run time: the rule goes on matching.
	const Array sheets = view->get_sheet_list();
	REQUIRE(sheets.size() >= 1);
	const int sheet_index = Dictionary(sheets[sheets.size() - 1])["sheet_index"];
	CHECK(view->edit_sheet_source(sheet_index, ".a { }\n.a.b { }\n").is_empty());
	view->update_now();
	CHECK_FALSE(entry_for(view->get_matched_declarations(view->get_element_by_id("p")), ".a", true).is_empty());
	free_view(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the pane keeps an emptied rule listed and lets a declaration be added to it") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/dt_test.css";
	const String page_path = "user://html_ui_styles/dt_page.html";
	write_file(css_path, DT_CSS);
	write_file(page_path, DT_PAGE);
	HtmlView *view = make_view(DT_PAGE, page_path);
	Ref<HtmlElement> inner = view->get_element_by_id("inner");
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, inner->get_node()));
	HtmlUIStylesPane *pane = tab->get_styles_pane();
	CHECK(rules_have(pane->describe_rules(), ".note | dt_test.css:2 | 2"));

	// Switch both declarations off, one after the other, applying each to the game as the tab does.
	auto refresh = [&]() {
		Inspector::apply_edit(view, inner->get_node(), tab->get_last_live_edit());
		view->update_now();
		tab->test_set_element(Inspector::serialize_element(view, inner->get_node()));
	};
	REQUIRE(pane->test_toggle(".note", "color"));
	refresh();
	REQUIRE(pane->test_toggle(".note", "margin"));
	refresh();
	// Nothing in `.note` applies now, and the rule is still there with both of them, off, to switch back on.
	CHECK(FileAccess::get_file_as_string(css_path).contains("/* color: red; */"));
	CHECK(FileAccess::get_file_as_string(css_path).contains("/* margin: 1px; */"));
	CHECK(rules_have(pane->describe_rules(), ".note | dt_test.css:2 | 2"));
	CHECK(rules_have(pane->describe_rows(), ".note | color: red | off"));
	CHECK(rules_have(pane->describe_rows(), ".note | margin: 1px | off"));
	CHECK(inner->get_computed_style("color") != "rgb(255, 0, 0)");

	// Switch one back on: the rule has a declaration again and the game takes it.
	REQUIRE(pane->test_toggle(".note", "color"));
	refresh();
	CHECK(FileAccess::get_file_as_string(css_path).contains("\tcolor: red;"));
	CHECK(inner->get_computed_style("color") == "rgb(255, 0, 0)");

	// Remove what is live, then add to the rule that has nothing live: it is a rule still, so the pane has its "+".
	REQUIRE(pane->test_remove(".note", "color"));
	refresh();
	CHECK(rules_have(pane->describe_rules(), ".note | dt_test.css:2 | 1")); // margin, off.
	REQUIRE(pane->test_add(".note", "padding", "7px"));
	refresh();
	CHECK(FileAccess::get_file_as_string(css_path).contains("padding: 7px;"));
	CHECK(inner->get_computed_style("padding-top") == "7px");

	// A rule that was empty to begin with (`.zap { }`) lists on an element it matches, and takes a declaration.
	view->get_element_by_id("plain")->add_class("zap");
	view->update_now();
	tab->test_set_element(Inspector::serialize_element(view, view->get_element_by_id("plain")->get_node()));
	CHECK(rules_have(pane->describe_rules(), ".zap | dt_test.css:6 | 0"));
	REQUIRE(pane->test_add(".zap", "opacity", "0.5"));
	CHECK(FileAccess::get_file_as_string(css_path).contains(".zap { opacity: 0.5; }"));
	free_view(view);
	memdelete(tab);
}

// ---- An ancestor's style attribute ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the style attribute of an ancestor is edited from its Inherited section, in the file and in the game") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/dt_test.css";
	const String page_path = "user://html_ui_styles/dt_page.html";
	write_file(css_path, DT_CSS);
	write_file(page_path, DT_PAGE);
	HtmlView *view = make_view(DT_PAGE, page_path);
	Ref<HtmlElement> plain = view->get_element_by_id("plain");
	Ref<HtmlElement> outer = view->get_element_by_id("outer");
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	HtmlUIStylesPane *pane = tab->get_styles_pane();

	// `#plain` has no colour of its own: the green comes from the style attribute of #outer, listed under it, and only what inherits
	// (the margin does not).
	Vector<String> rows = pane->describe_rows();
	CHECK(rows_have(rows, "element.style | color: green |"));
	CHECK_FALSE(rows_have(rows, "element.style | margin: 4px |"));
	CHECK(rules_have(pane->describe_rules(), "element.style | style attribute | 1 inherited"));
	CHECK(plain->get_computed_style("color") == "rgb(0, 128, 0)");

	REQUIRE(pane->test_set_value("element.style", "color", "teal", true));
	CHECK(FileAccess::get_file_as_string(page_path) == String(DT_PAGE).replace("color: green; margin", "color: teal; margin"));
	Dictionary live = tab->get_last_live_edit();
	CHECK(String(live["kind"]) == "attribute");
	CHECK(String(live["value"]) == "color: teal; margin: 4px;");
	CHECK(int64_t(live["node"]) == int64_t(outer->get_node())); // The ancestor's, not the selected element's.
	CHECK(bool(Inspector::apply_edit(view, outer->get_node(), live)["ok"]));
	view->update_now();
	CHECK(plain->get_computed_style("color") == "rgb(0, 128, 128)");
	CHECK(outer->get_attribute("style") == "color: teal; margin: 4px;");

	// Off and on, a rename, an addition and a removal take the same way, and switching off everything that inherits keeps the rule.
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	REQUIRE(pane->test_toggle("element.style", "color", true));
	CHECK(FileAccess::get_file_as_string(page_path).contains("style=\"/* color: teal; */ margin: 4px;\""));
	Inspector::apply_edit(view, outer->get_node(), tab->get_last_live_edit());
	view->update_now();
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	CHECK(plain->get_computed_style("color") != "rgb(0, 128, 128)");
	CHECK(rows_have(pane->describe_rows(), "element.style | color: teal | off"));
	REQUIRE(pane->test_toggle("element.style", "color", true));
	Inspector::apply_edit(view, outer->get_node(), tab->get_last_live_edit());
	view->update_now();
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	REQUIRE(pane->test_add("element.style", "font-style", "italic", true));
	CHECK(FileAccess::get_file_as_string(page_path).contains("font-style: italic;"));
	Inspector::apply_edit(view, outer->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(plain->get_computed_style("font-style") == "italic");
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	REQUIRE(pane->test_remove("element.style", "font-style", true));
	CHECK_FALSE(FileAccess::get_file_as_string(page_path).contains("font-style"));

	// The same edit in the UI tab, which has the file open: its preview is the file.
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	const HtmlSourceTree &tree = editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	int plain_node = -1;
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "plain") {
			plain_node = n;
		}
	}
	REQUIRE(plain_node > 0);
	editor->test_select_node(plain_node);
	REQUIRE(editor->get_styles_pane()->test_set_value("element.style", "color", "navy", true));
	CHECK(FileAccess::get_file_as_string(page_path).contains("color: navy; margin: 4px;"));
	editor->clear_document();
	memdelete(editor);

	// An ancestor whose attribute holds nothing that inherits is no section; one that holds only a comment of what does is.
	write_file(page_path, String(DT_PAGE).replace("color: green; margin: 4px;", "margin: 4px;"));
	view->load_html_string(FileAccess::get_file_as_string(page_path), page_path);
	view->update_now();
	plain = view->get_element_by_id("plain");
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	for (const String &r : pane->describe_rules()) {
		const bool inherited_inline = r.begins_with("element.style") && r.ends_with("inherited"); // (The .wrap rule's font-size does inherit.)
		CHECK_FALSE(inherited_inline);
	}
	write_file(page_path, String(DT_PAGE).replace("color: green; margin: 4px;", "/* color: green; */ margin: 4px;"));
	view->load_html_string(FileAccess::get_file_as_string(page_path), page_path);
	view->update_now();
	plain = view->get_element_by_id("plain");
	tab->test_set_element(Inspector::serialize_element(view, plain->get_node()));
	CHECK(rules_have(pane->describe_rows(), "element.style | color: green | off"));
	CHECK_FALSE(rows_have(pane->describe_rows(), "element.style | margin: 4px |"));
	REQUIRE(pane->test_toggle("element.style", "color", true));
	CHECK(FileAccess::get_file_as_string(page_path).contains("style=\"color: green; margin: 4px;\""));

	free_view(view);
	memdelete(tab);
}

// ---- The game and the file ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the file is the source: the game is brought to it, and the edit says so when the game had drifted") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/drift_page.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);
	HtmlView *view = make_view(PAGE, page_path);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	HtmlUIStylesPane *pane = tab->get_styles_pane();

	// In step: no notice, and undo hands the game the file's old text.
	const String style_before = "\n\t#box { margin: 3px; }\n";
	REQUIRE(pane->test_set_value("#box", "margin", "5px"));
	CHECK_FALSE(pane->get_status_text().contains("not the file's"));
	CHECK(String(tab->get_last_live_undo()["text"]) == style_before);
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(box->get_computed_style("margin-top") == "5px");

	// Undo and redo are the file's text and the game's, both ways (what the undo manager calls).
	const Dictionary redo_live = tab->get_last_live_edit();
	tab->apply_style_text(page_path, PAGE, tab->get_last_live_undo());
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE));
	CHECK(box->get_computed_style("margin-top") == "3px");
	tab->apply_style_text(page_path, String(PAGE).replace("margin: 3px;", "margin: 5px;"), redo_live);
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(box->get_computed_style("margin-top") == "5px");
	tab->apply_style_text(page_path, PAGE, tab->get_last_live_undo());
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();

	// The game edits its own copy of the <style> element's sheet (a script, or another tool): it is no longer the file's text.
	const Array sheets = view->get_sheet_list();
	int sheet_index = -1;
	for (int i = 0; i < sheets.size(); i++) {
		if (String(Dictionary(sheets[i])["kind"]) == "style") {
			sheet_index = Dictionary(sheets[i])["sheet_index"];
		}
	}
	REQUIRE(sheet_index >= 0);
	const String game_text = style_before + "\t#box { line-height: 33px; }\n";
	CHECK(view->edit_sheet_source(sheet_index, game_text).is_empty());
	view->update_now();
	CHECK(box->get_computed_style("line-height") == "33px");
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_set_value("#box", "margin", "9px"));
	// The file has the edit and nothing of the game's; the game gets the file's text with the edit, and the pane says what happened.
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE).replace("margin: 3px;", "margin: 9px;"));
	CHECK(pane->get_status_text().contains("not the file's"));
	CHECK(pane->get_status_text().contains("drift_page.html"));
	CHECK(String(tab->get_last_live_edit()["text"]) == "\n\t#box { margin: 9px; }\n");
	CHECK(String(tab->get_last_live_undo()["text"]) == game_text); // Undo brings the game's own copy back, not the file's.
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(box->get_computed_style("margin-top") == "9px");
	CHECK(box->get_computed_style("line-height") != "33px");
	tab->apply_style_text(page_path, PAGE, tab->get_last_live_undo());
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	CHECK(FileAccess::get_file_as_string(page_path) == String(PAGE));
	CHECK(box->get_computed_style("line-height") == "33px");
	CHECK(box->get_computed_style("margin-top") == "3px");

	// The same for a style attribute edited in the game.
	Ref<HtmlElement> card = view->get_element_by_id("box");
	card->set_attribute("style", "padding: 2px; opacity: 0.9;");
	view->update_now();
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	REQUIRE(pane->test_set_value("element.style", "padding", "6px"));
	CHECK(pane->get_status_text().contains("not the file's"));
	CHECK(String(tab->get_last_live_edit()["value"]) == "padding: 6px;");
	CHECK(String(tab->get_last_live_undo()["value"]) == "padding: 2px; opacity: 0.9;");

	free_view(view);
	memdelete(tab);
}

// ---- The Computed pane ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the Styles pane lists a declaration the cascade drops, struck with a warning, and Computed does not trace it") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String html = "<!DOCTYPE html>\n<html><head><style>\n.bad { colour: red; width: banana; color: blue; }\n.only { opacty: 1; }\n</style></head>\n"
						"<body><p id=\"p\" class=\"bad only\" style=\"margin: oops; padding: 2px\">x</p></body></html>\n";
	const String path = "user://html_ui_styles/dt_invalid.html";
	write_file(path, html);
	HtmlView *view = make_view(html, path);
	Ref<HtmlElement> p = view->get_element_by_id("p");
	const Array entries = view->get_matched_declarations(p);
	int invalid = 0;
	for (const Variant &v : entries) {
		const Dictionary e = v;
		if (bool(e.get("invalid", false))) {
			invalid++;
			CHECK_FALSE(bool(e["overridden"]));
			CHECK_FALSE(String(e["invalid_reason"]).is_empty());
			CHECK(int(e["declaration_index"]) >= 0);
			CHECK(int(e["line"]) > 0);
		}
	}
	CHECK(invalid == 4); // colour, banana, opacty, margin: oops
	// The all-invalid rule is listed by its declaration, not by an empty entry of its own.
	for (const Variant &v : entries) {
		const Dictionary e = v;
		if (String(e["selector"]) == ".only") {
			CHECK_FALSE(bool(e.get("rule_only", false)));
		}
	}
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, p->get_node()));
	Vector<String> rows = tab->get_styles_pane()->describe_rows();
	CHECK(rows_have(rows, ".bad | colour: red | invalid marked"));
	CHECK(rows_have(rows, ".bad | width: banana | invalid marked"));
	CHECK(rows_have(rows, ".only | opacty: 1 | invalid marked"));
	CHECK(rows_have(rows, "element.style | margin: oops | invalid marked"));
	// The working ones are not struck, and the order is the file's.
	CHECK(rows_have(rows, ".bad | color: blue |"));
	CHECK(rows_have(rows, "element.style | padding: 2px |"));
	CHECK(rows.find(".bad | colour: red | invalid marked") >= 0);
	CHECK(rows.find(".bad | colour: red | invalid marked") < rows.find(".bad | width: banana | invalid marked"));
	CHECK(rows.find(".bad | width: banana | invalid marked") < rows.find(".bad | color: blue |"));
	// The tooltip says why.
	const Array sections = tab->get_styles_pane()->get_sections();
	bool said = false;
	for (const Variant &s : sections) {
		for (const Variant &r : Array(Dictionary(s).get("rules", Array()))) {
			for (const Variant &d : Array(Dictionary(r).get("decls", Array()))) {
				if (String(Dictionary(d).get("property", String())) == "colour") {
					said = StyleTools::declaration_tooltip(r, d, sections).contains("Unknown property name");
				}
			}
		}
	}
	CHECK(said);
	// Computed: the invalid `colour` (a typo of `color`) is not a trace of anything, and `color: blue` wins as before.
	tab->test_set_element(Inspector::serialize_element(view, p->get_node()));
	HtmlUIComputedPane *pane = tab->get_computed_pane();
	REQUIRE(pane->test_expand("color"));
	bool winner = false;
	for (const String &r : pane->describe_rows()) {
		CHECK_FALSE(r.contains("banana"));
		CHECK_FALSE(r.contains("colour"));
		winner = winner || r.contains(".bad | styles") || r.contains(".bad |");
	}
	CHECK(winner);
	memdelete(tab);
	free_view(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] an edit to a <link> sheet made in the running page survives the view rebuilding its sheets") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	write_file("user://html_ui_styles/ov_sheet.css", ".a { width: 10px; }\n");
	const String page = "<!DOCTYPE html><html><head><link rel=\"stylesheet\" href=\"ov_sheet.css\"></head><body><div id=\"d\" class=\"a\">x</div></body></html>";
	HtmlView *view = make_view(page, "user://html_ui_styles/ov_page.html");
	CHECK(view->get_element_by_id("d")->get_computed_style("width") == "10px");
	int link_index = -1;
	for (const Variant &v : view->get_sheet_list()) {
		if (String(Dictionary(v)["kind"]) == "link") {
			link_index = Dictionary(v)["sheet_index"];
		}
	}
	REQUIRE(link_index >= 0);
	CHECK(view->edit_sheet_source(link_index, ".a { width: 30px; }\n").is_empty());
	view->update_now();
	CHECK(view->get_element_by_id("d")->get_computed_style("width") == "30px");
	// Whatever makes the view rebuild its sheets (here a string sheet coming and going) read the file again: the edit is kept.
	view->add_stylesheet_string("p { color: red; }");
	view->update_now();
	view->clear_stylesheet_strings();
	view->update_now();
	CHECK(view->get_element_by_id("d")->get_computed_style("width") == "30px");
	// The edit is to this page: loading another one starts from the files.
	view->load_html_string(page, "user://html_ui_styles/ov_page2.html");
	view->update_now();
	CHECK(view->get_element_by_id("d")->get_computed_style("width") == "10px");
	free_view(view);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] the Computed model sorts the set properties first and groups by category") {
	CHECK(ComputedModel::category_of("margin-top") == "Layout");
	CHECK(ComputedModel::category_of("flex-grow") == "Layout");
	CHECK(ComputedModel::category_of("min-width") == "Layout");
	CHECK(ComputedModel::category_of("overflow-wrap") == "Text");
	CHECK(ComputedModel::category_of("overflow-x") == "Layout");
	CHECK(ComputedModel::category_of("font-size") == "Text");
	CHECK(ComputedModel::category_of("color") == "Text");
	CHECK(ComputedModel::category_of("color-scheme") == "Appearance");
	CHECK(ComputedModel::category_of("border-top-left-radius") == "Appearance");
	CHECK(ComputedModel::category_of("background-color") == "Appearance");
	CHECK(ComputedModel::category_of("transition-duration") == "Animation");
	CHECK(ComputedModel::category_of("-godot-ui-thing") == "Appearance");
	CHECK(ComputedModel::category_of("something-unknown") == "Other");

	Dictionary computed;
	computed["width"] = "10px";
	computed["color"] = "red";
	computed["opacity"] = "1";
	computed["font-size"] = "16px";
	computed["margin-top"] = "3px";
	Array defaults;
	defaults.push_back("opacity");
	// A declaration sets color and margin-top.
	Array sections;
	{
		Dictionary rule, decl_color, decl_margin;
		decl_color["property"] = "color";
		decl_color["value"] = "red";
		decl_margin["property"] = "margin";
		decl_margin["value"] = "3px";
		Array decls;
		decls.push_back(decl_color);
		decls.push_back(decl_margin);
		rule["decls"] = decls;
		rule["selector"] = ".a";
		Array rules;
		rules.push_back(rule);
		Dictionary section;
		section["rules"] = rules;
		sections.push_back(section);
	}
	ComputedModel::Options options;
	options.show_all = true;
	Array rows = ComputedModel::build_rows(computed, defaults, sections, "", options);
	REQUIRE(rows.size() == 5);
	CHECK(String(Dictionary(rows[0])["property"]) == "color"); // by name
	CHECK(String(Dictionary(rows[0])["group"]).is_empty());

	options.sort = ComputedModel::SORT_SET_FIRST;
	rows = ComputedModel::build_rows(computed, defaults, sections, "", options);
	CHECK(String(Dictionary(rows[0])["property"]) == "color");
	CHECK(String(Dictionary(rows[1])["property"]) == "margin-top");
	CHECK(String(Dictionary(rows[2])["property"]) == "font-size"); // then the rest, by name
	CHECK(String(Dictionary(rows[3])["property"]) == "opacity");
	CHECK(String(Dictionary(rows[4])["property"]) == "width");

	options.sort = ComputedModel::SORT_NAME;
	options.group = true;
	rows = ComputedModel::build_rows(computed, defaults, sections, "", options);
	Vector<String> order;
	for (const Variant &r : rows) {
		order.push_back(String(Dictionary(r)["group"]) + ":" + String(Dictionary(r)["property"]));
	}
	CHECK(order == Vector<String>({ "Layout:margin-top", "Layout:width", "Text:color", "Text:font-size", "Appearance:opacity" }));
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the Computed pane groups, sorts, and strikes a declaration that loses") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/computed_page2.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);
	HtmlView *view = make_view(PAGE, page_path);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	HtmlUIComputedPane *pane = tab->get_computed_pane();
	REQUIRE(pane != nullptr);

	pane->test_set_group(true);
	Vector<String> rows = pane->describe_rows();
	CHECK(rows.find("== Layout ==") >= 0);
	CHECK(rows.find("== Text ==") >= 0);
	CHECK(rows.find("== Layout ==") < rows.find("== Text =="));
	// A property is under its own heading.
	int margin = -1, text = rows.find("== Text ==");
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].begins_with("margin-top:")) {
			margin = i;
		}
	}
	CHECK(margin > rows.find("== Layout =="));
	CHECK(margin < text);
	pane->test_set_group(false);
	CHECK(pane->describe_rows().find("== Layout ==") < 0);

	// Open margin-top: the declaration that loses is drawn struck, the one that wins is not.
	REQUIRE(pane->test_expand("margin-top"));
	rows = pane->describe_rows();
	const int win = rows.find("    #box | computed_page2.html:6 | margin: 3px |");
	CHECK(win >= 0);
	CHECK_FALSE(pane->test_is_struck("margin-top", 0));
	CHECK(pane->test_is_struck("margin-top", 1));
	// Choosing a declaration still works from inside a group.
	pane->test_set_group(true);
	CHECK(pane->test_expand("margin-top"));
	CHECK(pane->test_is_struck("margin-top", 1));
	CHECK(pane->test_activate("margin-top", 0));
	memdelete(tab);
	free_view(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the Computed pane lists each property with the declarations that set it, the winner first") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/styles_test.css";
	const String page_path = "user://html_ui_styles/computed_page.html";
	write_file(css_path, PAGE_CSS);
	write_file(page_path, PAGE);
	HtmlView *view = make_view(PAGE, page_path);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	HtmlUIComputedPane *pane = tab->get_computed_pane();
	REQUIRE(pane != nullptr);

	// Only what is not at its initial value, or is set by a declaration. `opacity` is switched off in the file: not set at all.
	Vector<String> rows = pane->describe_rows();
	CHECK(rows_have(rows, "color: rgb(255, 0, 0)"));
	CHECK(rows_have(rows, "margin-top: 3px"));
	for (const String &r : rows) {
		CHECK_FALSE(r.begins_with("opacity:"));
		CHECK_FALSE(r.ends_with(" default"));
	}
	// Show all brings the rest back, marked.
	pane->test_set_show_all(true);
	CHECK(rows_have(pane->describe_rows(), "opacity: 1 default"));
	CHECK(pane->describe_rows().size() > rows.size());
	pane->test_set_show_all(false);

	// Open a property: `#box { margin: 3px }` wins over `.card { margin: 1px }`, which is struck; a shorthand is named as written.
	REQUIRE(pane->test_expand("margin-top"));
	rows = pane->describe_rows();
	CHECK(rows_have(rows, "    #box | computed_page.html:6 | margin: 3px |"));
	CHECK(rows_have(rows, "    .card | styles_test.css:2 | margin: 1px | struck"));
	// The declaration that gives the value is first.
	const int win = rows.find("    #box | computed_page.html:6 | margin: 3px |");
	const int lose = rows.find("    .card | styles_test.css:2 | margin: 1px | struck");
	CHECK(win >= 0);
	CHECK(win < lose);
	pane->test_expand("margin-top", false);
	// An inherited property with no declaration of the element's own comes from the nearest ancestor that sets it.
	REQUIRE(pane->test_expand("font-size"));
	CHECK(rows_have(pane->describe_rows(), "    .wrap | styles_test.css:1 | 20px | inherited from div#outer.wrap"));
	// The filter narrows by name or value.
	pane->test_set_filter("margin");
	rows = pane->describe_rows();
	CHECK(rows.size() >= 4);
	for (const String &r : rows) {
		if (!r.begins_with(" ")) {
			CHECK(r.begins_with("margin"));
		}
	}
	pane->test_set_filter("rgb(255, 0, 0)");
	CHECK(rows_have(pane->describe_rows(), "color: rgb(255, 0, 0)"));
	pane->test_set_filter("");

	// Choosing a declaration asks for its rule: the debugger tab shows it in the Styles pane.
	REQUIRE(pane->test_expand("color"));
	RuleCatcher *catcher = memnew(RuleCatcher);
	pane->connect("rule_requested", callable_mp(catcher, &RuleCatcher::got_rule));
	REQUIRE(pane->test_activate("color", 0));
	CHECK(catcher->requested.contains("styles_test.css"));
	CHECK(catcher->requested.contains("|3")); // `.card { color: red }` is on line 3.
	memdelete(catcher);
	CHECK(tab->get_styles_pane()->get_revealed_rule().contains(".card"));

	// A switched-off declaration is not a trace; a switched-on one is, at once.
	REQUIRE(tab->get_styles_pane()->test_toggle(".card", "color"));
	Inspector::apply_edit(view, box->get_node(), tab->get_last_live_edit());
	view->update_now();
	tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	CHECK(rows_have(pane->describe_rows(), "color: rgb(0, 128, 0)"));
	REQUIRE(pane->test_expand("color"));
	rows = pane->describe_rows();
	CHECK(rows_have(rows, "    .wrap | styles_test.css:1 | green | inherited from div#outer.wrap"));
	for (const String &r : rows) {
		CHECK_FALSE(r.contains(".card | styles_test.css:2 | color"));
	}

	free_view(view);
	memdelete(tab);
}

} // namespace TestHtmlUIDevtools

#endif // TOOLS_ENABLED
