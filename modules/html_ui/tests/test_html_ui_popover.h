/**************************************************************************/
/*  test_html_ui_popover.h                                                */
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
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_sound_theme.h"
#include "modules/html_ui/view/html_view.h"

// The Popover API: the popover attribute, show, hide and toggle, popovertarget, nested popovers, light dismiss, Escape, focus and
// the beforetoggle and toggle events.

namespace TestHtmlUIPopover {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> log;
	bool cancel_before = false;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + p_event->get_old_state() + ">" + p_event->get_new_state());
		if (cancel_before && p_event->get_type() == "beforetoggle") {
			p_event->prevent_default();
		}
	}
	String joined() const { return String(",").join(log); }
};

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<HtmlElement> el(HtmlView *p_view, const String &p_id) {
	return p_view->get_element_by_id(p_id);
}

static void press(HtmlView *p_view, const Vector2 &p_pos) {
	for (int i = 0; i < 2; i++) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p_pos);
		mb->set_global_position(p_pos);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(i == 0);
		p_view->gui_input(mb);
		p_view->update_now();
	}
}

static void key(HtmlView *p_view, Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	p_view->gui_input(k);
	p_view->update_now();
}

static const char *PAGE = "<style>body{margin:0} button{display:block;width:80px;height:24px;margin:0;padding:0;border:0}"
						  " [popover]{width:100px;height:60px;padding:0;border:0;margin:0}"
						  " #a{left:10px;top:100px;inset:auto;left:10px;top:100px}"
						  " #b{inset:auto;left:200px;top:100px}"
						  " #c{inset:auto;left:200px;top:200px}"
						  "</style>"
						  "<button id='ba' popovertarget='a'>a</button><button id='bb' popovertarget='b'>b</button><button id='bc' popovertarget='c'>c</button>"
						  "<div id='a' popover><button id='ina' popovertarget='b' autofocus>in a</button></div>"
						  "<div id='b' popover>b</div><div id='c' popover=manual>c</div>";

TEST_CASE("[HtmlUI][Popover] a popover is hidden until shown, then in the top layer and :popover-open") {
	HtmlView *view = make_view(PAGE);
	Ref<HtmlElement> a = el(view, "a");
	CHECK(a->get_popover() == "auto");
	CHECK(el(view, "c")->get_popover() == "manual");
	CHECK_FALSE(a->is_popover_open());
	CHECK(a->get_bounding_rect().size == Vector2()); // display: none
	a->show_popover();
	view->update_now();
	CHECK(a->is_popover_open());
	CHECK(a->matches(":popover-open"));
	CHECK(view->get_dom().is_in_top_layer(a->get_node()));
	CHECK(a->get_bounding_rect() == Rect2(10, 100, 100, 60));
	a->hide_popover();
	view->update_now();
	CHECK_FALSE(a->matches(":popover-open"));
	CHECK_FALSE(view->get_dom().is_in_top_layer(a->get_node()));
	CHECK(a->get_bounding_rect().size == Vector2());
	CHECK(a->toggle_popover());
	CHECK_FALSE(a->toggle_popover());
	CHECK(a->toggle_popover(true));
	CHECK(a->toggle_popover(true)); // already open: stays open
	CHECK_FALSE(a->toggle_popover(false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] beforetoggle can be cancelled, toggle follows the change") {
	HtmlView *view = make_view(PAGE);
	Log log;
	Ref<HtmlElement> a = el(view, "a");
	a->add_event_listener("beforetoggle", callable_mp(&log, &Log::on).bind("before"));
	a->add_event_listener("toggle", callable_mp(&log, &Log::on).bind("toggle"));
	log.cancel_before = true;
	a->show_popover();
	view->update_now();
	CHECK_FALSE(a->is_popover_open());
	CHECK(log.joined() == "before:closed>open");
	log.cancel_before = false;
	log.log.clear();
	a->show_popover();
	view->update_now();
	CHECK(log.joined() == "before:closed>open,toggle:closed>open");
	log.log.clear();
	a->hide_popover();
	view->update_now();
	CHECK(log.joined() == "before:open>closed,toggle:open>closed"); // a closing beforetoggle is not cancelable
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] popovertarget buttons toggle, show or hide, and the popover anchors to the invoker") {
	HtmlView *view = make_view(PAGE);
	Ref<HtmlElement> a = el(view, "a");
	el(view, "ba")->click();
	view->update_now();
	CHECK(a->is_popover_open());
	CHECK(view->get_dom().get_implicit_anchor(a->get_node()) == el(view, "ba")->get_node());
	el(view, "ba")->click();
	view->update_now();
	CHECK_FALSE(a->is_popover_open());
	CHECK(view->get_dom().get_implicit_anchor(a->get_node()) == INVALID_NODE);
	view->get_dom().set_attribute(el(view, "bb")->get_node(), StringName("popovertargetaction"), "hide");
	el(view, "bb")->click(); // hide on a hidden popover: nothing
	view->update_now();
	CHECK_FALSE(el(view, "b")->is_popover_open());
	view->get_dom().set_attribute(el(view, "bb")->get_node(), StringName("popovertargetaction"), "show");
	el(view, "bb")->click();
	el(view, "bb")->click();
	view->update_now();
	CHECK(el(view, "b")->is_popover_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] light dismiss: auto popovers close on an outside press, manual ones do not") {
	HtmlView *view = make_view(PAGE);
	el(view, "a")->show_popover();
	el(view, "c")->show_popover();
	view->update_now();
	CHECK(el(view, "a")->is_popover_open());
	press(view, Vector2(300, 20)); // outside both
	CHECK_FALSE(el(view, "a")->is_popover_open());
	CHECK(el(view, "c")->is_popover_open()); // manual
	// A press inside leaves it.
	el(view, "a")->show_popover();
	view->update_now();
	press(view, Vector2(50, 150));
	CHECK(el(view, "a")->is_popover_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] nested auto popovers: the one opened from inside another stays with it, an unrelated one closes it") {
	HtmlView *view = make_view(PAGE);
	Ref<HtmlElement> a = el(view, "a");
	Ref<HtmlElement> b = el(view, "b");
	a->show_popover();
	view->update_now();
	// `ina` is inside a and targets b: a stays open.
	el(view, "ina")->click();
	view->update_now();
	CHECK(a->is_popover_open());
	CHECK(b->is_popover_open());
	// A press inside a (outside b) closes b only.
	press(view, Vector2(50, 150));
	CHECK(a->is_popover_open());
	CHECK_FALSE(b->is_popover_open());
	// Opening b from outside a closes a.
	b->show_popover(el(view, "bb"));
	view->update_now();
	CHECK_FALSE(a->is_popover_open());
	CHECK(b->is_popover_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] Escape closes the topmost auto popover, then the modal dialog under it") {
	HtmlView *view = make_view(String(PAGE) + "<dialog id='d'><button id='ok'>ok</button></dialog>");
	Ref<HtmlElement> d = el(view, "d");
	d->show_modal();
	view->update_now();
	el(view, "b")->show_popover();
	view->update_now();
	CHECK(el(view, "b")->is_popover_open());
	key(view, Key::ESCAPE);
	CHECK_FALSE(el(view, "b")->is_popover_open());
	CHECK(d->is_open());
	key(view, Key::ESCAPE);
	CHECK_FALSE(d->is_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] autofocus takes focus on show, and the previous focus comes back on hide") {
	HtmlView *view = make_view(PAGE);
	el(view, "bc")->focus();
	el(view, "a")->show_popover();
	view->update_now();
	CHECK(view->get_focused_element()->get_id() == "ina");
	el(view, "a")->hide_popover();
	view->update_now();
	CHECK(view->get_focused_element()->get_id() == "bc");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Popover] a popover inside a clipped, transformed ancestor still lays out against the view") {
	HtmlView *view = make_view("<style>body{margin:0} #p{position:relative;left:30px;top:30px;width:60px;height:40px;overflow:hidden;transform:rotate(1deg)}"
							   " #pop{width:100px;height:50px;padding:0;border:0}</style><div id='p'><div id='pop' popover>x</div></div>");
	el(view, "pop")->show_popover();
	view->update_now();
	const Rect2 r = el(view, "pop")->get_bounding_rect();
	CHECK(r.position.x == doctest::Approx(150.0f));
	CHECK(r.position.y == doctest::Approx(125.0f));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// The context menu pattern (examples/context_menu): a `contextmenu` listener moves a zero-size anchor to the event's position and shows
// a popover anchored to it, which flips at the edges of the view.

struct MenuHost : public Object {
	HtmlView *view = nullptr;
	Vector<String> log;
	void on_context(const Ref<HtmlEvent> &p_event) {
		log.push_back(p_event->get_pointer_type() + ":" + itos((int)p_event->get_position().x) + "," + itos((int)p_event->get_position().y));
		p_event->prevent_default();
		view->get_element_by_id("pt")->set_style("left", rtos(p_event->get_position().x) + "px");
		view->get_element_by_id("pt")->set_style("top", rtos(p_event->get_position().y) + "px");
		view->get_element_by_id("menu")->show_popover();
	}
};

static const char *MENU_PAGE = "<style>body{margin:0} #pt{position:fixed;width:0;height:0;anchor-name:--pt}"
							   " #menu{position-anchor:--pt;inset:auto;margin:0;padding:0;border:0;width:100px;top:anchor(bottom);left:anchor(right);position-try-fallbacks:flip-inline, flip-block, flip-block flip-inline;-godot-focus-group:;}"
							   " #menu button{display:block;width:100px;height:24px;margin:0;padding:0;border:0} #area{width:400px;height:300px}</style>"
							   "<div id='area'>area</div><div id='pt'></div><div id='menu' popover><button id='i1' autofocus>one</button><button id='i2'>two</button><button id='i3'>three</button></div>";

TEST_CASE("[HtmlUI][Popover] context menu: right click, the keyboard and the gamepad open a popover at the pointer that flips at the edges") {
	HtmlView *view = make_view(MENU_PAGE, Size2(400, 300));
	MenuHost host;
	host.view = view;
	view->get_element_by_id("area")->add_event_listener("contextmenu", callable_mp(&host, &MenuHost::on_context));
	// Right click: down and to the right of the pointer.
	{
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(Vector2(50, 40));
		mb->set_global_position(Vector2(50, 40));
		mb->set_button_index(MouseButton::RIGHT);
		mb->set_pressed(true);
		view->gui_input(mb);
		view->update_now();
	}
	CHECK(host.log.size() == 1);
	CHECK(el(view, "menu")->is_popover_open());
	CHECK(el(view, "menu")->get_bounding_rect() == Rect2(50, 40, 100, 72));
	CHECK(view->get_focused_element()->get_id() == "i1"); // autofocus: the menu is driven from the keyboard and the pad at once
	// Near the right and bottom edges it opens up and to the left of the pointer.
	el(view, "menu")->hide_popover();
	view->update_now();
	{
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(Vector2(380, 290));
		mb->set_global_position(Vector2(380, 290));
		mb->set_button_index(MouseButton::RIGHT);
		mb->set_pressed(true);
		view->gui_input(mb);
		view->update_now();
	}
	CHECK(el(view, "menu")->get_bounding_rect() == Rect2(280, 218, 100, 72));
	// The keyboard's menu key and the gamepad's button: a contextmenu event on the focused element, at the middle of its box.
	el(view, "menu")->hide_popover();
	view->update_now();
	HtmlView::ensure_input_actions();
	host.log.clear();
	view->get_element_by_id("area")->set_attribute("tabindex", "0");
	view->get_element_by_id("area")->focus();
	CHECK(view->route_action("html_ui_context_menu"));
	view->update_now();
	CHECK(host.log.size() == 1);
	CHECK(host.log[0] == "keyboard:200,150");
	CHECK(el(view, "menu")->is_popover_open());
	memdelete(view);
}

struct SoundSpy : public Object {
	Vector<String> log;
	void on(const String &p_sound, const String &p_event, const Ref<HtmlElement> &p_element, float p_db, float p_pitch) {
		log.push_back(p_event + ":" + p_sound + "@" + (p_element.is_valid() ? p_element->get_id() : String()));
	}
	String joined() const { return String(",").join(log); }
};

TEST_CASE("[HtmlUI][Popover] opening and closing a popover asks for the open and close sounds, and its focus moves stay silent") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	Ref<HtmlSoundTheme> theme;
	theme.instantiate();
	theme->set_min_interval(0.0f);
	view->set_sound_theme(theme);
	SoundSpy spy;
	view->connect("ui_sound_requested", callable_mp(&spy, &SoundSpy::on));
	view->load_html_string("<style>body{-godot-sound-open: up; -godot-sound-close: down; -godot-sound-focus: move} button{display:block;width:80px;height:24px;margin:0;padding:0;border:0}</style>"
						   "<button id='b'>b</button><div id='p' popover><button id='in' autofocus>in</button></div>");
	view->update_now();
	key(view, Key::DOWN); // the keyboard is the device: focus moves would sound
	view->get_element_by_id("b")->focus();
	spy.log.clear();
	view->get_element_by_id("p")->show_popover();
	view->update_now();
	CHECK(view->get_focused_element()->get_id() == "in");
	CHECK(spy.joined() == "open:up@p");
	view->get_element_by_id("p")->hide_popover();
	view->update_now();
	CHECK(view->get_focused_element()->get_id() == "b"); // restored
	CHECK(spy.joined() == "open:up@p,close:down@p");
	memdelete(view);
}

} // namespace TestHtmlUIPopover
