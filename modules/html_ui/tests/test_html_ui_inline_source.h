/**************************************************************************/
/*  test_html_ui_inline_source.h                                          */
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
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_changes_pane.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_tools.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// A scene's inline HtmlView source (a built-in HtmlDocument, task 364) in the UI main screen: edited like a file, written to the resource.

namespace TestHtmlUIInlineSource {

using namespace HtmlUI;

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

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a built-in HtmlDocument (a scene's inline source) is edited in the UI screen and written back to the resource (task 364)") {
	if (!ClassDB::class_exists("HtmlDocument") || !ClassDB::class_exists("HtmlView")) {
		return;
	}
	Ref<Resource> doc(Object::cast_to<Resource>(ClassDB::instantiate("HtmlDocument")));
	REQUIRE(doc.is_valid());
	doc->set_path_cache("res://extras_scene.tscn::HtmlDocument_abc12");
	doc->call("set_source", "<!DOCTYPE html>\n<html><body><p id=\"one\" style=\"margin: 3px\">Hello</p></body></html>\n");
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->test_attach_docks();
	editor->set_size(Size2(1200, 800));
	editor->edit_document(doc);
	REQUIRE(editor->is_inline_document());
	CHECK(editor->get_source() == String(doc->call("get_source")));
	CHECK(editor->get_code_edit()->get_text() == String(doc->call("get_source")));
	const int one = node_with_id(editor, "one");
	REQUIRE(one > 0);

	// The Styles pane's edit goes into the resource, not to a file; the Changes tab shows it.
	editor->test_select_node(one);
	REQUIRE(editor->get_box_model()->test_edit("margin-top", "9"));
	CHECK(String(doc->call("get_source")).contains("margin: 3px; margin-top: 9px"));
	CHECK(editor->get_changes_pane()->get_change_count() == 1);
	CHECK_FALSE(FileAccess::exists("res://inline.html"));

	// Typing in the Source view is written to the resource when the save timer fires.
	CodeEdit *code = editor->get_code_edit();
	code->set_caret_line(1);
	code->set_caret_column(0);
	code->insert_text_at_caret("<!-- typed -->");
	MessageQueue::get_singleton()->flush();
	editor->flush_save();
	CHECK(String(doc->call("get_source")).contains("<!-- typed --><html>"));

	// The resource changed elsewhere (the inspector, an undo): the editor follows.
	doc->call("set_source", "<p id=\"two\">Changed</p>\n");
	CHECK(editor->get_source() == "<p id=\"two\">Changed</p>\n");
	CHECK(node_with_id(editor, "two") > 0);
	CHECK(node_with_id(editor, "one") < 0);
	editor->clear_document();
	editor->test_detach_docks();
	SceneTree::get_singleton()->get_root()->remove_child(editor);
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a built-in CssStyleSheet opens in the UI screen as inline.css, shows on a page it is applied to, and typing is written back to the resource (task 376)") {
	if (!ClassDB::class_exists("CssStyleSheet") || !ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String page_path = "user://html_ui_inline_sheet/page.html";
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_inline_sheet"));
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("<!DOCTYPE html>\n<html><body><p id=\"one\">Hello</p></body></html>\n");
	}
	Ref<Resource> sheet(Object::cast_to<Resource>(ClassDB::instantiate("CssStyleSheet")));
	REQUIRE(sheet.is_valid());
	sheet->set_path_cache("res://extras_scene.tscn::CssStyleSheet_abc12");
	sheet->call("set_source", "#one { color: red; }\n");
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->test_attach_docks();
	editor->set_size(Size2(1200, 800));
	Vector<String> pages;
	pages.push_back(page_path);
	editor->test_set_page_candidates(pages);
	editor->edit_document(sheet);
	REQUIRE(editor->is_inline_sheet());
	CHECK_FALSE(editor->is_inline_document());
	CHECK(editor->get_code_edit()->get_text() == "#one { color: red; }\n");
	CHECK(editor->get_page_path() == page_path);
	// The sheet is linked from no page, so the preview's own view applies it: the paragraph is red.
	HtmlView *view = Object::cast_to<HtmlView>(editor->get_preview());
	REQUIRE(view != nullptr);
	view->update_now();
	Ref<HtmlElement> one = view->get_element_by_id("one");
	REQUIRE(one.is_valid());
	CHECK(one->get_computed_style("color") == "rgb(255, 0, 0)");

	// Typing in the Source view is written to the resource, and the page follows.
	CodeEdit *code = editor->get_code_edit();
	code->set_text("#one { color: lime; }\n");
	editor->flush_save();
	editor->flush_preview();
	CHECK(String(sheet->call("get_source")) == "#one { color: lime; }\n");
	view->update_now();
	one = view->get_element_by_id("one");
	REQUIRE(one.is_valid());
	CHECK(one->get_computed_style("color") == "rgb(0, 255, 0)");
	CHECK_FALSE(FileAccess::exists("res://inline.css"));

	// The resource changed elsewhere (the inspector, an undo): the Source view follows.
	sheet->call("set_source", "#one { color: blue; }\n");
	CHECK(editor->get_code_edit()->get_text() == "#one { color: blue; }\n");
	editor->clear_document();
	CHECK(view->get("stylesheets").operator Array().is_empty());
	editor->test_detach_docks();
	SceneTree::get_singleton()->get_root()->remove_child(editor);
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] an inline sheet is shown on the page of the scene's HtmlView that uses it, inline document included (task 376)") {
	if (!ClassDB::class_exists("CssStyleSheet") || !ClassDB::class_exists("HtmlDocument") || !ClassDB::class_exists("HtmlView")) {
		return;
	}
	Ref<Resource> sheet(Object::cast_to<Resource>(ClassDB::instantiate("CssStyleSheet")));
	Ref<Resource> other(Object::cast_to<Resource>(ClassDB::instantiate("CssStyleSheet")));
	Ref<Resource> page(Object::cast_to<Resource>(ClassDB::instantiate("HtmlDocument")));
	sheet->set_path("res://menu.tscn::CssStyleSheet_aa111"); // In the resource cache, as a scene's sub-resource is.
	other->set_path_cache("res://menu.tscn::CssStyleSheet_bb222");
	page->set_path_cache("res://menu.tscn::HtmlDocument_cc333");
	sheet->call("set_source", "#one { color: red; margin-top: 2px; }\n");
	page->call("set_source", "<!DOCTYPE html>\n<html><body><p id=\"one\">Hello</p></body></html>\n");
	// A scene with two HtmlViews: only the second uses the sheet being edited.
	::Node *root = memnew(::Node);
	HtmlView *unrelated = memnew(HtmlView);
	unrelated->set_name("Unrelated");
	root->add_child(unrelated);
	Array unrelated_sheets;
	unrelated_sheets.push_back(other);
	unrelated->set("stylesheets", unrelated_sheets);
	unrelated->set("document", page);
	HtmlView *card = memnew(HtmlView);
	card->set_name("Card");
	root->add_child(card);
	Array card_sheets;
	card_sheets.push_back(sheet);
	card->set("stylesheets", card_sheets);
	card->set("document", page);
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->test_attach_docks();
	editor->set_size(Size2(1200, 800));
	editor->test_set_scene_root(root);
	editor->edit_document(sheet);
	REQUIRE(editor->is_inline_sheet());
	// The page is the inline document of the HtmlView that uses the sheet, under a name made from the node.
	CHECK(editor->get_page_path() == "res://inline-Card.html");
	CHECK(editor->get_source().contains("id=\"one\""));
	HtmlView *view = Object::cast_to<HtmlView>(editor->get_preview());
	REQUIRE(view != nullptr);
	view->update_now();
	Ref<HtmlElement> one = view->get_element_by_id("one");
	REQUIRE(one.is_valid());
	CHECK(one->get_computed_style("color") == "rgb(255, 0, 0)");
	// Editing the page from here (the Styles pane) goes to that HtmlView's document, not to a file.
	editor->test_select_node(node_with_id(editor, "one"));
	REQUIRE(editor->get_box_model()->test_edit("margin-top", "9"));
	CHECK(String(page->call("get_source")).contains("margin-top: 9px"));
	CHECK_FALSE(FileAccess::exists("res://inline-Card.html"));
	// Writing to the rule that styles the element changes the inline sheet, not a file made up from its path.
	editor->get_tools()->set_write_to_rule(true);
	editor->test_select_node(node_with_id(editor, "one"));
	REQUIRE(editor->get_box_model()->test_edit("margin-top", "7"));
	CHECK(String(sheet->call("get_source")).contains("margin-top: 7px"));
	CHECK(String(sheet->call("get_source")).contains("color: red"));
	editor->clear_document();
	editor->test_detach_docks();
	SceneTree::get_singleton()->get_root()->remove_child(editor);
	memdelete(editor);
	memdelete(root);
}

} // namespace TestHtmlUIInlineSource

#endif // TOOLS_ENABLED
