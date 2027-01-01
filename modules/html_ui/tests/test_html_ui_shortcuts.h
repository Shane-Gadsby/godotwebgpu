/**************************************************************************/
/*  test_html_ui_shortcuts.h                                              */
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

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_accessibility.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// Keyboard and pad input a page can ask for (task 640): accesskey presses an element with Alt+key, data-shortcut="<action>" presses it
// with an InputMap action, nav-up, nav-down, nav-left and nav-right say where a direction goes, and focus that arrives from a Control
// lands on an element of the page.

namespace TestHtmlUIShortcuts {

using namespace HtmlUI;

// The InputMap and Input singletons a headless run may not have, with the actions and events a test adds, and gone after it.
struct Guard {
	Vector<StringName> added_actions;
	Vector<Pair<StringName, Ref<InputEvent>>> added_events;
	InputMap *owned_map = nullptr;
	Input *owned_input = nullptr;
	Guard() {
		if (!InputMap::get_singleton()) {
			owned_map = memnew(InputMap);
			owned_map->load_default();
		}
		HtmlView::ensure_input_actions();
		if (!Input::get_singleton()) {
			owned_input = memnew(Input);
		}
	}
	void bind(const StringName &p_action, const Ref<InputEvent> &p_event) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.2f);
			added_actions.push_back(p_action);
		}
		if (!map->action_has_event(p_action, p_event)) {
			map->action_add_event(p_action, p_event);
			added_events.push_back(Pair<StringName, Ref<InputEvent>>(p_action, p_event));
		}
	}
	~Guard() {
		InputMap *map = InputMap::get_singleton();
		for (const Pair<StringName, Ref<InputEvent>> &e : added_events) {
			if (map->has_action(e.first)) {
				map->action_erase_event(e.first, e.second);
			}
		}
		for (const StringName &a : added_actions) {
			map->erase_action(a);
		}
		if (owned_input) {
			memdelete(owned_input);
		}
		if (owned_map) {
			memdelete(owned_map);
		}
	}
};

struct Recorder : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
	void on_prevent(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->prevent_default();
	}
	String joined() const { return String(",").join(log); }
};

static Ref<InputEventKey> key(Key p_key, bool p_alt = false, bool p_ctrl = false, bool p_pressed = true) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(p_pressed);
	k->set_alt_pressed(p_alt);
	k->set_ctrl_pressed(p_ctrl);
	return k;
}

static Ref<InputEventJoypadButton> pad(JoyButton p_button, bool p_pressed = true) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(p_button);
	jb->set_pressed(p_pressed);
	return jb;
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(Size2(600, 200));
	view->load_html_string("<style>body{margin:0} button{width:60px;height:30px;margin:0;display:inline-block} input{width:100px;height:24px}</style>" + p_html);
	view->update_now();
	return view;
}

static String focused_id(HtmlView *p_view) {
	Ref<HtmlElement> f = p_view->get_focused_element();
	return f.is_valid() ? String(f->get_id()) : String();
}

static void listen_clicks(HtmlView *p_view, Recorder &r_rec, std::initializer_list<const char *> p_ids) {
	for (const char *id : p_ids) {
		p_view->get_element_by_id(id)->add_event_listener("click", callable_mp(&r_rec, &Recorder::on).bind(String(id)));
	}
}

// What goes with Alt for an access key: Ctrl on macOS, where Alt alone types symbols.
#ifdef MACOS_ENABLED
static constexpr bool ACCESS_CTRL = true;
#else
static constexpr bool ACCESS_CTRL = false;
#endif

TEST_CASE("[HtmlUI][Input][Shortcuts] accesskey: Alt+key focuses an element and presses it, a text field is only focused") {
	Guard guard;
	HtmlView *view = make_view("<button id='a' accesskey='a'>a</button><button id='b' accesskey='B'>b</button><input id='t' accesskey='t'><button id='d' accesskey='d' disabled>d</button><button id='n'>n</button>");
	Recorder rec;
	listen_clicks(view, rec, { "a", "b", "t", "d" });
	view->gui_input(key(Key::B, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "b");
	CHECK(rec.joined() == "b"); // the attribute is upper case, the key is not told apart
	view->gui_input(key(Key::T, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "t");
	CHECK(rec.joined() == "b"); // typed into: focus, no click
	// What it must not do: a key with no Alt (it types), Alt with the wrong Ctrl (AltGr types on Linux and Windows, Option on macOS), a disabled element, a key no element names.
	view->get_element_by_id("n")->focus();
	view->gui_input(key(Key::A, false));
	CHECK(focused_id(view) == "n");
	view->gui_input(key(Key::A, true, !ACCESS_CTRL));
	CHECK(focused_id(view) == "n");
	view->gui_input(key(Key::D, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "n");
	view->gui_input(key(Key::Q, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "n");
	CHECK(rec.joined() == "b");
	view->gui_input(key(Key::A, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "a");
	CHECK(rec.joined() == "b,a");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][Shortcuts] accesskey: elements that share a key take turns, and a keydown listener can prevent it") {
	Guard guard;
	HtmlView *view = make_view("<button id='a' accesskey='c'>a</button><button id='b' accesskey='x c'>b</button><button id='z' accesskey='z'>z</button>");
	view->gui_input(key(Key::C, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "a");
	view->gui_input(key(Key::C, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "b");
	view->gui_input(key(Key::C, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "a");
	Recorder rec;
	view->get_document_element()->add_event_listener("keydown", callable_mp(&rec, &Recorder::on_prevent).bind(String("keydown")));
	view->gui_input(key(Key::Z, true, ACCESS_CTRL));
	CHECK(focused_id(view) == "a"); // the page took the key
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][Shortcuts] data-shortcut: the action presses the element, with focus anywhere in the view") {
	Guard guard;
	guard.bind("t640_fire", key(Key::F5));
	guard.bind("t640_fire", pad(JoyButton::Y));
	guard.bind("t640_letter", key(Key::X));
	HtmlView *view = make_view("<button id='a' data-shortcut='t640_fire'>a</button><button id='other'>o</button><button id='l' data-shortcut='t640_letter'>l</button><button id='off' data-shortcut='t640_fire' disabled>off</button><input id='t' type='text'>");
	Recorder rec;
	listen_clicks(view, rec, { "a", "l", "off", "other" });
	view->get_element_by_id("other")->focus();
	view->gui_input(key(Key::F5));
	CHECK(rec.joined() == "a");
	CHECK(focused_id(view) == "other"); // pressed, not focused
	view->gui_input(key(Key::F5, false, false, false));
	view->gui_input(pad(JoyButton::Y));
	CHECK(rec.joined() == "a,a"); // the pad too
	view->gui_input(pad(JoyButton::Y, false));
	view->gui_input(key(Key::X));
	CHECK(rec.joined() == "a,a,l");
	view->gui_input(key(Key::X, false, false, false));
	// A focused text field keeps the keys it types with; a key that types nothing still reaches the shortcut.
	view->get_element_by_id("t")->focus();
	view->gui_input(key(Key::X));
	CHECK(rec.joined() == "a,a,l");
	view->gui_input(key(Key::X, false, false, false));
	view->gui_input(key(Key::F5));
	CHECK(rec.joined() == "a,a,l,a");
	// The view's own steering is not a shortcut: accept presses the focused element, never the one that names it.
	Guard inner;
	HtmlView *second = make_view("<button id='a' data-shortcut='ui_accept'>a</button><button id='b'>b</button>");
	Recorder rec2;
	listen_clicks(second, rec2, { "a", "b" });
	second->get_element_by_id("b")->focus();
	second->gui_input(key(Key::ENTER));
	CHECK(rec2.joined() == "b");
	memdelete(second);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][Shortcuts] data-shortcut: the active screen's view takes the action without focus, and the page can prevent it") {
	Guard guard;
	guard.bind("t640_fire", key(Key::F6));
	HtmlView *view = make_view("<button id='a' data-shortcut='t640_fire'>a</button>");
	Recorder rec;
	listen_clicks(view, rec, { "a" });
	CHECK(view->dispatch_action("t640_fire", true, false, 1.0f, key(Key::F6)));
	CHECK(rec.joined() == "a");
	view->dispatch_action("t640_fire", false, false, 0.0f, key(Key::F6, false, false, false));
	view->get_element_by_id("a")->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind(String("again")));
	view->get_document_element()->add_event_listener("action", callable_mp(&rec, &Recorder::on_prevent).bind(String("action")));
	rec.log.clear();
	view->dispatch_action("t640_fire", true, false, 1.0f, key(Key::F6));
	CHECK(rec.joined() == "action"); // a listener that prevents the action keeps the shortcut from acting
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][Shortcuts] the accessibility tree shows the shortcut") {
	Guard guard;
	guard.bind("t640_fire", key(Key::F7));
	HtmlView *view = make_view("<button id='a' data-shortcut='t640_fire'>a</button><button id='k' accesskey='k'>k</button><button id='p'>p</button>");
	const A11yTree &t = view->get_accessibility().get_tree(true);
	const int ia = t.find(view->get_element_by_id("a")->get_node());
	const int ik = t.find(view->get_element_by_id("k")->get_node());
	const int ip = t.find(view->get_element_by_id("p")->get_node());
	REQUIRE(ia >= 0);
	REQUIRE(ik >= 0);
	REQUIRE(ip >= 0);
	CHECK(t.nodes[ia].shortcut.contains("F7"));
	CHECK(t.nodes[ik].shortcut.ends_with("Alt+K"));
	CHECK(t.nodes[ip].shortcut.is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][Shortcuts] nav-right and its siblings say where a direction goes") {
	Guard guard;
	guard.bind("ui_right", pad(JoyButton::DPAD_RIGHT));
	guard.bind("ui_down", pad(JoyButton::DPAD_DOWN));
	HtmlView *view = make_view("<style>#a{nav-right:#d; nav-down:#nope} #c{nav-right:#a}</style><div><button id='a'>a</button> <button id='b'>b</button></div><div><button id='c'>c</button> <button id='d'>d</button></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("nav-right") == "#d");
	CHECK(view->get_element_by_id("b")->get_computed_style("nav-right") == "auto");
	view->get_element_by_id("a")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "d"); // by position it is b
	view->get_element_by_id("a")->focus();
	view->gui_input(pad(JoyButton::DPAD_RIGHT)); // the pad takes the same way
	CHECK(focused_id(view) == "d");
	view->gui_input(pad(JoyButton::DPAD_RIGHT, false));
	view->get_element_by_id("a")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN));
	CHECK(focused_id(view) == "c"); // a target that is not there is no answer: the guess stands
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "a"); // an override can point back (d is where position says)
	// A target that cannot take focus is no answer either.
	view->get_element_by_id("d")->set_attribute("disabled", "");
	view->get_element_by_id("a")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "b");
	memdelete(view);
}

// A Button, a view and a Button in one parent, in the scene tree, with the first one focused.
struct Rig {
	Control *holder = nullptr;
	Button *before = nullptr;
	Button *after = nullptr;
	HtmlView *view = nullptr;
	explicit Rig(const String &p_html) {
		holder = memnew(Control);
		holder->set_size(Size2(800, 400));
		before = memnew(Button);
		before->set_text("before");
		view = make_view(p_html);
		after = memnew(Button);
		after->set_text("after");
		holder->add_child(before);
		holder->add_child(view);
		holder->add_child(after);
		SceneTree::get_singleton()->get_root()->add_child(holder);
		view->set_position(Point2(0, 100));
		after->set_position(Point2(0, 320));
		view->update_now();
		before->grab_focus();
	}
	~Rig() {
		SceneTree::get_singleton()->get_root()->remove_child(holder);
		memdelete(holder);
	}
	void tab(bool p_shift = false) {
		Ref<InputEventKey> k = key(Key::TAB);
		k->set_shift_pressed(p_shift);
		SceneTree::get_singleton()->get_root()->push_input(k);
	}
};

TEST_CASE("[HtmlUI][Input][Shortcuts][SceneTree] Tab into the view lands on its first element, and Tab past the last goes on to the next Control") {
	Guard guard;
	Rig rig("<button id='a'>a</button><button id='b'>b</button><button id='c'>c</button>");
	REQUIRE(rig.before->has_focus());
	CHECK(focused_id(rig.view).is_empty());
	rig.tab();
	CHECK(rig.view->has_focus());
	CHECK(focused_id(rig.view) == "a");
	rig.tab();
	CHECK(focused_id(rig.view) == "b");
	rig.tab();
	CHECK(focused_id(rig.view) == "c");
	rig.tab();
	CHECK(rig.after->has_focus());
	CHECK_FALSE(rig.view->has_focus());
	// Back the other way: Shift+Tab from the first element goes on to the Control before.
	rig.view->get_element_by_id("a")->focus();
	rig.view->grab_focus();
	rig.tab(true);
	CHECK(rig.before->has_focus());
}

TEST_CASE("[HtmlUI][Input][Shortcuts][SceneTree] grab_focus() takes the autofocus element, and a return restores where it was") {
	Guard guard;
	Rig rig("<button id='a'>a</button><button id='b'>b</button><button id='c'>c</button>");
	rig.view->get_element_by_id("b")->set_attribute("autofocus", ""); // (set after load: the load's own autofocus found nothing)
	CHECK(focused_id(rig.view).is_empty());
	rig.view->grab_focus();
	CHECK(focused_id(rig.view) == "b");
	rig.view->get_element_by_id("c")->focus();
	rig.before->grab_focus();
	CHECK(focused_id(rig.view).is_empty());
	rig.view->grab_focus();
	CHECK(focused_id(rig.view) == "c"); // where it was, not the autofocus element
}

TEST_CASE("[HtmlUI][Input][Shortcuts][SceneTree] a click's focus (the ring hidden) picks its own element, nothing is chosen on the way in") {
	Guard guard;
	Rig rig("<button id='a'>a</button><button id='b'>b</button>");
	rig.view->grab_focus(true);
	CHECK(rig.view->has_focus());
	CHECK(focused_id(rig.view).is_empty());
}

} // namespace TestHtmlUIShortcuts
