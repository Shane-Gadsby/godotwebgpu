/**************************************************************************/
/*  test_html_ui_players.h                                                */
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

#pragma once

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/tests/test_html_ui_pad_nav.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Per-player focus for local co-op and split screen (task 658): a pad given to a player moves that player's focus only, each player
// has its own :focus, :focus-visible and `action` events, and a view with one player behaves as it did.

namespace TestHtmlUIPlayers {

// The four directions on the D-pad, for every device (as the engine's own ui_* actions have them: an action event with a device number
// matches that pad only).
struct PadMap {
	Vector<Pair<String, Ref<InputEvent>>> added_events;
	Vector<String> added_actions;
	void add(const char *p_action, JoyButton p_button) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.5f);
			added_actions.push_back(p_action);
		}
		Ref<InputEventJoypadButton> e;
		e.instantiate();
		e->set_device(InputMap::ALL_DEVICES);
		e->set_button_index(p_button);
		e->set_pressed(true);
		map->action_add_event(p_action, e);
		added_events.push_back(Pair<String, Ref<InputEvent>>(p_action, e));
	}
	PadMap() {
		add("ui_left", JoyButton::DPAD_LEFT);
		add("ui_right", JoyButton::DPAD_RIGHT);
		add("ui_up", JoyButton::DPAD_UP);
		add("ui_down", JoyButton::DPAD_DOWN);
	}
	~PadMap() {
		InputMap *map = InputMap::get_singleton();
		for (const Pair<String, Ref<InputEvent>> &e : added_events) {
			if (map->has_action(e.first)) {
				map->action_erase_event(e.first, e.second);
			}
		}
		for (const String &a : added_actions) {
			map->erase_action(a);
		}
		Input::get_singleton()->release_pressed_events();
	}
};

// A pad button of the pad with the given device number (the number Godot gives a joypad).
static Ref<InputEventJoypadButton> pad(int p_device, JoyButton p_button, bool p_pressed = true) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_device(p_device);
	jb->set_button_index(p_button);
	jb->set_pressed(p_pressed);
	return jb;
}

// Two panels, one row each: the first player's a1 a2 a3 above the second's b1 b2 b3.
static const char *TWO_ROWS = "<div id='pa'><button id='a1'>1</button><button id='a2'>2</button><button id='a3'>3</button></div>"
							  "<div id='pb'><button id='b1'>1</button><button id='b2'>2</button><button id='b3'>3</button></div>";

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(Size2(600, 200));
	view->load_html_string("<style>body{margin:0} div{display:block} button{width:60px;height:30px;margin:0;display:inline-block}</style>" + p_html);
	view->update_now();
	return view;
}

static String id_of(const Ref<HtmlElement> &p_element) {
	return p_element.is_valid() ? String(p_element->get_id()) : String();
}

static String focused_id(HtmlView *p_view) {
	return id_of(p_view->get_focused_element());
}

static String player_id(HtmlView *p_view, int p_player) {
	return id_of(p_view->get_player_focused_element(p_player));
}

static uint32_t state_of(HtmlView *p_view, const char *p_id) {
	return p_view->get_dom().get(p_view->get_element_by_id(p_id)->get_node()).state;
}

static String marks_of(HtmlView *p_view, const char *p_id) {
	return p_view->get_element_by_id(p_id)->get_attribute("data-focus-player");
}

struct Recorder : public Object {
	Vector<String> seen;
	void on(const Ref<HtmlEvent> &p_event, const String &p_what) {
		seen.push_back(p_what + ":" + id_of(p_event->get_target()) + ":" + itos(p_event->get_player()));
	}
};

TEST_CASE("[SceneTree][HtmlUI][Players] with no player given a pad, every pad drives the one focus as before") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->gui_input(pad(2, JoyButton::DPAD_DOWN));
	CHECK(focused_id(view) == "b1");
	CHECK(view->get_players().is_empty());
	CHECK(marks_of(view, "b1") == ""); // a page for one player is not given the attribute
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] a pad given to a player moves that player's focus and nobody else's") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	CHECK(view->get_player_device(1) == 2);
	CHECK(view->get_device_player(2) == 1);
	CHECK(view->get_device_player(0) == 0);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	CHECK(focused_id(view) == "a1");
	CHECK(player_id(view, 1) == "b1");

	view->input(pad(2, JoyButton::DPAD_RIGHT)); // player 1's pad
	CHECK(player_id(view, 1) == "b2");
	CHECK(focused_id(view) == "a1");
	view->input(pad(2, JoyButton::DPAD_RIGHT, false));

	view->gui_input(pad(0, JoyButton::DPAD_RIGHT)); // the first player's
	CHECK(focused_id(view) == "a2");
	CHECK(player_id(view, 1) == "b2");

	// Player 1's pad reaching the focus owner (a Control that is not the player's) does nothing there.
	view->gui_input(pad(2, JoyButton::DPAD_RIGHT));
	CHECK(focused_id(view) == "a2");
	CHECK(player_id(view, 1) == "b2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] both players' elements are :focus and :focus-visible, and say whose they are") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	view->update_now();
	CHECK((state_of(view, "a1") & HtmlUI::STATE_FOCUS) != 0);
	CHECK((state_of(view, "b1") & HtmlUI::STATE_FOCUS) != 0);
	CHECK((state_of(view, "b1") & HtmlUI::STATE_FOCUS_VISIBLE) != 0);
	CHECK((state_of(view, "pb") & HtmlUI::STATE_FOCUS_WITHIN) != 0);
	CHECK(marks_of(view, "a1") == "0");
	CHECK(marks_of(view, "b1") == "1");

	view->input(pad(2, JoyButton::DPAD_RIGHT));
	CHECK((state_of(view, "b1") & (HtmlUI::STATE_FOCUS | HtmlUI::STATE_FOCUS_VISIBLE)) == 0);
	CHECK((state_of(view, "b2") & (HtmlUI::STATE_FOCUS | HtmlUI::STATE_FOCUS_VISIBLE)) == (HtmlUI::STATE_FOCUS | HtmlUI::STATE_FOCUS_VISIBLE));
	CHECK(marks_of(view, "b1") == "");
	CHECK(marks_of(view, "b2") == "1");
	CHECK((state_of(view, "a1") & HtmlUI::STATE_FOCUS) != 0); // the first player's did not go
	CHECK((state_of(view, "b2") & HtmlUI::STATE_GAMEPAD) != 0);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] a style sheet rings each player's element in its own colour") {
	PadMap map;
	HtmlView *view = make_view(String("<style>[data-focus-player~='1']:focus-visible { outline: 2px solid rgb(255, 0, 0) } [data-focus-player~='0']:focus-visible { outline: 2px solid rgb(0, 0, 255) }</style>") + TWO_ROWS);
	view->set_player_device(1, 2);
	view->set_player_focus(0, view->get_element_by_id("a1"));
	view->set_player_focus(1, view->get_element_by_id("b2"));
	view->update_now();
	CHECK(view->get_element_by_id("b2")->get_computed_style("outline-color") == "rgb(255, 0, 0)");
	CHECK(view->get_element_by_id("a1")->get_computed_style("outline-color") == "rgb(0, 0, 255)");
	// Without a sheet of the page's own the user agent's ring is another colour for each player.
	HtmlView *plain = make_view(TWO_ROWS);
	plain->set_player_device(1, 2);
	plain->set_player_focus(0, plain->get_element_by_id("a1"));
	plain->set_player_focus(1, plain->get_element_by_id("b2"));
	plain->update_now();
	CHECK(plain->get_element_by_id("b2")->get_computed_style("outline-color") != plain->get_element_by_id("a1")->get_computed_style("outline-color"));
	memdelete(plain);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] two players on one element: it stays focused until both leave") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("a1"));
	CHECK(marks_of(view, "a1") == "0 1");
	view->input(pad(2, JoyButton::DPAD_RIGHT));
	CHECK(player_id(view, 1) == "a2");
	CHECK((state_of(view, "a1") & HtmlUI::STATE_FOCUS) != 0); // player 0 is still on it
	CHECK(marks_of(view, "a1") == "0");
	view->get_element_by_id("a1")->blur();
	CHECK((state_of(view, "a1") & HtmlUI::STATE_FOCUS) == 0);
	CHECK(marks_of(view, "a1") == "");
	CHECK(marks_of(view, "a2") == "1");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] data-player keeps a player's focus inside the panels that name it") {
	PadMap map;
	HtmlView *view = make_view("<div id='pa' data-player='0'><button id='a1'>1</button><button id='a2'>2</button></div>"
							   "<div id='pb' data-player='1 2'><button id='b1'>1</button><button id='b2'>2</button></div>"
							   "<button id='shared'>s</button>");
	view->set_player_device(1, 2);
	view->get_element_by_id("a1")->focus();
	view->gui_input(pad(0, JoyButton::DPAD_DOWN));
	CHECK(focused_id(view) == "shared"); // past the other player's panel
	view->gui_input(pad(0, JoyButton::DPAD_UP));
	CHECK(focused_id(view) == "a1");
	// Nothing focused yet: a push takes the first element the player may have, not the first of the page.
	view->input(pad(2, JoyButton::DPAD_DOWN));
	CHECK(player_id(view, 1) == "b1");
	view->input(pad(2, JoyButton::DPAD_DOWN, false));
	view->input(pad(2, JoyButton::DPAD_UP));
	CHECK(player_id(view, 1) == "b1"); // a1 is not for it
	view->input(pad(2, JoyButton::DPAD_UP, false));
	view->input(pad(2, JoyButton::DPAD_RIGHT));
	CHECK(player_id(view, 1) == "b2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] each player's accept presses its own element") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	Recorder rec;
	for (const char *id : { "a1", "b2" }) {
		view->get_element_by_id(id)->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind(String("click")));
	}
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("b2"));
	view->input(pad(2, JoyButton::A));
	view->input(pad(2, JoyButton::A, false));
	view->gui_input(pad(0, JoyButton::A));
	view->gui_input(pad(0, JoyButton::A, false));
	REQUIRE(rec.seen.size() == 2);
	CHECK(rec.seen[0] == "click:b2:1");
	CHECK(rec.seen[1] == "click:a1:0");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] route_action and move_focus take a player") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	Recorder rec;
	view->get_document_element()->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind(String("action")));
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	view->route_action("fire", true, 1.0f, false, 1);
	view->route_action("fire", false, 1.0f, false, 1);
	view->route_action("fire", true, 1.0f, false, 0);
	REQUIRE(rec.seen.size() == 2);
	CHECK(rec.seen[0] == "action:b1:1");
	CHECK(rec.seen[1] == "action:a1:0");

	CHECK(view->move_focus_for_player(HtmlView::DIR_RIGHT, 1));
	CHECK(player_id(view, 1) == "b2");
	CHECK(focused_id(view) == "a1");
	CHECK(view->focus_next_for_player(false, 1));
	CHECK(player_id(view, 1) == "b3");
	CHECK(view->move_focus_for_player(HtmlView::DIR_RIGHT, 0));
	CHECK(focused_id(view) == "a2");
	CHECK(player_id(view, 1) == "b3");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] a held direction repeats for its own player") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	Ref<InputEventJoypadButton> held = pad(2, JoyButton::DPAD_RIGHT);
	Input::get_singleton()->parse_input_event(held);
	view->input(held);
	CHECK(player_id(view, 1) == "b2");
	view->process_frame_for_test(0.45); // past the delay
	CHECK(player_id(view, 1) == "b3");
	CHECK(focused_id(view) == "a1");
	Input::get_singleton()->parse_input_event(pad(2, JoyButton::DPAD_RIGHT, false));
	view->input(pad(2, JoyButton::DPAD_RIGHT, false));
	view->process_frame_for_test(1.0);
	CHECK(player_id(view, 1) == "b3");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] taking a player away, or its element out of the page, leaves the others alone") {
	PadMap map;
	HtmlView *view = make_view(TWO_ROWS);
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_device(2, 3);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	view->set_player_focus(2, view->get_element_by_id("b2"));
	CHECK(view->get_players().size() == 2);
	view->set_player_device(2, 2); // a pad is one player's
	CHECK(view->get_player_device(1) == -1);
	CHECK(view->get_device_player(2) == 2);
	view->get_element_by_id("b1")->remove();
	view->update_now();
	CHECK(player_id(view, 1) == "");
	CHECK(player_id(view, 2) == "b2");
	view->clear_players();
	CHECK(view->get_players().is_empty());
	CHECK(focused_id(view) == "a1");
	CHECK(marks_of(view, "a1") == "");
	CHECK(view->get_device_player(2) == 0);
	view->gui_input(pad(2, JoyButton::DPAD_RIGHT)); // as before: one more pad for the first player
	CHECK(focused_id(view) == "a2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] a modal dialog takes every player's focus out of the page") {
	PadMap map;
	HtmlView *view = make_view(String(TWO_ROWS) + "<dialog id='dlg'><button id='ok'>ok</button></dialog>");
	view->get_element_by_id("a1")->focus();
	view->set_player_device(1, 2);
	view->set_player_focus(1, view->get_element_by_id("b1"));
	view->get_element_by_id("dlg")->show_modal();
	view->update_now();
	CHECK(player_id(view, 1) == "");
	CHECK((state_of(view, "b1") & HtmlUI::STATE_FOCUS) == 0);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] another player's pad does not switch the device the first player's prompts follow") {
	PadMap map;
	HtmlView::set_input_device("keyboard");
	HtmlView *view = make_view(TWO_ROWS);
	view->set_player_device(1, 2);
	view->input(pad(2, JoyButton::DPAD_RIGHT));
	view->input(pad(2, JoyButton::DPAD_RIGHT, false));
	CHECK(HtmlView::get_input_device() == "keyboard");
	view->gui_input(pad(0, JoyButton::DPAD_RIGHT)); // a pad nobody holds is the first player's
	CHECK(HtmlView::get_input_device() == "gamepad");
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Players] a <godot-input player> prompt shows the glyphs of that player's pad") {
	PadMap map;
	HtmlView::set_input_device("keyboard"); // (an earlier test's pad events may have switched it)
	HtmlView *view = make_view("<godot-input id='p0' action='ui_accept'></godot-input><godot-input id='p1' action='ui_accept' player='1'></godot-input>");
	view->set_player_device(1, 5);
	view->update_now();
	view->update_now();
	// The first one shows what the keyboard in use presses, the second what the player's pad does.
	CHECK(view->get_element_by_id("p0")->get_inner_html() != view->get_element_by_id("p1")->get_inner_html());
	CHECK(!view->get_element_by_id("p1")->get_inner_html().is_empty());
	memdelete(view);
}

} // namespace TestHtmlUIPlayers
