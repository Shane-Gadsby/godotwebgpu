/**************************************************************************/
/*  html_view_drag.cpp                                                    */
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

// HtmlView, part six: drag and drop. HTML Standard section 6.11 (the processing model: dragstart, drag, dragenter, dragover,
// dragleave, drop, dragend), for a mouse, a touch, the keyboard and a gamepad, with Godot's own drag and drop where the
// pointer leaves the page.

#include "html_view.h"

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "scene/2d/drop_zone_2d.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_enums.h"

using namespace HtmlUI;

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
bool joy_accept(const Ref<InputEvent> &p_event) {
	Ref<InputEventJoypadButton> jb = p_event;
	return jb.is_valid() && jb->is_pressed() && jb->get_button_index() == JoyButton::A;
}
// The face button a pad cancels a carried drag with: ui_cancel has no pad button in Godot's default map, so B is read directly, as
// the popovers and pickers do.
bool joy_cancel(const Ref<InputEvent> &p_event) {
	Ref<InputEventJoypadButton> jb = p_event;
	return jb.is_valid() && jb->is_pressed() && !jb->is_echo() && jb->get_button_index() == JoyButton::B;
}
// The action that picks an element up: `ui_html_pick_up` when the project defines it, otherwise ui_accept (and the bottom
// face button of a pad).
bool is_pick_up(const Ref<InputEvent> &p_event) {
	if (!p_event->is_pressed() || p_event->is_echo()) {
		return false;
	}
	if (InputMap::get_singleton() && InputMap::get_singleton()->has_action("ui_html_pick_up")) {
		return p_event->is_action_pressed("ui_html_pick_up");
	}
	return p_event->is_action_pressed("ui_accept") || joy_accept(p_event);
}
bool is_put_down(const Ref<InputEvent> &p_event) {
	if (is_pick_up(p_event)) {
		return true;
	}
	return p_event->is_pressed() && !p_event->is_echo() && (p_event->is_action_pressed("ui_accept") || joy_accept(p_event));
}
} // namespace

bool DragDrop::is_pick_up_input(const Ref<InputEvent> &p_event) {
	if (Object::cast_to<InputEventMouse>(p_event.ptr()) || Object::cast_to<InputEventScreenTouch>(p_event.ptr()) || Object::cast_to<InputEventScreenDrag>(p_event.ptr()) || !InputMap::get_singleton()) {
		return false; // (the ones nav_input() leaves alone)
	}
	return is_pick_up(p_event);
}

DragDrop::~DragDrop() {
	if (ghost_image) {
		ghost_image->painter.clear();
		memdelete(ghost_image);
	}
}

NodeId DragDrop::draggable_for(HtmlView &p_view, NodeId p_node) {
	static const AttrName draggable("draggable");
	for (NodeId n = p_node; n != INVALID_NODE && p_view.dom.is_alive(n) && p_view.dom.get(n).type == NODE_ELEMENT; n = p_view.dom.get(n).parent) {
		const String *a = p_view.dom.get_attribute(n, draggable);
		if (a && a->strip_edges().to_lower() == "true") {
			return n;
		}
	}
	return INVALID_NODE;
}

// The element itself, else the draggable it sits in, else the first draggable inside it.
NodeId DragDrop::pickable_for(HtmlView &p_view, NodeId p_node) {
	NodeId d = draggable_for(p_view, p_node);
	if (d == INVALID_NODE) {
		static const AttrName draggable("draggable");
		for (NodeId n = p_view.dom.next_in_tree_order(p_node, p_node); n != INVALID_NODE; n = p_view.dom.next_in_tree_order(n, p_node)) {
			const String *a = p_view.dom.get_attribute(n, draggable);
			if (a && a->strip_edges().to_lower() == "true") {
				d = n;
				break;
			}
		}
	}
	return d;
}

NodeId DragDrop::_hit(HtmlView &p_view, const Vector2 &p_pos) const {
	const NodeId n = p_view._node_at(p_pos);
	return n != INVALID_NODE ? n : p_view._root_element();
}

void DragDrop::_read_modifiers(const Ref<InputEvent> &p_event) {
	Ref<InputEventWithModifiers> m = p_event;
	if (m.is_valid()) {
		shift = m->is_shift_pressed();
		ctrl = m->is_ctrl_pressed();
		alt = m->is_alt_pressed();
		meta = m->is_meta_pressed();
	}
	Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_valid()) {
		buttons = (int)mouse->get_button_mask();
	}
}

Ref<HtmlEvent> DragDrop::_fire(HtmlView &p_view, const char *p_type, NodeId p_target, NodeId p_related, bool p_cancelable, const Vector2 &p_pos) {
	if (p_target == INVALID_NODE || !p_view.dom.is_alive(p_target)) {
		return Ref<HtmlEvent>();
	}
	// What dropEffect reads in each event (Chrome): none in dragstart, drag and dragleave, the default for the allowed effects (and
	// the held keys) in dragenter, which dragover then starts from; drop and dragend read what the last dragover left.
	if (transfer.is_valid()) {
		const String t = p_type;
		if (t == "dragstart" || t == "drag" || t == "dragleave") {
			transfer->set_drop_effect("none");
		} else if (t == "dragenter") {
			transfer->set_drop_effect(HtmlDataTransfer::default_drop_effect(transfer->get_effect_allowed(), ctrl, shift, alt));
		}
	}
	Ref<HtmlEvent> ev = p_view._new_event(p_type, p_target, true, p_cancelable);
	ev->position = p_pos;
	ev->data_transfer = transfer;
	ev->buttons = buttons;
	ev->shift_key = shift;
	ev->ctrl_key = ctrl;
	ev->alt_key = alt;
	ev->meta_key = meta;
	switch (kind) {
		case KIND_MOUSE:
			ev->pointer_id = 1;
			ev->pointer_type = "mouse";
			break;
		case KIND_TOUCH:
			ev->pointer_id = 2 + touch_index;
			ev->pointer_type = "touch";
			break;
		case KIND_KEYBOARD:
			ev->pointer_id = 0;
			ev->pointer_type = "keyboard";
			break;
	}
	if (p_related != INVALID_NODE && p_view.dom.is_alive(p_related)) {
		ev->related_target = p_related;
		ev->related_target_generation = p_view.dom.get(p_related).generation;
	}
	p_view.dispatch_event(ev, p_target);
	return ev;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pending: a press on a draggable element

bool DragDrop::_start_pending(HtmlView &p_view, NodeId p_node, Kind p_kind, const Vector2 &p_pos, int p_touch_index, bool p_needs_hold) {
	if (phase == PHASE_ACTIVE) {
		return false;
	}
	phase = PHASE_IDLE;
	if (p_node == INVALID_NODE || p_view._is_text_input(p_node)) {
		return false;
	}
	const NodeId d = draggable_for(p_view, p_node);
	if (d == INVALID_NODE) {
		return false;
	}
	source = make_ref(p_view.dom, d);
	press_pos = pos = p_pos;
	kind = p_kind;
	touch_index = p_touch_index;
	needs_hold = p_needs_hold;
	phase = PHASE_PENDING;
	return true;
}

void DragDrop::mouse_press(HtmlView &p_view, NodeId p_node, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT || Pointers::is_emulated(p_event)) {
		return;
	}
	_read_modifiers(p_event);
	_start_pending(p_view, p_node, KIND_MOUSE, p_event->get_position(), -1, false);
}

void DragDrop::touch_down(HtmlView &p_view, NodeId p_node, int p_index, const Vector2 &p_pos, uint8_t p_touch_action) {
	// touch-action: none hands the touch to the page, so it may drag at once; otherwise the element is picked up by a long
	// press and a plain swipe scrolls.
	const bool hold = (p_touch_action & (ComputedStyle::TOUCH_PAN_X | ComputedStyle::TOUCH_PAN_Y)) != 0;
	_start_pending(p_view, p_node, KIND_TOUCH, p_pos, p_index, hold);
}

bool DragDrop::touch_hold(HtmlView &p_view, int p_index) {
	if (phase != PHASE_PENDING || kind != KIND_TOUCH || touch_index != p_index || !needs_hold) {
		return false;
	}
	return _begin(p_view, source.id, KIND_TOUCH, pos);
}

bool DragDrop::touch_move(HtmlView &p_view, int p_index, const Vector2 &p_pos) {
	if (kind != KIND_TOUCH || touch_index != p_index) {
		return false;
	}
	if (phase == PHASE_PENDING) {
		pos = p_pos;
		const float dist = p_pos.distance_to(press_pos);
		if (needs_hold) {
			if (dist > interaction_setting("html_ui/gestures/touch_slop", 8.0f)) {
				phase = PHASE_IDLE; // it moved before the hold: a scroll, not a drag
			}
			return false;
		}
		if (dist >= interaction_setting("html_ui/drag/threshold", 5.0f)) {
			return _begin(p_view, source.id, KIND_TOUCH, p_pos);
		}
		return true; // touch-action: none, below the threshold: still the page's
	}
	if (phase == PHASE_ACTIVE) {
		if (!native) {
			if (!Rect2(Vector2(), p_view.get_size()).has_point(p_pos) && p_view.is_inside_tree()) {
				pos = p_pos;
				_to_native(p_view); // pushes its first motion
			} else {
				_step(p_view, p_pos);
			}
		} else {
			pos = p_pos;
			_push_mouse(p_view, p_pos, 0);
		}
		return true;
	}
	return false;
}

bool DragDrop::touch_up(HtmlView &p_view, int p_index, const Vector2 &p_pos, bool p_cancelled) {
	if (kind != KIND_TOUCH || touch_index != p_index) {
		return false;
	}
	if (phase == PHASE_PENDING) {
		phase = PHASE_IDLE;
		return false;
	}
	if (phase != PHASE_ACTIVE) {
		return false;
	}
	if (native) {
		// The Viewport finishes it with the mouse release: Godot's, when it makes mouse events from touches, else ours.
		if (!p_cancelled) {
			_push_mouse(p_view, p_pos, 1);
		} else if (p_view.is_inside_tree()) {
			p_view.get_viewport()->gui_cancel_drag();
		}
		return true;
	}
	if (!p_cancelled && p_pos != pos) {
		_step(p_view, p_pos);
	}
	_finish(p_view, !p_cancelled, p_pos);
	return true;
}

bool DragDrop::_emulating_mouse() {
	return Input::get_singleton() && Input::get_singleton()->is_emulating_mouse_from_touch();
}

// Godot's drag and drop is driven by the mouse, and a touch has none unless the project asks Godot to make one
// (input_devices/pointing/emulate_mouse_from_touch). Without it the touch hands the Viewport the mouse events it would have made:
// p_what 0 is the finger moving, 1 it lifting. They carry the emulation device id, so the page ignores them as it does Godot's own.
// The position is already the Viewport's own (the view's canvas transform): pushed as local, or a stretched window undoes its stretch
// twice and the drop lands short of the Control under the finger.
void DragDrop::_push_mouse(HtmlView &p_view, const Vector2 &p_pos, int p_what) {
	if (_emulating_mouse() || !p_view.is_inside_tree()) {
		return;
	}
	const Vector2 at = p_view.get_global_transform_with_canvas().xform(p_pos);
	if (p_what == 0) {
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_device(InputEvent::DEVICE_ID_EMULATION);
		mm->set_position(at);
		mm->set_global_position(at);
		mm->set_relative(at - last_pushed);
		mm->set_button_mask(MouseButtonMask::LEFT);
		last_pushed = at;
		p_view.get_viewport()->push_input(mm, true);
	} else {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_device(InputEvent::DEVICE_ID_EMULATION);
		mb->set_position(at);
		mb->set_global_position(at);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(false);
		mb->set_button_mask(MouseButtonMask::NONE);
		p_view.get_viewport()->push_input(mb, true);
	}
}

bool DragDrop::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	const bool emulated = Pointers::is_emulated(p_event);
	_read_modifiers(p_event);
	if (phase == PHASE_PENDING && kind == KIND_MOUSE) {
		if (emulated) {
			return false;
		}
		if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			phase = PHASE_IDLE; // the release went elsewhere
			return false;
		}
		if (p_event->get_position().distance_to(press_pos) >= interaction_setting("html_ui/drag/threshold", 5.0f)) {
			return _begin(p_view, source.id, KIND_MOUSE, p_event->get_position());
		}
		return false;
	}
	if (phase != PHASE_ACTIVE) {
		return false;
	}
	if (kind == KIND_TOUCH) {
		return true; // the touch drives it; the mouse Godot made from the touch is swallowed
	}
	if (kind == KIND_MOUSE && !emulated) {
		if (native) {
			return false;
		}
		const Vector2 p = p_event->get_position();
		if (!Rect2(Vector2(), p_view.get_size()).has_point(p) && p_view.is_inside_tree()) {
			pos = p;
			_to_native(p_view);
		} else {
			_step(p_view, p);
		}
		return true;
	}
	return false;
}

bool DragDrop::mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	const bool emulated = Pointers::is_emulated(p_event);
	if (phase == PHASE_PENDING && kind == KIND_MOUSE && !emulated) {
		phase = PHASE_IDLE;
		return false;
	}
	if (phase != PHASE_ACTIVE) {
		return false;
	}
	if (kind == KIND_TOUCH) {
		return emulated;
	}
	if (kind == KIND_MOUSE && !emulated && !native) {
		_read_modifiers(p_event);
		_finish(p_view, true, p_event->get_position());
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Starting a drag

bool DragDrop::_begin(HtmlView &p_view, NodeId p_source, Kind p_kind, const Vector2 &p_pos) {
	if (p_source == INVALID_NODE || !p_view.dom.is_alive(p_source)) {
		phase = PHASE_IDLE;
		return false;
	}
	kind = p_kind;
	source = make_ref(p_view.dom, p_source);
	pos = p_pos;
	canvas_pos = p_view.get_global_transform().xform(p_pos);
	accepting = false;
	native = foreign = dropped_here = finishing = only_over = false;
	over = accepted = DomRef();
	since_over = 0.0;
	transfer.instantiate();
	transfer->set_source(p_view.get_instance_id(), p_source, source.generation);
	phase = PHASE_ACTIVE;
	fresh = true;

	Ref<HtmlEvent> start = _fire(p_view, "dragstart", p_source, INVALID_NODE, true, p_pos);
	if (start.is_null() || start->default_prevented || phase != PHASE_ACTIVE || !p_view.dom.is_alive(p_source)) {
		if (phase == PHASE_ACTIVE) {
			phase = PHASE_IDLE;
			transfer.unref();
			source = DomRef();
		}
		return false;
	}
	// The pointer is the drag's from here on: the page gets pointercancel and no more mouse or pointer events.
	if (kind == KIND_MOUSE) {
		p_view.pointers.cancel_pointer(p_view, 1);
	} else if (kind == KIND_TOUCH) {
		p_view.pointers.cancel_pointer(p_view, 2 + touch_index);
	}
	if (p_view._alive(p_view.active_chain)) {
		p_view._set_active_chain(p_view.active_chain.id, false);
	}
	for (int i = 0; i < 3; i++) {
		p_view.pressed_target[i] = HtmlView::NodeRef();
	}
	p_view.dom.set_state(p_source, STATE_DRAGGING, true);
	p_view._ui_sound(ComputedStyle::SOUND_DRAG, p_source);
	p_view.queue_update();

	Vector2 grab;
	if (kind == KIND_KEYBOARD) {
		grab = p_view._visual_rect_of(p_source, true).size * 0.5f;
	} else {
		grab = p_pos - p_view._visual_rect_of(p_source, true).position;
	}
	_build_ghost(p_view, p_source, grab);
#ifndef PHYSICS_2D_DISABLED
	DropZone2D::page_drag_started(&p_view, transfer); // While the drag is on the page the viewport has nothing to tell them.
#endif

	if (kind == KIND_KEYBOARD) {
		_fire(p_view, "drag", p_source, INVALID_NODE, true, p_pos);
		if (phase == PHASE_ACTIVE) {
			_set_target(p_view, p_source, p_pos);
		}
		if (phase == PHASE_ACTIVE) {
			_dragover(p_view, p_pos);
		}
	} else {
		_step(p_view, p_pos);
		// A browser sends dragEnter and then dragOver as a drag arrives: the first target gets both at once.
		if (phase == PHASE_ACTIVE && only_over) {
			_dragover(p_view, p_pos);
		}
	}
	return phase == PHASE_ACTIVE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Moving: drag, dragenter, dragover, dragleave

// One pointer update, as Chrome's EventHandler::UpdateDragAndDrop does it: `drag` on the source first, then, when the element under
// the pointer changed, dragenter on the new one and dragleave on the old (and nothing more: dragover waits for the next update,
// which is a bare dragover with no `drag`), else dragover on the element it is still over.
void DragDrop::_step(HtmlView &p_view, const Vector2 &p_pos) {
	if (phase != PHASE_ACTIVE) {
		return;
	}
	pos = p_pos;
	canvas_pos = p_view.get_global_transform().xform(p_pos);
	_move_ghost(p_view);
	since_over = 0.0;
	if (!foreign && !only_over) {
		_fire(p_view, "drag", source.id, INVALID_NODE, true, p_pos);
		if (phase != PHASE_ACTIVE) {
			return;
		}
	}
	const NodeId hit = _hit(p_view, p_pos);
	if (ref_alive(p_view.dom, over) && over.id == hit) {
		only_over = false;
		_dragover(p_view, p_pos);
		return;
	}
	only_over = true;
	_set_target(p_view, hit, p_pos);
}

void DragDrop::_set_target(HtmlView &p_view, NodeId p_hit, const Vector2 &p_pos) {
	const bool had = ref_alive(p_view.dom, over);
	if (had && over.id == p_hit) {
		return;
	}
	const NodeId prev = had ? over.id : INVALID_NODE;
	over = make_ref(p_view.dom, p_hit);
	if (p_hit != INVALID_NODE) {
		// dragenter first, then dragleave on the element that was current (the processing model's order).
		_fire(p_view, "dragenter", p_hit, prev, true, p_pos);
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	if (prev != INVALID_NODE && p_view.dom.is_alive(prev)) {
		_fire(p_view, "dragleave", prev, p_hit, false, p_pos);
	}
	if (phase == PHASE_ACTIVE) {
		_set_accepted(p_view, INVALID_NODE, false);
	}
}

void DragDrop::_set_accepted(HtmlView &p_view, NodeId p_node, bool p_accepting) {
	if (ref_alive(p_view.dom, accepted) && accepted.id != p_node) {
		p_view.dom.set_state(accepted.id, STATE_DROP_TARGET, false);
	}
	accepted = make_ref(p_view.dom, p_node);
	if (accepted.id != INVALID_NODE) {
		p_view.dom.set_state(accepted.id, STATE_DROP_TARGET, true);
	}
	accepting = p_accepting;
}

void DragDrop::_dragover(HtmlView &p_view, const Vector2 &p_pos) {
	only_over = false;
	if (!ref_alive(p_view.dom, over)) {
		_set_accepted(p_view, INVALID_NODE, false);
		return;
	}
	// Each dragover starts from the effect the allowed ones and the modifier keys give; a listener may change it.
	transfer->set_drop_effect(HtmlDataTransfer::default_drop_effect(transfer->get_effect_allowed(), ctrl, shift, alt));
	Ref<HtmlEvent> ev = _fire(p_view, "dragover", over.id, INVALID_NODE, true, p_pos);
	if (phase != PHASE_ACTIVE || ev.is_null()) {
		return;
	}
	const bool ok = ev->default_prevented && HtmlDataTransfer::effect_permits(transfer->get_effect_allowed(), transfer->get_drop_effect());
	NodeId acc = INVALID_NODE;
	if (ok) {
		acc = ev->canceled_at;
		if (acc == INVALID_NODE || !p_view.dom.is_alive(acc)) {
			acc = over.id;
		}
	}
	_set_accepted(p_view, acc, ok);
}

// ---------------------------------------------------------------------------------------------------------------------
// Ending: drop and dragend

// The end of an in-page drag. A release is one more update at the pointer (a `drag` and a dragover, which decides whether the
// drop is accepted), then drop on the element that accepted it. Anything else (a refused drop, a cancel) is `drag` and dragleave on
// the element it was over (Chrome's CancelDragAndDrop). dragend comes last, and its dropEffect is the operation the drag ended with:
// what the last dragover chose when a drop was accepted, none otherwise. A drop need not be cancelled for that, only dragover.
void DragDrop::_finish(HtmlView &p_view, bool p_commit, const Vector2 &p_pos) {
	if (phase != PHASE_ACTIVE || finishing) {
		return;
	}
	finishing = true;
	pos = p_pos;
	if (p_commit && kind != KIND_KEYBOARD) {
		// The keyboard's target is the one it moved to, not what lies under a pointer.
		_step(p_view, p_pos);
		if (phase == PHASE_ACTIVE && only_over) {
			_dragover(p_view, p_pos);
		}
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	const bool do_drop = p_commit && accepting && ref_alive(p_view.dom, over);
	if (do_drop) {
		_note_landing(p_view);
		_fire(p_view, "drop", over.id, INVALID_NODE, true, p_pos);
		p_view._ui_sound(ComputedStyle::SOUND_DROP, over.id);
	} else {
		if (ref_alive(p_view.dom, over)) {
			if (!foreign && ref_alive(p_view.dom, source)) {
				_fire(p_view, "drag", source.id, INVALID_NODE, true, p_pos);
			}
			if (ref_alive(p_view.dom, over)) {
				_fire(p_view, "dragleave", over.id, INVALID_NODE, false, p_pos);
			}
		}
		if (transfer.is_valid()) {
			transfer->set_drop_effect("none");
		}
	}
	if (!foreign && ref_alive(p_view.dom, source)) {
		_fire(p_view, "dragend", source.id, INVALID_NODE, false, p_pos);
	}
	_reset(p_view);
}

void DragDrop::_reset(HtmlView &p_view) {
	if (ref_alive(p_view.dom, source)) {
		p_view.dom.set_state(source.id, STATE_DRAGGING, false);
	}
	if (phase == PHASE_ACTIVE && !foreign) {
		_start_glide(p_view);
	}
	if (ref_alive(p_view.dom, accepted)) {
		p_view.dom.set_state(accepted.id, STATE_DROP_TARGET, false);
	}
	_free_ghost(p_view);
#ifndef PHYSICS_2D_DISABLED
	if (phase == PHASE_ACTIVE && !foreign) {
		DropZone2D::page_drag_ended(&p_view);
	}
#endif
	const Kind was = kind;
	phase = PHASE_IDLE;
	source = over = accepted = DomRef();
	accepting = native = foreign = dropped_here = finishing = only_over = false;
	routed = false;
	external_result = -1;
	pad_repeat_dir = -1;
	ctrl_target = ObjectID();
	transfer.unref();
	touch_index = -1;
	needs_hold = false;
	p_view.queue_update();
	if (was == KIND_MOUSE && p_view.is_inside_tree()) {
		// The pointer is back to hovering.
		const NodeId hovered_now = p_view._node_at(pos);
		p_view._set_hover(hovered_now != INVALID_NODE ? hovered_now : p_view._root_element(), Ref<InputEventMouse>());
	}
}

void DragDrop::cancel(HtmlView &p_view) {
	if (phase == PHASE_PENDING) {
		phase = PHASE_IDLE;
		return;
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	if (native && p_view.is_inside_tree()) {
		p_view.get_viewport()->gui_cancel_drag(); // DRAG_END finishes it
		return;
	}
	_finish(p_view, false, pos);
}

void DragDrop::clear(HtmlView &p_view) {
	for (const Glide &glide : glides) {
		memdelete(glide.picture);
	}
	glides.clear();
	if (ref_alive(p_view.dom, source)) {
		p_view.dom.set_state(source.id, STATE_DRAGGING, false);
	}
	_free_ghost(p_view);
#ifndef PHYSICS_2D_DISABLED
	if (phase == PHASE_ACTIVE && !foreign) {
		DropZone2D::page_drag_ended(&p_view);
	}
#endif
	phase = PHASE_IDLE;
	source = over = accepted = DomRef();
	accepting = native = foreign = dropped_here = finishing = only_over = false;
	routed = false;
	external_result = -1;
	ctrl_target = ObjectID();
	transfer.unref();
}

void DragDrop::node_removed(HtmlView &p_view, NodeId p_node) {
	if (phase == PHASE_IDLE) {
		return;
	}
	if (source.id == p_node) {
		if (phase == PHASE_PENDING) {
			phase = PHASE_IDLE;
		} else if (native) {
			source = DomRef(); // Godot's drag and drop still has the drag; its DRAG_END ends it, with no dragend for a gone element
		} else {
			cancel(p_view);
		}
		return;
	}
	if (over.id == p_node) {
		over = DomRef();
	}
	if (accepted.id == p_node) {
		accepted = DomRef();
		accepting = false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Godot's drag and drop

void DragDrop::_to_native(HtmlView &p_view) {
	if (native || kind == KIND_KEYBOARD || !p_view.is_inside_tree() || phase != PHASE_ACTIVE) {
		return;
	}
	// The pointer left the page: leave the current target and let the Viewport carry the drag over the other Controls. The
	// page stays a drop target through can_drop_data / drop_data, and the source gets its dragend when the Viewport is done.
	if (ref_alive(p_view.dom, over)) {
		_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	over = DomRef();
	_set_accepted(p_view, INVALID_NODE, false);
	native = true;
	p_view.force_drag(Variant(transfer), nullptr);
	last_pushed = p_view.get_global_transform_with_canvas().xform(pos);
	if (kind == KIND_TOUCH) {
		_push_mouse(p_view, pos, 0);
	}
}

bool DragDrop::can_drop(HtmlView &p_view, const Point2 &p_point, const Variant &p_data) {
	if (phase == PHASE_IDLE || phase == PHASE_PENDING) {
		Ref<HtmlDataTransfer> dt = HtmlDataTransfer::from_variant(p_data);
		phase = PHASE_IDLE;
		transfer = dt;
		foreign = true;
		kind = KIND_MOUSE;
		native = false;
		dropped_here = false;
		finishing = false;
		accepting = false;
		over = accepted = DomRef();
		source = DomRef();
		foreign_data = p_data;
		if (Input::get_singleton()) {
			ctrl = Input::get_singleton()->is_key_pressed(Key::CTRL);
			shift = Input::get_singleton()->is_key_pressed(Key::SHIFT);
			alt = Input::get_singleton()->is_key_pressed(Key::ALT);
			meta = Input::get_singleton()->is_key_pressed(Key::META);
		}
		phase = PHASE_ACTIVE;
	} else {
		if (foreign) {
			if (!(foreign_data == p_data)) {
				return false;
			}
		} else {
			Ref<HtmlDataTransfer> own = p_data;
			if (own.is_null() || own != transfer || !native) {
				return false;
			}
		}
	}
	pos = p_point;
	// tick() follows the pointer for a drag of the page's own that the Viewport carries, and knows by canvas_pos that it moved: writing it
	// here would leave the picture and the `drag` events behind while the pointer is over the view.
	if (foreign || kind == KIND_KEYBOARD) {
		canvas_pos = p_view.get_global_transform().xform(p_point);
	}
	_set_target(p_view, _hit(p_view, p_point), p_point);
	if (phase == PHASE_ACTIVE) {
		_dragover(p_view, p_point);
	}
	return phase == PHASE_ACTIVE && accepting;
}

void DragDrop::drop(HtmlView &p_view, const Point2 &p_point, const Variant &p_data) {
	if (phase != PHASE_ACTIVE || !accepting || !ref_alive(p_view.dom, over)) {
		return;
	}
	pos = p_point;
	_note_landing(p_view);
	_fire(p_view, "drop", over.id, INVALID_NODE, true, p_point);
	p_view._ui_sound(ComputedStyle::SOUND_DROP, over.id);
	if (phase != PHASE_ACTIVE) {
		return;
	}
	if (foreign) {
		_reset(p_view);
	} else {
		dropped_here = true; // the Viewport's DRAG_END gives the source its dragend
	}
}

void DragDrop::mouse_exit(HtmlView &p_view) {
	if (phase != PHASE_ACTIVE || !(foreign || native)) {
		return;
	}
	if (ref_alive(p_view.dom, over)) {
		_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	over = DomRef();
	_set_accepted(p_view, INVALID_NODE, false);
}

void DragDrop::notification(HtmlView &p_view, int p_what) {
	if (p_what != Control::NOTIFICATION_DRAG_END || phase != PHASE_ACTIVE || finishing) {
		return;
	}
	if (foreign) {
		if (ref_alive(p_view.dom, over)) {
			_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
		}
		if (phase == PHASE_ACTIVE) {
			_reset(p_view);
		}
		return;
	}
	if (!native) {
		return;
	}
	finishing = true;
	const bool success = external_result >= 0 ? external_result == 1 : (p_view.is_inside_tree() && p_view.get_viewport()->gui_is_drag_successful());
	if (!dropped_here && ref_alive(p_view.dom, over)) {
		_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
	}
	if (success) {
		if (transfer->get_drop_effect() == "none") {
			transfer->set_drop_effect(HtmlDataTransfer::default_drop_effect(transfer->get_effect_allowed(), ctrl, shift, alt));
		}
	} else {
		transfer->set_drop_effect("none");
	}
	if (ref_alive(p_view.dom, source)) {
		_fire(p_view, "dragend", source.id, INVALID_NODE, false, pos);
	}
	_reset(p_view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Each frame

// The D-pad or stick held down while a drag is carried: one more step after a delay, then at a steady rate, until it is let go.
void DragDrop::_pad_repeat(HtmlView &p_view, double p_delta) {
	static const char *actions[4] = { "ui_up", "ui_down", "ui_left", "ui_right" };
	static const int directions[4] = { HtmlView::DIR_UP, HtmlView::DIR_DOWN, HtmlView::DIR_LEFT, HtmlView::DIR_RIGHT };
	if (pad_repeat_dir < 0) {
		return;
	}
	if (!Input::get_singleton() || !Input::get_singleton()->is_action_pressed(actions[pad_repeat_dir])) {
		pad_repeat_dir = -1;
		return;
	}
	pad_repeat_wait -= p_delta;
	if (pad_repeat_wait <= 0.0) {
		pad_repeat_wait += interaction_setting("html_ui/drag/gamepad_repeat_interval", 180.0f) / 1000.0;
		_kbd_navigate(p_view, directions[pad_repeat_dir]);
	}
}

void DragDrop::tick(HtmlView &p_view, double p_delta) {
	if (unlikely(!glides.is_empty())) {
		_step_glides(p_view, p_delta);
	}
	if (phase == PHASE_ACTIVE && !foreign) {
		_swing_ghost(p_view, p_delta);
	}
	if (phase == PHASE_ACTIVE && kind == KIND_KEYBOARD && !foreign) {
		_pad_repeat(p_view, p_delta);
		return;
	}
	if (phase != PHASE_ACTIVE || kind == KIND_KEYBOARD) {
		return;
	}
	if (native) {
		// The Viewport owns the pointer: follow it for the ghost and the drag events.
		if (!p_view.is_inside_tree()) {
			return;
		}
		Viewport *vp = p_view.get_viewport();
		const Vector2 m = vp->get_mouse_position();
		const Vector2 local = p_view.get_global_transform_with_canvas().affine_inverse().xform(m);
		const Vector2 canvas = vp->get_canvas_transform().affine_inverse().xform(m);
		if (canvas != canvas_pos) {
			canvas_pos = canvas;
			pos = local;
			_move_ghost(p_view);
			_fire(p_view, "drag", source.id, INVALID_NODE, true, local);
		}
		return;
	}
	if (foreign) {
		if (!routed && p_view.is_inside_tree() && !Rect2(Vector2(), p_view.get_size()).has_point(p_view.get_local_mouse_position())) {
			mouse_exit(p_view);
			if (phase == PHASE_ACTIVE && !ref_alive(p_view.dom, over)) {
				// Nothing under it any more; the Viewport's DRAG_END or the next can_drop_data ends the session.
			}
			return;
		}
	}
	const bool scrolled = _autoscroll(p_view, p_delta);
	if (phase != PHASE_ACTIVE) {
		return;
	}
	if (fresh) {
		fresh = false; // the frame that started it has nothing to repeat yet
		return;
	}
	since_over += p_delta;
	if (scrolled) {
		// What is under the pointer changed without it moving.
		_set_target(p_view, _hit(p_view, pos), pos);
		if (phase == PHASE_ACTIVE) {
			_dragover(p_view, pos);
		}
		since_over = 0.0;
	} else if (since_over >= 0.35) {
		// The processing model repeats drag and dragover while the pointer rests.
		if (foreign) {
			since_over = 0.0;
			_dragover(p_view, pos);
		} else {
			_step(p_view, pos);
		}
	}
}

// Scrolls the scroll container under the pointer when it is near that container's edge. Returns whether anything moved.
bool DragDrop::_autoscroll(HtmlView &p_view, double p_delta) {
	const float edge = interaction_setting("html_ui/drag/autoscroll_edge", 48.0f);
	const float speed = interaction_setting("html_ui/drag/autoscroll_speed", 700.0f);
	if (edge <= 0.0f || speed <= 0.0f || p_view.layout_tree.boxes.size() < 2) {
		return false;
	}
	if (!Rect2(Vector2(), p_view.get_size()).has_point(pos)) {
		return false;
	}
	const NodeId hit = _hit(p_view, pos);
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(hit);
	BoxId b = it ? it->value : 0;
	for (; b != INVALID_BOX && b < p_view.layout_tree.boxes.size(); b = p_view.layout_tree.boxes[b].parent) {
		const Box &box = p_view.layout_tree.boxes[b];
		Rect2 r;
		bool can_x = false, can_y = false;
		const Vector2 max_scroll = p_view._max_scroll(b);
		if (b == 0) {
			r = Rect2(Vector2(), p_view.get_size());
			const ComputedStyle *root_style = p_view.style_result.viewport_style(p_view.dom);
			can_y = (!root_style || (root_style->specified_overflow_y() != OVERFLOW_HIDDEN && root_style->specified_overflow_y() != OVERFLOW_CLIP)) && max_scroll.y > 0.0f;
			can_x = (!root_style || (root_style->specified_overflow_x() != OVERFLOW_HIDDEN && root_style->specified_overflow_x() != OVERFLOW_CLIP)) && max_scroll.x > 0.0f;
		} else if (box.style && !box.anonymous) {
			r = box.padding_rect();
			r.position -= p_view._scroll_of_ancestors(b);
			can_y = (box.style->overflow_y == OVERFLOW_AUTO || box.style->overflow_y == OVERFLOW_SCROLL) && max_scroll.y > 0.0f;
			can_x = (box.style->overflow_x == OVERFLOW_AUTO || box.style->overflow_x == OVERFLOW_SCROLL) && max_scroll.x > 0.0f;
		}
		if (!can_x && !can_y) {
			continue;
		}
		const float reach = MIN(edge, MIN(r.size.x, r.size.y) * 0.5f);
		Vector2 d;
		if (can_y && pos.x >= r.position.x && pos.x <= r.position.x + r.size.x) {
			const float top = pos.y - r.position.y, bottom = r.position.y + r.size.y - pos.y;
			if (top < reach) {
				d.y = -(reach - MAX(top, 0.0f)) / reach;
			} else if (bottom < reach) {
				d.y = (reach - MAX(bottom, 0.0f)) / reach;
			}
		}
		if (can_x && pos.y >= r.position.y && pos.y <= r.position.y + r.size.y) {
			const float left = pos.x - r.position.x, right = r.position.x + r.size.x - pos.x;
			if (left < reach) {
				d.x = -(reach - MAX(left, 0.0f)) / reach;
			} else if (right < reach) {
				d.x = (reach - MAX(right, 0.0f)) / reach;
			}
		}
		if (d == Vector2()) {
			continue;
		}
		if (p_view._scroll_box_by(b, d * speed * (float)p_delta)) {
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// The drag image

// What is drawn of one element and what is in it, as a display list of its own. Returns where it is in the view.
Rect2 DragDrop::capture_element(HtmlView &p_view, NodeId p_node, bool p_drag_image, DisplayList &r_list) {
	// Capture with :-godot-drag-image set, so a stylesheet can restyle the snapshot (a tilt, a shadow) without touching the source.
	if (p_drag_image) {
		p_view.dom.set_state(p_node, STATE_DRAG_IMAGE, true);
	}
	p_view.update_now();
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
	Rect2 rect;
	r_list.clear();
	Rect2 visual;
	if (it) {
		const BoxId root = it->value;
		rect = p_view.layout_tree.boxes[root].border_rect;
		// Where the snapshot lands is the element as it is drawn: every transform of it and of its ancestors, 2D and 3D, is in it,
		// as it is in Chrome's drag image. The ancestors' layers that move or project (a rotation, a tilt in perspective) are replayed
		// around the element's own ops, bare of their opacity, filter, mask and material; nothing else of an ancestor is.
		visual = p_view._visual_rect_of(p_node, false);
		HashSet<BoxId> ancestor_layers;
		for (BoxId b = p_view.layout_tree.boxes[root].parent; b != INVALID_BOX && b < p_view.layout_tree.boxes.size(); b = p_view.layout_tree.boxes[b].parent) {
			ancestor_layers.insert(b);
		}
		LocalVector<bool> included;
		p_view.display_list.ensure_flat();
		const Vector<PaintOp> &ops = p_view.display_list.ops;
		for (int i = 0; i < ops.size(); i++) {
			const PaintOp &op = ops[i];
			bool inc = false;
			switch (op.type) {
				case PAINT_POP_CLIP:
				case PAINT_POP_LAYER: {
					if (!included.is_empty()) {
						inc = included[included.size() - 1];
						included.resize(included.size() - 1);
					}
				} break;
				case PAINT_PUSH_CLIP:
				case PAINT_PUSH_LAYER:
				default: {
					if (op.type == PAINT_PUSH_LAYER && ancestor_layers.has(op.box) && (op.x().viewport_index >= 0 || op.x().transform != Transform2D())) {
						PaintOp bare = op;
						bare.xw().opacity = 1.0f;
						bare.xw().ancestor_alpha = 1.0f;
						bare.xw().filter_index = -1;
						bare.xw().mask_index = -1;
						bare.resource_index = -1;
						included.push_back(true);
						r_list.ops.push_back(bare);
						break;
					}
					for (BoxId b = op.box; b != INVALID_BOX && b < p_view.layout_tree.boxes.size(); b = p_view.layout_tree.boxes[b].parent) {
						if (b == root) {
							inc = true;
							break;
						}
					}
					// Backgrounds, borders, shadows and images are not tied to a box in the display list: they belong to
					// the snapshot when they lie inside the element's border box.
					if (op.box == INVALID_BOX && op.type != PAINT_PUSH_CLIP && op.type != PAINT_PUSH_LAYER && op.type != PAINT_FOCUS_RING) {
						inc = rect.grow(1.0f).encloses(op.shape.rect);
					}
					if (op.type == PAINT_SLOT) {
						inc = false;
					}
					if (op.type == PAINT_PUSH_CLIP || op.type == PAINT_PUSH_LAYER) {
						included.push_back(inc);
					}
				} break;
			}
			if (inc) {
				r_list.ops.push_back(op);
			}
		}
		r_list.gradients = p_view.display_list.gradients;
		r_list.styleboxes = p_view.display_list.styleboxes;
		r_list.materials = p_view.display_list.materials;
		r_list.textures = p_view.display_list.textures;
		r_list.filters = p_view.display_list.filters;
		r_list.viewports = p_view.display_list.viewports;
		r_list.polygons = p_view.display_list.polygons;
		r_list.masks = p_view.display_list.masks;
	}
	if (p_drag_image) {
		p_view.dom.set_state(p_node, STATE_DRAG_IMAGE, false);
		p_view.queue_update();
	}
	return visual;
}

void DragDrop::_build_ghost(HtmlView &p_view, NodeId p_source, const Vector2 &p_grab) {
	_free_ghost(p_view);
	NodeId img = p_source;
	Vector2 offset = p_grab;
	if (transfer->has_drag_image() && p_view.dom.is_alive(transfer->get_image_node(), transfer->get_image_generation())) {
		img = transfer->get_image_node();
		offset = transfer->get_image_offset();
	}
	GhostImage &ghost = _ghost_image();
	const Rect2 visual = capture_element(p_view, img, true, ghost.list);
	ghost_ops = ghost.list.ops.size();
	ghost_offset = offset;
	ghost_size = visual.size;
	ghost_origin = visual.position;

	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_view.is_inside_tree() || ghost.list.ops.is_empty() || !ghost.painter.is_available()) {
		return;
	}
	Viewport *vp = p_view.get_viewport();
	if (!vp) {
		return;
	}
	Control *g = memnew(Control);
	g->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	g->set_as_top_level(true);
	g->set_focus_mode(Control::FOCUS_NONE);
	g->set_modulate(Color(1, 1, 1, CLAMP(p_view.drag_ghost_opacity, 0.0f, 1.0f)));
	g->set_z_index(RSE::CANVAS_ITEM_Z_MAX);
	g->set_z_as_relative(false);
	g->set_size(visual.size);
	vp->add_child(g);
	g->move_to_front();
	ghost_id = g->get_instance_id();
	ghost_holder = rs->canvas_item_create();
	rs->canvas_item_set_parent(ghost_holder, g->get_canvas_item());
	rs->canvas_item_set_transform(ghost_holder, Transform2D(0.0f, -visual.position));
	ghost.painter.replay(p_view.layout_tree, ghost.list, ghost_holder, true);
	ghost_at = canvas_pos;
	ghost_tilt = 0.0f;
	has_land_at = false;
	_move_ghost(p_view);
}

Control *DragDrop::get_ghost(HtmlView &p_view) const {
	return ghost_id.is_valid() ? ObjectDB::get_instance<Control>(ghost_id) : nullptr;
}

void DragDrop::_move_ghost(HtmlView &p_view) {
	Control *g = get_ghost(p_view);
	if (g) {
		if (_feel(p_view, transfer->get_weight(), p_view.drag_weight) <= 0.0f && _feel(p_view, transfer->get_pull(), p_view.drag_pull) <= 0.0f) {
			ghost_at = canvas_pos;
		}
		g->set_position(ghost_at - ghost_offset);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// How the picture moves

float DragDrop::_feel(const HtmlView &p_view, float p_of_drag, float p_of_view) const {
	const float value = p_of_drag >= 0.0f ? p_of_drag : p_of_view;
	return value > 0.0f && !p_view.is_reduced_motion_active() ? value : 0.0f;
}

Vector2 DragDrop::_slot_middle(HtmlView &p_view, NodeId p_node) const {
	return p_view.get_global_transform().xform(p_view._visual_rect_of(p_node, true).get_center());
}

void DragDrop::_note_landing(HtmlView &p_view) {
	if (ref_alive(p_view.dom, accepted)) {
		has_land_at = true;
		land_at = _slot_middle(p_view, accepted.id);
		// A wide list that takes drops anywhere is not a slot: it lands where it was let go.
		const Size2 slot = p_view._visual_rect_of(accepted.id, true).size;
		if (slot.x > ghost_size.x * 4 || slot.y > ghost_size.y * 4) {
			has_land_at = false;
		}
	}
}

void DragDrop::_swing_ghost(HtmlView &p_view, double p_delta) {
	Control *g = get_ghost(p_view);
	const float weight = MIN(_feel(p_view, transfer->get_weight(), p_view.drag_weight), 1.0f);
	const float pull = MIN(_feel(p_view, transfer->get_pull(), p_view.drag_pull), 1.0f);
	if (!g || (weight <= 0.0f && pull <= 0.0f) || p_delta <= 0.0) {
		return;
	}
	Vector2 goal = canvas_pos;
	if (pull > 0.0f && accepting && ref_alive(p_view.dom, accepted)) {
		const Vector2 hold = ghost_size * 0.5f - ghost_offset; // from the hand to the picture's middle
		goal += (_slot_middle(p_view, accepted.id) - (canvas_pos + hold)).limit_length(64.0f) * pull;
	}
	// Independent of the frame rate. A pull alone still eases in, and lets go as softly.
	const float behind = MAX(weight * 0.12f, pull > 0.0f ? 0.04f : 0.0f);
	const Vector2 before = ghost_at;
	ghost_at = goal + (ghost_at - goal) * Math::exp(-p_delta / behind);
	if (ghost_at.distance_squared_to(goal) < 0.01f) {
		ghost_at = goal;
	}
	const float speed = (ghost_at.x - before.x) / p_delta;
	const float lean = CLAMP(speed * 0.0004f, -0.3f, 0.3f) * weight;
	ghost_tilt = lean + (ghost_tilt - lean) * Math::exp(-p_delta / 0.08);
	g->set_pivot_offset(ghost_offset);
	g->set_rotation(ghost_tilt);
	g->set_position(ghost_at - ghost_offset);
}

// The drag is over: its picture goes the rest of the way by itself.
void DragDrop::_start_glide(HtmlView &p_view) {
	const Control *g = get_ghost(p_view);
	const float duration = transfer.is_valid() ? _feel(p_view, transfer->get_glide(), p_view.drag_glide) : 0.0f;
	const bool taken = has_land_at;
	has_land_at = false;
	if (duration <= 0.0f || !g || !g->is_visible() || !p_view.is_inside_tree()) {
		return;
	}
	const bool accepted_elsewhere = !taken && transfer->get_drop_effect() != "none";
	if (accepted_elsewhere) {
		return; // A Control or a zone in the world has it, and shows so itself.
	}
	GhostCopy *picture = make_ghost_copy(p_view, p_view.get_viewport());
	if (!picture) {
		return;
	}
	Control *c = ObjectDB::get_instance<Control>(picture->control);
	c->set_as_top_level(true);
	c->set_z_index(RSE::CANVAS_ITEM_Z_MAX);
	c->set_z_as_relative(false);
	c->set_pivot_offset(ghost_size * 0.5f);
	Glide glide;
	glide.picture = picture;
	glide.back = !taken;
	glide.source = source;
	glide.tilt = ghost_tilt;
	glide.from = g->get_transform().xform(ghost_size * 0.5f);
	glide.to = taken ? land_at : glide.from;
	glide.duration = duration;
	if (glide.back && ref_alive(p_view.dom, source)) {
		p_view.dom.set_state(source.id, STATE_DRAGGING, true); // Its place stays as it was until the picture is back.
	}
	glides.push_back(glide);
	_step_glides(p_view, 0.0);
}

void DragDrop::_end_glide(HtmlView &p_view, uint32_t p_index) {
	const Glide glide = glides[p_index];
	glides.remove_at(p_index);
	memdelete(glide.picture);
	const bool dragged_again = phase == PHASE_ACTIVE && source.id == glide.source.id;
	if (glide.back && ref_alive(p_view.dom, glide.source) && !dragged_again) {
		p_view.dom.set_state(glide.source.id, STATE_DRAGGING, false);
		p_view.queue_update();
	}
}

void DragDrop::_step_glides(HtmlView &p_view, double p_delta) {
	for (uint32_t i = 0; i < glides.size();) {
		Glide &glide = glides[i];
		glide.elapsed += p_delta;
		Control *c = ObjectDB::get_instance<Control>(glide.picture->control);
		const bool dragged_again = p_delta > 0.0 && phase == PHASE_ACTIVE && source.id == glide.source.id; // (at 0 the drag it comes from is just ending)
		if (!c || glide.elapsed >= glide.duration || (glide.back && dragged_again)) {
			_end_glide(p_view, i);
			continue;
		}
		const bool has_home = glide.back && ref_alive(p_view.dom, glide.source);
		if (has_home) {
			glide.to = _slot_middle(p_view, glide.source.id); // The page may have moved or scrolled meanwhile.
		}
		const float t = glide.elapsed / glide.duration;
		const float e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
		c->set_rotation(glide.tilt * (1.0f - e));
		c->set_position(glide.from.lerp(glide.to, e) - Vector2(glide.picture->size) * 0.5f);
		if (glide.back && !has_home) {
			c->set_modulate(Color(1, 1, 1, CLAMP(p_view.drag_ghost_opacity, 0.0f, 1.0f) * (1.0f - t))); // Nowhere to go back to.
		}
		i++;
	}
}

void DragDrop::_free_ghost(HtmlView &p_view) {
	if (ghost_image) {
		ghost_image->painter.clear();
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (ghost_holder.is_valid() && rs) {
		rs->free_rid(ghost_holder);
	}
	ghost_holder = RID();
	Control *g = get_ghost(p_view);
	if (g) {
		if (g->is_inside_tree()) {
			g->get_parent()->remove_child(g);
		}
		memdelete(g);
	}
	ghost_id = ObjectID();
	ghost_ops = 0;
	memdelete(ghost_image);
	ghost_image = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Keyboard and gamepad

bool DragDrop::pick_up(HtmlView &p_view, NodeId p_node) {
	p_view.update_now();
	if (phase == PHASE_ACTIVE || p_node == INVALID_NODE || !p_view.dom.is_alive(p_node)) {
		return false;
	}
	const NodeId d = pickable_for(p_view, p_node);
	if (d == INVALID_NODE) {
		return false;
	}
	shift = ctrl = alt = meta = false;
	buttons = 0;
	const Rect2 r = p_view._visual_rect_of(d, true);
	return _begin(p_view, d, KIND_KEYBOARD, r.position + r.size * 0.5f);
}

bool DragDrop::put_down(HtmlView &p_view) {
	if (phase != PHASE_ACTIVE || kind != KIND_KEYBOARD) {
		return false;
	}
	if (native && p_view.is_inside_tree()) {
		Viewport *vp = p_view.get_viewport();
		Control *c = ctrl_target.is_valid() ? ObjectDB::get_instance<Control>(ctrl_target) : nullptr;
		if (c && c->is_inside_tree()) {
			// On a Control: the Viewport drops it there, and its DRAG_END gives the source its dragend with the operation.
			vp->gui_perform_drop_at(c->get_size() * 0.5f, c);
		} else {
			// Back on the page after visiting a Control: an ordinary drop here, then the Viewport's drag is over.
			native = false;
			_finish(p_view, true, pos);
			vp->gui_cancel_drag();
		}
		return true;
	}
	_finish(p_view, true, pos);
	return true;
}

bool DragDrop::nav_input(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	if (Object::cast_to<InputEventMouse>(p_event.ptr()) || Object::cast_to<InputEventScreenTouch>(p_event.ptr()) || Object::cast_to<InputEventScreenDrag>(p_event.ptr()) || !InputMap::get_singleton()) {
		return false;
	}
	if (phase == PHASE_ACTIVE && !foreign) {
		if (p_event->is_pressed() && (p_event->is_action_pressed("ui_cancel") || joy_cancel(p_event))) {
			cancel(p_view);
			return true;
		}
		if (kind != KIND_KEYBOARD) {
			return false;
		}
		if (!p_event->is_pressed()) {
			return false;
		}
		if (is_put_down(p_event)) {
			put_down(p_view);
			return true;
		}
		static const struct {
			const char *action;
			int direction;
		} dirs[4] = { { "ui_up", HtmlView::DIR_UP }, { "ui_down", HtmlView::DIR_DOWN }, { "ui_left", HtmlView::DIR_LEFT }, { "ui_right", HtmlView::DIR_RIGHT } };
		for (int i = 0; i < 4; i++) {
			if (p_event->is_action_pressed(dirs[i].action, true)) {
				_kbd_navigate(p_view, dirs[i].direction);
				// A key repeats by itself (echo events); a pad's button or stick does not, so it is repeated here while it is held.
				if (!p_event->is_echo() && (p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion"))) {
					pad_repeat_dir = i;
					pad_repeat_wait = interaction_setting("html_ui/drag/gamepad_repeat_delay", 400.0f) / 1000.0;
				}
				return true;
			}
		}
		return false;
	}
	if (phase == PHASE_IDLE && is_pick_up(p_event) && p_view._alive(p_view.focused)) {
		return pick_up(p_view, p_view.focused.id);
	}
	return false;
}

// The score of a candidate in the direction of travel (both rectangles already turned so that the direction is "right"): how far
// along, how far off to the side, how little it overlaps. False for one that is not further along than where it starts.
bool DragDrop::_kbd_score(const Rect2 &p_cur, const Rect2 &p_c, float &r_score) {
	const float cur_end = p_cur.position.x + p_cur.size.x;
	const float c_end = p_c.position.x + p_c.size.x;
	if (!(p_c.position.x + p_c.size.x * 0.5f > p_cur.position.x + p_cur.size.x * 0.5f + 0.5f) || c_end <= cur_end - 0.5f) {
		return false;
	}
	const float along = MAX(0.0f, p_c.position.x - cur_end);
	const float gap = MAX(0.0f, MAX(p_c.position.y - (p_cur.position.y + p_cur.size.y), p_cur.position.y - (p_c.position.y + p_c.size.y)));
	const float overlap = MAX(0.0f, MIN(p_c.position.y + p_c.size.y, p_cur.position.y + p_cur.size.y) - MAX(p_c.position.y, p_cur.position.y));
	const float center_dy = Math::abs((p_c.position.y + p_c.size.y * 0.5f) - (p_cur.position.y + p_cur.size.y * 0.5f));
	r_score = along + gap * 3.0f + center_dy * 0.5f - overlap * 0.25f;
	return true;
}

// A Control's box in the view's space.
Rect2 DragDrop::_control_rect(HtmlView &p_view, Control *p_control) {
	const Transform2D to_view = p_view.get_global_transform_with_canvas().affine_inverse() * p_control->get_global_transform_with_canvas();
	return to_view.xform(Rect2(Vector2(), p_control->get_size()));
}

// The visible Controls of the view's viewport that a drag could land on, outside this view and the drag's ghost.
void DragDrop::_collect_controls(HtmlView &p_view, ::Node *p_node, LocalVector<Control *> &r_out, int &r_budget) {
	for (int i = 0; i < p_node->get_child_count() && r_budget > 0; i++) {
		::Node *n = p_node->get_child(i);
		r_budget--;
		if (n == &p_view || n->get_instance_id() == ghost_id || Object::cast_to<Viewport>(n)) {
			continue; // another Window or SubViewport has a drag of its own
		}
		Control *c = Object::cast_to<Control>(n);
		if (c && !c->is_visible_in_tree()) {
			continue;
		}
		if (c && c->get_mouse_filter_with_override() != Control::MOUSE_FILTER_IGNORE && c->get_size().x > 0.0f && c->get_size().y > 0.0f) {
			r_out.push_back(c);
		}
		_collect_controls(p_view, n, r_out, r_budget);
	}
}

// The keyboard or gamepad drag moves away from the Control it was on.
void DragDrop::_leave_control() {
#ifndef PHYSICS_2D_DISABLED
	Control *c = ctrl_target.is_valid() ? ObjectDB::get_instance<Control>(ctrl_target) : nullptr;
	if (c) {
		DropZone2D::drag_left_control(c);
	}
#endif
	ctrl_target = ObjectID();
}

// The drag moves onto a Control: the page's target is left, and the Viewport's drag (Godot's own, which tells every Control that a
// drag began and ends) carries it from here, as it does when the pointer leaves the page.
void DragDrop::_kbd_enter_control(HtmlView &p_view, Control *p_control, const Vector2 &p_center) {
	if (ref_alive(p_view.dom, over)) {
		_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
	}
	if (phase != PHASE_ACTIVE) {
		return;
	}
	over = DomRef();
	_set_accepted(p_view, INVALID_NODE, false);
	pos = p_center;
	canvas_pos = p_view.get_global_transform().xform(p_center);
	_move_ghost(p_view);
	_fire(p_view, "drag", source.id, INVALID_NODE, true, p_center);
	if (phase != PHASE_ACTIVE) {
		return;
	}
	if (ctrl_target != p_control->get_instance_id()) {
		_leave_control();
	}
	ctrl_target = p_control->get_instance_id();
	accepting = true;
	if (!native && p_view.is_inside_tree()) {
		native = true;
		p_view.force_drag(Variant(transfer), nullptr);
	}
}

// Moves the carried element's target to the nearest element in a direction that accepts it. Candidates are the focusable
// elements and the elements with a dragover or drop listener; each is asked with a dragover event, and the first to cancel it
// wins (so the page sees dragover for the elements passed over, as it would for a pointer).
bool DragDrop::_kbd_navigate(HtmlView &p_view, int p_direction) {
	p_view.update_now();
	const NodeId cur_node = ref_alive(p_view.dom, over) ? over.id : source.id;
	if (cur_node == INVALID_NODE || !p_view.dom.is_alive(cur_node)) {
		return false;
	}
	auto to_dir = [&](const Rect2 &r) {
		switch (p_direction) {
			case HtmlView::DIR_RIGHT:
				return r;
			case HtmlView::DIR_LEFT:
				return Rect2(Vector2(-(r.position.x + r.size.x), r.position.y), r.size);
			case HtmlView::DIR_DOWN:
				return Rect2(Vector2(r.position.y, r.position.x), Vector2(r.size.y, r.size.x));
			default:
				return Rect2(Vector2(-(r.position.y + r.size.y), r.position.x), Vector2(r.size.y, r.size.x));
		}
	};
	static const StringName t_dragover("dragover"), t_dragenter("dragenter"), t_drop("drop");
	static const StringName a_dragover("on:dragover"), a_drop("on:drop");
	struct Candidate {
		NodeId node = INVALID_NODE;
		ObjectID control; // a Godot Control that takes the drag (its can_drop_data said yes)
		float score = 0.0f;
	};
	LocalVector<Candidate> found;
	Control *cur_control = ctrl_target.is_valid() ? ObjectDB::get_instance<Control>(ctrl_target) : nullptr;
	const Rect2 cur = to_dir(cur_control ? _control_rect(p_view, cur_control) : p_view._visual_rect_of(cur_node, true));
	const NodeId doc = p_view.dom.get_document();
	for (NodeId n = p_view.dom.next_in_tree_order(doc, doc); n != INVALID_NODE; n = p_view.dom.next_in_tree_order(n, doc)) {
		if (p_view.dom.get(n).type != NODE_ELEMENT || n == cur_node || p_view.dom.is_inclusive_ancestor(n, cur_node) || p_view.dom.is_inclusive_ancestor(cur_node, n)) {
			continue;
		}
		bool candidate = p_view._is_focusable(n);
		if (!candidate) {
			if (p_view.dom.has_attribute(n, a_dragover) || p_view.dom.has_attribute(n, a_drop)) {
				candidate = true;
			} else {
				HashMap<NodeId, Vector<HtmlView::Listener>>::ConstIterator li = p_view.listeners.find(n);
				if (li) {
					for (const HtmlView::Listener &l : li->value) {
						if (l.type == t_dragover || l.type == t_dragenter || l.type == t_drop) {
							candidate = true;
							break;
						}
					}
				}
			}
		}
		if (!candidate || !p_view.layout_tree.node_to_box.has(n)) {
			continue;
		}
		const Rect2 c = to_dir(p_view._visual_rect_of(n, true));
		if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
			continue;
		}
		float score = 0.0f;
		if (!_kbd_score(cur, c, score)) {
			continue;
		}
		Candidate cand;
		cand.node = n;
		cand.score = score;
		found.push_back(cand);
	}
	// Godot's Controls that take what is carried: found by asking can_drop_data at their middle, nearest in the direction first.
	if (p_view.is_inside_tree()) {
		LocalVector<Control *> controls;
		int budget = 4096;
		_collect_controls(p_view, p_view.get_viewport(), controls, budget);
		for (Control *c : controls) {
			const Rect2 r = to_dir(_control_rect(p_view, c));
			float score = 0.0f;
			if (c->get_instance_id() == ctrl_target || r.size.x <= 0.0f || r.size.y <= 0.0f || !_kbd_score(cur, r, score)) {
				continue;
			}
			Candidate cand;
			cand.control = c->get_instance_id();
			cand.score = score;
			found.push_back(cand);
		}
	}
	for (uint32_t i = 1; i < found.size(); i++) { // by score, nearest first
		Candidate v = found[i];
		int j = (int)i - 1;
		while (j >= 0 && found[j].score > v.score) {
			found[j + 1] = found[j];
			j--;
		}
		found[j + 1] = v;
	}
	for (const Candidate &cand : found) {
		if (cand.control.is_valid()) {
			Control *c = ObjectDB::get_instance<Control>(cand.control);
			if (!c || !c->is_inside_tree()) {
				continue;
			}
			const Rect2 r = _control_rect(p_view, c);
			const Vector2 center = r.position + r.size * 0.5f;
			const Vector2 local = c->get_size() * 0.5f;
			if (!c->can_drop_data(local, Variant(transfer))) {
				continue;
			}
			_kbd_enter_control(p_view, c, center);
			return true;
		}
		const Rect2 r = p_view._visual_rect_of(cand.node, true);
		const Vector2 center = r.position + r.size * 0.5f;
		transfer->set_drop_effect(HtmlDataTransfer::default_drop_effect(transfer->get_effect_allowed(), ctrl, shift, alt));
		Ref<HtmlEvent> probe = _fire(p_view, "dragover", cand.node, INVALID_NODE, true, center);
		if (phase != PHASE_ACTIVE) {
			return true;
		}
		if (probe.is_null() || !probe->default_prevented || !HtmlDataTransfer::effect_permits(transfer->get_effect_allowed(), transfer->get_drop_effect())) {
			continue;
		}
		pos = center;
		canvas_pos = p_view.get_global_transform().xform(center);
		_move_ghost(p_view);
		_fire(p_view, "drag", source.id, INVALID_NODE, true, center);
		if (phase != PHASE_ACTIVE) {
			return true;
		}
		_leave_control();
		_set_target(p_view, cand.node, center);
		if (phase == PHASE_ACTIVE) {
			_dragover(p_view, center);
		}
		if (phase == PHASE_ACTIVE) {
			const NodeId f = p_view._focusable_ancestor(cand.node);
			if (f != INVALID_NODE) {
				p_view._set_focus(f, true);
			}
			p_view.scroll_node_into_view(cand.node);
		}
		return true;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Drags routed through HtmlView3D panels (task 252)

void GhostCopy::free() {
	painter.clear();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (holder.is_valid() && rs) {
		rs->free_rid(holder);
	}
	holder = RID();
	Control *c = ObjectDB::get_instance<Control>(control);
	if (c) {
		if (c->is_inside_tree()) {
			c->get_parent()->remove_child(c);
		}
		memdelete(c);
	}
	control = ObjectID();
}

bool DragDrop::hand_over(HtmlView &p_view) {
	if (native) {
		return true;
	}
	if (!is_pointer_drag()) {
		return false;
	}
	_to_native(p_view);
	return native;
}

// The same snapshot the page draws under the pointer, drawn again into another viewport at its top left.
GhostCopy *DragDrop::make_ghost_copy(HtmlView &p_view, Viewport *p_into) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_into || !ghost_image || ghost_image->list.ops.is_empty() || ghost_size.x < 1.0f || ghost_size.y < 1.0f) {
		return nullptr;
	}
	GhostCopy *copy = memnew(GhostCopy);
	if (!copy->painter.is_available()) {
		memdelete(copy);
		return nullptr;
	}
	Control *g = memnew(Control);
	g->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	g->set_focus_mode(Control::FOCUS_NONE);
	g->set_modulate(Color(1, 1, 1, CLAMP(p_view.drag_ghost_opacity, 0.0f, 1.0f)));
	g->set_position(Vector2());
	g->set_size(ghost_size);
	p_into->add_child(g);
	copy->control = g->get_instance_id();
	copy->size = ghost_size;
	copy->offset = ghost_offset;
	copy->holder = rs->canvas_item_create();
	rs->canvas_item_set_parent(copy->holder, g->get_canvas_item());
	rs->canvas_item_set_transform(copy->holder, Transform2D(0.0f, -ghost_origin));
	copy->painter.replay(p_view.layout_tree, ghost_image->list, copy->holder, true);
	return copy;
}

void DragDrop::set_ghost_visible(HtmlView &p_view, bool p_visible) {
	Control *g = get_ghost(p_view);
	if (g) {
		g->set_visible(p_visible);
	}
}

bool DragDrop::route_over(HtmlView &p_view, const Point2 &p_point, const Variant &p_data) {
	const bool accepts = can_drop(p_view, p_point, p_data);
	if (foreign && phase == PHASE_ACTIVE) {
		routed = true;
	}
	return accepts;
}

void DragDrop::route_leave(HtmlView &p_view) {
	if (!routed || !foreign || phase != PHASE_ACTIVE) {
		return;
	}
	if (ref_alive(p_view.dom, over)) {
		_fire(p_view, "dragleave", over.id, INVALID_NODE, false, pos);
	}
	if (phase == PHASE_ACTIVE) {
		_reset(p_view);
	}
}

bool DragDrop::route_drop(HtmlView &p_view, const Point2 &p_point) {
	if (!routed || !foreign || phase != PHASE_ACTIVE || !accepting || !ref_alive(p_view.dom, over)) {
		return false;
	}
	drop(p_view, p_point, foreign_data);
	return true;
}
