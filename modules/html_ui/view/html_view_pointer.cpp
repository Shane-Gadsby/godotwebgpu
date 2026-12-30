/**************************************************************************/
/*  html_view_pointer.cpp                                                 */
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

// HtmlView, part four: pointer events for touches, pointer capture and touch-action. The gestures are in
// html_view_gestures.cpp, drag and drop in html_view_drag.cpp.

#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/os/spin_lock.h"
#include "core/os/time.h"

using namespace HtmlUI;

namespace HtmlUI {

static uint64_t interaction_reads = 0;

uint64_t interaction_setting_reads_for_test() {
	return interaction_reads;
}

namespace {
// The project settings the gesture, drag and scroll code asks for, read from ProjectSettings once and again when it says something changed
// (ProjectSettings::get_version() moves on every set): a touch move or a layout used to look three or four of them up by text each time.
struct SettingCache {
	struct Entry {
		CharString name;
		bool present = false;
		double value = 0.0;
	};
	LocalVector<Entry> entries;
	uint32_t version = UINT32_MAX;
	SpinLock lock;
};

SettingCache &setting_cache() {
	static SettingCache cache;
	return cache;
}

// Whether p_name is a registered numeric setting, and its value.
bool read_setting(const char *p_name, double &r_value) {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		return false;
	}
	SettingCache &c = setting_cache();
	c.lock.lock();
	if (c.version != ps->get_version()) {
		c.entries.clear();
		c.version = ps->get_version();
	}
	for (const SettingCache::Entry &e : c.entries) {
		if (strcmp(e.name.get_data(), p_name) == 0) {
			r_value = e.value;
			const bool present = e.present;
			c.lock.unlock();
			return present;
		}
	}
	c.lock.unlock();
	interaction_reads++;
	SettingCache::Entry e;
	e.name = String(p_name).utf8();
	e.present = ps->has_setting(p_name);
	e.value = e.present ? (double)ps->get_setting(p_name) : 0.0;
	r_value = e.value;
	const bool present = e.present;
	c.lock.lock();
	c.entries.push_back(e);
	c.lock.unlock();
	return present;
}
} // namespace

float interaction_setting(const char *p_name, float p_default) {
	double v = 0.0;
	return read_setting(p_name, v) ? (float)v : p_default;
}

int interaction_setting_int(const char *p_name, int p_default) {
	double v = 0.0;
	return read_setting(p_name, v) ? (int)v : p_default;
}

} // namespace HtmlUI

namespace {
DomRef make_ref(const Dom &p_dom, NodeId p_node) {
	DomRef r;
	if (p_node != INVALID_NODE && p_dom.is_alive(p_node)) {
		r.id = p_node;
		r.generation = p_dom.get(p_node).generation;
	}
	return r;
}
bool ref_alive(const Dom &p_dom, const DomRef &p_ref) {
	return p_ref.id != INVALID_NODE && p_dom.is_alive(p_ref.id, p_ref.generation);
}
} // namespace

double Pointers::now() const {
	if (test_clock) {
		return clock;
	}
	return (double)Time::get_singleton()->get_ticks_usec() / 1000000.0;
}

bool Pointers::is_emulated(const Ref<InputEventMouse> &p_event) {
	return p_event.is_valid() && p_event->get_device() == InputEvent::DEVICE_ID_EMULATION;
}

void Pointers::fill_mouse(const Ref<HtmlEvent> &p_event, const Ref<InputEventMouse> &p_mouse) const {
	if (p_mouse.is_null()) {
		return;
	}
	const bool emulated = is_emulated(p_mouse);
	p_event->pointer_id = emulated ? 2 : 1;
	p_event->is_primary = true;
	static const String TYPE_TOUCH("touch"), TYPE_MOUSE("mouse"); // shared: one event of many needs no text of its own
	p_event->pointer_type = emulated ? TYPE_TOUCH : TYPE_MOUSE;
	float pressure = p_mouse->get_button_mask().is_empty() ? 0.0f : 0.5f;
	Ref<InputEventMouseMotion> mm = p_mouse;
	if (mm.is_valid() && (mm->get_pressure() > 0.0f || mm->get_tilt() != Vector2() || mm->get_pen_inverted())) {
		p_event->pointer_type = "pen";
		pressure = mm->get_pressure();
	}
	Ref<InputEventMouseButton> mb = p_mouse;
	if (mb.is_valid()) {
		pressure = mb->is_pressed() ? 0.5f : 0.0f;
	}
	p_event->pressure = pressure;
}

Pointers::Touch *Pointers::_find(int p_index) {
	for (Touch &t : touches) {
		if (t.index == p_index) {
			return &t;
		}
	}
	return nullptr;
}

NodeId Pointers::_element_at(HtmlView &p_view, const Vector2 &p_pos) const {
	NodeId n = p_view._node_at(p_pos);
	return n != INVALID_NODE ? n : p_view._root_element();
}

uint8_t Pointers::_effective_touch_action(HtmlView &p_view, NodeId p_node) const {
	uint8_t bits = ComputedStyle::TOUCH_ACTION_AUTO;
	for (NodeId n = p_node; n != INVALID_NODE && p_view.dom.is_alive(n) && p_view.dom.get(n).type == NODE_ELEMENT; n = p_view.dom.get(n).parent) {
		const ComputedStyle *st = p_view.style_result.get(p_view.dom, n);
		if (st) {
			bits &= st->touch_action;
		}
	}
	return bits;
}

Ref<HtmlEvent> Pointers::_make(HtmlView &p_view, const char *p_type, NodeId p_target, int p_id, const char *p_pointer_type, const Vector2 &p_pos, float p_pressure, bool p_primary, bool p_bubbles, bool p_cancelable) {
	Ref<HtmlEvent> ev = p_view._new_event(p_type, p_target, p_bubbles, p_cancelable);
	ev->pointer_id = p_id;
	ev->pointer_type = p_pointer_type;
	ev->position = p_pos;
	ev->pressure = p_pressure;
	ev->is_primary = p_primary;
	return ev;
}

void Pointers::_fire_pointer(HtmlView &p_view, const char *p_type, NodeId p_target, int p_id, const Touch *p_touch, bool p_cancelable) {
	if (p_target == INVALID_NODE || !p_view.dom.is_alive(p_target)) {
		return;
	}
	if (!p_view._event_wanted(StringName(p_type))) {
		return; // nothing listens, and a touch pointer event has no default action to prevent (task 721)
	}
	const bool up = strcmp(p_type, "pointerup") == 0 || strcmp(p_type, "pointercancel") == 0;
	Ref<HtmlEvent> ev = _make(p_view, p_type, p_target, p_id, "touch", p_touch ? p_touch->pos : Vector2(), up ? 0.0f : 0.5f, p_touch ? p_touch->primary : true, true, p_cancelable);
	ev->buttons = up ? 0 : 1;
	ev->button = 0;
	p_view.dispatch_event(ev, p_target);
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointer capture (Pointer Events section 8)

void Pointers::set_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id) {
	ERR_FAIL_COND(p_node == INVALID_NODE || !p_view.dom.is_alive(p_node));
	ERR_FAIL_COND_MSG(!active.has(p_pointer_id), vformat("set_pointer_capture(%d): that pointer has no button or finger down.", p_pointer_id));
	requested[p_pointer_id] = make_ref(p_view.dom, p_node);
	p_view._rouse();
}

void Pointers::release_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id) {
	HashMap<int, DomRef>::Iterator req = requested.find(p_pointer_id);
	if (req && req->value.id == p_node) {
		requested.erase(p_pointer_id);
	}
	HashMap<int, DomRef>::Iterator cur = captured.find(p_pointer_id);
	if (cur && cur->value.id == p_node) {
		_release_now(p_view, p_pointer_id);
	}
}

bool Pointers::has_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id) const {
	HashMap<int, DomRef>::ConstIterator req = requested.find(p_pointer_id);
	if (req) {
		return req->value.id == p_node;
	}
	HashMap<int, DomRef>::ConstIterator cur = captured.find(p_pointer_id);
	return cur && cur->value.id == p_node && ref_alive(p_view.dom, cur->value);
}

void Pointers::_announce_capture(HtmlView &p_view, int p_id) {
	HashMap<int, DomRef>::Iterator req = requested.find(p_id);
	if (!req) {
		return;
	}
	const DomRef want = req->value;
	requested.erase(p_id);
	HashMap<int, DomRef>::Iterator cur = captured.find(p_id);
	if (cur && cur->value.id == want.id && cur->value.generation == want.generation) {
		return;
	}
	if (cur) {
		_release_now(p_view, p_id);
	}
	if (!ref_alive(p_view.dom, want)) {
		return;
	}
	captured[p_id] = want;
	if (p_view._event_wanted(SNAME("gotpointercapture"))) {
		Ref<HtmlEvent> ev = _make(p_view, "gotpointercapture", want.id, p_id, p_id == 1 ? "mouse" : "touch", Vector2(), 0.0f, true, true, false);
		p_view.dispatch_event(ev, want.id);
	}
}

void Pointers::_release_now(HtmlView &p_view, int p_id) {
	HashMap<int, DomRef>::Iterator cur = captured.find(p_id);
	if (!cur) {
		return;
	}
	const DomRef was = cur->value;
	captured.erase(p_id);
	if (ref_alive(p_view.dom, was) && p_view._event_wanted(SNAME("lostpointercapture"))) {
		Ref<HtmlEvent> ev = _make(p_view, "lostpointercapture", was.id, p_id, p_id == 1 ? "mouse" : "touch", Vector2(), 0.0f, true, true, false);
		p_view.dispatch_event(ev, was.id);
	}
}

NodeId Pointers::retarget(HtmlView &p_view, int p_pointer_id, NodeId p_hit) {
	HashMap<int, DomRef>::Iterator cur = captured.find(p_pointer_id);
	if (cur && ref_alive(p_view.dom, cur->value)) {
		return cur->value.id;
	}
	return p_hit;
}

void Pointers::mouse_pressed() {
	active.insert(1);
}

void Pointers::mouse_down(HtmlView &p_view) {
	_announce_capture(p_view, 1);
}

void Pointers::mouse_up(HtmlView &p_view, bool p_last_button) {
	_announce_capture(p_view, 1);
	if (p_last_button) {
		_release_now(p_view, 1);
		active.erase(1);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Touches

uint8_t Pointers::touch_event(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	Ref<InputEventScreenTouch> t = p_event;
	Ref<InputEventScreenDrag> d = p_event;
	const uint8_t pan_bits = ComputedStyle::TOUCH_PAN_X | ComputedStyle::TOUCH_PAN_Y;

	if (t.is_valid() && t->is_pressed()) {
		p_view.update_now();
		const int index = t->get_index();
		if (Touch *stale = _find(index)) {
			_release_now(p_view, 2 + index);
			active.erase(2 + index);
			const int at = (int)(stale - touches.ptr());
			touches.remove_at(at);
		}
		const Vector2 pos = t->get_position();
		const NodeId node = _element_at(p_view, pos);
		Touch tr;
		tr.index = index;
		tr.start = tr.pos = pos;
		tr.start_time = now();
		tr.down = make_ref(p_view.dom, node);
		tr.target = tr.down;
		tr.touch_action = _effective_touch_action(p_view, node);
		tr.primary = touches.is_empty();
		tr.mouse_emulated = Input::get_singleton() && Input::get_singleton()->is_emulating_mouse_from_touch();
		touches.push_back(tr);
		const int id = 2 + index;
		active.insert(id);
		if (tr.primary) {
			p_view.keyboard_modality = false;
		}
		// A drag by touch owns the fingers: a second one does not scroll, pinch or tap while it goes on (the drag keeps its own).
		tr.ignored = !touches.is_empty() && p_view.rare.is_made() && p_view.rare->drag_drop.is_active() && p_view.rare->drag_drop.get_kind() == DragDrop::KIND_TOUCH;
		_fire_pointer(p_view, "pointerdown", node, id, &tr, true);
		// Touches are captured by the element they land on until they lift (Pointer Events: implicit capture).
		if (requested.find(id)) {
			_announce_capture(p_view, id);
		} else if (ref_alive(p_view.dom, tr.down)) {
			requested[id] = tr.down;
			_announce_capture(p_view, id);
		}
		if (tr.ignored) {
			return 0;
		}
		if (touches.size() == 1) {
			if (p_view.rare.is_made() || DragDrop::draggable_for(p_view, node) != INVALID_NODE) { // (no drag state for a view that never had a draggable element touched)
				p_view.rare.make().drag_drop.touch_down(p_view, node, index, pos, tr.touch_action);
			}
		} else if (touches.size() == 2) {
			// A second finger turns the touches into a pinch and rotate gesture: nothing else is pending.
			for (Touch &other : touches) {
				other.moved = true;
				other.long_press_done = true;
			}
			if (p_view.rare.is_made()) {
				p_view.rare->drag_drop.touch_up(p_view, touches[0].index, touches[0].pos, true);
			}
			pinch_started = false;
			const Vector2 a = touches[0].pos, b = touches[1].pos;
			pinch_center = (a + b) * 0.5f;
			pinch_d0 = MAX(1.0f, a.distance_to(b));
			pinch_a_prev = (b - a).angle();
			pinch_scale = pinch_reported = 1.0f;
			rotate_total = rotate_reported = 0.0f;
			pinch_moving = rotate_moving = false;
			pinch_suppressed = false;
			gesture_target = make_ref(p_view.dom, _element_at(p_view, pinch_center));
			if (ref_alive(p_view.dom, gesture_target)) {
				pinch_started = true;
				Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-gesturestart", gesture_target.id, pinch_center, 2);
				pinch_suppressed = ev.is_valid() && ev->default_prevented;
			}
			tap_valid = false;
		}
		const Touch *now_tr = _find(index);
		return (pinch_started || !now_tr) ? 0 : (now_tr->touch_action & pan_bits);
	}

	if (t.is_valid()) { // released or cancelled
		const int index = t->get_index();
		Touch *tr = _find(index);
		if (!tr) {
			return pan_bits;
		}
		const int id = 2 + index;
		tr->pos = t->get_position();
		const Touch copy = *tr;
		const bool cancel = t->is_canceled();
		const bool drag_took = p_view.rare.is_made() && p_view.rare->drag_drop.touch_up(p_view, index, copy.pos, cancel);
		const NodeId target = retarget(p_view, id, ref_alive(p_view.dom, copy.down) ? copy.down.id : INVALID_NODE);
		if (!copy.cancelled && !drag_took) {
			_fire_pointer(p_view, cancel ? "pointercancel" : "pointerup", target, id, &copy, !cancel);
		}
		_announce_capture(p_view, id);
		_release_now(p_view, id);
		active.erase(id);
		if (!cancel && !drag_took && !copy.ignored) {
			_touch_released_gestures(p_view, copy, copy.pos);
			_tap_as_mouse(p_view, copy);
		}
		Touch *after = _find(index);
		if (after) {
			touches.remove_at((int)(after - touches.ptr()));
		}
		if (pinch_started && touches.size() < 2) {
			_end_pinch(p_view);
		}
		return 0;
	}

	if (d.is_valid()) {
		const int index = d->get_index();
		Touch *tr = _find(index);
		if (!tr) {
			return pan_bits;
		}
		const int id = 2 + index;
		tr->pos = d->get_position();
		if (!tr->moved && tr->pos.distance_to(tr->start) > interaction_setting("html_ui/gestures/touch_slop", 8.0f)) {
			tr->moved = true;
		}
		const Vector2 pos = tr->pos;
		if (p_view.rare.is_made() && p_view.rare->drag_drop.touch_move(p_view, index, pos)) {
			tr = _find(index);
			return 0; // a drag holds this touch
		}
		if (tr->ignored) {
			return 0;
		}
		tr = _find(index);
		if (!tr) {
			return 0;
		}
		if (!tr->cancelled) {
			const NodeId target = retarget(p_view, id, ref_alive(p_view.dom, tr->down) ? tr->down.id : INVALID_NODE);
			_fire_pointer(p_view, "pointermove", target, id, tr, true);
			tr = _find(index);
			if (!tr) {
				return 0;
			}
			_announce_capture(p_view, id);
		}
		if (pinch_started) {
			_update_pinch(p_view);
			return 0;
		}
		return tr->touch_action & pan_bits;
	}
	return pan_bits;
}

Vector2 Pointers::scroll_movement(HtmlView &p_view, int p_index, const Vector2 &p_relative, uint8_t p_allowed) {
	Touch *tr = _find(p_index);
	Vector2 r = p_relative;
	if (!(p_allowed & ComputedStyle::TOUCH_PAN_X)) {
		r.x = 0.0f;
	}
	if (!(p_allowed & ComputedStyle::TOUCH_PAN_Y)) {
		r.y = 0.0f;
	}
	if (!tr || tr->scroll_started) {
		return r;
	}
	tr->scroll_pending += r;
	if (tr->scroll_pending.length() < interaction_setting("html_ui/gestures/touch_slop", 8.0f)) {
		return Vector2();
	}
	r = tr->scroll_pending;
	tr->scroll_pending = Vector2();
	return r;
}

void Pointers::scroll_started(HtmlView &p_view, int p_index) {
	Touch *tr = _find(p_index);
	if (!tr || tr->scroll_started) {
		return;
	}
	tr->scroll_started = true;
	tr->moved = true;
	if (!tr->cancelled) {
		// The view takes the touch to scroll: the page gets pointercancel (Pointer Events section 9).
		tr->cancelled = true;
		const int id = 2 + p_index;
		const Touch copy = *tr;
		_fire_pointer(p_view, "pointercancel", retarget(p_view, id, ref_alive(p_view.dom, copy.down) ? copy.down.id : INVALID_NODE), id, &copy, false);
		_release_now(p_view, id);
		active.erase(id);
	}
	if (p_view.rare.is_made()) {
		p_view.rare->drag_drop.touch_up(p_view, p_index, tr->pos, true);
	}
}

void Pointers::cancel_pointer(HtmlView &p_view, int p_id) {
	if (p_id == 1) {
		if (!active.has(1)) {
			return;
		}
		HashMap<int, DomRef>::Iterator cur = captured.find(1);
		NodeId target = cur && ref_alive(p_view.dom, cur->value) ? cur->value.id : p_view._node_at(p_view.last_mouse_pos);
		if (target == INVALID_NODE) {
			target = p_view._root_element();
		}
		if (target != INVALID_NODE) {
			Ref<HtmlEvent> ev = _make(p_view, "pointercancel", target, 1, "mouse", p_view.last_mouse_pos, 0.0f, true, true, false);
			p_view.dispatch_event(ev, target);
		}
		_release_now(p_view, 1);
		active.erase(1);
		return;
	}
	Touch *tr = _find(p_id - 2);
	if (!tr || tr->cancelled) {
		return;
	}
	tr->cancelled = true;
	const Touch copy = *tr;
	_fire_pointer(p_view, "pointercancel", retarget(p_view, p_id, ref_alive(p_view.dom, copy.down) ? copy.down.id : INVALID_NODE), p_id, &copy, false);
	_release_now(p_view, p_id);
	active.erase(p_id);
}

void Pointers::tick(HtmlView &p_view, double p_delta) {
	if (!requested.is_empty()) {
		LocalVector<int> ids;
		for (const KeyValue<int, DomRef> &kv : requested) {
			ids.push_back(kv.key);
		}
		for (int id : ids) {
			_announce_capture(p_view, id);
		}
	}
	if (touches.is_empty() && !magnify_started) {
		return; // no gesture is under way
	}
	const double t = now();
	if (touches.size() == 1) {
		Touch &tr = touches[0];
		if (!tr.moved && !tr.long_press_done && !tr.cancelled && t - tr.start_time >= interaction_setting("html_ui/gestures/long_press_time", 500.0f) / 1000.0) {
			tr.long_press_done = true;
			_long_press(p_view, tr);
		}
	}
	if (magnify_started && t - magnify_last > 0.3) {
		magnify_started = false;
		if (!magnify_suppressed) {
			Ref<HtmlEvent> ev = _fire_gesture(p_view, "-godot-gestureend", gesture_target.id, magnify_pos, 0, false);
			if (ev.is_valid()) {
				ev->scale = magnify_scale;
			}
		}
	}
}

void Pointers::clear() {
	captured.clear();
	requested.clear();
	active.clear();
	touches.clear();
	pinch_started = false;
	magnify_started = false;
	tap_valid = false;
}

void Pointers::node_removed(HtmlView &p_view, NodeId p_node) {
	LocalVector<int> drop;
	for (const KeyValue<int, DomRef> &kv : captured) {
		if (kv.value.id == p_node) {
			drop.push_back(kv.key);
		}
	}
	for (int id : drop) {
		captured.erase(id); // the element is going: no lostpointercapture to a dead element
	}
	drop.clear();
	for (const KeyValue<int, DomRef> &kv : requested) {
		if (kv.value.id == p_node) {
			drop.push_back(kv.key);
		}
	}
	for (int id : drop) {
		requested.erase(id);
	}
	if (gesture_target.id == p_node) {
		gesture_target = DomRef();
	}
}
