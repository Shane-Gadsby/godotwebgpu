/**************************************************************************/
/*  test_html_ui_commands.h                                               */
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
#include "editor/settings/editor_command_palette.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_commands.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_view.h"

// The UI screen's one list of actions (task 729): every action has a shortcut, a palette entry and a callback, no two share a default
// key in one context (nor with Godot's own shortcuts: the windowed half, tests/editor_commands/run.sh, reads those from a real editor),
// the keys the designer used to hard-code are shortcuts that can be changed, and the right-click menus come from the same list.

namespace TestHtmlUICommands {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<body>\n"
						  "\t<div id=\"a\">A</div>\n"
						  "\t<div id=\"b\" class=\"x\">B</div>\n"
						  "</body>\n"
						  "</html>\n";

static Ref<InputEventKey> key(Key p_key) {
	Ref<InputEventKey> k = InputEventKey::create_reference(p_key);
	k->set_pressed(true);
	return k;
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

static HtmlUIEditor *open_page() {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_commands"));
	const String page_path = "user://html_ui_commands/commands_page.html";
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

static int index_of(const String &p_id) {
	const int index = HtmlUICommands::find(p_id);
	REQUIRE_MESSAGE(index >= 0, "no command ", p_id);
	return index;
}

TEST_CASE("[HtmlUI][EditorTools][Commands] every action has a name, a shortcut, a palette entry and a callback") {
	const Vector<EditorCommand> &list = HtmlUICommands::all();
	CHECK(list.size() > 60); // The toolbar, the designer, the outline, the panels and the Source view.

	// The palette: the entries one palette gets from the list.
	const Vector<HtmlUICommands::PaletteEntry> in_palette = HtmlUICommands::palette_entries();
	int menu_only = 0;
	for (const EditorCommand &c : list) {
		menu_only += c.menu_only ? 1 : 0;
	}
	CHECK(menu_only == HtmlUIEditor::get_palette_size()); // The twelve "Add <tag> Inside Selection" rows, which only a menu has.
	CHECK(in_palette.size() == list.size() - menu_only);
	HashSet<String> palette_keys;
	for (const HtmlUICommands::PaletteEntry &entry : in_palette) {
		CHECK(entry.run.is_valid());
		CHECK(entry.shortcut.is_valid());
		palette_keys.insert(entry.key);
	}

	HashSet<String> ids;
	HashSet<String> names;
	for (int i = 0; i < list.size(); i++) {
		const EditorCommand &c = list[i];
		INFO(c.id);
		CHECK(c.id.begins_with("html_ui/"));
		CHECK_FALSE(ids.has(c.id)); // One definition per action.
		ids.insert(c.id);
		CHECK_FALSE(c.name.is_empty());
		CHECK_FALSE(c.group.is_empty());
		CHECK_FALSE(names.has(c.name)); // Two commands with one name could not be told apart in the palette.
		names.insert(c.name);
		CHECK(c.run != nullptr);
		if (c.menu_only) {
			// In a menu and nowhere else: no shortcut to rebind and no palette entry (one command, "Add Element Inside Selection...", asks which).
			CHECK(HtmlUICommands::get_shortcut(i).is_null());
			CHECK_FALSE(palette_keys.has(c.id));
			CHECK((c.menus & EditorCommand::ADD_MENU) != 0);
			continue;
		}
		// A shortcut entry (Editor Settings > Shortcuts), unbound or not.
		const Ref<Shortcut> shortcut = HtmlUICommands::get_shortcut(i);
		REQUIRE(shortcut.is_valid());
		CHECK(shortcut->get_name() == c.name);
		CHECK(shortcut->get_events().size() == HtmlUICommands::get_default_keys(i).size());
		// A command palette entry.
		CHECK(palette_keys.has(c.id));
	}
}

TEST_CASE("[HtmlUI][EditorTools][Commands] no two actions share a default key in one context, nor with another listener's") {
	CHECK(HtmlUICommands::find_conflicts(Vector<CommandRival>()).is_empty());

	// The check can fail: two commands that share a key and a context, and one that takes a key another listener has.
	Vector<EditorCommand> list = HtmlUICommands::all();
	int first = -1;
	int second = -1;
	for (int i = 0; i < list.size(); i++) {
		if (list[i].keys[0] != 0 && list[i].shortcut_path.is_empty() && list[i].contexts == EditorCommand::SCREEN) {
			if (first < 0) {
				first = i;
			} else if (second < 0) {
				second = i;
			}
		}
	}
	REQUIRE(second > 0);
	list.write[second].keys[0] = list[first].keys[0];
	CHECK(HtmlUICommands::find_conflicts(list, Vector<CommandRival>()).size() == 1);
	// ... in another context they are no conflict.
	list.write[second].contexts = EditorCommand::TREE;
	CHECK(HtmlUICommands::find_conflicts(list, Vector<CommandRival>()).is_empty());

	CommandRival rival;
	rival.path = "editor/example";
	rival.contexts = EditorCommand::GLOBAL;
	rival.keys.push_back(HtmlUICommands::get_default_keys(first)[0]);
	Vector<CommandRival> rivals;
	rivals.push_back(rival);
	CHECK(HtmlUICommands::find_conflicts(HtmlUICommands::all(), rivals).size() == 1);
	// A shortcut of another dock (the scene tree's) is not in the UI screen's way.
	rivals.write[0].contexts = HtmlUICommands::context_of_path("scene_tree/delete");
	CHECK(HtmlUICommands::find_conflicts(HtmlUICommands::all(), rivals).is_empty());
	// A key taken on purpose (the Source view handles it first) is no clash, and says so when it stops being one.
	Vector<EditorCommand> shadowing = HtmlUICommands::all();
	shadowing.write[first].shadows = "editor/example";
	rivals.write[0].contexts = EditorCommand::GLOBAL;
	CHECK(HtmlUICommands::find_conflicts(shadowing, rivals).is_empty());
	rivals.write[0].keys.write[0] = int(Key::F24); // A key no command has.
	CHECK(HtmlUICommands::find_conflicts(shadowing, rivals).size() == 1);
	CHECK(HtmlUICommands::context_of_path("editor/save_scene") == EditorCommand::GLOBAL);
	CHECK(HtmlUICommands::context_of_path("script_text_editor/toggle_comment") == EditorCommand::SOURCE);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Commands] the designer's keys are shortcuts: Delete, Ctrl+D and Escape do what they did, and a rebound key counts") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	const int a = node_with_id(editor, "a");
	const int b = node_with_id(editor, "b");
	REQUIRE(a > 0);
	REQUIRE(b > 0);

	// Nothing is selected: the command says why, the key passes on.
	const int delete_command = index_of("html_ui/delete_element");
	CHECK_FALSE(HtmlUICommands::unavailable(editor, delete_command).is_empty());
	CHECK_FALSE(HtmlUICommands::dispatch(editor, key(Key::KEY_DELETE), EditorCommand::CANVAS));
	CHECK_FALSE(HtmlUICommands::dispatch(editor, key(Key::ESCAPE), EditorCommand::CANVAS));

	// Ctrl+D duplicates, Delete deletes (in the canvas and the element tree, not anywhere on the screen), Escape clears the selection.
	editor->test_select_node(b);
	CHECK(HtmlUICommands::unavailable(editor, delete_command).is_empty());
	CHECK_FALSE(HtmlUICommands::dispatch(editor, key(Key::KEY_DELETE), EditorCommand::SCREEN));
	CHECK(HtmlUICommands::dispatch(editor, key(KeyModifierMask::CMD_OR_CTRL | Key::D), EditorCommand::CANVAS));
	CHECK(editor->get_source().count("id=\"b\"") == 2);
	editor->test_select_node(node_with_id(editor, "a"));
	CHECK(HtmlUICommands::dispatch(editor, key(Key::BACKSPACE), EditorCommand::TREE));
	CHECK_FALSE(editor->get_source().contains("id=\"a\""));
	editor->test_select_node(node_with_id(editor, "b"));
	CHECK(HtmlUICommands::dispatch(editor, key(Key::ESCAPE), EditorCommand::CANVAS));
	CHECK(editor->get_selected_node() == -1);

	// A key the user rebinds is the key that works, and the old one stops.
	const Ref<Shortcut> shortcut = HtmlUICommands::get_shortcut(delete_command);
	const Array original = shortcut->get_events().duplicate();
	Array rebound;
	rebound.push_back(InputEventKey::create_reference(KeyModifierMask::CMD_OR_CTRL | Key::K));
	shortcut->set_events(rebound);
	editor->test_select_node(node_with_id(editor, "b"));
	CHECK_FALSE(HtmlUICommands::dispatch(editor, key(Key::KEY_DELETE), EditorCommand::CANVAS));
	CHECK(HtmlUICommands::dispatch(editor, key(KeyModifierMask::CMD_OR_CTRL | Key::K), EditorCommand::CANVAS));
	CHECK(editor->get_source().count("id=\"b\"") == 1);
	shortcut->set_events(original);

	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Commands] a command that cannot run says what to do, and the screen's toggles, wrap and parent commands work") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	// No page open: every command that needs one says so.
	HtmlUIEditor *empty = memnew(HtmlUIEditor);
	int needing_a_page = 0;
	for (int i = 0; i < HtmlUICommands::all().size(); i++) {
		const EditorCommand &c = HtmlUICommands::all()[i];
		if (c.unavailable) {
			needing_a_page++;
			CHECK_MESSAGE(HtmlUICommands::unavailable(empty, i).begins_with("Open an HTML page"), c.id);
		}
	}
	CHECK(needing_a_page > 50);
	CHECK_FALSE(HtmlUICommands::run(empty, index_of("html_ui/toggle_source")));
	memdelete(empty);

	HtmlUIEditor *editor = open_page();
	const int b = node_with_id(editor, "b");
	REQUIRE(b > 0);

	// Show or Hide Source flips the Source dock (a tab of the bottom panel).
	CHECK(editor->is_source_shown());
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/toggle_source")));
	CHECK_FALSE(editor->is_source_shown());
	// A command about the Source says to show it first, and runs once it is shown.
	CHECK(HtmlUICommands::unavailable(editor, index_of("html_ui/toggle_comment")) == "Show the Source first.");
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/toggle_source")));
	CHECK(HtmlUICommands::unavailable(editor, index_of("html_ui/toggle_comment")).is_empty());

	// Designer commands name what they need.
	CHECK(HtmlUICommands::unavailable(editor, index_of("html_ui/nudge_left")) == "Switch Design on first.");
	CHECK_FALSE(HtmlUICommands::unavailable(editor, index_of("html_ui/spread_across")).is_empty());

	// Wrap in a Box: the element goes in a new div, indented, and the box is selected.
	editor->test_select_node(b);
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/wrap_in_box")));
	CHECK(editor->get_source() == String(PAGE).replace("\t<div id=\"b\" class=\"x\">B</div>\n", "\t<div>\n\t\t<div id=\"b\" class=\"x\">B</div>\n\t</div>\n"));

	// Select Parent: from #b to the box around it.
	editor->test_select_node(node_with_id(editor, "b"));
	CHECK(HtmlUICommands::run(editor, index_of("html_ui/select_parent")));
	CHECK(editor->get_source_tree().get(editor->get_selected_node()).tag == "div");
	CHECK(editor->get_source_tree().get(editor->get_selected_node()).find_attribute("id") == nullptr);

	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Commands] the page's and the element tree's right-click menus are made from the list, with a reason on what is grey") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page();
	PopupMenu *page_menu = memnew(PopupMenu);
	PopupMenu *tree_menu = memnew(PopupMenu);

	const auto ids_of = [](PopupMenu *p_menu) {
		Vector<int> ids;
		for (int i = 0; i < p_menu->get_item_count(); i++) {
			if (p_menu->get_item_submenu_node(i)) {
				PopupMenu *sub = p_menu->get_item_submenu_node(i);
				for (int j = 0; j < sub->get_item_count(); j++) {
					ids.push_back(sub->get_item_id(j));
				}
			} else if (!p_menu->is_item_separator(i)) {
				ids.push_back(p_menu->get_item_id(i));
			}
		}
		return ids;
	};
	const auto find_item = [](PopupMenu *p_menu, int p_id) {
		for (int i = 0; i < p_menu->get_item_count(); i++) {
			if (!p_menu->is_item_separator(i) && p_menu->get_item_id(i) == p_id) {
				return i;
			}
		}
		return -1;
	};

	// Nothing selected: Delete is there, grey, and says why.
	HtmlUICommands::fill_menu(page_menu, editor, EditorCommand::PAGE_MENU, Callable());
	HtmlUICommands::fill_menu(tree_menu, editor, EditorCommand::TREE_MENU, Callable());
	const int delete_command = index_of("html_ui/delete_element");
	const int duplicate_command = index_of("html_ui/duplicate_element");
	int item = find_item(page_menu, delete_command);
	REQUIRE(item >= 0);
	CHECK(page_menu->is_item_disabled(item));
	CHECK(page_menu->get_item_tooltip(item).begins_with("Select an element first"));
	CHECK(page_menu->get_item_shortcut(item).is_valid());
	CHECK(page_menu->get_item_shortcut(item)->get_as_text().contains("Delete"));

	// "Add Element Inside Selection..." is the one command that asks which element; its menu is flat and has the same twelve.
	const int ask = index_of("html_ui/add_element");
	CHECK_FALSE(HtmlUICommands::get_shortcut(ask).is_null());
	PopupMenu *ask_menu = memnew(PopupMenu);
	HtmlUICommands::fill_menu(ask_menu, editor, EditorCommand::ADD_MENU, Callable());
	CHECK(ask_menu->get_item_count() == HtmlUIEditor::get_palette_size());
	for (int i = 0; i < ask_menu->get_item_count(); i++) {
		CHECK_FALSE(ask_menu->get_item_submenu_node(i));
		CHECK(ask_menu->get_item_text(i) == HtmlUIEditor::get_palette_label(i));
	}
	memdelete(ask_menu);

	// The same commands in both menus: one list.
	const Vector<int> page_ids = ids_of(page_menu);
	CHECK(page_ids.size() > 15); // The element, edit and add groups.
	CHECK(page_ids == ids_of(tree_menu));
	CHECK(page_ids.has(duplicate_command));
	CHECK(page_ids.has(index_of("html_ui/wrap_in_box")));
	CHECK(page_ids.has(index_of("html_ui/show_in_source")));
	CHECK(page_ids.has(index_of("html_ui/add_class")));
	CHECK(page_ids.has(index_of("html_ui/connect_click")));
	CHECK_FALSE(page_ids.has(index_of("html_ui/zoom_in"))); // A view command is not an element's.

	// An element selected: the same items are on offer.
	editor->test_select_node(node_with_id(editor, "b"));
	HtmlUICommands::fill_menu(page_menu, editor, EditorCommand::PAGE_MENU, Callable());
	item = find_item(page_menu, delete_command);
	REQUIRE(item >= 0);
	CHECK_FALSE(page_menu->is_item_disabled(item));
	CHECK(page_menu->get_item_tooltip(item).is_empty());
	CHECK(ids_of(page_menu) == page_ids);

	memdelete(page_menu);
	memdelete(tree_menu);
	memdelete(editor);
}

} // namespace TestHtmlUICommands

#endif // TOOLS_ENABLED
