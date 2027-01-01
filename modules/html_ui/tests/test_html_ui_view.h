/**************************************************************************/
/*  test_html_ui_view.h                                                   */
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
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/os/memory.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

#include <cstdlib>
#include <cstring>

// The view package: handles, events, focus, navigation, hot reload, slots and the display list's op order. Painting itself
// cannot be seen headless, so the canvas replay is covered by checking what the builder emits.

namespace TestHtmlUIView {

using namespace HtmlUI;

struct Recorder : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + itos(p_event->get_event_phase()));
	}
	void on_stop(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + itos(p_event->get_event_phase()));
		p_event->stop_propagation();
	}
	void on_immediate(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->stop_immediate_propagation();
	}
	void on_prevent(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->prevent_default();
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

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

static Ref<InputEventMouseButton> button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	return mb;
}

static Ref<InputEventKey> key(Key p_key, bool p_shift = false) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	k->set_shift_pressed(p_shift);
	return k;
}

TEST_CASE("[HtmlUI][View] element handles are cached and generation checked") {
	HtmlView *view = make_view("<div id='a'></div><div id='b'></div>");
	Ref<HtmlElement> a1 = view->get_element_by_id("a");
	Ref<HtmlElement> a2 = view->get_element_by_id("a");
	REQUIRE(a1.is_valid());
	CHECK(a1 == a2);
	CHECK(a1->is_valid());
	CHECK(a1->get_tag_name() == "div");

	view->get_body()->set_inner_html("<div id='b'></div>"); // destroys it; remove() would only take it out
	CHECK_FALSE(a1->is_valid());
	CHECK(view->get_element_by_id("a").is_null());

	// The freed node is reused by the next element; the old handle must not alias it.
	Ref<HtmlElement> fresh = view->create_element("span");
	CHECK(fresh->is_valid());
	CHECK_FALSE(a1->is_valid());
	CHECK(fresh != a1);

	// Loading another document invalidates every handle even if ids repeat.
	Ref<HtmlElement> b = view->get_element_by_id("b");
	view->load_html_string("<div id='b'></div>");
	CHECK_FALSE(b->is_valid());
	CHECK(view->get_element_by_id("b")->is_valid());
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] attribute, class and tree API") {
	HtmlView *view = make_view("<div id='box' class='one'><p>x</p></div>");
	Ref<HtmlElement> box = view->get_element_by_id("box");
	CHECK(box->has_class("one"));
	box->add_class("two");
	CHECK(box->get_attribute("class") == "one two");
	box->toggle_class("one");
	CHECK_FALSE(box->has_class("one"));
	CHECK(box->toggle_class("three", Variant()));
	CHECK(box->toggle_class("three", true));
	CHECK_FALSE(box->toggle_class("three", false));
	box->remove_class("two");
	CHECK_FALSE(box->has_attribute("class"));

	box->set_attribute("data-x", "1");
	CHECK(box->get_attribute("data-x") == "1");
	box->remove_attribute("data-x");
	CHECK_FALSE(box->has_attribute("data-x"));

	CHECK(box->get_child_count() == 1);
	Ref<HtmlElement> p = box->get_first_child();
	CHECK(p->get_tag_name() == "p");
	CHECK(p->get_parent() == box);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] event dispatch: capture, target, bubble, stop and preventDefault") {
	HtmlView *view = make_view("<div id='outer'><div id='inner'><button id='b'>go</button></div></div>");
	Recorder rec;
	Ref<HtmlElement> outer = view->get_element_by_id("outer");
	Ref<HtmlElement> inner = view->get_element_by_id("inner");
	Ref<HtmlElement> b = view->get_element_by_id("b");

	outer->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("outer-cap"), true);
	outer->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("outer-bub"), false);
	inner->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("inner-bub"), false);
	b->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("b-bub"), false);
	b->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("b-cap"), true);

	Ref<HtmlEvent> ev = HtmlEvent::create("click", true, true);
	CHECK(b->dispatch_event(ev));
	// Phases: 1 capture, 2 at target, 3 bubble. At the target, capture listeners run before the others.
	CHECK(rec.joined() == "outer-cap:1,b-cap:2,b-bub:2,inner-bub:3,outer-bub:3");

	rec.log.clear();
	inner->add_event_listener("mousedown", callable_mp(&rec, &Recorder::on_stop).bind("inner-stop"), false);
	outer->add_event_listener("mousedown", callable_mp(&rec, &Recorder::on).bind("outer"), false);
	b->dispatch_event(HtmlEvent::create("mousedown", true, true));
	CHECK(rec.joined() == "inner-stop:3");

	rec.log.clear();
	b->add_event_listener("keydown", callable_mp(&rec, &Recorder::on_immediate).bind("first"), false);
	b->add_event_listener("keydown", callable_mp(&rec, &Recorder::on).bind("second"), false);
	b->dispatch_event(HtmlEvent::create("keydown", true, true));
	CHECK(rec.joined() == "first");

	rec.log.clear();
	b->add_event_listener("submit", callable_mp(&rec, &Recorder::on_prevent).bind("prevent"), false);
	CHECK_FALSE(b->dispatch_event(HtmlEvent::create("submit", true, true)));
	CHECK(b->dispatch_event(HtmlEvent::create("submit", true, false))); // not cancelable: preventDefault is ignored
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] on:click binds to a method of the view's script") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar clicks = 0\nvar last_target = \"\"\nfunc _on_ok(e):\n\tclicks += 1\n\tlast_target = e.target.get_id()\nfunc no_args():\n\tclicks += 10\n");
	REQUIRE(script->reload() == OK);

	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(300, 200));
	view->load_html_string("<div id='wrap' on:click='_on_ok'><button id='btn'>ok</button><button id='b2' on:click='no_args'>x</button><button id='b3' on:click='missing'>x</button></div>");
	view->update_now();
	view->get_element_by_id("btn")->click();
	CHECK((int)view->get("clicks") == 1); // bubbled from the button to the wrapper's handler
	CHECK(String(view->get("last_target")) == "btn");
	view->get_element_by_id("b2")->click();
	CHECK((int)view->get("clicks") == 12); // no_args runs at the button, then _on_ok bubbles
	ERR_PRINT_OFF;
	view->get_element_by_id("b3")->click(); // a missing method warns and does nothing
	ERR_PRINT_ON;
	CHECK((int)view->get("clicks") == 13);

	// Changing the attribute re-binds.
	view->get_element_by_id("wrap")->set_attribute("on:click", "no_args");
	view->get_element_by_id("btn")->click();
	CHECK((int)view->get("clicks") == 23);
	memdelete(view);
	script.unref();
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][View] script_handlers_enabled=false: on:* attributes do nothing and do not warn") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar clicks = 0\nfunc _on_ok(e):\n\tclicks += 1\n");
	REQUIRE(script->reload() == OK);
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(300, 200));
	view->load_html_string("<button id='btn' on:click='_on_ok'>ok</button><button id='nope' on:click='missing'>x</button>");
	view->update_now();
	CHECK(view->get_script_handlers_enabled());
	view->set_script_handlers_enabled(false);
	// No handler, no lookup: the missing method would warn (an error in the test runner) if it were looked up.
	view->get_element_by_id("btn")->click();
	view->get_element_by_id("nope")->click();
	CHECK((int)view->get("clicks") == 0);
	view->set_script_handlers_enabled(true);
	view->get_element_by_id("btn")->click();
	CHECK((int)view->get("clicks") == 1);
	memdelete(view);
	script.unref();
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][View] get_matched_declarations: one entry per declaration as written") {
	HtmlView *view = make_view("<style>.a { gap: 8px 4px; margin: 1px 2px; color: red }</style><div class='a' id='x' style='padding: 3px; color: blue'>hi</div>");
	Ref<HtmlElement> el = view->get_element_by_id("x");
	REQUIRE(el.is_valid());
	Array entries = view->get_matched_declarations(el);
	int gap = 0, margin = 0, padding = 0, inline_color = 0, sheet_color = 0;
	for (int i = 0; i < entries.size(); i++) {
		Dictionary d = entries[i];
		const String kind = d["kind"], property = d["property"];
		if (kind == "ua") {
			continue;
		}
		CHECK_FALSE(property.is_empty()); // inline entries were nameless
		if (property == "gap") {
			gap++;
		} else if (property == "margin") {
			margin++;
		} else if (property == "padding") {
			padding++;
			CHECK(kind == "inline");
			CHECK(String(d["value"]) == "3px");
		} else if (property == "color") {
			if (kind == "inline") {
				inline_color++;
				CHECK_FALSE(bool(d["overridden"]));
			} else {
				sheet_color++;
				CHECK(bool(d["overridden"])); // the style attribute wins
			}
		}
	}
	CHECK(gap == 1);
	CHECK(margin == 1);
	CHECK(padding == 1);
	CHECK(inline_color == 1);
	CHECK(sheet_color == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] a css file loaded through ResourceLoader is in ResourceCache (the editor reloads it on disk changes)") {
	const String path = TestUtils::get_temp_path("html_ui_cache_test.css");
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("a { color: red }");
	}
	Ref<CssStyleSheet> sheet = ResourceLoader::load(path, "CssStyleSheet");
	REQUIRE(sheet.is_valid());
	CHECK(ResourceCache::has(path));
	CHECK(sheet->get_data().source_path == path);
	sheet.unref();
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[HtmlUI][View] text keeps its fonts alive when another view reloads the font cache") {
	HtmlView *a = make_view("<p style='font-family: sans-serif'>Hello</p>");
	const HtmlUI::LayoutTree &tree = a->get_layout_tree();
	// What every HtmlView does when it reloads its @font-face rules: empties the resolver's global cache. The shaped text
	// only holds font RIDs, so it is the layout tree that must own the fonts, or their glyph atlases go from under the text.
	// Looked up by ObjectID so this test does not hold a reference itself.
	Vector<ObjectID> fonts;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		if (!tree.boxes[i].text_fragments.is_empty() && tree.boxes[i].style) {
			Ref<Font> resolved = FontResolver::resolve(*tree.boxes[i].style);
			REQUIRE(resolved.is_valid());
			fonts.push_back(resolved->get_instance_id());
			break;
		}
	}
	REQUIRE(fonts.size() == 1);
	FontResolver::clear_font_faces();
	for (const ObjectID &id : fonts) {
		CHECK(ObjectDB::get_instance(id) != nullptr);
	}
	memdelete(a);
}

TEST_CASE("[HtmlUI][View] focus order and Tab navigation") {
	HtmlView *view = make_view("<button id='a'>a</button><div id='skip' tabindex='-1'>s</div><button id='b'>b</button><button id='off' disabled>d</button><a id='link' href='#x'>l</a><div id='t2' tabindex='2'>t</div><div id='t1' tabindex='1'>t</div>");
	// Positive tabindex first (ascending), then the rest in tree order; -1 and disabled are skipped.
	const char *expected[] = { "t1", "t2", "a", "b", "link" };
	for (int i = 0; i < 5; i++) {
		CHECK(view->navigate_tab(false));
		CHECK(view->get_focused_element()->get_id() == expected[i]);
	}
	CHECK_FALSE(view->navigate_tab(false)); // past the end: Godot's own navigation takes over
	CHECK(view->navigate_tab(true));
	CHECK(view->get_focused_element()->get_id() == "b");

	// Keyboard focus is :focus-visible, a pointer click is not.
	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK((view->get_dom().get(b->get_node()).state & STATE_FOCUS_VISIBLE) != 0);
	view->get_element_by_id("a")->focus();
	view->blur_node(view->get_focused_node());
	CHECK(view->get_focused_element().is_null());

	// Tab as a key event.
	view->gui_input(key(Key::TAB));
	CHECK(view->get_focused_element()->get_id() == "t1");
	view->gui_input(key(Key::TAB, true));
	CHECK(view->get_focused_element()->get_id() == "t1"); // shift+Tab from the first stop stays: Godot moves on
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][View] a key shows the focus ring on the element that has the focus, as in Chrome (1016)") {
	HtmlView *view = make_view("<button id='a' style='width:100px;height:40px'>a</button><div id='rest' style='height:100px'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	const auto ringed = [&]() { return (view->get_dom().get(a->get_node()).state & STATE_FOCUS_VISIBLE) != 0; };
	const auto click_a = [&]() {
		const Vector2 at = a->get_bounding_rect().get_center();
		for (const bool pressed : { true, false }) {
			Ref<InputEventMouseButton> mb;
			mb.instantiate();
			mb->set_button_index(MouseButton::LEFT);
			mb->set_button_mask(pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
			mb->set_position(at);
			mb->set_global_position(at);
			mb->set_pressed(pressed);
			view->gui_input(mb);
		}
	};
	click_a();
	REQUIRE(view->get_focused_element()->get_id() == "a");
	CHECK_FALSE(ringed());

	// Tab on the only element has nowhere to go: it still shows where the focus is.
	view->gui_input(key(Key::TAB));
	CHECK(ringed());
	view->blur_node(a->get_node());

	// Any key that is not a shortcut's does the same; Ctrl, Alt and Meta and what is held with them do not.
	click_a();
	view->gui_input(key(Key::CTRL));
	view->gui_input(key(Key::ALT));
	view->gui_input(key(Key::META));
	Ref<InputEventKey> copy = key(Key::C);
	copy->set_ctrl_pressed(true);
	view->gui_input(copy);
	CHECK_FALSE(ringed());
	// Nor does a script's focus() after them count as the keyboard's.
	view->blur_node(a->get_node());
	a->focus();
	CHECK_FALSE(ringed());
	view->gui_input(key(Key::SHIFT));
	CHECK(ringed());

	// A click on the element that shows its ring leaves it.
	click_a();
	CHECK(ringed());
	view->blur_node(a->get_node());

	// A pad's direction with nowhere to go, the same.
	click_a();
	CHECK_FALSE(ringed());
	Ref<InputEventJoypadButton> down;
	down.instantiate();
	down->set_button_index(JoyButton::DPAD_DOWN);
	down->set_pressed(true);
	// (a test run may have no default joypad events)
	InputMap *map = InputMap::get_singleton();
	const bool had_action = map->has_action("ui_down");
	if (!had_action) {
		map->add_action("ui_down");
	}
	const bool had_event = map->action_has_event("ui_down", down);
	if (!had_event) {
		map->action_add_event("ui_down", down);
	}
	view->gui_input(down);
	CHECK(view->get_focused_element()->get_id() == "a");
	CHECK(ringed());
	if (!had_event) {
		map->action_erase_event("ui_down", down);
	}
	if (!had_action) {
		map->erase_action("ui_down");
	}
	Input::get_singleton()->release_pressed_events();
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][View] focus_visible_keys limits the focus ring to navigation keys (1016)") {
	HtmlView *view = make_view("<button id='a' style='width:100px;height:40px'>a</button><div style='height:100px'></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Recorder rec;
	a->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("click"), false);
	const auto ringed = [&]() { return (view->get_dom().get(a->get_node()).state & STATE_FOCUS_VISIBLE) != 0; };
	// Focus by a mouse click: no ring yet, and the keyboard is not in use.
	const auto click_a = [&]() {
		view->blur_node(a->get_node());
		const Vector2 at = a->get_bounding_rect().get_center();
		for (const bool pressed : { true, false }) {
			Ref<InputEventMouseButton> mb;
			mb.instantiate();
			mb->set_button_index(MouseButton::LEFT);
			mb->set_button_mask(pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
			mb->set_position(at);
			mb->set_global_position(at);
			mb->set_pressed(pressed);
			view->gui_input(mb);
		}
		CHECK_FALSE(ringed());
	};
	// (a test run may have no default joypad events)
	InputMap *map = InputMap::get_singleton();
	const auto pad = [](JoyButton p_button) {
		Ref<InputEventJoypadButton> jb;
		jb.instantiate();
		jb->set_button_index(p_button);
		jb->set_pressed(true);
		return jb;
	};
	const bool had_action = map->has_action("ui_down");
	if (!had_action) {
		map->add_action("ui_down");
	}
	const Ref<InputEventJoypadButton> down = pad(JoyButton::DPAD_DOWN);
	const bool had_event = map->action_has_event("ui_down", down);
	if (!had_event) {
		map->action_add_event("ui_down", down);
	}

	CHECK(view->get_focus_visible_keys() == HtmlView::FOCUS_VISIBLE_KEYS_ANY);
	for (const HtmlView::FocusVisibleKeys mode : { HtmlView::FOCUS_VISIBLE_KEYS_ANY, HtmlView::FOCUS_VISIBLE_KEYS_NAVIGATION }) {
		CAPTURE(mode);
		view->set("focus_visible_keys", mode);
		CHECK(view->get_focus_visible_keys() == mode);
		const bool any = mode == HtmlView::FOCUS_VISIBLE_KEYS_ANY;

		// A game's keys.
		for (const Key k : { Key::W, Key::SPACE, Key::KEY_1, Key::SHIFT, Key::F5 }) {
			CAPTURE(k);
			click_a();
			rec.log.clear();
			view->gui_input(key(k));
			CHECK(ringed() == any);
			CHECK(rec.log.size() == (k == Key::SPACE ? 1 : 0)); // Space presses the button either way
			// Nor do they count as the keyboard for a script's focus() later.
			view->blur_node(a->get_node());
			a->focus();
			CHECK(ringed() == any);
		}

		for (const Key k : { Key::TAB, Key::UP, Key::DOWN, Key::LEFT, Key::RIGHT, Key::ENTER, Key::KP_ENTER, Key::ESCAPE, Key::HOME, Key::END }) {
			CAPTURE(k);
			click_a();
			view->gui_input(key(k));
			CHECK(ringed());
		}
		click_a();
		view->gui_input(key(Key::TAB, true));
		CHECK(ringed());

		// Shortcuts stay out of it in both.
		click_a();
		Ref<InputEventKey> word = key(Key::HOME);
		word->set_ctrl_pressed(true);
		view->gui_input(word);
		CHECK_FALSE(ringed());

		// A pad: a direction with nowhere to go, and the confirm button.
		click_a();
		view->gui_input(down);
		CHECK(ringed());
		Ref<InputEventJoypadButton> up = pad(JoyButton::DPAD_DOWN);
		up->set_pressed(false);
		view->gui_input(up); // (a direction still held is not a new push)
		click_a();
		rec.log.clear();
		view->gui_input(pad(JoyButton::A));
		CHECK(ringed());
		CHECK(rec.log.size() == 1);
		Input::get_singleton()->release_pressed_events();
	}

	if (!had_event) {
		map->action_erase_event("ui_down", down);
	}
	if (!had_action) {
		map->erase_action("ui_down");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] focus and blur events fire in order") {
	HtmlView *view = make_view("<div id='w'><button id='a'>a</button><button id='b'>b</button></div>");
	Recorder rec;
	Ref<HtmlElement> w = view->get_element_by_id("w");
	for (const char *t : { "focus", "blur", "focusin", "focusout" }) {
		view->get_element_by_id("a")->add_event_listener(t, callable_mp(&rec, &Recorder::on).bind(String("a-") + t));
		view->get_element_by_id("b")->add_event_listener(t, callable_mp(&rec, &Recorder::on).bind(String("b-") + t));
	}
	w->add_event_listener("focusin", callable_mp(&rec, &Recorder::on).bind("w-focusin"));
	view->get_element_by_id("a")->focus();
	view->get_element_by_id("b")->focus();
	CHECK(rec.joined() == "a-focus:2,a-focusin:2,w-focusin:3,a-blur:2,a-focusout:2,b-focus:2,b-focusin:2,w-focusin:3");
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] spatial navigation picks the neighbour in the direction") {
	// Two rows of two buttons: a b / c d, d one button further right than c's column.
	HtmlView *view = make_view("<div><button id='a'>a</button> <button id='b'>b</button></div><div><button id='c'>c</button> <button id='d'>d</button></div>");
	view->get_element_by_id("a")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(view->get_focused_element()->get_id() == "b");
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN));
	CHECK(view->get_focused_element()->get_id() == "d");
	CHECK(view->navigate_spatial(HtmlView::DIR_LEFT));
	CHECK(view->get_focused_element()->get_id() == "c");
	CHECK(view->navigate_spatial(HtmlView::DIR_UP));
	CHECK(view->get_focused_element()->get_id() == "a");
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_UP)); // nothing above: the move is left to Godot
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_LEFT));

	if (InputMap::get_singleton() && InputMap::get_singleton()->has_action("ui_down")) {
		Ref<InputEventAction> act;
		act.instantiate();
		act->set_action("ui_right");
		act->set_pressed(true);
		view->gui_input(act);
		CHECK(view->get_focused_element()->get_id() == "b");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] hover and active state from the mouse, click on release") {
	HtmlView *view = make_view("<div id='a' style='height:40px'>a</div><div id='b' style='height:40px'>b</div>");
	Recorder rec;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("click"));
	a->add_event_listener("mouseenter", callable_mp(&rec, &Recorder::on).bind("enter"));
	a->add_event_listener("mouseleave", callable_mp(&rec, &Recorder::on).bind("leave"));
	const Rect2 ra = a->get_bounding_rect();
	const Vector2 inside = ra.get_center();

	view->gui_input(motion(inside));
	CHECK((view->get_dom().get(a->get_node()).state & STATE_HOVER) != 0);
	view->gui_input(button(inside, true));
	CHECK((view->get_dom().get(a->get_node()).state & STATE_ACTIVE) != 0);
	view->gui_input(button(inside, false));
	CHECK_FALSE((view->get_dom().get(a->get_node()).state & STATE_ACTIVE) != 0);
	CHECK(rec.joined() == "enter:2,click:2");
	view->gui_input(motion(Vector2(inside.x, ra.get_end().y + 20)));
	CHECK_FALSE((view->get_dom().get(a->get_node()).state & STATE_HOVER) != 0);
	CHECK(rec.log[rec.log.size() - 1] == "leave:2");
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] checkbox toggles with change events") {
	HtmlView *view = make_view("<input id='c' type='checkbox'>");
	Recorder rec;
	Ref<HtmlElement> c = view->get_element_by_id("c");
	c->add_event_listener("change", callable_mp(&rec, &Recorder::on).bind("change"));
	c->click();
	CHECK(c->has_attribute("checked"));
	CHECK((view->get_dom().get(c->get_node()).state & STATE_CHECKED) != 0);
	c->click();
	CHECK_FALSE(c->has_attribute("checked"));
	CHECK(rec.log.size() == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] hot reload of an HtmlDocument re-applies") {
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<div id='one'></div>");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	view->set_document(doc);
	view->update_now();
	CHECK(view->get_element_by_id("one").is_valid());
	doc->set_source("<div id='two'></div>");
	view->update_now();
	CHECK(view->get_element_by_id("one").is_null());
	CHECK(view->get_element_by_id("two").is_valid());

	// A stylesheet string added later is part of the next update, and replacing the document keeps it.
	view->add_stylesheet_string("div { color: red }");
	view->update_now();
	view->clear_stylesheet_strings();
	view->update_now();
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] godot-slot positions the matching child Control") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	Control *slotted = memnew(Control);
	slotted->set_name("inv");
	Control *stray = memnew(Control);
	stray->set_name("stray");
	view->add_child(slotted);
	view->add_child(stray);
	view->load_html_string("<div style='height:30px'>head</div><godot-slot name='inv' style='height:50px;width:120px'></godot-slot>");
	view->update_now();
	Ref<HtmlElement> slot = view->query_selector("godot-slot");
	REQUIRE(slot.is_valid());
	const Rect2 r = slot->get_bounding_rect();
	CHECK(slotted->get_position().is_equal_approx(r.position));
	CHECK(slotted->get_size().is_equal_approx(r.size));
	CHECK(slotted->is_visible());
	CHECK_FALSE(stray->is_visible()); // no slot names it
	memdelete(view);
}

TEST_CASE("[HtmlUI][View][SceneTree] a child Control added, renamed or removed after the first layout is placed by update_now") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<div style='height:30px'>head</div><godot-slot name='late' style='height:50px;width:120px'></godot-slot>");
	view->update_now();
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->update_now();

	// Added after the first layout: no edit to the document follows, update_now alone must place it.
	Control *late = memnew(Control);
	late->set_name("late");
	view->add_child(late);
	view->update_now();
	CHECK(late->get_size().is_equal_approx(Size2(120, 50)));
	CHECK(late->get_position().is_equal_approx(view->query_selector("godot-slot")->get_bounding_rect().position));
	CHECK(late->is_visible());

	// Renamed to a name no slot has: it is hidden; renamed back: shown and placed again.
	late->set_name("other");
	view->update_now();
	CHECK_FALSE(late->is_visible());
	late->set_name("late");
	view->update_now();
	CHECK(late->is_visible());
	CHECK(late->get_size().is_equal_approx(Size2(120, 50)));

	// A second child that the slot would also match once the first goes: removing the first places the second.
	Control *other = memnew(Control);
	other->set_name("late2");
	view->add_child(other);
	view->update_now();
	CHECK_FALSE(other->is_visible()); // no slot names it
	other->set_name("late3");
	view->remove_child(late);
	other->set_name("late");
	view->update_now();
	CHECK(other->is_visible());
	CHECK(other->get_size().is_equal_approx(Size2(120, 50)));

	memdelete(late);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] overflow scroll: wheel scrolls the box and moves hit testing") {
	HtmlView *view = make_view("<div id='s' style='overflow:scroll;height:60px'><div style='height:200px'>tall</div></div>");
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const Vector2 inside = s->get_bounding_rect().get_center();
	Ref<InputEventMouseButton> wheel;
	wheel.instantiate();
	wheel->set_position(inside);
	wheel->set_button_index(MouseButton::WHEEL_DOWN);
	wheel->set_pressed(true);
	view->gui_input(wheel);
	view->update_now();
	const BoxId box = view->get_layout_tree().node_to_box[s->get_node()];
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y > 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] display list: paint order and ops") {
	HtmlView *view = make_view("<div id='a' style='background-color:red;width:100px;height:40px;border:2px solid blue'>hi</div>");
	const DisplayList &list = view->get_display_list();
	int box_index = -1, text_index = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BOX) {
			if (box_index < 0 && list.ops[i].color.a > 0.0f && list.ops[i].border_widths[0] > 0.0f) {
				box_index = i;
			}
		}
		if (list.ops[i].type == PAINT_TEXT && text_index < 0) {
			text_index = i;
		}
	}
	CHECK(box_index >= 0);
	CHECK(text_index > box_index); // the background and border are painted before the text on top
	CHECK(list.ops[box_index].shape.rect.size.x == doctest::Approx(104.0f)); // 100 content + 2 x 2 border

	// Push and pop ops are balanced.
	int depth = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_PUSH_CLIP || op.type == PAINT_PUSH_LAYER) {
			depth++;
		} else if (op.type == PAINT_POP_CLIP || op.type == PAINT_POP_LAYER) {
			depth--;
		}
		CHECK(depth >= 0);
	}
	CHECK(depth == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] text_content on an element with one text child changes that text node in place") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'><div id=a style='width:max-content'>one</div><div id=b><span>x</span>two</div><div id=c></div></body>");
	view->update_now();
	Dom &dom = view->get_dom();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	REQUIRE((a.is_valid() && b.is_valid() && c.is_valid()));
	const NodeId text_a = dom.public_first_child(a->get_node());
	REQUIRE(text_a != INVALID_NODE);
	const float width_one = a->get_bounding_rect().size.x;

	a->set_text_content("a much longer line");
	CHECK(dom.public_first_child(a->get_node()) == text_a); // (a freed id is handed out again, so this alone does not tell a kept node from a new one: the accessibility test counts the nodes made and freed)
	CHECK(dom.public_next_sibling(text_a) == INVALID_NODE);
	CHECK(a->get_text_content() == "a much longer line");
	view->update_now();
	CHECK(a->get_bounding_rect().size.x > width_one * 2.0f); // the box follows the text
	a->set_text_content("one");
	view->update_now();
	CHECK(a->get_bounding_rect().size.x == doctest::Approx(width_one));

	// Several children (or none) are replaced by one new text node, as before.
	b->set_text_content("only");
	CHECK(b->get_text_content() == "only");
	const NodeId text_b = dom.public_first_child(b->get_node());
	REQUIRE(text_b != INVALID_NODE);
	CHECK(dom.get(text_b).type == NODE_TEXT);
	CHECK(dom.public_next_sibling(text_b) == INVALID_NODE);
	c->set_text_content("new");
	CHECK(c->get_text_content() == "new");
	// Empty text leaves no child.
	a->set_text_content("");
	CHECK(dom.public_first_child(a->get_node()) == INVALID_NODE);
	a->set_text_content("back");
	CHECK(a->get_text_content() == "back");
	view->update_now();
	CHECK(a->get_bounding_rect().size.x > 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][View] resources: html and css are text resources") {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	int changed = 0;
	(void)changed;
	sheet->set_source("a { color: red }");
	CHECK(sheet->get_source() == "a { color: red }");
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<p>x</p>");
	CHECK(doc->get_source() == "<p>x</p>");
}

TEST_CASE("[HtmlUI][View] get_malloc_memory_usage tracks plain malloc and large allocations") {
	CHECK(ClassDB::has_method(StringName("HtmlView"), StringName("get_malloc_memory_usage")));
// Not under AddressSanitizer or ThreadSanitizer, whose malloc glibc's mallinfo2() does not see.
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33)) && !defined(ASAN_ENABLED) && !defined(TSAN_ENABLED)
	const int64_t base = HtmlView::get_malloc_memory_usage();
	REQUIRE(base > 0);

	// Arena allocation via plain malloc (invisible to Memory::get_mem_usage()).
	constexpr size_t arena_bytes = 64 * 1024;
	const uint64_t static_before = Memory::get_mem_usage();
	void *arena_ptr = std::malloc(arena_bytes);
	REQUIRE(arena_ptr != nullptr);
	std::memset(arena_ptr, 0x5a, arena_bytes);
	volatile uint8_t sink = static_cast<uint8_t *>(arena_ptr)[arena_bytes - 1];
	CHECK(sink == 0x5a);
	const int64_t after_arena = HtmlView::get_malloc_memory_usage();
	CHECK(Memory::get_mem_usage() == static_before);
	CHECK(after_arena - base >= (int64_t)arena_bytes);
	std::free(arena_ptr);
	const int64_t after_arena_free = HtmlView::get_malloc_memory_usage();
	CHECK(after_arena - after_arena_free >= (int64_t)(arena_bytes / 2));

	// Large mmap-backed allocation via plain malloc (above glibc's 32 MiB max mmap threshold, counted in hblkhd, not uordblks).
	constexpr size_t large_bytes = 40 * 1024 * 1024;
	const int64_t before_large = HtmlView::get_malloc_memory_usage();
	void *large_ptr = std::malloc(large_bytes);
	REQUIRE(large_ptr != nullptr);
	static_cast<volatile uint8_t *>(large_ptr)[0] = 0x3c;
	static_cast<volatile uint8_t *>(large_ptr)[large_bytes - 1] = 0x3c;
	sink = static_cast<volatile uint8_t *>(large_ptr)[large_bytes - 1];
	CHECK(sink == 0x3c);
	const int64_t after_large = HtmlView::get_malloc_memory_usage();
	CHECK(after_large - before_large >= (int64_t)large_bytes);
	std::free(large_ptr);
	const int64_t after_large_free = HtmlView::get_malloc_memory_usage();
	CHECK(after_large - after_large_free >= (int64_t)large_bytes);
#else
	CHECK(HtmlView::get_malloc_memory_usage() == -1);
#endif
}

// A view with nothing to show again runs no update: not on its frames, and not when a script that reads a rectangle or a computed style every
// frame (a marker that follows an element) asks for the page up to date, which forces one (task 576: an idle inventory bar updated on 359 of
// 360 frames because the training marker read get_bounding_rect() of one of its items). Anything that changed is still picked up.
TEST_CASE("[HtmlUI][View][Idle] a settled view runs no update, on its frames or when a script reads its layout") {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	view->load_html_string("<style>#a{width:50px;height:20px;background:#f00}#t{width:10px;height:10px;transition:width .5s linear}</style><div id='a'>x</div><div id='t'></div>");
	view->update_now();
	for (int i = 0; i < 5; i++) {
		view->process_frame_for_test(0.016);
	}
	auto updates = [&]() { return (int64_t)view->get_update_stats()["update_serial"]; };
	Ref<HtmlElement> a = view->get_element_by_id("a");
	const int64_t settled = updates();
	CHECK(settled > 0);
	for (int i = 0; i < 40; i++) {
		view->process_frame_for_test(0.016);
		view->update_now();
		CHECK(a->get_bounding_rect().size.x == 50);
		CHECK(a->get_computed_style("width") == "50px");
	}
	CHECK_MESSAGE(updates() == settled, "an idle view updated ", updates() - settled, " times in 40 frames");
	// What changes is picked up by the next read, and by the frames after it, which then settle again.
	a->set_style("width", "80px");
	CHECK(a->get_bounding_rect().size.x == 80);
	CHECK(updates() > settled);
	view->process_frame_for_test(0.016);
	const int64_t after_change = updates();
	for (int i = 0; i < 20; i++) {
		view->process_frame_for_test(0.016);
		view->update_now();
	}
	CHECK_MESSAGE(updates() == after_change, "the view updated ", updates() - after_change, " times after it settled");
	// The size of the view is a change.
	view->set_size(Size2(300, 100));
	view->update_now();
	CHECK(updates() > after_change);
	// A transition keeps the view updating while it runs, and lets it go when it ends.
	view->process_frame_for_test(0.016);
	view->get_element_by_id("t")->set_style("width", "100px");
	view->update_now();
	const int64_t transition_start = updates();
	for (int i = 0; i < 10; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(updates() >= transition_start + 9);
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(0.016);
	view->process_frame_for_test(0.016);
	const int64_t after_transition = updates();
	for (int i = 0; i < 20; i++) {
		view->process_frame_for_test(0.016);
		view->update_now();
	}
	CHECK_MESSAGE(updates() == after_transition, "the view updated ", updates() - after_transition, " times after its transition ended");
	CHECK(view->get_element_by_id("t")->get_bounding_rect().size.x == 100);
	memdelete(view);
}

// The same for a view that is a Control with the size of its content (what the engine asks of it once is asked for again at every layout).
TEST_CASE("[HtmlUI][View][Idle] a settled view that reports its content's minimum size runs no update either") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<style>#a{width:50px;height:20px;background:#f00}</style><div id='a'>x</div>");
	view->update_now();
	(void)view->get_combined_minimum_size(); // from here on the view measures its content at every layout
	for (int i = 0; i < 5; i++) {
		view->process_frame_for_test(0.016);
	}
	auto updates = [&]() { return (int64_t)view->get_update_stats()["update_serial"]; };
	const int64_t settled = updates();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	for (int i = 0; i < 40; i++) {
		view->process_frame_for_test(0.016);
		CHECK(a->get_bounding_rect().size.x == 50);
	}
	CHECK_MESSAGE(updates() == settled, "an idle view updated ", updates() - settled, " times in 40 frames");
	a->set_style("width", "90px");
	CHECK(a->get_bounding_rect().size.x == 90);
	view->process_frame_for_test(0.016);
	memdelete(view);
}

} // namespace TestHtmlUIView
