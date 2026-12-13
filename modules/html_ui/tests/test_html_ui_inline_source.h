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

#include "core/io/file_access.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_changes_pane.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"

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
	SceneTree::get_singleton()->get_root()->remove_child(editor);
	memdelete(editor);
}

} // namespace TestHtmlUIInlineSource

#endif // TOOLS_ENABLED
