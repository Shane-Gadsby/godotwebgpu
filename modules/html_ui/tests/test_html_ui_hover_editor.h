/**************************************************************************/
/*  test_html_ui_hover_editor.h                                           */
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

#include "../editor/html_code_colors.h"
#include "../editor/html_code_editor.h"
#include "../editor/html_code_hover.h"
#include "../language/project_index.h"

#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Hover documentation in a real CodeEdit (task 280): the pointer rests on a token and the card opens after the delay, follows the
// pointer from token to token, closes on a key or a click, stands aside for the colour swatches' tooltip, and the shortcut opens
// the card of the caret.

namespace TestHtmlUIHoverEditor {

using namespace HtmlUI;

static CodeEdit *make_edit(const String &p_path, const String &p_text) {
	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	return edit;
}

static void show_edit(CodeEdit *p_edit) {
	SceneTree::get_singleton()->get_root()->set_size(Size2i(1200, 800)); // Room for a popup under the pointer.
	SceneTree::get_singleton()->get_root()->add_child(p_edit);
	p_edit->set_size(Size2(700, 300));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(p_edit);
	REQUIRE(editor);
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(editor->is_document_current());
	p_edit->queue_redraw();
	MessageQueue::get_singleton()->flush();
}

static void close_edit(CodeEdit *p_edit) {
	SceneTree::get_singleton()->get_root()->remove_child(p_edit);
	memdelete(p_edit);
}

// A point, in the CodeEdit's coordinates, that the CodeEdit itself reads as p_column of p_line.
static Point2 point_at(CodeEdit *p_edit, int p_line, int p_column) {
	const Rect2i rect = p_edit->get_rect_at_line_column(p_line, MIN(p_column, p_edit->get_line(p_line).length()));
	const float y = rect.position.y + rect.size.y / 2.0f;
	for (float x = 0; x < p_edit->get_size().x; x += 1.0f) {
		const Point2i at = p_edit->get_line_column_at_pos(Point2i(x, y), false, false);
		if (at.y == p_line && at.x == p_column) {
			return Point2(x + 1, y);
		}
	}
	FAIL(vformat("no point reads as line %d column %d", p_line, p_column));
	return Point2();
}

static void move_to(CodeEdit *p_edit, int p_line, int p_column) {
	const Point2 global = p_edit->get_global_position() + point_at(p_edit, p_line, p_column);
	SEND_GUI_MOUSE_MOTION_EVENT(global, MouseButtonMask::NONE, Key::NONE);
}

// The seconds pass: the timers fire.
static void wait(double p_seconds) {
	for (int i = 0; i < 5; i++) {
		SceneTree::get_singleton()->process(p_seconds / 5.0);
		MessageQueue::get_singleton()->flush();
	}
}

static int column_of(const String &p_line, const String &p_needle, int p_shift = 0) {
	return p_line.find(p_needle) + p_shift;
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Hover] the pointer resting on a token opens its card after the delay, and moving on changes it") {
	const String css = ".card:hover { display: flex; margin: 10px 0; }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeHover *hover = HtmlCodeHover::get_for(edit);
	REQUIRE(hover);
	hover->set_hover_delay(0.2);

	// Nothing before the pointer moves.
	CHECK_FALSE(hover->is_showing());
	move_to(edit, 0, column_of(css, "display", 2));
	CHECK(hover->is_pending());
	CHECK_FALSE(hover->is_showing());
	wait(0.1);
	CHECK_FALSE(hover->is_showing());
	wait(0.3);
	REQUIRE(hover->is_showing());
	CHECK_FALSE(hover->is_pending());
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_PROPERTY);
	CHECK_EQ(hover->get_card().title, String("display"));
	const String shown = hover->get_shown_text();
	CHECK(shown.contains("display"));
	CHECK(shown.contains("Initial value: inline"));
	CHECK(shown.contains("Supported"));
	// The popup is a window of its own, away from the keyboard, with a size that holds the words.
	CHECK_GT(hover->get_popup_rect().size.x, 100);
	CHECK_GT(hover->get_popup_rect().size.y, 0); // The headless text server has no glyphs, so no height to speak of: the looks measure it.

	// Still on the same token: nothing changes, nothing reopens.
	move_to(edit, 0, column_of(css, "display", 4));
	CHECK(hover->is_showing());
	CHECK_FALSE(hover->is_pending());
	// On the value: the card goes at once, the next one comes after the delay.
	move_to(edit, 0, column_of(css, "flex", 1));
	CHECK_FALSE(hover->is_showing());
	CHECK(hover->is_pending());
	wait(0.4);
	REQUIRE(hover->is_showing());
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_VALUE);
	CHECK_EQ(hover->get_card().title, String("flex"));
	CHECK(hover->get_shown_text().contains("flex container"));
	// The unit, the selector.
	move_to(edit, 0, column_of(css, "10px", 3));
	wait(0.4);
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_UNIT);
	move_to(edit, 0, column_of(css, ":hover", 2));
	wait(0.4);
	REQUIRE(hover->is_showing());
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_PSEUDO_CLASS);
	CHECK(hover->get_shown_text().contains("Specificity: (0, 2, 0)"));
	// White space has nothing to say: the card goes and none comes.
	move_to(edit, 0, column_of(css, "{ display", 1));
	wait(0.5);
	CHECK_FALSE(hover->is_showing());
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Hover] a key or a click closes the card, a modifier does not, and the pointer leaving does") {
	const String css = ".a { display: flex }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeHover *hover = HtmlCodeHover::get_for(edit);
	hover->set_hover_delay(0.1);

	move_to(edit, 0, column_of(css, "display", 1));
	wait(0.3);
	REQUIRE(hover->is_showing());
	// Holding Ctrl to click is not typing.
	const Ref<InputEventKey> ctrl = memnew(InputEventKey);
	ctrl->set_keycode(Key::CTRL);
	ctrl->set_pressed(true);
	edit->emit_signal(SceneStringName(gui_input), ctrl);
	CHECK(hover->is_showing());
	const Ref<InputEventKey> letter = memnew(InputEventKey);
	letter->set_keycode(Key::X);
	letter->set_pressed(true);
	edit->emit_signal(SceneStringName(gui_input), letter);
	CHECK_FALSE(hover->is_showing());

	move_to(edit, 0, column_of(css, "display", 2));
	wait(0.3);
	REQUIRE(hover->is_showing());
	const Point2 click = edit->get_global_position() + point_at(edit, 0, column_of(css, "flex", 1));
	SEND_GUI_MOUSE_BUTTON_EVENT(click, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(click, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	CHECK_FALSE(hover->is_showing());
	CHECK_FALSE(hover->is_pending());

	// Typing into the text closes it too (the text under the card has changed).
	hover->show_at(0, column_of(css, "display", 1));
	REQUIRE(hover->is_showing());
	edit->insert_text_at_caret("x");
	MessageQueue::get_singleton()->flush(); // The text's own signal is deferred.
	CHECK_FALSE(hover->is_showing());

	// The pointer going out of the text.
	move_to(edit, 0, column_of(css, "display", 2));
	wait(0.3);
	REQUIRE(hover->is_showing());
	edit->emit_signal(SceneStringName(mouse_exited));
	wait(0.6);
	CHECK_FALSE(hover->is_showing());
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Hover] the card stands aside for the colour swatches' tooltip, and the card of a colour value is there without one") {
	const String css = ".a { color: #aaaaaa; background: #ffffff; margin: 10px }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeHover *hover = HtmlCodeHover::get_for(edit);
	HtmlCodeColors *colors = HtmlCodeColors::get_for(edit);
	REQUIRE(colors);
	REQUIRE_GT(colors->get_contrast_problems().size(), 0);
	hover->set_hover_delay(0.1);
	// Over the text of the colour with the contrast problem the colours tooltip is up, and the card does not open.
	move_to(edit, 0, column_of(css, "#aaaaaa", 2));
	CHECK_FALSE(colors->get_hover_tooltip().is_empty());
	wait(0.4);
	CHECK_FALSE(hover->is_showing());
	CHECK_FALSE(hover->is_pending());
	// Over a unit, where the colours have nothing to say, it opens.
	move_to(edit, 0, column_of(css, "10px", 1));
	CHECK(colors->get_hover_tooltip().is_empty());
	wait(0.4);
	CHECK(hover->is_showing());
	// Over a colour that is fine, the card says the colour.
	move_to(edit, 0, column_of(css, "background", 2));
	wait(0.4);
	CHECK_EQ(hover->get_card().title, String("background"));
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Hover] the shortcut opens the card of the caret and it stays until a key, a click or the caret moves") {
	const String css = ".card { color: var(--accent); padding: 4px }\n:root { --accent: #3366ff; }\n";
	CodeEdit *edit = make_edit("res://t.css", css);
	show_edit(edit);
	HtmlCodeHover *hover = HtmlCodeHover::get_for(edit);
	REQUIRE(hover);

	edit->set_caret_line(0);
	edit->set_caret_column(column_of(css.get_slice("\n", 0), "color", 5)); // At the end of the word.
	CHECK(hover->show_at_caret());
	REQUIRE(hover->is_showing());
	CHECK(hover->is_sticky());
	CHECK_EQ(hover->get_card().title, String("color"));
	// The pointer moving does not close a card the caret asked for.
	move_to(edit, 0, 2);
	wait(0.6);
	CHECK(hover->is_showing());
	CHECK_EQ(hover->get_card().title, String("color"));
	// The caret moving does.
	edit->set_caret_column(column_of(css.get_slice("\n", 0), "padding", 1));
	MessageQueue::get_singleton()->flush(); // The caret's own signal is deferred.
	CHECK_FALSE(hover->is_showing());
	// var(): the value it resolves to.
	edit->set_caret_column(column_of(css.get_slice("\n", 0), "--accent", 3));
	CHECK(hover->show_at_caret());
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_CUSTOM_PROPERTY);
	CHECK(hover->get_shown_text().contains("Colour: #3366ff"));
	hover->hide_card();
	// White space at the caret: no card.
	edit->set_caret_column(column_of(css.get_slice("\n", 0), "{ color", 1));
	CHECK_FALSE(hover->show_at_caret());
	CHECK_FALSE(hover->is_showing());
	close_edit(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Hover] the card reads the project's index for usages, and the buffer's own unsaved text for the rest") {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://page.html", "<div class=\"card\"></div><p class=\"card\"></p>\n");
	index->update_file("res://a.css", ".card { color: red }\n");
	const String css = ".card { color: red }\n.new-rule { margin: 0 }\n";
	CodeEdit *edit = make_edit("res://a.css", css);
	show_edit(edit);
	HtmlCodeHover *hover = HtmlCodeHover::get_for(edit);
	hover->set_snapshot_override(index->get_snapshot());
	REQUIRE(hover->show_at(0, 2));
	CHECK_EQ(hover->get_card().kind, LANG_HOVER_CLASS);
	CHECK(hover->get_shown_text().contains("Used: 2 places in 1 file"));
	CHECK(hover->get_shown_text().contains("res://page.html:1"));
	// A rule typed since the index was made is declared, because the open buffer is what the card reads.
	REQUIRE(hover->show_at(1, 2));
	CHECK(hover->get_card().get_fact("Declared").begins_with("res://a.css:2"));
	CHECK_EQ(hover->get_card().get_fact("Used"), String("nowhere in the project"));
	close_edit(edit);

	// A language that is not ours gets nothing.
	CodeEdit *text = make_edit("res://t.txt", "display: flex\n");
	SceneTree::get_singleton()->get_root()->add_child(text);
	text->set_size(Size2(300, 100));
	MessageQueue::get_singleton()->flush();
	HtmlCodeHover *none = HtmlCodeHover::get_for(text);
	REQUIRE(none);
	CHECK_FALSE(none->show_at(0, 2));
	CHECK_FALSE(none->show_at_caret());
	close_edit(text);
}

} // namespace TestHtmlUIHoverEditor

#endif // TOOLS_ENABLED
