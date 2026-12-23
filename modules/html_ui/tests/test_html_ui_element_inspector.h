/**************************************************************************/
/*  test_html_ui_element_inspector.h                                      */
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
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_element_inspector.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_view.h"

// The selected element as an object for Godot's Inspector (task 731): selecting an element fills it, a set on one of its properties writes
// the page source, and the raw attributes are a list that can grow and shrink. (That the Inspector dock shows it, that an edit is one
// undo step and that undo restores it need a whole editor: tests/editor_commands/run.sh.)

namespace TestHtmlUIElementInspector {

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<body>\n"
						  "\t<div id=\"a\">A</div>\n"
						  "\t<div id=\"b\" class=\"x y\" data-n=\"1\" style=\"color: red; width: 10px;\">B</div>\n"
						  "\t<section id=\"c\"><p id=\"d\">D</p></section>\n"
						  "</body>\n"
						  "</html>\n";

static HtmlUIEditor *open_page(const char *p_page = PAGE) {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_inspector"));
	const String page_path = "user://html_ui_inspector/inspector_page.html";
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_page);
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	return editor;
}

static int node_with_id(HtmlUIEditor *p_editor, const String &p_id) {
	const HtmlUI::HtmlSourceTree &tree = p_editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	for (int n : elements) {
		const HtmlUI::HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == p_id) {
			return n;
		}
	}
	return -1;
}

static bool has_path(const PackedStringArray &p_paths, const String &p_path) {
	return p_paths.has(p_path);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementInspector] selecting an element fills the Inspector's object with its id, classes, text, styles and raw attributes") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	HtmlUIElementProperties *props = editor->get_element_properties();
	REQUIRE(props != nullptr);

	// Nothing selected: nothing to show.
	editor->test_select_node(-1);
	CHECK_FALSE(props->has_element());
	CHECK(props->get_property_paths().is_empty());

	editor->test_select_node(node_with_id(editor, "b"));
	REQUIRE(props->has_element());
	const PackedStringArray paths = props->get_property_paths();
	CHECK(has_path(paths, "element/id"));
	CHECK(has_path(paths, "element/class"));
	CHECK(has_path(paths, "text/content")); // A div that holds only text.
	for (const char *group_property : { "text/color", "text/font_size", "box/width", "box/padding_top", "layout/display", "look/background_color", "look/opacity" }) {
		CHECK_MESSAGE(has_path(paths, group_property), group_property);
	}
	CHECK(has_path(paths, "raw_attributes/data-n"));
	CHECK(has_path(paths, "raw_attributes/style")); // Always there, so the first style written does not change the rows.
	CHECK_FALSE(has_path(paths, "raw_attributes/id")); // The id and the classes are in the first group, once.
	CHECK_FALSE(has_path(paths, "raw_attributes/class"));
	CHECK(has_path(paths, "raw_attributes/_add"));
	// The groups come in the order a beginner reads them: the element, its text, its box, its layout, its look, then the raw list.
	CHECK(paths.find("element/id") < paths.find("text/color"));
	CHECK(paths.find("text/color") < paths.find("box/width"));
	CHECK(paths.find("box/width") < paths.find("layout/display"));
	CHECK(paths.find("layout/display") < paths.find("look/opacity"));
	CHECK(paths.find("look/opacity") < paths.find("raw_attributes/data-n"));

	// The values are what the page says.
	CHECK(String(props->get("element/id")) == "b");
	CHECK(String(props->get("element/class")) == "x y");
	CHECK(String(props->get("text/content")) == "B");
	CHECK(String(props->get("raw_attributes/data-n")) == "1");
	CHECK(String(props->get("raw_attributes/style")) == "color: red; width: 10px;");
	CHECK(String(props->get("text/color")) == "red"); // The element's own style attribute first, as written.
	CHECK(String(props->get("box/width")) == "10px");
	// A style the attribute does not say is the one the page computed: the row shows what the element looks like.
	CHECK_FALSE(String(props->get("text/font_size")).is_empty());
	CHECK(String(props->get("layout/display")) == "block");
	editor->test_select_node(node_with_id(editor, "a"));
	CHECK(has_path(props->get_property_paths(), "raw_attributes/style")); // An element with no style attribute has the row, empty.
	CHECK(String(props->get("raw_attributes/style")).is_empty());
	editor->test_select_node(node_with_id(editor, "b"));
	// Words a person reads, not CSS names.
	CHECK(props->get_label_of("text/color") == "Text Color");
	CHECK(props->get_label_of("box/padding_top") == "Padding Top");
	CHECK(props->get_label_of("element/class") == "Classes");
	CHECK(props->get_label_of("raw_attributes/data-n") == "data-n"); // A raw attribute keeps the name it has in the page.

	// An element with children has no text row, and a button of the page has its own attributes.
	editor->test_select_node(node_with_id(editor, "c"));
	CHECK_FALSE(has_path(props->get_property_paths(), "text/content"));
	CHECK(String(props->get("element/id")) == "c");
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementInspector] a set on a row writes the page source, one declaration at a time, and an empty value takes it out") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	HtmlUIElementProperties *props = editor->get_element_properties();
	const int a = node_with_id(editor, "a");
	const int b = node_with_id(editor, "b");

	// A style on an element with no style attribute: the attribute is made, with that one declaration.
	editor->test_select_node(a);
	const PackedStringArray rows_before = props->get_property_paths();
	props->set("text/color", "#ff0000");
	CHECK(editor->get_source().contains("<div id=\"a\" style=\"color: #ff0000;\">A</div>"));
	CHECK(props->get_property_paths() == rows_before); // The first style written does not change the rows under the hand that wrote it.
	CHECK(String(props->get("raw_attributes/style")) == "color: #ff0000;");
	CHECK(String(props->get("text/color")) == "#ff0000");
	CHECK(props->property_can_revert("text/color"));
	// Another style joins it, and one that is there changes in place (no second `color`).
	props->set("box/width", "50%");
	props->set("text/color", "#00ff00");
	CHECK(editor->get_source().contains("<div id=\"a\" style=\"color: #00ff00; width: 50%;\">A</div>"));
	// An empty value takes a declaration out; the last one takes the attribute with it.
	props->set("box/width", "");
	props->set("text/color", "");
	CHECK(editor->get_source().contains("<div id=\"a\">A</div>"));
	CHECK_FALSE(props->property_can_revert("text/color"));

	// On an element that has a style attribute the other declarations stay as they were written.
	editor->test_select_node(b);
	props->set("text/color", "blue");
	CHECK(editor->get_source().contains("style=\"color: blue; width: 10px;\""));
	props->set("look/opacity", "0.5");
	CHECK(editor->get_source().contains("style=\"color: blue; width: 10px; opacity: 0.5;\""));

	// Id, classes and text.
	props->set("element/id", "bee");
	CHECK(editor->get_source().contains("id=\"bee\""));
	props->set("element/class", "  one   two ");
	CHECK(editor->get_source().contains("class=\"one two\""));
	props->set("element/class", "");
	CHECK_FALSE(editor->get_source().contains("class=\"one two\""));
	props->set("text/content", "Hello & goodbye");
	CHECK(editor->get_source().contains(">Hello &amp; goodbye</div>"));
	CHECK(String(props->get("text/content")) == "Hello & goodbye");
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementInspector] the raw attribute list: edit, add and remove") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	HtmlUIElementProperties *props = editor->get_element_properties();
	editor->test_select_node(node_with_id(editor, "b"));

	props->set("raw_attributes/data-n", "2");
	CHECK(editor->get_source().contains("data-n=\"2\""));
	CHECK(String(props->get("raw_attributes/data-n")) == "2");

	props->add_attribute("Title", "Hi there");
	CHECK(editor->get_source().contains("title=\"Hi there\""));
	CHECK(has_path(props->get_property_paths(), "raw_attributes/title")); // The rows are made again.
	CHECK(String(props->get("raw_attributes/title")) == "Hi there");

	props->remove_attribute("data-n");
	CHECK_FALSE(editor->get_source().contains("data-n"));
	CHECK_FALSE(has_path(props->get_property_paths(), "raw_attributes/data-n"));
	CHECK(has_path(props->get_property_paths(), "raw_attributes/title"));

	// An empty name adds nothing.
	const String before = editor->get_source();
	props->add_attribute("  ", "x");
	CHECK(editor->get_source() == before);
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementInspector] a component's exported variables are rows of the Inspector, typed, and writing one writes the attribute (task 636)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	GDScriptLanguage::get_singleton()->init();
	{
		Ref<GDScript> script;
		script.instantiate();
		script->set_source_code(
				"extends HtmlComponent\n"
				"enum Mode { SMALL, BIG }\n"
				"@export var max_hp: int = 3\n"
				"@export var enabled: bool = false\n"
				"@export var tint: Color = Color.WHITE\n"
				"@export var mode: Mode = Mode.SMALL\n"
				"@export var title_text: String = \"none\"\n"
				"@export var data: Resource\n"
				"var private_state = 1\n");
		REQUIRE(script->reload() == OK);
		HtmlView::register_component_source("stat-bar", "<b></b>", script);
		HtmlUIEditor *editor = open_page("<!DOCTYPE html>\n<html>\n<body>\n\t<stat-bar id=\"s\" max-hp=\"5\" tint=\"red\"></stat-bar>\n\t<div id=\"plain\">x</div>\n</body>\n</html>\n");
		HtmlUIElementProperties *props = editor->get_element_properties();
		editor->test_select_node(node_with_id(editor, "s"));
		const PackedStringArray paths = props->get_property_paths();
		for (const char *path : { "component/max_hp", "component/enabled", "component/tint", "component/mode", "component/title_text" }) {
			CHECK_MESSAGE(has_path(paths, path), path);
		}
		CHECK_FALSE(has_path(paths, "component/data")); // an Object is not text: bind:attr passes it
		CHECK_FALSE(has_path(paths, "component/private_state"));
		CHECK(paths.find("element/class") < paths.find("component/max_hp"));
		// Typed values, as the page says them; the script's default where it says nothing.
		CHECK(props->get("component/max_hp").get_type() == Variant::INT);
		CHECK(int(props->get("component/max_hp")) == 5);
		CHECK(Color(props->get("component/tint")) == Color(1, 0, 0));
		CHECK(bool(props->get("component/enabled")) == false);
		CHECK(String(props->get("component/title_text")) == "none");
		CHECK(props->property_can_revert("component/max_hp"));
		CHECK_FALSE(props->property_can_revert("component/enabled"));
		// The row for an enum is a dropdown of the script's names.
		bool found_enum = false;
		List<PropertyInfo> list;
		props->get_property_list(&list);
		for (const PropertyInfo &p : list) {
			if (p.name == "component/mode") {
				found_enum = true;
				CHECK(p.type == Variant::INT);
				CHECK(p.hint == PROPERTY_HINT_ENUM);
				CHECK(p.hint_string.contains("Big"));
			}
		}
		CHECK(found_enum);

		// A set writes the attribute, as the source says it.
		props->set("component/max_hp", 9);
		CHECK(editor->get_source().contains("max-hp=\"9\""));
		props->set("component/enabled", true);
		CHECK(editor->get_source().contains("enabled=\"true\""));
		props->set("component/mode", 1);
		CHECK(editor->get_source().contains("mode=\"Big\""));
		props->set("component/tint", Color(0, 1, 0));
		CHECK(editor->get_source().contains("tint=\"#00ff00\""));
		CHECK(Color(props->get("component/tint")) == Color(0, 1, 0));
		// Setting the default takes the attribute out.
		props->set("component/max_hp", 3);
		CHECK_FALSE(editor->get_source().contains("max-hp"));
		props->set("component/enabled", false);
		CHECK_FALSE(editor->get_source().contains("enabled="));

		// An element that is not a component has none of these rows.
		editor->test_select_node(node_with_id(editor, "plain"));
		CHECK_FALSE(has_path(props->get_property_paths(), "component/max_hp"));
		memdelete(editor);
		HtmlView::unregister_component("stat-bar");
	}
	GDScriptLanguage::get_singleton()->finish();
}

} // namespace TestHtmlUIElementInspector

#endif // TOOLS_ENABLED
