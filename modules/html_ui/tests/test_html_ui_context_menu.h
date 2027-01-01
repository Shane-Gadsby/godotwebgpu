/**************************************************************************/
/*  test_html_ui_context_menu.h                                           */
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

#include "core/input/input_event.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_view.h"

// The context menu of a text field (task 633, modules/html_ui/view/form_context_menu.cpp): Undo, Redo, Cut, Copy, Paste and Select All on a
// right click, the Menu key and a long press, drawn as a part of the field, the `contextmenu` event first and cancelable.

namespace TestHtmlUIContextMenu {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> lines;
	bool prevent = false;
	bool menu_open_in_handler = false;
	HtmlView *view = nullptr;
	NodeId field = INVALID_NODE;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		lines.push_back(p_name);
		if (view && field != INVALID_NODE) {
			menu_open_in_handler = view->get_forms().context_menu_is_open(*view);
		}
		if (prevent && p_event->get_type() == "contextmenu") {
			p_event->prevent_default();
		}
	}
	String joined() const { return String(",").join(lines); }
};

static const char *PAGE =
		"<style>body{margin:0;font-size:16px} input,textarea{display:block;width:240px;margin:0 0 20px 0;box-sizing:border-box}"
		" #btn{display:block;width:100px;height:30px}</style>"
		"<input id='a' value='hello world'>"
		"<input id='e' value=''>"
		"<input id='p' type='password' value='secret'>"
		"<input id='r' readonly value='fixed'>"
		"<input id='d' disabled value='off'>"
		"<input id='x' value='no menu' data-godot-context-menu='off'>"
		"<textarea id='t'>line one\nline two</textarea>"
		"<button id='btn'>Click</button>";

static HtmlView *make_view(const char *p_page = PAGE) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 500));
	view->load_html_string(p_page);
	view->update_now();
	view->process_frame_for_test(0.0);
	return view;
}

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, MouseButton p_button, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(p_button);
	mb->set_pressed(p_pressed);
	if (p_pressed) {
		mb->set_button_mask(p_button == MouseButton::RIGHT ? MouseButtonMask::RIGHT : MouseButtonMask::LEFT);
	}
	return mb;
}

static void click(HtmlView *p_view, const Vector2 &p_pos, MouseButton p_button = MouseButton::LEFT) {
	p_view->gui_input(mouse_button(p_pos, p_button, true));
	p_view->gui_input(mouse_button(p_pos, p_button, false));
	p_view->update_now();
}

static void move_to(HtmlView *p_view, const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	p_view->gui_input(mm);
	p_view->update_now();
}

static Ref<InputEventKey> key(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	return k;
}

static void press(HtmlView *p_view, Key p_key) {
	p_view->gui_input(key(p_key));
	p_view->update_now();
}

static Ref<InputEventScreenTouch> touch(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(0);
	t->set_position(p_pos);
	t->set_pressed(p_pressed);
	return t;
}

static void long_press(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(touch(p_pos, true));
	p_view->process_frame_for_test(0.6);
	p_view->gui_input(touch(p_pos, false));
	p_view->process_frame_for_test(0.05);
	p_view->update_now();
}

static void tap(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(touch(p_pos, true));
	p_view->process_frame_for_test(0.05);
	p_view->gui_input(touch(p_pos, false));
	p_view->process_frame_for_test(0.2);
	p_view->update_now();
}

static NodeId node_of(HtmlView *p_view, const char *p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_node();
}

static Vector2 center_of(HtmlView *p_view, NodeId p_node) {
	const LayoutTree &tree = p_view->get_layout_tree();
	NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_node);
	REQUIRE(it);
	return tree.boxes[it->value].border_rect.get_center();
}

static Vector2 field_center(HtmlView *p_view, const char *p_id) {
	return center_of(p_view, node_of(p_view, p_id));
}

struct Item {
	String action; // "separator" for the rule
	String label;
	bool enabled = true;
	NodeId row = INVALID_NODE;
	bool highlighted = false;
};

static Vector<Item> items(HtmlView *p_view, const char *p_id) {
	Vector<Item> out;
	Dom &dom = p_view->get_dom();
	const NodeId menu = FormControls::context_menu_part(dom, node_of(p_view, p_id));
	if (menu == INVALID_NODE) {
		return out;
	}
	for (NodeId c = dom.get(menu).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		Item item;
		item.row = c;
		const String *action = dom.get_attribute(c, SNAME("data-godot-action"));
		item.action = action ? *action : String("separator");
		for (NodeId t = dom.get(c).first_child; t != INVALID_NODE; t = dom.get(t).next_sibling) {
			if (dom.get(t).type == NODE_TEXT) {
				item.label += dom.get(t).text; // (an internal part's text is not the script's text content)
			}
		}
		item.enabled = !dom.has_attribute(c, SNAME("aria-disabled"));
		item.highlighted = (dom.get(c).state & STATE_FOCUS_VISIBLE) != 0;
		out.push_back(item);
	}
	return out;
}

static String actions(HtmlView *p_view, const char *p_id) {
	String out;
	for (const Item &i : items(p_view, p_id)) {
		out += (out.is_empty() ? "" : ",") + i.action + (i.enabled ? "" : "!");
	}
	return out;
}

static bool is_open(HtmlView *p_view) {
	return p_view->get_forms().context_menu_is_open(*p_view);
}

static bool choose(HtmlView *p_view, const char *p_id, const String &p_action) {
	for (const Item &i : items(p_view, p_id)) {
		if (i.action == p_action) {
			click(p_view, center_of(p_view, i.row));
			return true;
		}
	}
	return false;
}

static void select(HtmlView *p_view, const char *p_id, int p_from, int p_to) {
	p_view->get_forms().set_selection(*p_view, node_of(p_view, p_id), p_from, p_to);
	p_view->update_now();
}

static bool has_text(HtmlView *p_view, const char *p_id) {
	const LayoutTree &tree = p_view->get_layout_tree();
	NodeBoxMap::ConstIterator it = tree.node_to_box.find(node_of(p_view, p_id));
	return it && tree.boxes[it->value].paragraph.is_valid();
}

TEST_CASE("[HtmlUI][ContextMenu] a right click on a field opens the menu with the items and what each can do") {
	HtmlView *view = make_view();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(is_open(view) == false);
	// Nothing selected, something on the clipboard: Cut and Copy cannot be chosen, Paste can.
	clipboard_write("from outside");
	a->focus();
	select(view, "a", 3, 3);
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	CHECK(view->get_forms().context_menu_field(*view) == node_of(view, "a"));
	CHECK(actions(view, "a") == "undo!,redo!,separator,cut!,copy!,paste,select-all");
	CHECK(items(view, "a")[3].label == "Cut");
	CHECK(items(view, "a")[6].label == "Select All");
	// The menu is a part of the field in the top layer, and it was laid out somewhere in the view.
	const Dom &dom = view->get_dom();
	const NodeId menu = FormControls::context_menu_part(dom, node_of(view, "a"));
	CHECK(dom.is_in_top_layer(menu));
	const Vector2 at = center_of(view, menu);
	CHECK(at.x > 0);
	CHECK(at.y > 0);
	CHECK(view->get_layout_tree().boxes[view->get_layout_tree().node_to_box.find(menu)->value].border_rect.size.x >= 168.0f);
	// With a selection Cut and Copy are on; with nothing on the clipboard Paste is off.
	press(view, Key::ESCAPE);
	REQUIRE(is_open(view) == false);
	clipboard_write("");
	select(view, "a", 0, 5);
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	// (the press put the caret where it landed unless that was inside the selection: the selection is what the menu is about)
	if (a->get_selection_range() != Vector2i(0, 5)) {
		press(view, Key::ESCAPE);
		select(view, "a", 0, 5);
		const Rect2 r = a->get_bounding_rect();
		click(view, Vector2(r.position.x + 4.0f, r.get_center().y), MouseButton::RIGHT);
	}
	REQUIRE(is_open(view));
	CHECK(actions(view, "a") == "undo!,redo!,separator,cut,copy,paste!,select-all");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] the contextmenu event comes first and a page can cancel it") {
	HtmlView *view = make_view();
	Log log;
	log.view = view;
	log.field = node_of(view, "a");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_event_listener("contextmenu", callable_mp(&log, &Log::on).bind("contextmenu"));
	a->focus();
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	CHECK(log.joined() == "contextmenu");
	CHECK(log.menu_open_in_handler == false); // the event is fired before the menu is
	CHECK(is_open(view));
	press(view, Key::ESCAPE);
	// preventDefault: no menu, as in a browser.
	log.prevent = true;
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	CHECK(log.joined() == "contextmenu,contextmenu");
	CHECK(is_open(view) == false);
	CHECK(FormControls::context_menu_part(view->get_dom(), node_of(view, "a")) == INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] a field can turn the menu off, and a disabled one has none") {
	HtmlView *view = make_view();
	click(view, field_center(view, "x"), MouseButton::RIGHT);
	CHECK(is_open(view) == false);
	click(view, field_center(view, "d"), MouseButton::RIGHT);
	CHECK(is_open(view) == false);
	click(view, field_center(view, "btn"), MouseButton::RIGHT); // not a field
	CHECK(is_open(view) == false);
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	CHECK(is_open(view));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] Copy, Cut, Paste, Select All and Undo do what the keys do, through the clipboard") {
	HtmlView *view = make_view();
	if (!has_text(view, "a")) {
		memdelete(view);
		return; // no font to shape with: the caret has nothing to be put on
	}
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> e = view->get_element_by_id("e");
	clipboard_write("");
	// Select All, then Copy: the clipboard has the text, the field is as it was.
	a->focus();
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(choose(view, "a", "select-all"));
	CHECK(is_open(view) == false);
	CHECK(a->get_selected_text() == "hello world");
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	REQUIRE(choose(view, "a", "copy"));
	CHECK(clipboard_read() == "hello world");
	CHECK(a->get_value() == "hello world");
	// Cut takes the selection out and keeps it.
	select(view, "a", 0, 6);
	Log log;
	a->add_event_listener("input", callable_mp(&log, &Log::on).bind("input"));
	const Rect2 r = a->get_bounding_rect();
	click(view, Vector2(r.position.x + 4.0f, r.get_center().y), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	REQUIRE(choose(view, "a", "cut"));
	CHECK(a->get_value() == "world");
	CHECK(clipboard_read() == "hello ");
	CHECK(log.joined() == "input");
	// Undo puts it back, Redo takes it out again.
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	CHECK(items(view, "a")[0].enabled == true);
	REQUIRE(choose(view, "a", "undo"));
	CHECK(a->get_value() == "hello world");
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	CHECK(items(view, "a")[1].enabled == true);
	REQUIRE(choose(view, "a", "redo"));
	CHECK(a->get_value() == "world");
	// Paste goes into another field, in place of the selection.
	e->focus();
	click(view, field_center(view, "e"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	REQUIRE(choose(view, "e", "paste"));
	CHECK(e->get_value() == "hello ");
	CHECK(view->get_forms().context_menu_field(*view) == INVALID_NODE);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] a password gives nothing to copy, a readonly field nothing to change") {
	HtmlView *view = make_view();
	Ref<HtmlElement> p = view->get_element_by_id("p");
	p->focus();
	select(view, "p", 0, 6);
	const Rect2 pr = p->get_bounding_rect();
	click(view, Vector2(pr.position.x + 4.0f, pr.get_center().y), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	const String pa = actions(view, "p");
	CHECK((pa == "undo!,redo!,separator,cut!,copy!,paste!,select-all" || pa == "undo!,redo!,separator,cut!,copy!,paste,select-all"));
	clipboard_write("keep");
	CHECK(choose(view, "p", "copy") == true);
	CHECK(clipboard_read() == "keep"); // a disabled item does nothing
	press(view, Key::ESCAPE);
	Ref<HtmlElement> r = view->get_element_by_id("r");
	r->focus();
	click(view, field_center(view, "r"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	// A readonly field has no history to go back in, and Cut and Paste cannot be chosen.
	CHECK(actions(view, "r") == "cut!,copy,paste!,select-all"); // (focus() selected it: Copy works on a readonly field)
	CHECK(choose(view, "r", "paste"));
	CHECK(r->get_value() == "fixed");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] the keyboard opens it, moves in it and Escape closes it") {
	HtmlView *view = make_view();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->focus();
	select(view, "a", 0, 5);
	clipboard_write("");
	CHECK(view->route_action("html_ui_context_menu")); // the Menu key, Shift+F10 or the pad's Y
	REQUIRE(is_open(view));
	// The first item that can be chosen has the highlight.
	Vector<Item> list = items(view, "a");
	REQUIRE(list.size() == 7);
	CHECK(list[3].highlighted); // Cut (Undo, Redo are off; the first on is Cut)
	press(view, Key::DOWN);
	CHECK(items(view, "a")[4].highlighted); // Copy
	press(view, Key::DOWN);
	CHECK(items(view, "a")[6].highlighted); // Select All (Paste is off, skipped)
	press(view, Key::DOWN);
	CHECK(items(view, "a")[3].highlighted); // round the end
	press(view, Key::UP);
	CHECK(items(view, "a")[6].highlighted);
	press(view, Key::HOME);
	CHECK(items(view, "a")[3].highlighted);
	press(view, Key::END);
	CHECK(items(view, "a")[6].highlighted);
	// The arrows did not move the caret behind the menu.
	CHECK(a->get_selection_range() == Vector2i(0, 5));
	// Escape closes it and the field keeps its focus and selection.
	press(view, Key::ESCAPE);
	CHECK(is_open(view) == false);
	CHECK(view->get_focused_element().is_valid());
	CHECK(a->get_selection_range() == Vector2i(0, 5));
	// Enter on an item does it.
	CHECK(view->route_action("html_ui_context_menu"));
	REQUIRE(is_open(view));
	press(view, Key::DOWN); // Copy
	CHECK(items(view, "a")[4].highlighted);
	press(view, Key::ENTER);
	CHECK(is_open(view) == false);
	CHECK(clipboard_read() == "hello");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] a press outside closes it and is not the click of what is underneath; the pointer highlights") {
	HtmlView *view = make_view();
	Log log;
	Ref<HtmlElement> btn = view->get_element_by_id("btn");
	btn->add_event_listener("click", callable_mp(&log, &Log::on).bind("click"));
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->focus();
	clipboard_write("x");
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	// The pointer over an item that can be chosen highlights it; over one that cannot, nothing moves.
	const Vector<Item> list = items(view, "a");
	move_to(view, center_of(view, list[4].row)); // Copy: off (nothing selected)
	CHECK(items(view, "a")[4].highlighted == false);
	move_to(view, center_of(view, list[5].row)); // Paste
	CHECK(items(view, "a")[5].highlighted);
	// A press outside (on the button): the menu is gone, the button was not clicked.
	click(view, field_center(view, "btn"));
	CHECK(is_open(view) == false);
	CHECK(log.joined() == "");
	CHECK(FormControls::context_menu_part(view->get_dom(), node_of(view, "a")) == INVALID_NODE);
	// A second right click moves the menu instead of stacking another.
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	click(view, field_center(view, "t"), MouseButton::RIGHT);
	CHECK(is_open(view));
	CHECK(view->get_forms().context_menu_field(*view) == node_of(view, "t"));
	CHECK(FormControls::context_menu_part(view->get_dom(), node_of(view, "a")) == INVALID_NODE);
	CHECK(actions(view, "t") == "undo!,redo!,separator,cut!,copy!,paste,select-all");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] a long press on a field shows a bar of what can be done, and a paste works into an empty one") {
	HtmlView *view = make_view();
	clipboard_write("pasted by touch");
	long_press(view, field_center(view, "e"));
	REQUIRE(is_open(view));
	CHECK(view->get_forms().context_menu_field(*view) == node_of(view, "e"));
	// Empty field, text on the clipboard: Paste alone (nothing to cut, copy or select).
	CHECK(actions(view, "e") == "paste");
	// The bar hangs above the finger, inside the view.
	const NodeId menu = FormControls::context_menu_part(view->get_dom(), node_of(view, "e"));
	const LayoutTree &tree = view->get_layout_tree();
	Rect2 bar = tree.boxes[tree.node_to_box.find(menu)->value].border_rect;
	CHECK(Rect2(Vector2(), view->get_size()).encloses(bar));
	CHECK(bar.has_point(field_center(view, "e")) == false); // (this field is at the top: the bar is under the finger)
	tap(view, center_of(view, items(view, "e")[0].row));
	CHECK(view->get_element_by_id("e")->get_value() == "pasted by touch");
	CHECK(is_open(view) == false);
	// Lower in the page there is room above the finger: the bar hangs there.
	long_press(view, field_center(view, "t"));
	REQUIRE(is_open(view));
	const NodeId tmenu = FormControls::context_menu_part(view->get_dom(), node_of(view, "t"));
	bar = tree.boxes[tree.node_to_box.find(tmenu)->value].border_rect;
	CHECK(bar.get_end().y < field_center(view, "t").y);
	press(view, Key::ESCAPE);
	// A field with text gets Cut, Copy and Select All as well when text is selected.
	select(view, "a", 0, 5);
	const Rect2 r = view->get_element_by_id("a")->get_bounding_rect();
	long_press(view, Vector2(r.position.x + 4.0f, r.get_center().y));
	REQUIRE(is_open(view));
	CHECK(actions(view, "a") == "cut,copy,paste,select-all");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] on the web a paste waits for the clipboard to answer") {
	HtmlView *view = make_view();
	view->get_forms().set_async_clipboard_for_test(*view, true);
	clipboard_write("old text");
	Ref<HtmlElement> e = view->get_element_by_id("e");
	e->focus();
	click(view, field_center(view, "e"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	CHECK(actions(view, "e") == "undo!,redo!,separator,cut!,copy!,paste,select-all!"); // Paste is on: the clipboard cannot be asked without waiting
	REQUIRE(choose(view, "e", "paste"));
	CHECK(e->get_value() == ""); // nothing yet
	clipboard_write("new text"); // the read came back with something else
	view->process_frame_for_test(0.1);
	CHECK(e->get_value() == "new text");
	// The clipboard that does not change is pasted after the wait.
	e->set_value("");
	click(view, field_center(view, "e"), MouseButton::RIGHT);
	REQUIRE(choose(view, "e", "paste"));
	view->process_frame_for_test(0.3);
	CHECK(e->get_value() == "");
	view->process_frame_for_test(0.6);
	CHECK(e->get_value() == "new text");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ContextMenu] a page themes it with ::-godot-context-menu and the rows, and the field's own parts are left alone") {
	HtmlView *view = make_view("<style>input{width:200px} input::-godot-context-menu{background-color:rgb(10,20,30);min-width:300px}"
							   " input::-godot-context-item[aria-disabled=true]{color:rgb(1,2,3)}</style><input id='a' value='abc' type='search'>");
	click(view, field_center(view, "a"), MouseButton::RIGHT);
	REQUIRE(is_open(view));
	const NodeId menu = FormControls::context_menu_part(view->get_dom(), node_of(view, "a"));
	const LayoutTree &tree = view->get_layout_tree();
	CHECK(tree.boxes[tree.node_to_box.find(menu)->value].border_rect.size.x >= 300.0f);
	// A change that makes the field sync its parts again (the search field's cancel button) does not take the menu away.
	view->get_element_by_id("a")->set_value("abcd");
	view->update_now();
	CHECK(FormControls::context_menu_part(view->get_dom(), node_of(view, "a")) == menu);
	CHECK(is_open(view));
	memdelete(view);
}

} // namespace TestHtmlUIContextMenu
