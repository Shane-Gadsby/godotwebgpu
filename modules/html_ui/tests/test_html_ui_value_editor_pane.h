/**************************************************************************/
/*  test_html_ui_value_editor_pane.h                                      */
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

#include "modules/html_ui/editor/html_ui_debugger.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/html_ui_value_editors.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_inspector.h"
#include "modules/html_ui/view/html_view.h"

// The Styles pane's value editors (task 341): the buttons a declaration gets, and what each editor writes to the file, checked in the
// debugger tab (the same pane as the UI screen's) so the file and the running page both take the edit. And the :hov menu of that tab,
// which asks the game to hold a state.

namespace TestHtmlUIValueEditorPane {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "<link rel=\"stylesheet\" href=\"value_editor.css\">\n"
						  "</head>\n"
						  "<body>\n"
						  "<div id=\"box\" class=\"card\">Hello</div>\n"
						  "<div id=\"other\">Other</div>\n"
						  "</body>\n"
						  "</html>\n";

static const char *CSS = ".card {\n"
						 "\ttransform: rotate(30deg);\n"
						 "\tbox-shadow: 0 2px 4px #0003;\n"
						 "\ttext-shadow: 1px 1px red;\n"
						 "\ttransition: opacity 1s ease-in;\n"
						 "\tbackground: linear-gradient(to right, red, blue);\n"
						 "\tcolor: black;\n"
						 "}\n"
						 ".card:hover { color: lime; }\n";

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

struct Fixture {
	String css_path = "user://html_ui_value_editors/value_editor.css";
	String page_path = "user://html_ui_value_editors/page.html";
	HtmlView *view = nullptr;
	Ref<HtmlElement> box;
	HtmlUIDebuggerTab *tab = nullptr;
	HtmlUIStylesPane *pane = nullptr;

	Fixture() {
		DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_value_editors"));
		write_text(css_path, CSS);
		write_text(page_path, PAGE);
		view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 300));
		SceneTree::get_singleton()->get_root()->add_child(view);
		view->load_html_string(PAGE, page_path);
		view->update_now();
		box = view->get_element_by_id("box");
		REQUIRE(box.is_valid());
		tab = memnew(HtmlUIDebuggerTab);
		reselect();
		pane = tab->get_styles_pane();
	}
	// What the debugger does when the game answers: the pane gets the element's rules again.
	void reselect() {
		const Dictionary live = tab->get_last_live_edit();
		if (!live.is_empty()) {
			Inspector::apply_edit(view, box->get_node(), live); // What the debugger sends the running game after an edit.
		}
		view->update_now();
		tab->test_set_element(Inspector::serialize_element(view, box->get_node()));
	}
	String css() const { return FileAccess::get_file_as_string(css_path); }
	~Fixture() {
		memdelete(tab);
		view->get_parent()->remove_child(view);
		memdelete(view);
	}
};

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][ValueEditors] a declaration gets a button for each part an editor reads, and none for what it cannot") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f;
	CHECK(f.pane->test_value_editor_count(".card", "transform") == 1);
	CHECK(f.pane->test_value_editor_count(".card", "box-shadow") == 1);
	CHECK(f.pane->test_value_editor_count(".card", "text-shadow") == 1);
	CHECK(f.pane->test_value_editor_count(".card", "transition") == 1);
	CHECK(f.pane->test_value_editor_count(".card", "background") == 1);
	CHECK(f.pane->test_value_editor_count(".card", "color") == 0);
	CHECK(f.pane->test_value_editor_count(".card", "nonesuch") == -1);
	// A colour has the swatch, not an editor button.
	CHECK(f.pane->test_open_value_editor(".card", "color") == nullptr);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][ValueEditors] the angle dial, shadow fields, easing curve and gradient bar write their part of the value to the file") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f;

	// Angle: a turn of the dial is one edit; the unit is kept and the page turns.
	HtmlUIValueEditorPopup *popup = f.pane->test_open_value_editor(".card", "transform");
	REQUIRE(popup != nullptr);
	CHECK(popup->get_kind() == ValueEditors::KIND_ANGLE);
	popup->test_set_angle(90);
	CHECK(f.css().contains("\ttransform: rotate(90deg);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "transform");
	popup->test_set_angle_unit("turn");
	CHECK(f.css().contains("\ttransform: rotate(0.25turn);\n"));

	// Shadow: x, y, blur, spread, inset and colour each rewrite the shadow and leave the rest of the value alone.
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "box-shadow");
	REQUIRE(popup != nullptr);
	CHECK(popup->get_kind() == ValueEditors::KIND_SHADOW);
	popup->test_set_shadow(1, 6);
	CHECK(f.css().contains("\tbox-shadow: 0 6px 4px #0003;\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "box-shadow");
	popup->test_set_shadow(3, 2);
	CHECK(f.css().contains("\tbox-shadow: 0 6px 4px 2px #0003;\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "box-shadow");
	popup->test_set_shadow_inset(true);
	CHECK(f.css().contains("\tbox-shadow: inset 0 6px 4px 2px #0003;\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "box-shadow");
	popup->test_set_shadow_color(Color(1, 0, 0, 1));
	CHECK(f.css().contains("inset 0 6px 4px 2px #f00f;\n"));
	// A text-shadow has no spread.
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "text-shadow");
	popup->test_set_shadow(0, 3);
	CHECK(f.css().contains("\ttext-shadow: 3px 1px red;\n"));

	// Easing: a handle moves the curve off its keyword, a keyword comes back, steps replaces it.
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "transition");
	REQUIRE(popup != nullptr);
	CHECK(popup->get_kind() == ValueEditors::KIND_EASING);
	popup->test_set_easing_point(0, Vector2(0.1, 0.9));
	CHECK(f.css().contains("\ttransition: opacity 1s cubic-bezier(0.1, 0.9, 1, 1);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "transition");
	popup->test_choose_easing("ease-in-out");
	CHECK(f.css().contains("\ttransition: opacity 1s ease-in-out;\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "transition");
	popup->test_choose_easing("steps");
	CHECK(f.css().contains("\ttransition: opacity 1s steps(4);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "transition");
	popup->test_set_steps(6);
	CHECK(f.css().contains("\ttransition: opacity 1s steps(6);\n"));

	// Gradient: a stop moves, one is added where the bar already has a colour, the direction turns, a stop goes.
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	REQUIRE(popup != nullptr);
	CHECK(popup->get_kind() == ValueEditors::KIND_GRADIENT);
	popup->test_move_stop(0, 20);
	CHECK(f.css().contains("\tbackground: linear-gradient(to right, red 20%, blue);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	popup->test_add_stop(60);
	CHECK(popup->get_stop_count() == 3);
	CHECK(f.css().contains("red 20%, #"));
	CHECK(f.css().contains(" 60%, blue);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	popup->test_set_stop_color(1, Color(0, 1, 0, 1));
	CHECK(f.css().contains("red 20%, #00ff00 60%, blue);\n"));
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	popup->test_set_prelude("45deg");
	CHECK(f.css().contains("linear-gradient(45deg, red 20%, #00ff00 60%, blue);\n"));
	// What is typed must still be a gradient: anything else leaves the file as it was.
	const String before = f.css();
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	popup->test_set_prelude("sideways, 99");
	CHECK(f.css() == before);
	popup->test_remove_stop(1);
	CHECK(f.css().contains("linear-gradient(45deg, red 20%, blue);\n"));
	// Two colours is the least: the last stops stay.
	f.reselect();
	popup = f.pane->test_open_value_editor(".card", "background");
	popup->test_remove_stop(0);
	CHECK(f.css().contains("linear-gradient(45deg, red 20%, blue);\n"));
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][ValueEditors] the debugger tab's :hov menu asks the game to hold a state on the selected element, and lets go when another is selected") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f;
	const int64_t node = f.box->get_node();
	f.tab->test_set_forced_state(true, false, false);
	Dictionary asked = f.tab->get_last_forced();
	CHECK(int64_t(asked["node"]) == node);
	CHECK(bool(asked["hover"]));
	CHECK_FALSE(bool(asked["active"]));
	// The game's side of that message: the page matches :hover on the element, without a pointer over it.
	Array a;
	a.push_back((int64_t)Inspector::view_id(f.view));
	a.push_back(node);
	a.push_back(true);
	a.push_back(false);
	a.push_back(false);
	Vector<Inspector::Reply> replies;
	Inspector::handle_message("force_state", a, replies);
	f.view->update_now();
	CHECK(bool(f.view->get_forced_state()["hover"]));
	CHECK(f.box->get_computed_style("color") == "rgb(0, 255, 0)");
	// Another element selected: the tab lets go.
	Ref<HtmlElement> other = f.view->get_element_by_id("other");
	f.tab->test_set_element(Inspector::serialize_element(f.view, other->get_node()));
	asked = f.tab->get_last_forced();
	CHECK(int64_t(asked["node"]) == -1);
	CHECK_FALSE(bool(asked["hover"]));
	a[1] = -1;
	a[2] = false;
	Inspector::handle_message("force_state", a, replies);
	f.view->update_now();
	CHECK_FALSE(bool(f.view->get_forced_state()["hover"]));
	CHECK(f.box->get_computed_style("color") == "rgb(0, 0, 0)");
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][ValueEditors] the debugger tab's box model diagram tells the game which layer the pointer is on, and the game's highlight shows that layer") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f;
	HtmlUIBoxModel *diagram = f.tab->get_box_model();
	diagram->set_size(Size2(220, 150));
	CHECK(f.tab->get_last_layer() == -1);
	// The diagram's pointer on the margin, then the content, then off it.
	f.tab->test_hover_box_layer(Point2(3, 3));
	CHECK(f.tab->get_last_layer() == 0);
	f.tab->test_hover_box_layer(diagram->get_size() / 2);
	CHECK(f.tab->get_last_layer() == 3);
	// The game's side of that message: the selected element is highlighted with the layer at full strength.
	Array a;
	a.push_back((int64_t)Inspector::view_id(f.view));
	a.push_back(3);
	Vector<Inspector::Reply> replies;
	CHECK(f.view->get_highlight_layer() == -1);
	Inspector::handle_message("highlight_layer", a, replies);
	CHECK(f.view->get_highlight_layer() == 3);
	a[1] = 0;
	Inspector::handle_message("highlight_layer", a, replies);
	CHECK(f.view->get_highlight_layer() == 0);
	a[1] = 99; // Nothing the diagram sends, but a message from another version must not break the view.
	Inspector::handle_message("highlight_layer", a, replies);
	CHECK(f.view->get_highlight_layer() == 3);
	f.tab->test_hover_box_layer(Point2(-5, -5));
	CHECK(f.tab->get_last_layer() == -1);
	a[1] = -1;
	Inspector::handle_message("highlight_layer", a, replies);
	CHECK(f.view->get_highlight_layer() == -1);
}

} // namespace TestHtmlUIValueEditorPane

#endif // TOOLS_ENABLED
