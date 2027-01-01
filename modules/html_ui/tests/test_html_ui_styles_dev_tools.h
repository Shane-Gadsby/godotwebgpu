/**************************************************************************/
/*  test_html_ui_styles_dev_tools.h                                       */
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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/style_complete.h"
#include "modules/html_ui/editor/style_model.h"
#include "modules/html_ui/language/project_index.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_inspector.h"
#include "modules/html_ui/view/html_view.h"

// The Styles pane as the browsers' dev tools have it (task 732): the at-rules a rule sits in, the suggestions offered while a name or a
// value is typed, and Tab walking through the declarations. The edits themselves (value, name, switch, add, new rule) are
// test_html_ui_styles_pane.h; undo of them and the whole pane in a window are tests/editor_commands.

namespace TestHtmlUIStylesDevTools {

using namespace HtmlUI;

static bool has_label(const Vector<String> &p_labels, const String &p_label) {
	return p_labels.has(p_label);
}

// The ops the pane emits, as the host would receive them.
class OpCatcher : public Object {
	GDCLASS(OpCatcher, Object);

public:
	Vector<Dictionary> ops;
	void on_op(const Dictionary &p_edit) { ops.push_back(p_edit); }
};

static Dictionary make_decl(const String &p_property, const String &p_value, int p_line) {
	Dictionary d;
	d["property"] = p_property;
	d["value"] = p_value;
	d["important"] = false;
	d["overridden"] = false;
	d["invalid"] = false;
	d["invalid_reason"] = String();
	d["disabled"] = false;
	d["editable"] = true;
	d["declaration_index"] = p_line - 2;
	d["line"] = p_line;
	d["column"] = 2;
	return d;
}

// One editable rule `.a { display: block; color: red; margin: 1px }` in a sheet.
static Array one_rule_sections() {
	Dictionary rule;
	rule["key"] = "link|0|-1|0|.a";
	rule["kind"] = "link";
	rule["selector"] = ".a";
	rule["file"] = "res://x.css";
	rule["location"] = "x.css:1";
	rule["line"] = 1;
	rule["editable"] = true;
	rule["inherited"] = false;
	Array decls;
	decls.push_back(make_decl("display", "block", 2));
	decls.push_back(make_decl("color", "red", 3));
	decls.push_back(make_decl("margin", "1px", 4));
	rule["decls"] = decls;
	Array rules;
	rules.push_back(rule);
	Dictionary section;
	section["title"] = String();
	section["inherited"] = false;
	section["rules"] = rules;
	Array sections;
	sections.push_back(section);
	return sections;
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] suggestions for a name and a value come from the language service's own tables") {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://styles/theme.css", ":root { --ink: #223344; --accent: rebeccapurple; --gap: 8px; }\n");
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();

	StyleSuggestions names = StyleComplete::for_name("dis", snapshot);
	REQUIRE(names.items.size() > 0);
	bool all_start = true;
	bool has_display = false;
	for (const StyleSuggestion &s : names.items) {
		all_start = all_start && s.label.begins_with("dis");
		has_display = has_display || (s.label == "display" && s.insert == "display"); // No ": " for a name field.
	}
	CHECK(all_start);
	CHECK(has_display);
	CHECK(names.replace_from == 0);

	// A value: keywords of that property, from the word the caret is in.
	StyleSuggestions values = StyleComplete::for_value("display", "fl", snapshot);
	Vector<String> labels;
	for (const StyleSuggestion &s : values.items) {
		labels.push_back(s.label);
	}
	CHECK(has_label(labels, "flex"));
	CHECK(has_label(labels, "flow-root"));
	CHECK_FALSE(has_label(labels, "grid"));

	// The word after another: a shorthand's second part is completed and the first is kept.
	values = StyleComplete::for_value("margin", "1px au", snapshot);
	CHECK(values.replace_from == 4);
	labels.clear();
	for (const StyleSuggestion &s : values.items) {
		labels.push_back(s.label);
	}
	CHECK(has_label(labels, "auto"));

	// A stylesheet variable, with its value, and a swatch when it is a colour.
	values = StyleComplete::for_value("color", "var(--ac", snapshot);
	const StyleSuggestion *accent = nullptr;
	for (const StyleSuggestion &s : values.items) {
		if (s.label.contains("--accent")) {
			accent = &s;
		}
	}
	REQUIRE(accent != nullptr);
	CHECK(accent->has_color);
	CHECK(accent->detail.contains("rebeccapurple"));
	CHECK(accent->insert.contains("--accent"));

	// A number needs no list.
	CHECK(StyleComplete::for_value("width", "12", snapshot).items.is_empty());
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] a rule shows the at-rules it sits in, above its selector") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String css_path = "user://html_ui_styles/media_test.css";
	const String page_path = "user://html_ui_styles/media_page.html";
	const String css = ".wrap { color: green; }\n"
					   "@media (min-width: 100px) {\n"
					   "\t.card { margin: 7px; }\n"
					   "}\n"
					   "@media screen {\n"
					   "\t@supports (display: grid) {\n"
					   "\t\t.big { padding: 1px; }\n"
					   "\t}\n"
					   "}\n"
					   ".plain { opacity: 0.5; }\n";
	const String page = "<!DOCTYPE html>\n<html><head><link rel=\"stylesheet\" href=\"media_test.css\"></head>\n"
						"<body><div id=\"box\" class=\"wrap card big plain\">Hello</div></body></html>\n";
	{
		Ref<FileAccess> f = FileAccess::open(css_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(css);
		f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(page);
	}
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string(page, page_path);
	view->update_now();
	Ref<HtmlElement> box = view->get_element_by_id("box");
	REQUIRE(box.is_valid());
	const Dictionary element = Inspector::serialize_element(view, box->get_node());

	class Files : public StyleTextSource {
	public:
		HashMap<String, String> files;
		virtual String get_text(const String &p_file) const override {
			HashMap<String, String>::ConstIterator it = files.find(p_file);
			return it ? it->value : String();
		}
	} text;
	text.files[css_path] = css;
	text.files[page_path] = page;
	Dictionary context;
	context["html_file"] = page_path;
	const Array sections = StyleModel::build_sections(element["matched"], element["inherited"], context, text);

	HtmlUIStylesPane *pane = memnew(HtmlUIStylesPane);
	pane->set_sections(sections);
	CHECK(pane->test_get_conditions(".card") == Vector<String>({ "@media (min-width: 100px)" }));
	CHECK(pane->test_get_conditions(".big") == Vector<String>({ "@media screen", "@supports (display: grid)" }));
	CHECK(pane->test_get_conditions(".plain").is_empty());
	CHECK(pane->test_get_conditions(".wrap").is_empty());
	memdelete(pane);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] typing in a field offers suggestions, the arrows and Enter take one and write the declaration") {
	HtmlUIStylesPane *pane = memnew(HtmlUIStylesPane);
	SceneTree::get_singleton()->get_root()->add_child(pane);
	pane->set_sections(one_rule_sections());
	OpCatcher catcher;
	pane->connect("style_op", callable_mp(&catcher, &OpCatcher::on_op));

	// A value: `fl` offers the display keywords that start with it, the best first.
	Vector<String> labels = pane->test_type(".a", "display", false, "fl");
	REQUIRE(labels.size() >= 2);
	CHECK(labels[0] == "flex");
	CHECK(pane->test_complete_open());

	// Down moves to the next, Enter writes it as the value and the pane says so as an edit.
	REQUIRE(pane->test_key(".a", "display", false, Key::DOWN));
	CHECK(pane->test_complete_open());
	REQUIRE(pane->test_key(".a", "display", false, Key::ENTER));
	CHECK_FALSE(pane->test_complete_open());
	REQUIRE(catcher.ops.size() == 1);
	CHECK(String(catcher.ops[0]["kind"]) == "set_value");
	CHECK(String(catcher.ops[0]["value"]) == labels[1]);

	// Esc closes the list and keeps what was typed.
	labels = pane->test_type(".a", "color", false, "re");
	CHECK(has_label(labels, "red"));
	REQUIRE(pane->test_key(".a", "color", false, Key::ESCAPE));
	CHECK_FALSE(pane->test_complete_open());
	CHECK(catcher.ops.size() == 1);

	// A name: `pad` offers padding and not margin; accepting it writes the name only.
	labels = pane->test_type(".a", "margin", true, "pad");
	CHECK(has_label(labels, "padding"));
	CHECK_FALSE(has_label(labels, "margin"));
	REQUIRE(pane->test_complete_accept());
	CHECK(pane->test_get_field(".a", "margin", true) == "padding");
	CHECK_FALSE(pane->test_complete_open());

	// Where nothing fits there is no list, and Enter is the plain commit.
	CHECK(pane->test_type(".a", "margin", false, "12").is_empty());
	CHECK_FALSE(pane->test_complete_open());

	SceneTree::get_singleton()->get_root()->remove_child(pane);
	memdelete(pane);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] Tab goes from a name to its value to the next declaration, and Shift+Tab back") {
	HtmlUIStylesPane *pane = memnew(HtmlUIStylesPane);
	SceneTree::get_singleton()->get_root()->add_child(pane);
	pane->set_sections(one_rule_sections());
	OpCatcher catcher;
	pane->connect("style_op", callable_mp(&catcher, &OpCatcher::on_op));

	REQUIRE(pane->test_key(".a", "display", true, Key::TAB));
	CHECK(pane->test_get_focus() == ".a | display | value");
	REQUIRE(pane->test_key(".a", "display", false, Key::TAB));
	CHECK(pane->test_get_focus() == ".a | color | name");
	REQUIRE(pane->test_key(".a", "color", true, Key::TAB));
	CHECK(pane->test_get_focus() == ".a | color | value");
	REQUIRE(pane->test_key(".a", "color", false, Key::TAB, true));
	CHECK(pane->test_get_focus() == ".a | color | name");
	REQUIRE(pane->test_key(".a", "color", true, Key::TAB, true));
	CHECK(pane->test_get_focus() == ".a | display | value");
	REQUIRE(pane->test_key(".a", "display", false, Key::TAB, true));
	CHECK(pane->test_get_focus() == ".a | display | name");
	// Nothing was changed on the way, so nothing was written.
	CHECK(catcher.ops.is_empty());

	// After the last value a blank declaration opens, as the dev tools do.
	REQUIRE(pane->test_key(".a", "margin", false, Key::TAB));
	CHECK(pane->test_get_focus() == ".a | (new) | name");
	// A blank name has nowhere to go yet.
	CHECK(catcher.ops.is_empty());

	// A changed value is written on the way: one edit, and the focus is on the next name.
	pane->set_sections(one_rule_sections());
	REQUIRE(pane->test_set_field(".a", "display", false, "grid"));
	REQUIRE(pane->test_key(".a", "display", false, Key::TAB));
	REQUIRE(catcher.ops.size() == 1);
	CHECK(String(catcher.ops[0]["kind"]) == "set_value");
	CHECK(String(catcher.ops[0]["value"]) == "grid");
	CHECK(pane->test_get_focus() == ".a | color | name");

	SceneTree::get_singleton()->get_root()->remove_child(pane);
	memdelete(pane);
}

} // namespace TestHtmlUIStylesDevTools

#endif // TOOLS_ENABLED
