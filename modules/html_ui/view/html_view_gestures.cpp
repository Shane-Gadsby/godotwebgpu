/**************************************************************************/
/*  html_view_gestures.cpp                                                */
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

// HtmlView, part five: gestures. Long press, double tap, swipe, pinch and rotate from touches, pinch and pan from trackpad
// gestures. The touch tracking is in html_view_pointer.cpp.

#include "html_view.h"

using namespace HtmlUI;

namespace {
bool ref_alive(const Dom &p_dom, const DomRef &p_ref) {
	return p_ref.id != INVALID_NODE && p_dom.is_alive(p_ref.id, p_ref.generation);
}
DomRef make_ref(const Dom &p_dom, NodeId p_node) {
	DomRef r;
	if (p_node != INVALID_NODE && p_dom.is_alive(p_node)) {
		r.id = p_node;
		r.generation = p_dom.get(p_node).generation;
	}
	return r;
}
} // namespace

Ref<HtmlEvent> Pointers::_fire_gesture(HtmlView &p_view, const char *p_type, NodeId p_target, const Vector2 &p_pos, int p_touch_count, bool p_cancelable) {
	if (p_target == INVALID_NODE || !p_view.dom.is_alive(p_target) || !p_view._event_wanted(StringName(p_type))) {
		return Ref<HtmlEvent>(); // gone, or nothing listens (a caller reads a null event as not prevented; task 721)
	}
	Ref<HtmlEvent> ev = p_view._new_event(p_type, p_target, true, p_cancelable);
	ev->position = p_pos;
	ev->touch_count = p_touch_count;
	ev->pointer_type = p_touch_count > 0 ? "touch" : "mouse";
	ev->scale = pinch_scale;
	ev->rotation = rotate_total;
	p_view.dispatch_event(ev, p_target);
	return ev;
}

void Pointers::_long_press(HtmlView &p_view, Touch &p_touch) {
	const Touch copy = p_touch;
	NodeId target = ref_alive(p_view.dom, copy.down) ? copy.down.id : _element_at(p_view, copy.start);
	if (target == INVALID_NODE) {
		return;
	}
	Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-long-press", target, copy.start, 1);
	if (ev.is_valid() && ev->default_prevented) {
		return;
	}
	// A draggable element is picked up; anything else gets the context menu a long press asks for on a touch screen.
	if (p_view.rare.is_made() && p_view.rare->drag_drop.touch_hold(p_view, copy.index)) {
		return;
	}
	// On a touch screen a long press on text selects the word under the finger (HtmlView.touch_text_selection): it is the long press's
	// answer, so the context menu is not asked for as well.
	if (p_view.touch_text_selection && p_view.rare.make().touch_selection.begin_from_long_press(p_view, copy.start, copy.index)) { // (it is off unless the page or the project turned it on: no state before)
		return;
	}
	if (!p_view.dom.is_alive(target)) {
		return;
	}
	Ref<HtmlEvent> menu = _make(p_view, "contextmenu", target, 2 + copy.index, "touch", copy.start, 0.5f, copy.primary, true, true);
	menu->buttons = 1;
	menu->button = 2;
	if (p_view.dispatch_event(menu, target) && p_view.dom.is_alive(target)) {
		p_view.forms.context_menu_show(p_view, target, copy.start, "touch"); // the default action: Cut, Copy, Paste and Select All over a text field
	}
}

// A browser follows a tap with the mouse events it stands for: mousedown, mouseup and click, with focus and a form control's press.
// Godot makes those itself when it emulates the mouse from touch; without it a tap would click nothing, so the view makes them here
// (emulated, so they fire no pointer events of their own). One finger that did not travel, scroll, drag, pinch or turn into a long press.
// A scrollbar takes the finger itself (or, under touch-action: none, does not): the tap's mouse events skip it, as a browser's do.
void Pointers::_tap_as_mouse(HtmlView &p_view, const Touch &p_touch) {
	if (p_touch.mouse_emulated) {
		return; // Godot's own mouse events clicked already, and may have turned the emulation off (a toggle): no second click
	}
	if (!p_touch.primary || p_touch.moved || p_touch.long_press_done || touches.size() > 1 || pinch_started) {
		return;
	}
	if ((p_touch.pos - p_touch.start).length() > interaction_setting("html_ui/gestures/touch_slop", 8.0f)) {
		return;
	}
	for (const bool pressed : { true, false }) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_device(InputEvent::DEVICE_ID_EMULATION);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_button_mask(pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
		mb->set_pressed(pressed);
		mb->set_position(p_touch.pos);
		mb->set_global_position(p_touch.pos);
		p_view.tap_mouse = true;
		p_view._mouse_button(mb);
		p_view.tap_mouse = false;
	}
}

void Pointers::_touch_released_gestures(HtmlView &p_view, const Touch &p_touch, const Vector2 &p_pos) {
	const double t = now();
	const double duration = MAX(t - p_touch.start_time, 0.0);
	const Vector2 delta = p_pos - p_touch.start;
	const float slop = interaction_setting("html_ui/gestures/touch_slop", 8.0f);
	const bool alone = touches.size() <= 1 && !pinch_started;

	// A tap: short, and it did not travel. Two of them close together are a double tap.
	const bool is_tap = !p_touch.moved && !p_touch.long_press_done && delta.length() <= slop && duration <= interaction_setting("html_ui/gestures/long_press_time", 500.0f) / 1000.0 && alone;
	if (is_tap) {
		if (tap_valid && t - tap_time <= interaction_setting("html_ui/gestures/double_tap_time", 300.0f) / 1000.0 && (p_pos - tap_pos).length() <= interaction_setting("html_ui/gestures/double_tap_distance", 32.0f)) {
			tap_valid = false;
			const NodeId target = _element_at(p_view, p_pos);
			Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-doubletap", target, p_pos, 1);
			(void)ev;
		} else {
			tap_valid = true;
			tap_pos = p_pos;
			tap_time = t;
		}
	} else {
		tap_valid = false;
	}

	// A swipe: far enough, fast enough, in a short enough time, from one finger.
	if (alone && !p_touch.long_press_done && delta.length() >= interaction_setting("html_ui/gestures/swipe_distance", 48.0f) && duration <= interaction_setting("html_ui/gestures/swipe_time", 600.0f) / 1000.0) {
		const Vector2 velocity = delta / (float)MAX(duration, 0.016);
		if (velocity.length() >= interaction_setting("html_ui/gestures/swipe_velocity", 250.0f)) {
			const NodeId target = ref_alive(p_view.dom, p_touch.down) ? p_touch.down.id : _element_at(p_view, p_touch.start);
			if (target != INVALID_NODE) {
				Ref<HtmlEvent> ev = p_view._new_event("-godot-swipe", target, true, true);
				ev->position = p_touch.start;
				ev->touch_count = 1;
				ev->pointer_type = "touch";
				ev->pointer_id = 2 + p_touch.index;
				ev->velocity = velocity;
				ev->delta = delta;
				if (Math::abs(delta.x) >= Math::abs(delta.y)) {
					ev->direction = delta.x > 0 ? "right" : "left";
				} else {
					ev->direction = delta.y > 0 ? "down" : "up";
				}
				p_view.dispatch_event(ev, target);
			}
		}
	}
}

void Pointers::_update_pinch(HtmlView &p_view) {
	if (!pinch_started || pinch_suppressed || touches.size() < 2) {
		return;
	}
	const Vector2 a = touches[0].pos, b = touches[1].pos;
	pinch_center = (a + b) * 0.5f;
	const float d = a.distance_to(b);
	pinch_scale = d / pinch_d0;
	const float angle = (b - a).angle();
	rotate_total += Math::fposmod(angle - pinch_a_prev + (float)Math::PI, (float)Math::TAU) - (float)Math::PI;
	pinch_a_prev = angle;
	const NodeId target = ref_alive(p_view.dom, gesture_target) ? gesture_target.id : INVALID_NODE;
	if (target == INVALID_NODE) {
		return;
	}
	if (!pinch_moving && Math::abs(pinch_scale - 1.0f) >= interaction_setting("html_ui/gestures/pinch_threshold", 0.04f)) {
		pinch_moving = true;
	}
	if (!rotate_moving && Math::abs(rotate_total) >= Math::deg_to_rad(interaction_setting("html_ui/gestures/rotate_threshold", 6.0f))) {
		rotate_moving = true;
	}
	if (pinch_moving && pinch_scale != pinch_reported) {
		const float step = pinch_scale / pinch_reported;
		pinch_reported = pinch_scale;
		if (p_view._event_wanted(SNAME("-godot-pinch"))) {
			Ref<HtmlEvent> ev = p_view._new_event("-godot-pinch", target, true, true);
			ev->position = pinch_center;
			ev->touch_count = 2;
			ev->pointer_type = "touch";
			ev->scale = pinch_scale;
			ev->scale_delta = step;
			ev->rotation = rotate_total;
			ev->rotation_delta = 0.0f;
			p_view.dispatch_event(ev, target);
		}
	}
	if (rotate_moving && rotate_total != rotate_reported) {
		const float step = rotate_total - rotate_reported;
		rotate_reported = rotate_total;
		if (p_view._event_wanted(SNAME("-godot-rotate"))) {
			Ref<HtmlEvent> ev = p_view._new_event("-godot-rotate", target, true, true);
			ev->position = pinch_center;
			ev->touch_count = 2;
			ev->pointer_type = "touch";
			ev->scale = pinch_scale;
			ev->scale_delta = 1.0f;
			ev->rotation = rotate_total;
			ev->rotation_delta = step;
			p_view.dispatch_event(ev, target);
		}
	}
}

void Pointers::_end_pinch(HtmlView &p_view) {
	if (!pinch_started) {
		return;
	}
	pinch_started = false;
	if (!pinch_suppressed && ref_alive(p_view.dom, gesture_target)) {
		Ref<HtmlEvent> ev = p_view._new_event("-godot-gestureend", gesture_target.id, true, false);
		ev->position = pinch_center;
		ev->touch_count = 0;
		ev->pointer_type = "touch";
		ev->scale = pinch_scale;
		ev->rotation = rotate_total;
		p_view.dispatch_event(ev, gesture_target.id);
	}
	pinch_moving = rotate_moving = false;
	pinch_suppressed = false;
}

bool Pointers::gesture_input(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	Ref<InputEventMagnifyGesture> mg = p_event;
	Ref<InputEventPanGesture> pg = p_event;
	if (mg.is_valid()) {
		p_view.update_now();
		const double t = now();
		const Vector2 pos = mg->get_position();
		if (magnify_started && t - magnify_last > 0.3) {
			magnify_started = false;
			if (!magnify_suppressed) {
				Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-gestureend", gesture_target.id, magnify_pos, 0, false);
				if (ev.is_valid()) {
					ev->scale = magnify_scale;
				}
			}
		}
		if (!magnify_started) {
			magnify_started = true;
			magnify_moving = false;
			magnify_scale = magnify_reported = 1.0f;
			gesture_target = make_ref(p_view.dom, _element_at(p_view, pos));
			magnify_suppressed = false;
			pinch_scale = 1.0f;
			rotate_total = 0.0f;
			if (ref_alive(p_view.dom, gesture_target)) {
				Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-gesturestart", gesture_target.id, pos, 0);
				magnify_suppressed = ev.is_valid() && ev->default_prevented;
			} else {
				magnify_suppressed = true;
			}
		}
		magnify_last = t;
		magnify_pos = pos;
		magnify_scale *= mg->get_factor();
		pinch_scale = magnify_scale;
		if (magnify_suppressed || !ref_alive(p_view.dom, gesture_target)) {
			return true;
		}
		if (!magnify_moving && Math::abs(magnify_scale - 1.0f) >= interaction_setting("html_ui/gestures/pinch_threshold", 0.04f)) {
			magnify_moving = true;
		}
		if (magnify_moving && magnify_scale != magnify_reported) {
			const float step = magnify_scale / magnify_reported;
			magnify_reported = magnify_scale;
			if (p_view._event_wanted(SNAME("-godot-pinch"))) {
				Ref<HtmlEvent> ev = p_view._new_event("-godot-pinch", gesture_target.id, true, true);
				ev->position = pos;
				ev->touch_count = 0;
				ev->pointer_type = "mouse";
				ev->scale = magnify_scale;
				ev->scale_delta = step;
				ev->input_event = p_event;
				p_view.dispatch_event(ev, gesture_target.id);
			}
		}
		return true;
	}
	if (pg.is_valid()) {
		p_view.update_now();
		const Vector2 pos = pg->get_position();
		const NodeId node = _element_at(p_view, pos);
		if (node == INVALID_NODE) {
			return false;
		}
		if (p_view._event_wanted(SNAME("-godot-pan"))) {
			Ref<HtmlEvent> ev = p_view._new_event("-godot-pan", node, true, true);
			ev->position = pos;
			ev->delta = pg->get_delta();
			ev->pointer_type = "mouse";
			ev->input_event = p_event;
			p_view.dispatch_event(ev, node);
			if (ev->default_prevented) {
				return true;
			}
		}
		// The default action scrolls what is under the pointer, as a wheel does.
		const Vector2 step = pg->get_delta() * 40.0f;
		const BoxId box = p_view._find_scroll_box(node, step);
		if (box != INVALID_BOX) {
			p_view.scroller.pan_step(p_view, box, p_view._user_scroll_delta(box, step));
			return true;
		}
		return false;
	}
	return false;
}
