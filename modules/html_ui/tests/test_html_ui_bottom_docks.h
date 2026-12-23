/**************************************************************************/
/*  test_html_ui_bottom_docks.h                                           */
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
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/tab_container.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_bottom_docks.h"
#include "modules/html_ui/editor/html_ui_commands.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_view.h"

// Source and the cascade in Godot's bottom panel, the page all the main screen (task 733, A5 of the editor redesign): the Source view and the
// Styles, Computed, Layout... tabs are EditorDocks the dock system places, the page is under the toolbar with nothing beside or under it, the tools
// of the bar are icons, and every command and key of the command table still works. (The real bottom panel, the sizes and Godot's layout memory
// are checked in a real editor: tests/editor_fit and tests/editor_commands.)

namespace TestHtmlUIBottomDocks {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<body>\n"
						  "\t<div id=\"a\">A</div>\n"
						  "\t<div id=\"b\" class=\"x\">B</div>\n"
						  "</body>\n"
						  "</html>\n";

static HtmlUIEditor *open_page() {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_bottom"));
	const String page_path = "user://html_ui_bottom/bottom_page.html";
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(PAGE);
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	return editor;
}

static int node_with_id(HtmlUIEditor *p_editor, const String &p_id) {
	const HtmlSourceTree &tree = p_editor->get_source_tree();
	Vector<int> elements;
	tree.get_elements(elements);
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == p_id) {
			return n;
		}
	}
	return -1;
}

static int index_of(const String &p_id) {
	const int index = HtmlUICommands::find(p_id);
	REQUIRE_MESSAGE(index >= 0, "no command ", p_id);
	return index;
}

static void collect_buttons(::Node *p_from, Vector<Button *> &r_out) {
	for (int i = 0; i < p_from->get_child_count(); i++) {
		::Node *c = p_from->get_child(i);
		Button *b = Object::cast_to<Button>(c);
		if (b) {
			r_out.push_back(b);
		}
		collect_buttons(c, r_out);
	}
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][BottomDocks] the Source view and the cascade are docks of the bottom panel, not parts of the UI screen") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	HtmlUISourceDock *source = editor->get_source_dock();
	HtmlUIStylesDock *styles = editor->get_styles_dock();
	REQUIRE(source != nullptr);
	REQUIRE(styles != nullptr);
	CHECK(source->get_default_slot() == EditorDock::DOCK_SLOT_BOTTOM);
	CHECK(styles->get_default_slot() == EditorDock::DOCK_SLOT_BOTTOM);
	CHECK(source->get_display_title() == "HTML Source");
	CHECK(styles->get_display_title() == "HTML Styles");
	CHECK(source->get_dock_shortcut().is_valid());
	CHECK(styles->get_dock_shortcut().is_valid());
	// Godot's dock system moves them: to a side or the bottom corners, and into a window.
	for (EditorDock *dock : { (EditorDock *)source, (EditorDock *)styles }) {
		CHECK(dock->get_available_layouts().has_flag(EditorDock::DOCK_LAYOUT_HORIZONTAL));
		CHECK(dock->get_available_layouts().has_flag(EditorDock::DOCK_LAYOUT_VERTICAL));
		CHECK(dock->get_available_layouts().has_flag(EditorDock::DOCK_LAYOUT_FLOATING));
		CHECK(dock->get_parent() == nullptr); // Added to the dock manager by the plugin; a screen of a test has none.
	}

	// What is inside each, and nothing of it left on the screen.
	CHECK(source->is_ancestor_of(editor->get_code_edit()));
	CHECK_FALSE(editor->is_ancestor_of(editor->get_code_edit()));
	REQUIRE(editor->get_tabs() != nullptr);
	CHECK(styles->is_ancestor_of(editor->get_tabs()));
	CHECK_FALSE(editor->is_ancestor_of(editor->get_tabs()));
	CHECK(editor->get_tabs()->get_tab_count() >= 8);
	CHECK(styles->is_ancestor_of(editor->get_box_model()));

	// The page is what the screen is: under the bar, in no splitter, with no panel beside it or under it.
	Control *page = editor->get_preview_scroll();
	REQUIRE(page != nullptr);
	CHECK(editor->is_ancestor_of(page));
	CHECK(page->get_parent()->get_parent() == editor); // The screen's one column: bar, page, status line.
	CHECK(editor->find_children("*", "SplitContainer", true, false).is_empty());
	CHECK(editor->find_children("*", "TabContainer", true, false).is_empty());
	CHECK(editor->find_children("*", "CodeEdit", true, false).is_empty());
	memdelete(editor); // Frees the docks that no manager has.
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][BottomDocks] the bar has icon tools and no Source or Side by side switch") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	Vector<Button *> buttons;
	collect_buttons(editor, buttons);
	int tools = 0;
	for (Button *b : buttons) {
		CHECK_MESSAGE(b->get_text() != "Source", "a Source switch is on the bar");
		CHECK_MESSAGE(b->get_text() != "Side by side", "a Side by side switch is on the bar");
		const String name = b->get_name();
		if (name == "PickTool" || name == "DesignTool" || name == "MoveResizeTool" || name == "SnapTool") {
			tools++;
			CHECK_MESSAGE(b->is_toggle_mode(), name);
			CHECK_MESSAGE(b->get_text().is_empty(), name, " has words next to its icon");
			CHECK_MESSAGE(!b->get_tooltip_text().is_empty(), name, " has no tooltip");
			CHECK_MESSAGE(!b->get_accessibility_name().is_empty(), name, " has no name for a screen reader");
		}
	}
	CHECK(tools == 4);
	// They are the toggles of their commands.
	CHECK_FALSE(editor->is_picking());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/pick_element")));
	CHECK(editor->is_picking());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/pick_element")));
	CHECK_FALSE(editor->is_picking());
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][BottomDocks] Show or Hide Source, Show in Source and the panel commands bring the docks up") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	// A screen with no dock manager keeps its docks as plain controls: shown to begin with, as the Source view was.
	CHECK(editor->is_source_shown());
	CHECK(editor->is_styles_shown());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/toggle_source")));
	CHECK_FALSE(editor->is_source_shown());
	CHECK(HtmlUICommands::unavailable(editor, index_of("html_ui/toggle_comment")) == "Show the Source first.");
	// Show in Source shows it, with the element's tag selected.
	editor->test_select_node(node_with_id(editor, "b"));
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/show_in_source")));
	CHECK(editor->is_source_shown());
	CHECK(editor->get_code_edit()->get_selected_text().begins_with("<div id=\"b\""));

	// A panel command shows the Styles dock and its tab; so does anything that needs a pane (Design brings up its panel).
	editor->show_styles(false);
	CHECK_FALSE(editor->is_styles_shown());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/show_computed")));
	CHECK(editor->is_styles_shown());
	CHECK(editor->get_tabs()->get_tab_title(editor->get_tabs()->get_current_tab()) == "Computed");
	editor->show_styles(false);
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/show_styles")));
	CHECK(editor->is_styles_shown());
	CHECK(editor->get_tabs()->get_tab_title(editor->get_tabs()->get_current_tab()) == "Styles");
	// Floating and putting it back is the dock system's: with none around, the command does nothing and breaks nothing.
	CHECK_FALSE(editor->is_source_floating());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/source_beside_preview")));
	CHECK_FALSE(editor->is_source_floating());
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][BottomDocks] every command of the table and its key is still there") {
	// The 729 table's View and Panels rows: the ids and their default keys, none dropped or moved by the bottom panel.
	struct Row {
		const char *id;
		int key;
	};
	const int CA = int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT);
	const int CAS = CA | int(KeyModifierMask::SHIFT);
	const Row rows[] = {
		{ "html_ui/toggle_source", CA | int(Key::S) },
		{ "html_ui/source_beside_preview", CA | int(Key::B) },
		{ "html_ui/next_file", CA | int(Key::PAGEDOWN) },
		{ "html_ui/previous_file", CA | int(Key::PAGEUP) },
		{ "html_ui/pick_element", CA | int(Key::I) },
		{ "html_ui/design_mode", CA | int(Key::D) },
		{ "html_ui/move_and_resize", CA | int(Key::M) },
		{ "html_ui/snap", CA | int(Key::N) },
		{ "html_ui/preview_1920", CAS | int(Key::KEY_1) },
		{ "html_ui/zoom_fit", CA | int(Key::KEY_0) },
		{ "html_ui/show_styles", CA | int(Key::KEY_1) },
		{ "html_ui/show_computed", CA | int(Key::KEY_2) },
		{ "html_ui/show_layout", CA | int(Key::KEY_3) },
		{ "html_ui/show_changes", CA | int(Key::KEY_4) },
		{ "html_ui/show_attributes", CA | int(Key::KEY_5) },
		{ "html_ui/show_events", CA | int(Key::KEY_6) },
		{ "html_ui/show_warnings", CA | int(Key::KEY_7) },
		{ "html_ui/show_animations", CA | int(Key::KEY_8) },
		{ "html_ui/show_design", CA | int(Key::KEY_9) },
		{ "html_ui/show_in_source", CA | int(Key::E) },
	};
	for (const Row &r : rows) {
		const int index = index_of(r.id);
		CHECK_MESSAGE(HtmlUICommands::all()[index].keys[0] == r.key, r.id);
	}
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][BottomDocks] the caret's line and column are over the Source") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	editor->get_code_edit()->set_caret_line(3);
	editor->get_code_edit()->set_caret_column(4);
	editor->flush_caret(); // The code editor tells of a moved caret in a deferred call; the screen follows the caret after a moment.
	CHECK(editor->get_source_position() == "Ln 4, Col 5");
	memdelete(editor);
}

} // namespace TestHtmlUIBottomDocks

#endif // TOOLS_ENABLED
