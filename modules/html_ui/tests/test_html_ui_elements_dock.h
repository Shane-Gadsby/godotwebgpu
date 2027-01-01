/**************************************************************************/
/*  test_html_ui_elements_dock.h                                          */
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
#include "editor/docks/editor_dock.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_elements_dock.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_view.h"

// The element tree as a dock below Scene, with FileSystem (task 730): the tree, its filter and the Elements list are in an EditorDock that Godot's dock
// system places, not on the UI screen; choosing an element in the tree selects it in the designer and the other way round; what the
// dock holds is kept while the screen is left and come back to. (The command palette finding "html ui" with the space is checked in a
// real editor, tests/editor_commands: the palette cannot be searched from a test.)

namespace TestHtmlUIElementsDock {

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<body>\n"
						  "\t<div id=\"a\">A</div>\n"
						  "\t<div id=\"b\" class=\"x\">B</div>\n"
						  "\t<section id=\"c\"><p id=\"d\">D</p></section>\n"
						  "</body>\n"
						  "</html>\n";

static HtmlUIEditor *open_page(const String &p_name = "dock_page.html", const char *p_text = PAGE) {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_dock"));
	const String page_path = "user://html_ui_dock/" + p_name;
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_text);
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

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementsDock] the element tree is in a dock below Scene, not on the UI screen") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	HtmlUIElementsDock *dock = editor->get_elements_dock();
	REQUIRE(dock != nullptr);
	CHECK(dock->get_default_slot() == EditorDock::DOCK_SLOT_LEFT_BR); // The slot of the FileSystem dock.
	CHECK(dock->get_display_title() == "HTML");
	CHECK(dock->get_available_layouts().has_flag(EditorDock::DOCK_LAYOUT_FLOATING));
	CHECK(dock->get_dock_shortcut().is_valid());
	CHECK(dock->get_parent() == nullptr); // Added to the dock manager by the plugin; a screen of a test has no manager.

	Tree *tree = editor->get_dom_tree();
	REQUIRE(tree != nullptr);
	CHECK(dock->is_ancestor_of(tree));
	CHECK_FALSE(editor->is_ancestor_of(tree)); // Nothing of the tree is left on the screen.
	CHECK_FALSE(editor->is_ancestor_of(dock));
	CHECK(dock->is_ancestor_of(editor->get_dom_filter()));

	// Every element of the page is in it.
	Vector<int> elements;
	editor->get_source_tree().get_elements(elements);
	CHECK(elements.size() == 6); // html, body, the two divs, the section and its p.
	for (int n : elements) {
		CHECK(editor->get_dom_item(n) != nullptr);
	}
	memdelete(editor); // Frees the dock that no manager has.
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementsDock] choosing an element in the dock selects it in the designer, and selecting in the designer chooses it in the dock") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	Tree *tree = editor->get_dom_tree();
	const int a = node_with_id(editor, "a");
	const int b = node_with_id(editor, "b");
	REQUIRE(a > 0);
	REQUIRE(b > 0);

	// Dock to designer.
	editor->get_dom_item(b)->select(0);
	CHECK(editor->get_selected_node() == b);
	editor->get_dom_item(a)->select(0);
	CHECK(editor->get_selected_node() == a);

	// Designer to dock.
	editor->test_select_node(b);
	REQUIRE(tree->get_selected() != nullptr);
	CHECK(int(tree->get_selected()->get_metadata(0)) == b);
	editor->test_select_node(-1);
	CHECK(tree->get_selected() == nullptr);

	// Selecting an element of the page by another way (Select Parent) moves the dock's selection too.
	editor->test_select_node(node_with_id(editor, "d"));
	CHECK(HtmlUI::HtmlUICommands::run(editor, HtmlUI::HtmlUICommands::find("html_ui/select_parent")));
	REQUIRE(tree->get_selected() != nullptr);
	CHECK(int(tree->get_selected()->get_metadata(0)) == node_with_id(editor, "c"));
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][ElementsDock] the filter shows the elements that match and those around them, and the dock keeps its state while the screen is left") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	LineEdit *filter = editor->get_dom_filter();
	REQUIRE(filter != nullptr);
	const int a = node_with_id(editor, "a");
	const int b = node_with_id(editor, "b");
	const int p = node_with_id(editor, "d");
	const int section = node_with_id(editor, "c");

	// Filtering on a class: the element, and the html and body around it; the rest is hidden.
	filter->set_text(".x");
	filter->emit_signal(SceneStringName(text_changed), ".x");
	CHECK(editor->get_dom_item(b)->is_visible());
	CHECK_FALSE(editor->get_dom_item(a)->is_visible());
	CHECK_FALSE(editor->get_dom_item(p)->is_visible());
	CHECK(editor->get_dom_item(b)->get_parent()->is_visible()); // The body.

	// A match deep in the page opens the branches above it.
	filter->set_text("P#D");
	filter->emit_signal(SceneStringName(text_changed), "P#D"); // Case does not matter.
	CHECK(editor->get_dom_item(p)->is_visible());
	CHECK(editor->get_dom_item(section)->is_visible());
	CHECK_FALSE(editor->get_dom_item(section)->is_collapsed());
	CHECK_FALSE(editor->get_dom_item(b)->is_visible());

	// What the screen forgets when it is left: nothing, the dock is not part of it. The selection and the filter stay, and a choice in
	// the dock still reaches the designer while the screen is hidden.
	editor->test_select_node(p);
	editor->hide();
	CHECK(filter->get_text() == "P#D");
	CHECK(int(editor->get_dom_tree()->get_selected()->get_metadata(0)) == p);
	editor->get_dom_item(p)->select(0);
	CHECK(editor->get_selected_node() == p);
	editor->show();
	CHECK(filter->get_text() == "P#D");
	CHECK(editor->get_selected_node() == p);
	CHECK(editor->get_dom_item(p)->is_visible());
	CHECK_FALSE(editor->get_dom_item(a)->is_visible());

	// Another page is another filter.
	HtmlUIEditor *other = open_page("dock_other.html", "<!DOCTYPE html>\n<html>\n<body>\n<div id=\"o\">O</div>\n</body>\n</html>\n");
	other->get_dom_filter()->set_text("zzz");
	Ref<Resource> doc = memnew(Resource);
	doc->set_path("user://html_ui_dock/dock_page.html", true);
	other->edit_document(doc);
	CHECK(other->get_dom_filter()->get_text().is_empty());

	// An empty filter shows everything.
	filter->set_text("");
	filter->emit_signal(SceneStringName(text_changed), "");
	CHECK(editor->get_dom_item(a)->is_visible());
	CHECK(editor->get_dom_item(b)->is_visible());
	memdelete(other);
	memdelete(editor);
}

} // namespace TestHtmlUIElementsDock

#endif // TOOLS_ENABLED
