/**************************************************************************/
/*  test_html_ui_layout_extras.h                                          */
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

#include "modules/html_ui/editor/html_code_editor.h"
#include "modules/html_ui/editor/html_ui_changes_pane.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_layout_pane.h"
#include "modules/html_ui/editor/layout_model.h"

// The Layout pane's and Changes tab's leftovers (task 341): track labels that say what the template wrote, grid overlays for
// right-to-left and space-* grids, flex arrows and `order`, a box model layer highlighting its place on the page, and typing in the
// Source view showing in the Changes tab.

namespace TestHtmlUILayoutExtras {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "<style>\n"
						  "body { margin: 0; }\n"
						  "#g { display: grid; grid-template-columns: 100px 1fr repeat(2, 40px); width: 400px; }\n"
						  "#r { display: grid; direction: rtl; grid-template-columns: 80px 80px; justify-content: space-between; width: 400px; }\n"
						  "#f { display: flex; width: 300px; }\n"
						  "#f > div { width: 50px; height: 20px; }\n"
						  "#f > .grow { flex: 1 1 100px; }\n"
						  "#plain { margin: 10px; padding: 6px; border: 3px solid gray; }\n"
						  "</style>\n"
						  "</head>\n"
						  "<body>\n"
						  "<div id=\"g\"><div>a</div><div>b</div><div>c</div><div>d</div></div>\n"
						  "<div id=\"r\"><div>a</div><div>b</div></div>\n"
						  "<div id=\"f\"><div>1</div><div class=\"grow\">2</div><div>3</div></div>\n"
						  "<div id=\"plain\">x</div>\n"
						  "</body>\n"
						  "</html>\n";

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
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

static HtmlUIEditor *open_page(const String &p_name) {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_layout_extras"));
	const String page_path = "user://html_ui_layout_extras/" + p_name;
	write_text(page_path, PAGE);
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->test_attach_docks();
	editor->set_size(Size2(1200, 800));
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	editor->test_refresh_layout();
	return editor;
}

static void close_page(HtmlUIEditor *p_editor) {
	p_editor->clear_document();
	p_editor->test_detach_docks();
	SceneTree::get_singleton()->get_root()->remove_child(p_editor);
	memdelete(p_editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a grid overlay's track labels say the fr or auto the template wrote beside the size it came to") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("extras_tracks.html");
	REQUIRE(editor->get_layout_pane()->test_toggle(node_with_id(editor, "g"), true));
	const LayoutGridGeometry &g = editor->get_layout_overlay()->get_grids()[0].geometry;
	REQUIRE(g.columns.size() == 4);
	CHECK(g.columns[0].label == "100px"); // A length that is what it came to.
	// 400 - 100 - 40 - 40 = 220.
	CHECK(g.columns[1].label == String::utf8("1fr·220px"));
	CHECK(g.columns[2].label == "40px"); // repeat(2, 40px) is two of them.
	CHECK(g.columns[3].label == "40px");
	// The overlay draws them as the pills of its track size setting.
	editor->get_layout_pane()->test_set_settings(0, true, false, false);
	editor->get_layout_overlay()->queue_redraw();
	close_page(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a right-to-left grid with space-between lays its tracks out from the right edge to the left one") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("extras_rtl.html");
	REQUIRE(editor->get_layout_pane()->test_toggle(node_with_id(editor, "r"), true));
	const LayoutGridGeometry &g = editor->get_layout_overlay()->get_grids()[0].geometry;
	REQUIRE(g.columns.size() == 2);
	CHECK(g.columns[0].end == doctest::Approx(g.content.get_end().x)); // Track 1 is at the right.
	CHECK(g.columns[1].start == doctest::Approx(g.content.position.x)); // And the last one at the left, the free space between.
	CHECK(g.columns[0].start - g.columns[1].end == doctest::Approx(240)); // 400 - 2 * 80 shared into the one gutter.
	REQUIRE(g.gaps.size() == 1);
	CHECK(g.gaps[0].size.x == doctest::Approx(240));
	close_page(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a flex item that grew from its flex-basis has an arrow on the overlay") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("extras_flex.html");
	REQUIRE(editor->get_layout_pane()->test_toggle(node_with_id(editor, "f"), true));
	const LayoutFlexGeometry &g = editor->get_layout_overlay()->get_flexes()[0].geometry;
	REQUIRE(g.items.size() == 3);
	// 300 - 50 - 50 = 200 for the middle item, from a base of 100. The other two are 50px wide at a base of 50px: no arrow.
	REQUIRE(g.arrows.size() == 1);
	CHECK(g.arrows[0].grow);
	CHECK(g.arrows[0].to.x - g.arrows[0].from.x == doctest::Approx(100));
	CHECK(editor->get_layout_overlay()->get_arrow_count() == 1);
	close_page(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the box model diagram's layer under the pointer is the one the page highlights") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_page("extras_layer.html");
	editor->test_select_node(node_with_id(editor, "plain"));
	HtmlUIBoxModel *box = editor->get_layout_pane()->get_box_model();
	box->set_size(Size2(220, 150));
	CHECK(editor->get_overlay()->get_highlight_layer() == -1);
	// The diagram's layers, outside in: margin, border, padding, content. Inside the content is the size, outside all of them nothing.
	const Size2 size = box->get_size();
	CHECK(box->get_layer_at(Point2(3, 3)) == 0);
	CHECK(box->get_layer_at(Point2(size.x / 2, 2 + 30)) == 1);
	CHECK(box->get_layer_at(Point2(size.x / 2, 2 + 55)) == 2);
	CHECK(box->get_layer_at(size / 2) == 3);
	CHECK(box->get_layer_at(Point2(-5, -5)) == -1);
	box->test_hover_layer(Point2(3, 3));
	CHECK(editor->get_overlay()->get_highlight_layer() == 0);
	box->test_hover_layer(size / 2);
	CHECK(editor->get_overlay()->get_highlight_layer() == 3);
	// The pointer leaving it (or the selection going) takes the highlight back.
	box->test_hover_layer(Point2(-5, -5));
	CHECK(editor->get_overlay()->get_highlight_layer() == -1);
	box->test_hover_layer(Point2(3, 3));
	box->clear();
	CHECK(editor->get_overlay()->get_highlight_layer() == -1);
	close_page(editor);
}

static void settle(HtmlUIEditor *p_editor) {
	HtmlCodeEditor *code = p_editor->get_html_code_editor();
	for (int i = 0; i < 500 && !code->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	MessageQueue::get_singleton()->flush();
	REQUIRE(code->is_document_current());
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] typing in the Source view shows in the Changes tab, for a page and for a style sheet opened as Source") {
	if (!ClassDB::class_exists("HtmlView") || !ClassDB::class_exists("CssStyleSheet")) {
		return;
	}
	// A page: typed text is a change once the preview has caught up.
	HtmlUIEditor *editor = open_page("extras_typing.html");
	HtmlUIChangesPane *changes = editor->get_changes_pane();
	CHECK(changes->get_change_count() == 0);
	CodeEdit *code = editor->get_code_edit();
	const String text = code->get_text();
	const int at = text.find("<div id=\"plain\">");
	REQUIRE(at >= 0);
	code->set_caret_line(text.left(at).count("\n"));
	code->set_caret_column(0);
	code->insert_text_at_caret("<p>typed</p>\n");
	MessageQueue::get_singleton()->flush();
	settle(editor);
	editor->flush_preview();
	REQUIRE(changes->get_change_count() == 1);
	CHECK(changes->describe().has("+<p>typed</p>"));
	close_page(editor);

	// A style sheet opened as Source: the page it is shown on is another file; the sheet's own lines are the change.
	const String css = "user://html_ui_layout_extras/typing.css";
	const String page = "user://html_ui_layout_extras/typing_sheet.html";
	write_text(css, ".card { color: red; }\n.other { margin: 2px; }\n");
	write_text(page, "<!DOCTYPE html>\n<html>\n<head>\n<link rel=\"stylesheet\" href=\"typing.css\">\n</head>\n<body>\n<div class=\"card\" id=\"first\">x</div>\n</body>\n</html>\n");
	editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->test_attach_docks();
	editor->set_size(Size2(1200, 800));
	Vector<String> pages;
	pages.push_back(page);
	editor->test_set_page_candidates(pages);
	Ref<Resource> sheet = ResourceLoader::load(css, "CssStyleSheet", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(sheet.is_valid());
	editor->edit_document(sheet);
	changes = editor->get_changes_pane();
	code = editor->get_code_edit();
	CHECK(changes->get_change_count() == 0);
	const String sheet_text = code->get_text();
	const int red = sheet_text.find("red");
	REQUIRE(red >= 0);
	code->set_caret_line(0);
	code->set_caret_column(red - sheet_text.rfind("\n", red) - 1);
	code->select(0, red, 0, red + 3);
	code->insert_text_at_caret("green");
	MessageQueue::get_singleton()->flush();
	settle(editor);
	editor->flush_preview();
	REQUIRE(changes->get_change_count() == 1);
	const Vector<String> lines = changes->describe();
	CHECK(lines.has("file " + css));
	CHECK(lines.has("-.card { color: red; }"));
	CHECK(lines.has("+.card { color: green; }"));
	close_page(editor);
}

} // namespace TestHtmlUILayoutExtras

#endif // TOOLS_ENABLED
