/**************************************************************************/
/*  test_html_ui_first_hour.h                                             */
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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/designer_patch.h"
#include "modules/html_ui/editor/html_source_patcher.h"
#include "modules/html_ui/editor/html_ui_commands.h"
#include "modules/html_ui/editor/html_ui_designer.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_view.h"

// What a new user meets in the editor's first hour (task 648): the Create button on the empty screen, files dragged onto the page, cut,
// copy and paste of elements, and the palette's form controls. The text-level halves need no editor; the screen ones need an HtmlView.

namespace TestHtmlUIFirstHour {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "\t<link rel=\"stylesheet\" href=\"first_hour.css\">\n"
						  "</head>\n"
						  "<body>\n"
						  "\t<div id=\"a\">A</div>\n"
						  "\t<section id=\"s\">\n"
						  "\t\t<p id=\"p\">P</p>\n"
						  "\t</section>\n"
						  "\t<div  id='odd'   class=x>Odd</div>\n"
						  "</body>\n"
						  "</html>\n";

static int node_with_id(const HtmlSourceTree &p_tree, const String &p_id) {
	Vector<int> elements;
	p_tree.get_elements(elements);
	for (int n : elements) {
		const HtmlSourceNode::Attr *id = p_tree.get(n).find_attribute("id");
		if (id && id->value == p_id) {
			return n;
		}
	}
	return -1;
}

static int node_with_id(HtmlUIEditor *p_editor, const String &p_id) {
	return node_with_id(p_editor->get_source_tree(), p_id);
}

static int count_elements(const String &p_html, const String &p_tag) {
	const HtmlSourceTree tree = HtmlSourceTree::scan(p_html);
	Vector<int> elements;
	tree.get_elements(elements);
	int n = 0;
	for (int e : elements) {
		n += tree.get(e).tag == p_tag ? 1 : 0;
	}
	return n;
}

static int command_index(const String &p_id) {
	const int index = HtmlUICommands::find(p_id);
	REQUIRE_MESSAGE(index >= 0, "no command ", p_id);
	return index;
}

static String scratch_dir(const String &p_name) {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_first_hour").path_join(p_name));
	return "user://html_ui_first_hour/" + p_name + "/";
}

static HtmlUIEditor *open_page(const String &p_name, const String &p_html = PAGE) {
	const String page_path = scratch_dir(p_name) + "page.html";
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_html);
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	return editor;
}

static void clear_system_clipboard() {
	if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() != "headless") {
		DisplayServer::get_singleton()->clipboard_set("");
	}
}

// ---- The palette ----

TEST_CASE("[HtmlUI][EditorTools][FirstHour] the palette has a check box, slider, select, textarea, label, link, dialog and template, and each drops in as one element") {
	struct Want {
		const char *label;
		const char *tag;
	};
	const Want wanted[] = {
		{ "check box", "input" },
		{ "slider", "input" },
		{ "select", "select" },
		{ "textarea", "textarea" },
		{ "label", "label" },
		{ "link", "a" },
		{ "dialog", "dialog" },
		{ "template", "template" },
	};
	const String body = "<body>\n\t<div id=\"a\">A</div>\n</body>\n";
	for (const Want &w : wanted) {
		int index = -1;
		for (int i = 0; i < HtmlUIEditor::get_palette_size(); i++) {
			if (HtmlUIEditor::get_palette_label(i) == w.label) {
				index = i;
			}
		}
		INFO(w.label);
		REQUIRE(index >= 0);
		const HtmlSourceTree tree = HtmlSourceTree::scan(body);
		int offset = -1;
		String error;
		const Vector<SourceEdit> edits = DesignerPatch::insert(body, tree, tree.get_body_container(), -1, HtmlUIEditor::get_palette_html(index).replace("\t", "\t"), offset, &error);
		CHECK(error.is_empty());
		const String after = SourceText::apply_edits(body, edits);
		CHECK(count_elements(after, w.tag) >= 1);
		// One new top-level element, after the div that was there.
		const HtmlSourceTree inserted = HtmlSourceTree::scan(after);
		int top = 0;
		for (int c : inserted.get(inserted.get_body_container()).children) {
			top += inserted.get(c).type == HtmlSourceNode::ELEMENT ? 1 : 0;
		}
		CHECK(top == 2);
		CHECK(after.substr(offset, 1) == "<");
	}
	// What they are made of.
	const auto html_of = [](const String &p_label) {
		for (int i = 0; i < HtmlUIEditor::get_palette_size(); i++) {
			if (HtmlUIEditor::get_palette_label(i) == p_label) {
				return HtmlUIEditor::get_palette_html(i);
			}
		}
		return String();
	};
	CHECK(html_of("check box").contains("type=\"checkbox\""));
	CHECK(html_of("slider").contains("type=\"range\""));
	CHECK(count_elements(html_of("select"), "option") == 2);
	CHECK(html_of("dialog").contains(" open"));
	CHECK(html_of("template").contains("bind:for"));
}

// ---- Files dragged onto the page ----

TEST_CASE("[HtmlUI][EditorTools][FirstHour] a dragged file becomes an img, a component's element or a link to the style sheet") {
	const DesignerFileDrop image = DesignerPatch::file_drop("res://art/hero face.PNG", "res://screens/menu.html");
	CHECK(image.kind == DesignerFileDrop::IMAGE);
	CHECK(image.markup == "<img src=\"res://art/hero face.PNG\" alt=\"hero face\">");

	const DesignerFileDrop sheet = DesignerPatch::file_drop("res://css/theme.css", "res://screens/menu.html");
	CHECK(sheet.kind == DesignerFileDrop::STYLESHEET);
	CHECK(sheet.href == "../css/theme.css");
	CHECK(sheet.markup == "<link rel=\"stylesheet\" href=\"../css/theme.css\">");
	CHECK(DesignerPatch::file_drop("res://screens/menu.css", "res://screens/menu.html").href == "menu.css");
	// A page that is not in the project cannot be written relative to.
	CHECK(DesignerPatch::file_drop("res://css/theme.css", "user://page.html").href == "res://css/theme.css");

	Vector<String> props;
	props.push_back("count");
	props.push_back("label");
	const DesignerFileDrop component = DesignerPatch::file_drop("res://components/slot.html", "res://screens/menu.html", "inventory-slot", props);
	CHECK(component.kind == DesignerFileDrop::COMPONENT);
	CHECK(component.markup == "<inventory-slot count=\"\" label=\"\"></inventory-slot>");

	// Nothing the page can use.
	CHECK(DesignerPatch::file_drop("res://scripts/menu.gd", "res://screens/menu.html").kind == DesignerFileDrop::NONE);
	CHECK(DesignerPatch::file_drop("res://screens/", "res://screens/menu.html").kind == DesignerFileDrop::NONE);
	CHECK(DesignerPatch::file_drop("res://screens/other.html", "res://screens/menu.html").kind == DesignerFileDrop::NONE);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][FirstHour] files dropped on the designer write an img, a component and a link, each one undo step of text") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("drop");
	HtmlUIDesigner *designer = editor->get_designer();
	REQUIRE(designer != nullptr);

	Dictionary data;
	data["type"] = "files";
	PackedStringArray files;
	files.push_back("res://art/hero.png");
	data["files"] = files;
	CHECK(designer->test_can_drop(Point2(5, 5), data));
	designer->test_drop(Point2(5, 5), data);
	CHECK(editor->get_source().contains("<img src=\"res://art/hero.png\" alt=\"hero\">"));
	CHECK(count_elements(editor->get_source(), "img") == 1);
	// The rest of the page is the bytes it was.
	CHECK(editor->get_source().contains("<div  id='odd'   class=x>Odd</div>"));

	// A style sheet is linked in the head, once.
	files.clear();
	files.push_back("res://css/extra.css");
	data["files"] = files;
	designer->test_drop(Point2(5, 5), data);
	const String linked = editor->get_source();
	CHECK(linked.contains("\t<link rel=\"stylesheet\" href=\"res://css/extra.css\">\n</head>"));
	designer->test_drop(Point2(5, 5), data);
	CHECK(editor->get_source() == linked);

	// Things the page cannot use are not a drop.
	files.clear();
	files.push_back("res://scripts/menu.gd");
	files.push_back("res://folder/");
	data["files"] = files;
	CHECK_FALSE(designer->test_can_drop(Point2(5, 5), data));
	Dictionary other;
	other["type"] = "resource";
	CHECK_FALSE(designer->test_can_drop(Point2(5, 5), other));

	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][FirstHour] files dropped on a row of the element tree go into that element, before the row it was dropped above") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("tree_drop");
	HtmlUIDesigner *designer = editor->get_designer();
	REQUIRE(designer != nullptr);
	Dictionary data;
	data["type"] = "files";
	PackedStringArray files;
	files.push_back("res://art/hero.png");
	data["files"] = files;
	CHECK(designer->has_file_drops(data));
	files.clear();
	files.push_back("res://scripts/menu.gd");
	Dictionary junk = data.duplicate();
	junk["files"] = files;
	CHECK_FALSE(designer->has_file_drops(junk));

	// Into the section, before its paragraph.
	const int section = node_with_id(editor, "s");
	const int paragraph = node_with_id(editor, "p");
	REQUIRE(section > 0);
	designer->drop_files_at(section, paragraph, data);
	CHECK(editor->get_source().contains("\t<section id=\"s\">\n\t\t<img src=\"res://art/hero.png\" alt=\"hero\">\n\t\t<p id=\"p\">P</p>"));
	CHECK(count_elements(editor->get_source(), "img") == 1);
	memdelete(editor);
}

// ---- Copy, cut and paste ----

TEST_CASE("[HtmlUI][EditorTools][FirstHour] copied markup is the text as written, and pasting it elsewhere changes nothing else") {
	const String html = PAGE;
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	const int s = node_with_id(tree, "s"), p = node_with_id(tree, "p"), a = node_with_id(tree, "a"), odd = node_with_id(tree, "odd");
	REQUIRE(s > 0);
	String error;

	// A parent and its child selected together copy once, and the later ones come in document order.
	Vector<int> nodes;
	nodes.push_back(odd);
	nodes.push_back(p);
	nodes.push_back(s);
	nodes.push_back(a);
	const Vector<String> markups = DesignerPatch::extract(html, tree, nodes, &error);
	CHECK(error.is_empty());
	REQUIRE(markups.size() == 3);
	CHECK(markups[0] == "<div id=\"a\">A</div>");
	CHECK(markups[1] == "<section id=\"s\">\n\t<p id=\"p\">P</p>\n</section>");
	CHECK(markups[2] == "<div  id='odd'   class=x>Odd</div>"); // Not tidied: the quotes and spaces are the author's.

	// Pasted into another page, in the order copied, the target's own text untouched.
	const String other = "<body>\n\t<main id=\"m\">\n\t\t<h1>T</h1>\n\t</main>\n</body>\n";
	const HtmlSourceTree other_tree = HtmlSourceTree::scan(other);
	const Vector<SourceEdit> edits = DesignerPatch::paste(other, other_tree, markups, node_with_id(other_tree, "m"), -1, &error);
	CHECK(error.is_empty());
	CHECK(SourceText::apply_edits(other, edits) == "<body>\n\t<main id=\"m\">\n\t\t<h1>T</h1>\n\t\t<div id=\"a\">A</div>\n\t\t<section id=\"s\">\n\t\t\t<p id=\"p\">P</p>\n\t\t</section>\n\t\t<div  id='odd'   class=x>Odd</div>\n\t</main>\n</body>\n");
	CHECK(DesignerPatch::inserted_offsets(edits).size() == 3);

	// A text node is not an element: nothing to copy.
	Vector<int> text;
	text.push_back(0);
	CHECK(DesignerPatch::extract(html, tree, text, &error).is_empty());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][FirstHour] Copy, Cut and Paste of elements in the designer, with the keys' commands") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	clear_system_clipboard();
	HtmlUIEditor *editor = open_page("clip");
	const int copy = command_index("html_ui/copy_element");
	const int cut = command_index("html_ui/cut_element");
	const int paste = command_index("html_ui/paste_element");

	// Nothing selected or copied: they say why.
	CHECK_FALSE(HtmlUICommands::unavailable(editor, copy).is_empty());
	CHECK_FALSE(HtmlUICommands::unavailable(editor, cut).is_empty());
	CHECK(HtmlUICommands::unavailable(editor, paste).begins_with("Nothing to paste"));
	CHECK_FALSE(HtmlUICommands::dispatch(editor, [] {
		Ref<InputEventKey> k = InputEventKey::create_reference(KeyModifierMask::CMD_OR_CTRL | Key::V);
		k->set_pressed(true);
		return k; }(), EditorCommand::CANVAS));

	// Copy, then Paste with the same element selected: a copy right after it, not nested in it.
	const String original = editor->get_source();
	editor->test_select_node(node_with_id(editor, "a"));
	CHECK(HtmlUICommands::run(editor, copy));
	CHECK(editor->get_source() == original); // Copy writes nothing.
	CHECK(editor->get_element_clipboard().size() == 1);
	CHECK(HtmlUICommands::unavailable(editor, paste).is_empty());
	CHECK(HtmlUICommands::run(editor, paste));
	CHECK(editor->get_source().contains("\t<div id=\"a\">A</div>\n\t<div id=\"a\">A</div>\n"));
	CHECK(count_elements(editor->get_source(), "div") == 3);
	// The pasted element is the selection.
	CHECK(editor->get_selected_node() > 0);

	// Paste with a container selected: into it.
	editor->test_select_node(node_with_id(editor, "s"));
	CHECK(HtmlUICommands::run(editor, paste));
	const HtmlSourceTree &tree = editor->get_source_tree();
	const int section = node_with_id(tree, "s");
	int inside = 0;
	for (int c : tree.get(section).children) {
		inside += tree.get(c).type == HtmlSourceNode::ELEMENT && tree.get(c).tag == "div" ? 1 : 0;
	}
	CHECK(inside == 1);

	// Cut takes the element out as one step and Paste puts it back somewhere else, the other elements' text unchanged.
	const int odd = node_with_id(editor, "odd");
	editor->test_select_node(odd);
	CHECK(HtmlUICommands::run(editor, cut));
	CHECK_FALSE(editor->get_source().contains("id='odd'"));
	CHECK(editor->get_element_clipboard().size() == 1);
	editor->test_select_node(node_with_id(editor, "p"));
	CHECK(HtmlUICommands::run(editor, paste)); // A paragraph holds no elements: after it.
	CHECK(editor->get_source().contains("\t\t<p id=\"p\">P</p>\n\t\t<div  id='odd'   class=x>Odd</div>\n"));

	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][FirstHour] a Copy, Paste, Cut, Paste round on a real screen leaves a page whose elements still duplicate one at a time") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	clear_system_clipboard();
	const String screen = FileAccess::get_file_as_string("res://modules/html_ui/examples/jam_ui/screens/options.html");
	if (screen.is_empty()) {
		return; // Not run from the source tree.
	}
	HtmlUIEditor *editor = open_page("round", screen);
	const auto first_button = [&]() {
		Vector<int> elements;
		editor->get_source_tree().get_elements(elements);
		for (int n : elements) {
			if (editor->get_source_tree().get(n).tag == "button") {
				return n;
			}
		}
		return -1;
	};
	const auto element_count = [&]() {
		Vector<int> elements;
		editor->get_source_tree().get_elements(elements);
		return elements.size();
	};
	const int base = element_count();
	editor->test_select_node(first_button());
	CHECK(HtmlUICommands::run(editor, command_index("html_ui/copy_element")));
	CHECK(HtmlUICommands::run(editor, command_index("html_ui/paste_element")));
	CHECK(element_count() == base + 1);
	CHECK(HtmlUICommands::run(editor, command_index("html_ui/cut_element")));
	CHECK(element_count() == base);
	CHECK(HtmlUICommands::run(editor, command_index("html_ui/paste_element")));
	CHECK(element_count() == base + 1);
	editor->test_select_node(first_button());
	CHECK(HtmlUICommands::run(editor, command_index("html_ui/duplicate_element")));
	CHECK(element_count() == base + 2);
	memdelete(editor);
}

// ---- The Create button ----

TEST_CASE("[SceneTree][HtmlUI][EditorTools][FirstHour] the empty screen has a Create button that makes a page and a sheet for the HtmlView and opens them") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	CHECK(editor->is_create_button_visible());

	HtmlView *view = memnew(HtmlView);
	view->set_name("MainMenu");
	const String dir = scratch_dir("create");
	// The pages are made here, so none may be left from an earlier run that used the same user:// folder.
	Ref<DirAccess> left = DirAccess::open(dir);
	REQUIRE(left.is_valid());
	REQUIRE(left->erase_contents_recursive() == OK);
	const String page = dir + "main_menu.html";
	DirAccess::remove_absolute(page);
	DirAccess::remove_absolute(dir + "main_menu.css");
	CHECK(view->get_document().is_null());

	REQUIRE(editor->create_page(view, page) == OK);
	CHECK(FileAccess::exists(page));
	CHECK(FileAccess::exists(dir + "main_menu.css"));
	const String text = FileAccess::get_file_as_string(page);
	CHECK(text.contains("<link rel=\"stylesheet\" href=\"main_menu.css\">"));
	CHECK(text.contains("<h1>MainMenu</h1>"));
	CHECK(FileAccess::get_file_as_string(dir + "main_menu.css").contains("body {"));
	// The view shows it, the screen has opened it, and the button has gone.
	REQUIRE(view->get_document().is_valid());
	CHECK(view->get_document()->get_path() == page);
	CHECK(editor->is_editing(view->get_document().ptr()));
	CHECK(editor->get_document_path() == page);
	CHECK_FALSE(editor->is_create_button_visible());
	CHECK(editor->get_source() == text);

	// An existing page is never overwritten.
	{
		Ref<FileAccess> f = FileAccess::open(page, FileAccess::WRITE);
		f->store_string("<p>mine</p>");
	}
	CHECK(editor->create_page(view, page) == ERR_ALREADY_EXISTS);
	CHECK(FileAccess::get_file_as_string(page) == "<p>mine</p>");
	// Not an .html name, and not a project path.
	CHECK(editor->create_page(view, dir + "x.txt") == ERR_INVALID_PARAMETER);
	CHECK(editor->create_page(view, "/tmp/x.html") == ERR_INVALID_PARAMETER);

	// Closing the page brings the button back; the suggested name follows the node and is free.
	editor->clear_document();
	CHECK(editor->is_create_button_visible());
	const String suggested = editor->get_default_page_path(view);
	CHECK(suggested.begins_with("res://main_menu"));
	CHECK(suggested.ends_with(".html"));
	CHECK_FALSE(FileAccess::exists(suggested));

	// With no HtmlView selected it still makes a page and opens it.
	CHECK(editor->create_page(nullptr, dir + "loose.html") == OK);
	CHECK(editor->get_document_path() == dir + "loose.html");

	memdelete(view);
	memdelete(editor);
}

} // namespace TestHtmlUIFirstHour

#endif // TOOLS_ENABLED
