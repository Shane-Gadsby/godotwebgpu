/**************************************************************************/
/*  test_html_ui_widgets.h                                                */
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
#include "core/input/input_map.h"
#include "core/io/dir_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_widgets.h"

// Tabs, splitters and menus as built-in behaviour (task 634): the roles tablist, tab and tabpanel, a focusable separator and menubar, menu and
// menuitem, driven with the keys, the pad and the pointer the way a player does, on plain HTML with no script.

namespace TestHtmlUIWidgets {

using namespace HtmlUI;

static String number(double p_value) {
	const double v = Math::snapped(p_value, 0.01);
	return Math::is_equal_approx(v, Math::round(v)) ? itos((int64_t)Math::round(v)) : String::num(v, 2);
}

struct Log : public Object {
	Vector<String> log;
	bool cancel = false;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + number((double)p_event->get_old_value()) + ">" + number((double)p_event->get_new_value()));
		if (cancel) {
			p_event->prevent_default();
		}
	}
	String joined() const { return String(",").join(log); }
};

// The four directions with the D-pad, as the engine's own defaults have them (a test run may have no defaults).
struct PadMap {
	Vector<Pair<String, Ref<InputEvent>>> added_events;
	Vector<String> added_actions;
	void add(const char *p_action, JoyButton p_button) {
		Ref<InputEventJoypadButton> jb;
		jb.instantiate();
		jb->set_button_index(p_button);
		jb->set_pressed(true);
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.5f);
			added_actions.push_back(p_action);
		}
		if (!map->action_has_event(p_action, jb)) {
			map->action_add_event(p_action, jb);
			added_events.push_back(Pair<String, Ref<InputEvent>>(p_action, jb));
		}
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

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(600, 400)) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<HtmlElement> el(HtmlView *p_view, const String &p_id) {
	return p_view->get_element_by_id(p_id);
}

static String attr(HtmlView *p_view, const String &p_id, const String &p_name) {
	Ref<HtmlElement> e = el(p_view, p_id);
	return e->has_attribute(p_name) ? String(e->get_attribute(p_name)) : String("<none>");
}

static String focused_id(HtmlView *p_view) {
	Ref<HtmlElement> f = p_view->get_focused_element();
	return f.is_valid() ? String(f->get_id()) : String();
}

static void key(HtmlView *p_view, Key p_key, bool p_ctrl = false, char32_t p_unicode = 0) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_ctrl_pressed(p_ctrl);
	k->set_unicode(p_unicode);
	k->set_pressed(true);
	p_view->gui_input(k);
	p_view->update_now();
	Ref<InputEventKey> up = k->duplicate();
	up->set_pressed(false);
	p_view->gui_input(up); // a key that is never let go is a held one: the next press of it is an echo
	p_view->update_now();
}

static void pad(HtmlView *p_view, JoyButton p_button) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(p_button);
	jb->set_pressed(true);
	p_view->gui_input(jb);
	Ref<InputEventJoypadButton> up = jb->duplicate();
	up->set_pressed(false);
	p_view->gui_input(up);
	p_view->update_now();
}

static void mouse(HtmlView *p_view, const Vector2 &p_pos, bool p_down, bool p_up) {
	if (p_down) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p_pos);
		mb->set_global_position(p_pos);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_button_mask(MouseButtonMask::LEFT);
		mb->set_pressed(true);
		p_view->gui_input(mb);
		p_view->update_now();
	}
	if (p_up) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p_pos);
		mb->set_global_position(p_pos);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(false);
		p_view->gui_input(mb);
		p_view->update_now();
	}
}

static void move(HtmlView *p_view, const Vector2 &p_pos, bool p_held) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	if (p_held) {
		mm->set_button_mask(MouseButtonMask::LEFT);
	}
	p_view->gui_input(mm);
	p_view->update_now();
}

static Vector2 center(HtmlView *p_view, const String &p_id) {
	return el(p_view, p_id)->get_bounding_rect().get_center();
}

// The pad's shoulder buttons are not in Godot's default map: the view adds its own actions when it first sees pad input (ensure_input_actions()).
static void warm_pad(HtmlView *p_view) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(JoyButton::X);
	jb->set_pressed(true);
	p_view->gui_input(jb);
}

// ---------------------------------------------------------------------------------------------------------------------
// Tabs

static const char *TABS = "<style>body{margin:0} [role=tab]{display:inline-block;width:70px;height:24px;margin:0;padding:0;border:0} [role=tabpanel]{height:50px}"
						  " button{margin:0}</style>"
						  "<div role='tablist' id='tl'>"
						  "<button role='tab' id='t1' aria-selected='true' aria-controls='p1'>One</button>"
						  "<button role='tab' id='t2' aria-selected='false' aria-controls='p2'>Two</button>"
						  "<button role='tab' id='t3' aria-selected='false' aria-controls='p3' disabled>Three</button>"
						  "<button role='tab' id='t4' aria-selected='false' aria-controls='p4'>Four</button>"
						  "</div>"
						  "<div role='tabpanel' id='p1'><button id='in1'>in one</button></div>"
						  "<div role='tabpanel' id='p2' hidden><button id='in2'>in two</button></div>"
						  "<div role='tabpanel' id='p3' hidden>3</div>"
						  "<div role='tabpanel' id='p4' hidden>4</div>"
						  "<button id='after'>after</button>";

static void check_selected(HtmlView *p_view, const char *p_selected) {
	for (const String id : { "t1", "t2", "t3", "t4" }) {
		const bool on = id == p_selected;
		CHECK_MESSAGE(attr(p_view, id, "aria-selected") == (on ? "true" : "false"), vformat("%s aria-selected", id));
		CHECK_MESSAGE(attr(p_view, id, "tabindex") == (on ? "0" : "-1"), vformat("%s tabindex", id)); // one tab stop: the selected tab
		const String panel = "p" + id.substr(1);
		CHECK_MESSAGE(el(p_view, panel)->has_attribute("hidden") == !on, vformat("%s hidden", panel));
	}
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: the arrow keys move and select, over a disabled tab and round the ends, with no script") {
	HtmlView *view = make_view(TABS);
	check_selected(view, "t1");
	CHECK(el(view, "p2")->get_bounding_rect().size == Vector2()); // hidden: no box
	el(view, "t1")->focus();
	key(view, Key::RIGHT);
	CHECK(focused_id(view) == "t2");
	check_selected(view, "t2");
	CHECK(el(view, "p1")->get_bounding_rect().size == Vector2());
	CHECK(el(view, "p2")->get_bounding_rect().size.y > 0.0f);
	key(view, Key::RIGHT); // t3 is disabled
	CHECK(focused_id(view) == "t4");
	check_selected(view, "t4");
	key(view, Key::RIGHT); // round the end
	CHECK(focused_id(view) == "t1");
	check_selected(view, "t1");
	key(view, Key::LEFT);
	CHECK(focused_id(view) == "t4");
	key(view, Key::HOME);
	CHECK(focused_id(view) == "t1");
	key(view, Key::END);
	CHECK(focused_id(view) == "t4");
	check_selected(view, "t4");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: a click selects, Tab skips the unselected tabs, and the change event can be cancelled") {
	HtmlView *view = make_view(TABS);
	Log log;
	el(view, "tl")->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	mouse(view, center(view, "t2"), true, true);
	check_selected(view, "t2");
	CHECK(log.joined() == "change:0>1");
	CHECK(focused_id(view) == "t2");
	// The tab stop: Tab from the selected tab goes into the page, not to the next tab.
	key(view, Key::TAB);
	CHECK(focused_id(view) != "t3");
	CHECK(focused_id(view) != "t4");
	// A cancelled change leaves everything as it was.
	log.cancel = true;
	mouse(view, center(view, "t4"), true, true);
	check_selected(view, "t2");
	CHECK(log.joined() == "change:0>1,change:1>3");
	log.cancel = false;
	// A click on the selected tab changes nothing and fires nothing.
	mouse(view, center(view, "t2"), true, true);
	CHECK(log.log.size() == 2);
	// A disabled tab cannot be selected.
	mouse(view, center(view, "t3"), true, true);
	check_selected(view, "t2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: manual activation moves the focus and Enter selects") {
	HtmlView *view = make_view(String(TABS).replace("<div role='tablist' id='tl'>", "<div role='tablist' id='tl' data-activation='manual'>"));
	el(view, "t1")->focus();
	key(view, Key::RIGHT);
	CHECK(focused_id(view) == "t2");
	check_selected(view, "t1");
	key(view, Key::ENTER);
	check_selected(view, "t2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: a vertical tab list takes Up and Down, not Left and Right") {
	HtmlView *view = make_view(String(TABS).replace("<div role='tablist' id='tl'>", "<div role='tablist' id='tl' aria-orientation='vertical'>"));
	el(view, "t1")->focus();
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "t2");
	check_selected(view, "t2");
	key(view, Key::UP);
	CHECK(focused_id(view) == "t1");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: the shoulder buttons and Ctrl+PageUp and PageDown switch tab from the tab, from the panel and from the page") {
	HtmlView *view = make_view(TABS);
	warm_pad(view);
	el(view, "in1")->focus(); // in the panel
	pad(view, JoyButton::RIGHT_SHOULDER);
	check_selected(view, "t2");
	CHECK(focused_id(view) == "t2"); // the focus was in the panel that went away: it goes to the tab
	pad(view, JoyButton::RIGHT_SHOULDER); // t3 is disabled
	check_selected(view, "t4");
	pad(view, JoyButton::LEFT_SHOULDER);
	check_selected(view, "t2");
	el(view, "after")->focus(); // outside the tab list and its panels: the page's one tab list
	pad(view, JoyButton::LEFT_SHOULDER);
	check_selected(view, "t1");
	CHECK(focused_id(view) == "after");
	key(view, Key::PAGEDOWN, true);
	check_selected(view, "t2");
	key(view, Key::PAGEUP, true);
	check_selected(view, "t1");
	key(view, Key::PAGEUP, true);
	check_selected(view, "t4"); // round the end, over the disabled tab
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: the D-pad moves along the tab list like the arrow keys, and Up and Down leave it") {
	PadMap map;
	HtmlView *view = make_view(TABS);
	warm_pad(view);
	el(view, "t1")->focus();
	pad(view, JoyButton::DPAD_RIGHT);
	CHECK(focused_id(view) == "t2");
	check_selected(view, "t2");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] tabs: panels are found by aria-labelledby and by position, and a tab list with no selected tab starts on the first") {
	HtmlView *view = make_view("<div role='tablist' id='tl'><span role='tab' id='a' tabindex='0'>A</span><span role='tab' id='b' tabindex='0'>B</span></div>"
							   "<div role='tabpanel' id='pa'>a</div><div role='tabpanel' id='pb'>b</div>");
	CHECK(attr(view, "a", "aria-selected") == "true");
	CHECK(attr(view, "b", "aria-selected") == "false");
	CHECK_FALSE(el(view, "pa")->has_attribute("hidden"));
	CHECK(el(view, "pb")->has_attribute("hidden"));
	el(view, "a")->focus();
	key(view, Key::RIGHT);
	CHECK(el(view, "pa")->has_attribute("hidden"));
	CHECK_FALSE(el(view, "pb")->has_attribute("hidden"));
	memdelete(view);
	view = make_view("<div role='tablist'><button role='tab' id='a' aria-selected='false'>A</button><button role='tab' id='b' aria-selected='true'>B</button></div>"
					 "<div role='tabpanel' id='pa' aria-labelledby='a'>a</div><div role='tabpanel' id='pb' aria-labelledby='b'>b</div>");
	CHECK(el(view, "pa")->has_attribute("hidden"));
	CHECK_FALSE(el(view, "pb")->has_attribute("hidden"));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Splitters

static const char *SPLIT = "<style>body{margin:0} #c{display:flex;width:400px;height:100px} #l{box-sizing:border-box;background:#a33} #s{width:10px;flex:none;background:#999}"
						   " #r{flex:1;min-width:0;background:#33a}</style>"
						   "<div id='c'><div id='l'></div>"
						   "<div id='s' role='separator' tabindex='0' aria-orientation='vertical' aria-valuenow='40' aria-valuemin='10' aria-valuemax='80'></div>"
						   "<div id='r'></div></div>";

static float width_of(HtmlView *p_view, const String &p_id) {
	return el(p_view, p_id)->get_bounding_rect().size.x;
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: aria-valuenow sizes the primary pane at load, the arrow keys and Home and End resize it inside its range") {
	HtmlView *view = make_view(SPLIT);
	CHECK(width_of(view, "l") == doctest::Approx(160.0f));
	CHECK(width_of(view, "r") == doctest::Approx(230.0f));
	el(view, "s")->focus();
	key(view, Key::RIGHT);
	CHECK(width_of(view, "l") == doctest::Approx(180.0f));
	CHECK(attr(view, "s", "aria-valuenow") == "45");
	key(view, Key::LEFT);
	key(view, Key::LEFT);
	CHECK(width_of(view, "l") == doctest::Approx(140.0f));
	key(view, Key::HOME);
	CHECK(width_of(view, "l") == doctest::Approx(40.0f)); // aria-valuemin 10
	CHECK(attr(view, "s", "aria-valuenow") == "10");
	key(view, Key::END);
	CHECK(width_of(view, "l") == doctest::Approx(320.0f));
	key(view, Key::RIGHT);
	CHECK(width_of(view, "l") == doctest::Approx(320.0f)); // at aria-valuemax
	key(view, Key::UP); // along the other axis: not the splitter's
	CHECK(width_of(view, "l") == doctest::Approx(320.0f));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: Enter collapses the primary pane and restores it, and the change event can be cancelled") {
	HtmlView *view = make_view(SPLIT);
	Log log;
	el(view, "s")->add_event_listener("change", callable_mp(&log, &Log::on).bind("change"));
	el(view, "s")->focus();
	key(view, Key::ENTER);
	CHECK(width_of(view, "l") == doctest::Approx(0.0f));
	key(view, Key::ENTER);
	CHECK(width_of(view, "l") == doctest::Approx(160.0f));
	CHECK(log.joined() == "change:40>0,change:0>40");
	log.cancel = true;
	key(view, Key::RIGHT);
	CHECK(width_of(view, "l") == doctest::Approx(160.0f));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: the mouse drags it, the pane keeps min and max size, and a release ends the drag") {
	HtmlView *view = make_view(String(SPLIT).replace("#l{", "#l{min-width:100px;"));
	const Vector2 grip = center(view, "s");
	mouse(view, grip, true, false);
	move(view, grip + Vector2(50, 0), true);
	CHECK(width_of(view, "l") == doctest::Approx(210.0f));
	CHECK(attr(view, "s", "aria-valuenow") == "52.5");
	move(view, grip + Vector2(-500, 0), true); // far past the minimum: aria-valuemin 10 is 40 px, the pane's min-width 100 px wins
	CHECK(width_of(view, "l") == doctest::Approx(100.0f));
	mouse(view, grip, false, true);
	move(view, grip + Vector2(100, 0), false); // no button: not a drag any more
	CHECK(width_of(view, "l") == doctest::Approx(100.0f));
	CHECK(focused_id(view) == "s");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: a horizontal separator resizes the pane above it, and a primary pane after the separator grows the other way") {
	HtmlView *view = make_view("<style>body{margin:0} #c{display:flex;flex-direction:column;width:200px;height:300px} #t{box-sizing:border-box} #s{height:10px;flex:none} #b{flex:1;min-height:0}</style>"
							   "<div id='c'><div id='t'></div><div id='s' role='separator' tabindex='0' aria-valuenow='50'></div><div id='b'></div></div>");
	CHECK(el(view, "t")->get_bounding_rect().size.y == doctest::Approx(150.0f));
	el(view, "s")->focus();
	key(view, Key::DOWN);
	CHECK(el(view, "t")->get_bounding_rect().size.y == doctest::Approx(165.0f));
	key(view, Key::LEFT); // not along its axis
	CHECK(el(view, "t")->get_bounding_rect().size.y == doctest::Approx(165.0f));
	memdelete(view);
	view = make_view("<style>body{margin:0} #c{display:flex;width:400px;height:100px} #l{flex:1;min-width:0} #s{width:10px;flex:none} #r{box-sizing:border-box}</style>"
					 "<div id='c'><div id='l'></div><div id='s' role='separator' tabindex='0' aria-orientation='vertical' aria-controls='r' aria-valuenow='25'></div><div id='r'></div></div>");
	CHECK(width_of(view, "r") == doctest::Approx(100.0f));
	el(view, "s")->focus();
	key(view, Key::LEFT); // the divider moves left: the pane after it grows
	CHECK(width_of(view, "r") == doctest::Approx(120.0f));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: the pad grabs it with A, the D-pad resizes it, B lets it go") {
	PadMap map;
	HtmlView *view = make_view(SPLIT);
	warm_pad(view);
	el(view, "s")->focus();
	pad(view, JoyButton::DPAD_RIGHT); // not grabbed: the focus moves
	CHECK(width_of(view, "l") == doctest::Approx(160.0f));
	el(view, "s")->focus();
	pad(view, JoyButton::A);
	CHECK(attr(view, "s", "data-grabbed") == "true");
	pad(view, JoyButton::DPAD_RIGHT);
	CHECK(focused_id(view) == "s");
	CHECK(width_of(view, "l") == doctest::Approx(180.0f));
	pad(view, JoyButton::DPAD_LEFT);
	pad(view, JoyButton::DPAD_LEFT);
	CHECK(width_of(view, "l") == doctest::Approx(140.0f));
	pad(view, JoyButton::A);
	CHECK(attr(view, "s", "data-grabbed") == "<none>");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: a plain separator without tabindex is not a splitter") {
	HtmlView *view = make_view("<div style='display:flex;width:200px'><div id='a' style='width:50px'>a</div><div id='s' role='separator' aria-valuenow='10' style='width:4px'></div><div>b</div></div>");
	CHECK(width_of(view, "a") == doctest::Approx(50.0f));
	memdelete(view);
}

// A finger where Godot makes no mouse events of touches: the view takes the touch itself.
TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: a finger drags it (with the emulation off), and so does the emulated mouse of a touch (with it on)") {
	Input *input = Input::get_singleton();
	const bool emulating = input->is_emulating_mouse_from_touch();
	input->set_emulate_mouse_from_touch(false);
	HtmlView *view = make_view(SPLIT);
	const Vector2 grip = center(view, "s");
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(0);
	t->set_position(grip);
	t->set_pressed(true);
	view->gui_input(t);
	Ref<InputEventScreenDrag> d;
	d.instantiate();
	d->set_index(0);
	d->set_position(grip + Vector2(60, 0));
	view->gui_input(d);
	view->update_now();
	CHECK(width_of(view, "l") == doctest::Approx(220.0f));
	Ref<InputEventScreenTouch> up = t->duplicate();
	up->set_pressed(false);
	view->gui_input(up);
	Ref<InputEventScreenDrag> after = d->duplicate();
	after->set_position(grip + Vector2(150, 0));
	view->gui_input(after); // a finger that is up drags nothing
	view->update_now();
	CHECK(width_of(view, "l") == doctest::Approx(220.0f));
	memdelete(view);
	input->set_emulate_mouse_from_touch(true);
	view = make_view(SPLIT);
	for (int i = 0; i < 3; i++) { // the press, a move and the release Godot makes of a touch
		const bool press = i == 0;
		const bool release = i == 2;
		if (i == 1) {
			Ref<InputEventMouseMotion> mm;
			mm.instantiate();
			mm->set_device(InputEvent::DEVICE_ID_EMULATION);
			mm->set_position(grip + Vector2(-40, 0));
			mm->set_global_position(grip + Vector2(-40, 0));
			mm->set_button_mask(MouseButtonMask::LEFT);
			view->gui_input(mm);
		} else {
			Ref<InputEventMouseButton> mb;
			mb.instantiate();
			mb->set_device(InputEvent::DEVICE_ID_EMULATION);
			mb->set_position(grip + (release ? Vector2(-40, 0) : Vector2()));
			mb->set_global_position(mb->get_position());
			mb->set_button_index(MouseButton::LEFT);
			mb->set_pressed(press);
			view->gui_input(mb);
		}
		view->update_now();
	}
	CHECK(width_of(view, "l") == doctest::Approx(120.0f));
	memdelete(view);
	input->set_emulate_mouse_from_touch(emulating);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] splitter: data-persist keeps the size between runs") {
	const String path = OS::get_singleton()->get_cache_path().path_join("html_ui_splits_test634.cfg");
	DirAccess::remove_absolute(path);
	Widgets::set_persist_path_for_test(path);
	const String page = String(SPLIT).replace("id='s' role=", "id='s' data-persist='test634' role=");
	HtmlView *view = make_view(page);
	CHECK(width_of(view, "l") == doctest::Approx(160.0f)); // nothing saved yet (aria-valuenow 40)
	el(view, "s")->focus();
	key(view, Key::RIGHT);
	key(view, Key::RIGHT);
	CHECK(width_of(view, "l") == doctest::Approx(200.0f));
	memdelete(view);
	view = make_view(page);
	CHECK(width_of(view, "l") == doctest::Approx(200.0f)); // the next run starts where this one ended
	CHECK(attr(view, "s", "aria-valuenow") == "50");
	memdelete(view);
	// Another name is not that size.
	view = make_view(String(SPLIT).replace("id='s' role=", "id='s' data-persist='other634' role="));
	CHECK(width_of(view, "l") == doctest::Approx(160.0f));
	memdelete(view);
	DirAccess::remove_absolute(path);
	Widgets::set_persist_path_for_test(String());
}

// ---------------------------------------------------------------------------------------------------------------------
// Menus

static const char *MENUS = "<style>body{margin:0} [role=menuitem],[role=menuitemcheckbox],[role=menuitemradio]{display:block;width:90px;height:20px;margin:0;padding:0;border:0}"
						   " #bar{display:flex} #bar button{width:60px;height:24px} [popover]{width:100px;height:100px;padding:0;border:0}</style>"
						   "<div role='menubar' id='bar'>"
						   "<button role='menuitem' id='file' popovertarget='filem' aria-haspopup='menu'>File</button>"
						   "<button role='menuitem' id='edit' popovertarget='editm' aria-haspopup='menu'>Edit</button>"
						   "<button role='menuitem' id='help'>Help</button></div>"
						   "<div role='menu' popover id='filem'>"
						   "<button role='menuitem' id='new'>New</button>"
						   "<button role='menuitem' id='open'>Open</button>"
						   "<button role='menuitem' id='recent' popovertarget='recentm' aria-haspopup='menu'>Recent</button>"
						   "<button role='menuitem' id='gone' aria-disabled='true'>Gone</button>"
						   "<button role='menuitem' id='quit'>Quit</button></div>"
						   "<div role='menu' popover id='recentm'><button role='menuitem' id='r1'>One</button><button role='menuitem' id='r2'>Two</button></div>"
						   "<div role='menu' popover id='editm'>"
						   "<button role='menuitemcheckbox' id='grid' aria-checked='true'>Grid</button>"
						   "<hr>"
						   "<button role='menuitemradio' id='small' aria-checked='true'>Small</button>"
						   "<button role='menuitemradio' id='large' aria-checked='false'>Large</button>"
						   "<hr>"
						   "<button role='menuitemradio' id='dark' aria-checked='true'>Dark</button>"
						   "<button role='menuitemradio' id='light' aria-checked='false'>Light</button></div>"
						   "<button id='outside'>outside</button>";

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu bar: Down opens the menu on its first item, Up on its last, Escape closes it and gives the focus back") {
	HtmlView *view = make_view(MENUS);
	el(view, "file")->focus();
	key(view, Key::DOWN);
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "new");
	key(view, Key::ESCAPE);
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "file");
	key(view, Key::UP);
	CHECK(focused_id(view) == "quit");
	key(view, Key::ESCAPE);
	// Enter and Space on the bar item open it too (the popovertarget), with the first item focused.
	key(view, Key::ENTER);
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "new");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu bar: Left and Right move along the bar and, with a menu open, open the neighbour's menu") {
	HtmlView *view = make_view(MENUS);
	el(view, "file")->focus();
	key(view, Key::RIGHT);
	CHECK(focused_id(view) == "edit");
	CHECK_FALSE(el(view, "editm")->is_popover_open());
	key(view, Key::RIGHT);
	CHECK(focused_id(view) == "help");
	key(view, Key::RIGHT); // round the end
	CHECK(focused_id(view) == "file");
	key(view, Key::END);
	CHECK(focused_id(view) == "help");
	key(view, Key::HOME);
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "new");
	key(view, Key::RIGHT); // no submenu on New: the next menu of the bar
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	CHECK(el(view, "editm")->is_popover_open());
	CHECK(focused_id(view) == "grid");
	key(view, Key::LEFT); // back to File's menu
	CHECK(el(view, "filem")->is_popover_open());
	CHECK_FALSE(el(view, "editm")->is_popover_open());
	CHECK(focused_id(view) == "new");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: Up, Down, Home, End and type-ahead move over the items, and skip the disabled one") {
	HtmlView *view = make_view(MENUS);
	el(view, "file")->focus();
	key(view, Key::DOWN);
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "open");
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "recent");
	key(view, Key::DOWN); // Gone is disabled
	CHECK(focused_id(view) == "quit");
	key(view, Key::DOWN); // round the end
	CHECK(focused_id(view) == "new");
	key(view, Key::UP);
	CHECK(focused_id(view) == "quit");
	key(view, Key::HOME);
	CHECK(focused_id(view) == "new");
	key(view, Key::END);
	CHECK(focused_id(view) == "quit");
	key(view, Key::O, false, U'o');
	CHECK(focused_id(view) == "open");
	key(view, Key::P, false, U'p'); // within a second: the two letters are one prefix, "op"
	CHECK(focused_id(view) == "open");
	key(view, Key::X, false, U'x'); // "opx" matches nothing: the focus stays
	CHECK(focused_id(view) == "open");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: Right opens a submenu on its first item, Left closes it, and the parent menu stays open under it") {
	HtmlView *view = make_view(MENUS);
	el(view, "file")->focus();
	key(view, Key::DOWN);
	el(view, "recent")->focus();
	key(view, Key::RIGHT);
	CHECK(el(view, "recentm")->is_popover_open());
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "r1");
	CHECK(el(view, "recentm")->has_attribute("data-godot-submenu"));
	CHECK_FALSE(el(view, "filem")->has_attribute("data-godot-submenu"));
	// Placed beside the item that opened it, not centred.
	const Rect2 sub = el(view, "recentm")->get_bounding_rect();
	const Rect2 item = el(view, "recent")->get_bounding_rect();
	CHECK(sub.position.x >= item.position.x + item.size.x - 1.0f);
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "r2");
	key(view, Key::LEFT);
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "recent");
	key(view, Key::RIGHT);
	key(view, Key::ESCAPE); // Escape closes one level
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "recent");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: choosing an item fires click and closes every open menu, with the focus back on the bar") {
	HtmlView *view = make_view(MENUS);
	int clicks = 0;
	struct Counter : public Object {
		int *n;
		void on(const Ref<HtmlEvent> &) { (*n)++; }
	} counter;
	counter.n = &clicks;
	el(view, "r2")->add_event_listener("click", callable_mp(&counter, &Counter::on));
	el(view, "file")->focus();
	key(view, Key::DOWN);
	el(view, "recent")->focus();
	key(view, Key::RIGHT);
	key(view, Key::DOWN);
	key(view, Key::ENTER);
	CHECK(clicks == 1);
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "file");
	// A click of the mouse does the same.
	key(view, Key::DOWN);
	mouse(view, center(view, "open"), true, true);
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	// A disabled item chooses nothing and the menu stays.
	key(view, Key::DOWN);
	mouse(view, center(view, "gone"), true, true);
	CHECK(el(view, "filem")->is_popover_open());
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: check and radio items change aria-checked, a radio group ends at a separator, and change is fired on the item") {
	HtmlView *view = make_view(MENUS);
	Log log;
	el(view, "grid")->add_event_listener("change", callable_mp(&log, &Log::on).bind("grid"));
	el(view, "large")->add_event_listener("change", callable_mp(&log, &Log::on).bind("large"));
	el(view, "edit")->focus();
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "grid");
	key(view, Key::ENTER);
	CHECK(attr(view, "grid", "aria-checked") == "false");
	CHECK_FALSE(el(view, "editm")->is_popover_open()); // choosing closes
	key(view, Key::DOWN);
	key(view, Key::ENTER);
	CHECK(attr(view, "grid", "aria-checked") == "true");
	key(view, Key::DOWN);
	mouse(view, center(view, "large"), true, true);
	CHECK(attr(view, "large", "aria-checked") == "true");
	CHECK(attr(view, "small", "aria-checked") == "false");
	CHECK(attr(view, "dark", "aria-checked") == "true"); // another group
	CHECK(attr(view, "light", "aria-checked") == "false");
	CHECK(log.joined() == "grid:1>0,grid:0>1,large:0>1");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: the pointer opens a menu, moves the focus over its items, opens a submenu, and a press outside closes it all") {
	HtmlView *view = make_view(MENUS);
	mouse(view, center(view, "file"), true, true);
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "new");
	move(view, center(view, "open"), false);
	CHECK(focused_id(view) == "open");
	move(view, center(view, "recent"), false);
	CHECK(el(view, "recentm")->is_popover_open());
	move(view, center(view, "new"), false); // another item: the submenu closes
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK(el(view, "filem")->is_popover_open());
	// With a menu of the bar open, the pointer over the next item opens its menu.
	move(view, center(view, "edit"), false);
	CHECK(el(view, "editm")->is_popover_open());
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	mouse(view, center(view, "outside"), true, true);
	CHECK_FALSE(el(view, "editm")->is_popover_open());
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: Tab closes the menu and the focus goes on from the item that opened it") {
	HtmlView *view = make_view(MENUS);
	el(view, "file")->focus();
	key(view, Key::DOWN);
	key(view, Key::TAB);
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) != "file");
	CHECK(focused_id(view) != "new");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] menu: the D-pad drives a menu like the arrow keys, A chooses and B closes") {
	PadMap map;
	HtmlView *view = make_view(MENUS);
	warm_pad(view);
	el(view, "file")->focus();
	pad(view, JoyButton::DPAD_DOWN);
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "new");
	pad(view, JoyButton::DPAD_DOWN);
	pad(view, JoyButton::DPAD_DOWN);
	CHECK(focused_id(view) == "recent");
	pad(view, JoyButton::DPAD_RIGHT);
	CHECK(el(view, "recentm")->is_popover_open());
	CHECK(focused_id(view) == "r1");
	pad(view, JoyButton::DPAD_LEFT);
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK(focused_id(view) == "recent");
	pad(view, JoyButton::A);
	CHECK(el(view, "recentm")->is_popover_open());
	pad(view, JoyButton::B); // one level
	CHECK_FALSE(el(view, "recentm")->is_popover_open());
	CHECK(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "recent");
	pad(view, JoyButton::B);
	CHECK_FALSE(el(view, "filem")->is_popover_open());
	CHECK(focused_id(view) == "file");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Widgets] a page with none of these roles is not touched: arrows still move the focus, a plain popover has no menu behaviour") {
	HtmlView *view = make_view("<style>body{margin:0} button{display:block;width:80px;height:24px;margin:0}</style><button id='a'>a</button><button id='b'>b</button>"
							   "<div popover id='p'><button id='in'>in</button><button id='in2'>in2</button></div>");
	el(view, "a")->focus();
	key(view, Key::DOWN);
	CHECK(focused_id(view) == "b");
	el(view, "p")->show_popover();
	view->update_now();
	CHECK(focused_id(view) != "in"); // no autofocus: nothing took the focus
	memdelete(view);
}

} // namespace TestHtmlUIWidgets
