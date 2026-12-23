/**************************************************************************/
/*  cdp_input.cpp                                                         */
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

#include "../../view/html_view.h"
#include "cdp_page.h"
#include "cdp_screencast.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/input/input_event.h"
#include "core/math/math_funcs.h"
#include "core/os/keyboard.h"

namespace HtmlUI {

// The Input domain as the picture pane uses it: Chrome's DevTools sends the pointer over the picture as Input.emulateTouchFromMouseEvent (and
// other clients as Input.dispatchMouseEvent) and the keys as Input.dispatchKeyEvent. The coordinates are the view's own, the units of the
// frame's metadata, so an event is the view's input event with that position: it is handed to the view's gui_input() and goes nowhere else (not
// the game's own pointer, the focus, or the Input singleton), exactly as if the pointer were over the view and nowhere else. A client's
// pointer is let go of when it stops the screencast or leaves.

static bool _view_for_input(CdpSession &p_session, HtmlView *&r_view, CdpScreencaster *&r_screencaster, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	r_screencaster = page->get_screencaster();
	r_view = page->get_view();
	if (!r_screencaster || !r_view || !r_view->is_inside_tree()) {
		r_response.fail(CDP_ERROR_SERVER, "The page has no view to give input to.");
		return false;
	}
	if (!r_view->is_visible_in_tree()) {
		r_response.fail(CDP_ERROR_SERVER, "The view is not visible, so it takes no input.");
		return false;
	}
	return true;
}

// Alt 1, Ctrl 2, Meta 4, Shift 8.
static bool _read_modifiers(const Dictionary &p_params, int &r_modifiers, CdpResponse &r_response) {
	r_modifiers = 0;
	if (!p_params.has("modifiers")) {
		return true;
	}
	int64_t value = 0;
	if (!cdp_get_int(p_params, "modifiers", value) || value < 0 || value > 15) {
		r_response.fail_params("modifiers must be a whole number from 0 to 15");
		return false;
	}
	r_modifiers = (int)value;
	return true;
}

static void _apply_modifiers(const Ref<InputEventWithModifiers> &p_event, int p_modifiers) {
	p_event->set_alt_pressed(p_modifiers & 1);
	p_event->set_ctrl_pressed(p_modifiers & 2);
	p_event->set_meta_pressed(p_modifiers & 4);
	p_event->set_shift_pressed(p_modifiers & 8);
}

static bool _read_button(const Dictionary &p_params, MouseButton &r_button, CdpResponse &r_response) {
	r_button = MouseButton::NONE;
	if (!p_params.has("button")) {
		return true;
	}
	const Variant *v = p_params.getptr("button");
	const String name = v->get_type() == Variant::STRING ? String(*v) : String("?");
	if (name == "none") {
		return true;
	} else if (name == "left") {
		r_button = MouseButton::LEFT;
	} else if (name == "middle") {
		r_button = MouseButton::MIDDLE;
	} else if (name == "right") {
		r_button = MouseButton::RIGHT;
	} else if (name == "back") {
		r_button = MouseButton::MB_XBUTTON1;
	} else if (name == "forward") {
		r_button = MouseButton::MB_XBUTTON2;
	} else {
		r_response.fail_params("button must be none, left, middle, right, back or forward");
		return false;
	}
	return true;
}

static void _mouse(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response, bool p_touch) {
	const String type = cdp_get_string(p_params, "type");
	if (type != "mousePressed" && type != "mouseReleased" && type != "mouseMoved" && type != "mouseWheel") {
		r_response.fail_params("type must be mousePressed, mouseReleased, mouseMoved or mouseWheel");
		return;
	}
	double x = 0, y = 0;
	if (!cdp_get_number(p_params, "x", x) || !cdp_get_number(p_params, "y", y) || !Math::is_finite(x) || !Math::is_finite(y) || Math::abs(x) > 1e7 || Math::abs(y) > 1e7) {
		r_response.fail_params("x and y must be numbers");
		return;
	}
	int modifiers = 0;
	MouseButton button = MouseButton::NONE;
	if (!_read_modifiers(p_params, modifiers, r_response) || !_read_button(p_params, button, r_response)) {
		return;
	}
	double delta_x = 0, delta_y = 0;
	if (type == "mouseWheel") {
		if (!cdp_get_number(p_params, "deltaX", delta_x) || !cdp_get_number(p_params, "deltaY", delta_y) || !Math::is_finite(delta_x) || !Math::is_finite(delta_y)) {
			r_response.fail_params("deltaX and deltaY must be numbers");
			return;
		}
	}
	if ((type == "mousePressed" || type == "mouseReleased") && button == MouseButton::NONE) {
		r_response.fail_params("a press or release needs a button");
		return;
	}
	int64_t click_count = 1;
	if (p_params.has("clickCount") && (!cdp_get_int(p_params, "clickCount", click_count) || click_count < 0 || click_count > 100)) {
		r_response.fail_params("clickCount must be a whole number from 0 to 100");
		return;
	}
	HtmlView *view = nullptr;
	CdpScreencaster *screencaster = nullptr;
	if (!_view_for_input(p_session, view, screencaster, r_response)) {
		return;
	}
	CdpScreencaster::Pointer &pointer = screencaster->get_pointer(p_session.get_connection_id());
	const Point2 position(x, y);
	const Point2 global = view->get_global_transform_with_canvas().xform(position);
	// The buttons held: what the client says when it says (dispatchMouseEvent's `buttons`), else what its own presses and releases add up to.
	if (!p_touch && p_params.has("buttons")) {
		int64_t buttons = 0;
		if (!cdp_get_int(p_params, "buttons", buttons) || buttons < 0 || buttons > 31) {
			r_response.fail_params("buttons must be a whole number from 0 to 31");
			return;
		}
		// The protocol's bits are left 1, right 2, middle 4, back 8, forward 16: the engine's masks are left 1, right 2, middle 4, back 128 and forward 256.
		int mask = buttons & 7;
		mask |= (buttons & 8) ? (int)MouseButtonMask::MB_XBUTTON1 : 0;
		mask |= (buttons & 16) ? (int)MouseButtonMask::MB_XBUTTON2 : 0;
		pointer.buttons = mask;
	}
	if (type == "mouseMoved") {
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(position);
		motion->set_global_position(global);
		motion->set_relative(pointer.has_last ? position - pointer.last : Vector2());
		motion->set_button_mask((MouseButtonMask)pointer.buttons);
		_apply_modifiers(motion, modifiers);
		pointer.last = position;
		pointer.has_last = true;
		view->gui_input(motion);
	} else if (type == "mouseWheel") {
		// One notch of a wheel is 100 in the protocol; the page's own wheel handling reads the factor.
		const MouseButton wheel[2] = { delta_y < 0 ? MouseButton::WHEEL_UP : MouseButton::WHEEL_DOWN, delta_x < 0 ? MouseButton::WHEEL_LEFT : MouseButton::WHEEL_RIGHT };
		const double amount[2] = { Math::abs(delta_y), Math::abs(delta_x) };
		for (int i = 0; i < 2; i++) {
			if (amount[i] == 0) {
				continue;
			}
			for (bool pressed : { true, false }) {
				Ref<InputEventMouseButton> event;
				event.instantiate();
				event->set_button_index(wheel[i]);
				event->set_pressed(pressed);
				event->set_factor((float)(amount[i] / 100.0));
				event->set_position(position);
				event->set_global_position(global);
				event->set_button_mask((MouseButtonMask)pointer.buttons);
				_apply_modifiers(event, modifiers);
				view->gui_input(event);
			}
		}
		pointer.last = position;
		pointer.has_last = true;
	} else {
		const bool pressed = type == "mousePressed";
		const int mask = (int)mouse_button_to_mask(button);
		pointer.buttons = pressed ? (pointer.buttons | mask) : (pointer.buttons & ~mask);
		Ref<InputEventMouseButton> event;
		event.instantiate();
		event->set_button_index(button);
		event->set_pressed(pressed);
		event->set_double_click(pressed && click_count >= 2);
		event->set_position(position);
		event->set_global_position(global);
		event->set_button_mask((MouseButtonMask)pointer.buttons);
		_apply_modifiers(event, modifiers);
		pointer.last = position;
		pointer.has_last = true;
		view->gui_input(event);
	}
}

static void _dispatch_mouse_event(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	_mouse(p_session, p_params, r_response, false);
}

static void _emulate_touch_from_mouse_event(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	_mouse(p_session, p_params, r_response, true);
}

// Windows virtual-key codes (what the protocol sends) as the engine's keys.
static Key _key_from_virtual_code(int p_code) {
	if ((p_code >= 'A' && p_code <= 'Z') || (p_code >= '0' && p_code <= '9') || p_code == ' ') {
		return (Key)p_code; // The engine's letters, digits and space are their ASCII.
	}
	if (p_code >= 112 && p_code <= 123) {
		return (Key)((int)Key::F1 + (p_code - 112));
	}
	switch (p_code) {
		case 8:
			return Key::BACKSPACE;
		case 9:
			return Key::TAB;
		case 13:
			return Key::ENTER;
		case 16:
			return Key::SHIFT;
		case 17:
			return Key::CTRL;
		case 18:
			return Key::ALT;
		case 20:
			return Key::CAPSLOCK;
		case 27:
			return Key::ESCAPE;
		case 33:
			return Key::PAGEUP;
		case 34:
			return Key::PAGEDOWN;
		case 35:
			return Key::END;
		case 36:
			return Key::HOME;
		case 37:
			return Key::LEFT;
		case 38:
			return Key::UP;
		case 39:
			return Key::RIGHT;
		case 40:
			return Key::DOWN;
		case 45:
			return Key::INSERT;
		case 46:
			return Key::KEY_DELETE;
		case 91:
			return Key::META;
		case 186:
			return Key::SEMICOLON;
		case 187:
			return Key::EQUAL;
		case 188:
			return Key::COMMA;
		case 189:
			return Key::MINUS;
		case 190:
			return Key::PERIOD;
		case 191:
			return Key::SLASH;
		case 192:
			return Key::QUOTELEFT;
		case 219:
			return Key::BRACKETLEFT;
		case 220:
			return Key::BACKSLASH;
		case 221:
			return Key::BRACKETRIGHT;
		case 222:
			return Key::APOSTROPHE;
		default:
			return Key::NONE;
	}
}

static void _dispatch_key_event(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String type = cdp_get_string(p_params, "type");
	if (type != "keyDown" && type != "keyUp" && type != "rawKeyDown" && type != "char") {
		r_response.fail_params("type must be keyDown, keyUp, rawKeyDown or char");
		return;
	}
	int modifiers = 0;
	if (!_read_modifiers(p_params, modifiers, r_response)) {
		return;
	}
	int64_t code = 0;
	if (p_params.has("windowsVirtualKeyCode") && (!cdp_get_int(p_params, "windowsVirtualKeyCode", code) || code < 0 || code > 255)) {
		r_response.fail_params("windowsVirtualKeyCode must be a whole number from 0 to 255");
		return;
	}
	const String text = cdp_get_string(p_params, "text");
	if (text.length() > 16) {
		r_response.fail_params("text is too long for one key");
		return;
	}
	HtmlView *view = nullptr;
	CdpScreencaster *screencaster = nullptr;
	if (!_view_for_input(p_session, view, screencaster, r_response)) {
		return;
	}
	CdpScreencaster::Pointer &state = screencaster->get_pointer(p_session.get_connection_id());
	Key key = _key_from_virtual_code((int)code);
	if (key == Key::NONE) {
		const String name = cdp_get_string(p_params, "key");
		if (name.length() == 1) {
			key = (Key)String::char_uppercase(name[0]);
		}
	}
	Ref<InputEventKey> event;
	event.instantiate();
	_apply_modifiers(event, modifiers);
	event->set_echo(cdp_get_bool(p_params, "autoRepeat", false));
	if (type == "char") {
		// The text of a key whose down event carried none (a client that sends rawKeyDown, then char): typed on its own. A client that sends keyDown
		// with its text has typed it already.
		if (state.key_had_text || text.is_empty()) {
			return;
		}
		event->set_pressed(true);
		event->set_unicode(text[0]);
		view->gui_input(event);
		return;
	}
	if (key != Key::NONE) {
		event->set_keycode(key);
		event->set_physical_keycode(key);
		event->set_key_label(key);
	}
	event->set_pressed(type != "keyUp");
	if (type == "keyDown") {
		state.key_had_text = !text.is_empty();
		if (!text.is_empty()) {
			event->set_unicode(text[0]);
		}
	} else if (type == "rawKeyDown") {
		state.key_had_text = false;
	}
	view->gui_input(event);
}

// Text typed as one piece (a paste, an input method): the page gets it as the keys that type it.
static void _insert_text(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *v = p_params.getptr("text");
	if (!v || v->get_type() != Variant::STRING) {
		r_response.fail_params("text must be a string");
		return;
	}
	const String text = *v;
	if (text.length() > 4096) {
		r_response.fail_params("text is too long");
		return;
	}
	HtmlView *view = nullptr;
	CdpScreencaster *screencaster = nullptr;
	if (!_view_for_input(p_session, view, screencaster, r_response)) {
		return;
	}
	for (int i = 0; i < text.length(); i++) {
		for (bool pressed : { true, false }) {
			Ref<InputEventKey> event;
			event.instantiate();
			event->set_pressed(pressed);
			event->set_unicode(pressed ? text[i] : 0);
			view->gui_input(event);
		}
	}
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

void cdp_register_input(CdpMethodTable &r_methods) {
	r_methods["Input.dispatchMouseEvent"] = _dispatch_mouse_event;
	r_methods["Input.emulateTouchFromMouseEvent"] = _emulate_touch_from_mouse_event;
	r_methods["Input.dispatchKeyEvent"] = _dispatch_key_event;
	r_methods["Input.insertText"] = _insert_text;
	r_methods["Input.setIgnoreInputEvents"] = _empty;
}

} // namespace HtmlUI
