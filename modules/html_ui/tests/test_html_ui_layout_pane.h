/**************************************************************************/
/*  test_html_ui_layout_pane.h                                            */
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

#include "modules/html_ui/editor/html_ui_changes_pane.h"
#include "modules/html_ui/editor/html_ui_layout_pane.h"
#include "modules/html_ui/editor/layout_model.h"

// The Layout pane on the UI main screen (task 282): the page's grid and flex containers listed with their overlays, the overlay of a
// container switched on following the page, and a value typed in the box model written into the file. The windowed half (clicks,
// the drawing) is tests/html_ui_layout/run.sh.

namespace TestHtmlUILayoutPane {

using namespace HtmlUI;
using namespace TestHtmlUIStylesPane;

static const char *LAYOUT_PAGE = "<!DOCTYPE html>\n"
								 "<html>\n"
								 "<head>\n"
								 "<style>\n"
								 "body { margin: 0; }\n"
								 "#g { display: grid; grid-template-columns: [a] 100px [b] 1fr 60px; grid-template-rows: 40px 30px; gap: 10px 14px; width: 400px; padding: 6px; border: 2px solid #567; grid-template-areas: \"head head head\" \"nav main side\"; }\n"
								 "#f { display: flex; gap: 12px; width: 300px; padding: 4px; }\n"
								 "#f > div { width: 50px; height: 20px; }\n"
								 "</style>\n"
								 "</head>\n"
								 "<body>\n"
								 "<div id=\"g\"><div>a</div><div>b</div><div>c</div></div>\n"
								 "<div id=\"f\"><div>1</div><div>2</div><div>3</div></div>\n"
								 "<div id=\"plain\" style=\"margin: 3px; padding: 2px\">x</div>\n"
								 "</body>\n"
								 "</html>\n";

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

static HtmlUIEditor *open_layout_page(const String &p_name) {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_styles"));
	const String page_path = "user://html_ui_styles/" + p_name;
	write_file(page_path, LAYOUT_PAGE);
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	editor->test_refresh_layout();
	return editor;
}

static bool lines_have(const Vector<String> &p_lines, const String &p_text) {
	for (const String &l : p_lines) {
		if (l == p_text || l.begins_with(p_text)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the pane lists the grid and flex containers of the page, off until ticked") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_list.html");
	const int g = node_with_id(editor, "g");
	const int f = node_with_id(editor, "f");
	REQUIRE(g > 0);
	REQUIRE(f > 0);
	HtmlUILayoutPane *pane = editor->get_layout_pane();
	const Vector<String> entries = pane->describe_entries();
	CHECK(entries.size() == 2); // The plain div is neither.
	CHECK(lines_have(entries, vformat("grid %d div#g off", g)));
	CHECK(lines_have(entries, vformat("flex %d div#f off", f)));
	CHECK(editor->get_layout_overlay()->describe().is_empty());

	// Ticking a container draws its overlay, with the geometry of the page: the lines of its template, gaps and areas.
	REQUIRE(pane->test_toggle(g, true));
	Vector<String> overlays = editor->get_layout_overlay()->describe();
	REQUIRE(overlays.size() == 1);
	CHECK(overlays[0] == vformat("grid %d", g));
	const HtmlUILayoutOverlay::Grid &grid = editor->get_layout_overlay()->get_grids()[0];
	REQUIRE(grid.geometry.valid);
	CHECK(grid.geometry.columns.size() == 3);
	CHECK(grid.geometry.rows.size() == 2);
	CHECK(grid.geometry.columns[0].end - grid.geometry.columns[0].start == doctest::Approx(100));
	CHECK(grid.geometry.columns[1].start - grid.geometry.columns[0].end == doctest::Approx(14));
	CHECK(grid.geometry.rows[1].start - grid.geometry.rows[0].end == doctest::Approx(10));
	CHECK(grid.geometry.column_lines[1].names.has("b"));
	CHECK(grid.geometry.areas.size() == 4);
	// The content box starts inside the border and the padding: 2 + 6.
	CHECK(grid.geometry.content.position.x == doctest::Approx(8));

	REQUIRE(pane->test_toggle(f, true));
	CHECK(editor->get_layout_overlay()->describe().size() == 2);
	const HtmlUILayoutOverlay::Flex &flex = editor->get_layout_overlay()->get_flexes()[0];
	CHECK(flex.geometry.items.size() == 3);
	CHECK(flex.geometry.spaces.size() == 2); // The two 12px gaps.
	CHECK(flex.geometry.spaces[0].size.x == doctest::Approx(12));

	// Off again.
	REQUIRE(pane->test_toggle(g, false));
	REQUIRE(pane->test_toggle(f, false));
	CHECK(editor->get_layout_overlay()->describe().is_empty());
	CHECK(lines_have(pane->describe_entries(), vformat("grid %d div#g off", g)));

	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] an overlay that is on follows the page when it changes, and goes when the element stops being a container") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_follow.html");
	const int f = node_with_id(editor, "f");
	HtmlUILayoutPane *pane = editor->get_layout_pane();
	REQUIRE(pane->test_toggle(f, true));
	CHECK(editor->get_layout_overlay()->get_flexes()[0].geometry.spaces[0].size.x == doctest::Approx(12));
	// The gap changes in the file, through the Styles pane: the overlay is the new gap, still on.
	editor->test_select_node(f);
	REQUIRE(editor->get_styles_pane()->test_set_value("#f", "gap", "20px"));
	editor->test_refresh_layout();
	REQUIRE(editor->get_layout_overlay()->get_flexes().size() == 1);
	CHECK(editor->get_layout_overlay()->get_flexes()[0].geometry.spaces[0].size.x == doctest::Approx(20));
	CHECK(lines_have(pane->describe_entries(), vformat("flex %d div#f on", f)));
	// No longer a flex container: its entry and its overlay go.
	REQUIRE(editor->get_styles_pane()->test_set_value("#f", "display", "block"));
	editor->test_refresh_layout();
	CHECK(editor->get_layout_overlay()->describe().is_empty());
	CHECK_FALSE(lines_have(pane->describe_entries(), "flex"));

	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the select button picks the container") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_reveal.html");
	const int g = node_with_id(editor, "g");
	REQUIRE(editor->get_layout_pane()->test_reveal(g));
	CHECK(editor->get_selected_node() == g);
	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the box model shows the used values, and a value typed in a field is written to the style attribute") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_box.html");
	const int plain = node_with_id(editor, "plain");
	editor->test_select_node(plain);
	HtmlUIBoxModel *box = editor->get_layout_pane()->get_box_model();
	Vector<String> fields = box->describe_fields();
	CHECK(lines_have(fields, "margin-top=3"));
	CHECK(lines_have(fields, "padding-left=2"));
	CHECK(lines_have(fields, "border-top-width=0"));
	REQUIRE(box->is_editable());

	REQUIRE(box->test_edit("margin-top", "12"));
	CHECK(editor->get_source().contains("<div id=\"plain\" style=\"margin: 3px; padding: 2px; margin-top: 12px\">"));
	fields = box->describe_fields();
	CHECK(lines_have(fields, "margin-top=12"));
	// The same on the box model in the Styles tab.
	REQUIRE(editor->get_box_model()->test_edit("padding-left", "9"));
	CHECK(editor->get_source().contains("padding-left: 9px"));
	// A dash removes what the style attribute says.
	REQUIRE(box->test_edit("margin-top", "-"));
	CHECK_FALSE(editor->get_source().contains("margin-top: 12px"));
	// A border width on an element with no border style writes the style as well.
	REQUIRE(box->test_edit("border-left-width", "4"));
	CHECK(editor->get_source().contains("border-left-width: 4px"));
	CHECK(editor->get_source().contains("border-left-style: solid"));
	// What is not a value changes nothing.
	const String before = editor->get_source();
	REQUIRE(box->test_edit("padding-top", "banana"));
	CHECK(editor->get_source() == before);
	CHECK(lines_have(box->describe_fields(), "padding-top=2"));

	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] Tab in a box model field commits it and opens the next one, Shift+Tab the one before") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_box_tab.html");
	const int plain = node_with_id(editor, "plain");
	editor->test_select_node(plain);
	HtmlUIBoxModel *box = editor->get_layout_pane()->get_box_model();
	REQUIRE(box->is_editable());
	Vector<String> fields = box->describe_fields();
	REQUIRE(fields.size() > 3);
	const String first = fields[0].get_slicec('=', 0);
	const String second = fields[1].get_slicec('=', 0);
	REQUIRE(box->test_begin_edit(first));
	CHECK(box->get_editing_property() == first);
	box->test_type("11");
	box->test_press_tab(false);
	MessageQueue::get_singleton()->flush();
	// The value was written, and the next field is open for typing.
	CHECK(editor->get_source().contains(first + ": 11px"));
	CHECK(box->is_editing());
	CHECK(box->get_editing_property() == second);
	box->test_type("13");
	box->test_press_tab(true); // back to the first
	MessageQueue::get_singleton()->flush();
	CHECK(editor->get_source().contains(second + ": 13px"));
	CHECK(box->get_editing_property() == first);
	// A field left as it was is not an edit.
	const String before = editor->get_source();
	box->test_press_tab(false);
	MessageQueue::get_singleton()->flush();
	CHECK(editor->get_source() == before);
	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the Changes tab lists what the session did to the file, and Revert all puts it back") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_changes.html");
	const String original = editor->get_source();
	HtmlUIChangesPane *changes = editor->get_changes_pane();
	CHECK(changes->get_change_count() == 0);
	editor->test_select_node(node_with_id(editor, "plain"));
	REQUIRE(editor->get_layout_pane()->get_box_model()->test_edit("margin-top", "12"));
	REQUIRE(changes->get_change_count() == 1);
	const Vector<String> lines = changes->describe();
	CHECK(lines_have(lines, "file user://html_ui_styles/layout_changes.html"));
	CHECK(lines_have(lines, "-<div id=\"plain\" style=\"margin: 3px; padding: 2px\">"));
	CHECK(lines_have(lines, "+<div id=\"plain\" style=\"margin: 3px; padding: 2px; margin-top: 12px\">"));
	REQUIRE(editor->get_layout_pane()->get_box_model()->test_edit("margin-top", "20"));
	CHECK(changes->get_change_count() == 1);
	changes->test_revert();
	CHECK(editor->get_source() == original);
	CHECK(changes->get_change_count() == 0);
	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] a rule that applies to several elements says how many") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_used_by.html");
	const HtmlSourceTree &tree = editor->get_source_tree();
	const int f = node_with_id(editor, "f");
	REQUIRE(f > 0);
	int child = -1;
	for (int n = 1; n < tree.nodes.size(); n++) {
		if (tree.get(n).type == HtmlSourceNode::ELEMENT && tree.get(n).parent == f && child < 0) {
			child = n;
		}
	}
	REQUIRE(child > 0);
	editor->test_select_node(child);
	const Array sections = editor->get_styles_pane()->get_sections();
	REQUIRE(sections.size() >= 1);
	const Array rules = Dictionary(sections[0]).get("rules", Array());
	int found = -1;
	for (int i = 0; i < rules.size(); i++) {
		const Dictionary r = rules[i];
		if (String(r.get("selector", String())) == "#f > div") {
			found = int(r.get("used_by", 0));
		}
	}
	CHECK(found == 3); // The three children of the flex container.
	// A rule of a single element says nothing.
	editor->test_select_node(node_with_id(editor, "g"));
	const Array g_rules = Dictionary(editor->get_styles_pane()->get_sections()[0]).get("rules", Array());
	for (int i = 0; i < g_rules.size(); i++) {
		const Dictionary r = g_rules[i];
		if (String(r.get("selector", String())) == "#g") {
			CHECK(int(r.get("used_by", 0)) == 1);
		}
	}
	editor->clear_document();
	memdelete(editor);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][LayoutPane] the overlay settings and containers are what the overlay is given") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIEditor *editor = open_layout_page("layout_settings.html");
	HtmlUILayoutPane *pane = editor->get_layout_pane();
	pane->test_set_settings(2, true, true, true);
	HtmlUILayoutOverlay::Settings s = pane->get_settings();
	CHECK(s.line_labels == 2);
	CHECK(s.track_sizes);
	CHECK(s.area_names);
	CHECK(s.extend_lines);
	pane->test_set_settings(0, false, false, false);
	s = pane->get_settings();
	CHECK(s.line_labels == 0);
	CHECK_FALSE(s.track_sizes);
	// Every element gets the same colour each time.
	CHECK(HtmlUILayoutPane::color_for_node(5) == HtmlUILayoutPane::color_for_node(5));
	CHECK(HtmlUILayoutPane::color_for_node(5) != HtmlUILayoutPane::color_for_node(6));
	editor->clear_document();
	memdelete(editor);
}

} // namespace TestHtmlUILayoutPane

#endif // TOOLS_ENABLED
