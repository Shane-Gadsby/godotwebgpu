/**************************************************************************/
/*  html_event.h                                                          */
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

#include "../dom/html_dom.h"
#include "html_data_transfer.h"

#include "core/input/input_event.h"
#include "core/object/ref_counted.h"

class HtmlView;
class HtmlElement;
class HtmlViewTransition;

// The DOM event object handed to listeners, `on:` handlers and the HtmlView.html_event signal. The C++ side fills the
// public fields; scripts read them through the bound getters.
class HtmlEvent : public RefCounted {
	GDCLASS(HtmlEvent, RefCounted);

public:
	enum Phase {
		PHASE_NONE = 0,
		PHASE_CAPTURING = 1,
		PHASE_AT_TARGET = 2,
		PHASE_BUBBLING = 3,
	};

	ObjectID view_id;
	String type;
	HtmlUI::NodeId target = HtmlUI::INVALID_NODE;
	uint32_t target_generation = 0;
	HtmlUI::NodeId current_target = HtmlUI::INVALID_NODE;
	uint32_t current_target_generation = 0;
	HtmlUI::NodeId related_target = HtmlUI::INVALID_NODE;
	uint32_t related_target_generation = 0;
	int event_phase = PHASE_NONE;
	bool bubbles = false;
	bool cancelable = false;
	bool default_prevented = false;
	bool propagation_stopped = false;
	bool immediate_propagation_stopped = false;
	bool dispatched = false;

	Vector2 position;
	int button = 0;
	int buttons = 0;
	int detail = 0; // click count
	String key;
	String code;
	int keycode = 0;
	bool repeat = false;
	bool shift_key = false;
	bool ctrl_key = false;
	bool alt_key = false;
	bool meta_key = false;
	Vector2 delta;
	Ref<InputEvent> input_event;
	String action; // `action` and `actionup`: the InputMap action
	float strength = 0.0f; // `action`: how far the input is pressed (0..1)
	int player = 0; // the player whose input it is (HtmlView.set_player_device()); 0 in a view with one player
	float progress = 0.0f; // `holdstart`, `holdprogress`, `holdcomplete`, `holdcancel`: 0..1
	String return_value; // `close`: the dialog's return value
	String old_state; // `beforetoggle`, `toggle`: "closed" or "open"
	String new_state;
	String message; // `statemachinecustom`, `statemachineerror` and `statemachineinternal`: the machine's message
	String input_name; // `statemachineinput`, `statemachinefired`: the input
	Variant old_value; // `statemachineinput`: the input's value before and after
	Variant new_value;

	// Pointer events (pointerdown, pointermove, pointerup, pointercancel, gotpointercapture, lostpointercapture) and every
	// mouse event: which pointer, and what kind. The mouse is pointer 1; a touch is 2 + its index.
	int pointer_id = 0;
	String pointer_type;
	float pressure = 0.0f;
	bool is_primary = true;
	// Drag and drop: shared by every event of one drag.
	Ref<HtmlDataTransfer> data_transfer;
	// Where the event was cancelled (the element whose listener called prevent_default()): the element a dragover accepted on.
	HtmlUI::NodeId canceled_at = HtmlUI::INVALID_NODE;
	uint32_t canceled_at_generation = 0;
	// Gestures (-godot-pinch, -godot-rotate, -godot-swipe, -godot-pan, -godot-long-press, -godot-doubletap).
	float scale = 1.0f; // pinch: the factor since the gesture began
	float scale_delta = 1.0f; // pinch: the factor of this step
	float rotation = 0.0f; // rotate: radians since the gesture began, clockwise on screen
	float rotation_delta = 0.0f;
	Vector2 velocity; // swipe: px per second
	String direction; // swipe: left, right, up or down
	int touch_count = 0; // gestures: fingers down
	// `scrollsnapchange` and `scrollsnapchanging`: the elements the scroll container is (or would be) snapped to, per axis.
	HtmlUI::NodeId snap_block = HtmlUI::INVALID_NODE;
	uint32_t snap_block_generation = 0;
	HtmlUI::NodeId snap_inline = HtmlUI::INVALID_NODE;
	uint32_t snap_inline_generation = 0;
	Ref<RefCounted> view_transition; // `pageswap` and `pagereveal`: the HtmlViewTransition of the navigation, null without one

protected:
	static void _bind_methods();

	Ref<HtmlElement> _handle(HtmlUI::NodeId p_node, uint32_t p_generation) const;

public:
	// Creates an event as scripts do (`HtmlEvent.create("custom", true, true)`).
	static Ref<HtmlEvent> create(const String &p_type, bool p_bubbles = false, bool p_cancelable = false);
	// Fills the modifier flags from an Godot input event.
	void set_modifiers_from(const Ref<InputEventWithModifiers> &p_event);

	String get_type() const { return type; }
	Ref<HtmlElement> get_target() const { return _handle(target, target_generation); }
	Ref<HtmlElement> get_current_target() const { return _handle(current_target, current_target_generation); }
	Ref<HtmlElement> get_related_target() const { return _handle(related_target, related_target_generation); }
	Ref<HtmlElement> get_snap_target_block() const { return _handle(snap_block, snap_block_generation); }
	Ref<HtmlElement> get_snap_target_inline() const { return _handle(snap_inline, snap_inline_generation); }
	int get_event_phase() const { return event_phase; }
	bool get_bubbles() const { return bubbles; }
	bool get_cancelable() const { return cancelable; }
	bool get_default_prevented() const { return default_prevented; }
	void stop_propagation() { propagation_stopped = true; }
	void stop_immediate_propagation() {
		propagation_stopped = true;
		immediate_propagation_stopped = true;
	}
	void prevent_default() {
		if (cancelable) {
			if (!default_prevented) {
				canceled_at = current_target;
				canceled_at_generation = current_target_generation;
			}
			default_prevented = true;
		}
	}
	Vector2 get_position() const { return position; }
	int get_button() const { return button; }
	int get_buttons() const { return buttons; }
	int get_detail() const { return detail; }
	String get_key() const { return key; }
	String get_code() const { return code; }
	int get_keycode() const { return keycode; }
	Key get_keycode_typed() const { return (Key)keycode; }
	bool get_repeat() const { return repeat; }
	bool get_shift_key() const { return shift_key; }
	bool get_ctrl_key() const { return ctrl_key; }
	bool get_alt_key() const { return alt_key; }
	bool get_meta_key() const { return meta_key; }
	Vector2 get_delta() const { return delta; }
	Ref<InputEvent> get_input_event() const { return input_event; }
	int get_pointer_id() const { return pointer_id; }
	String get_pointer_type() const { return pointer_type; }
	float get_pressure() const { return pressure; }
	bool get_is_primary() const { return is_primary; }
	Ref<HtmlDataTransfer> get_data_transfer() const { return data_transfer; }
	float get_scale() const { return scale; }
	float get_scale_delta() const { return scale_delta; }
	float get_rotation() const { return rotation; }
	float get_rotation_delta() const { return rotation_delta; }
	Vector2 get_velocity() const { return velocity; }
	String get_direction() const { return direction; }
	int get_touch_count() const { return touch_count; }
	String get_action() const { return action; }
	float get_strength() const { return strength; }
	int get_player() const { return player; }
	float get_progress() const { return progress; }
	String get_return_value() const { return return_value; }
	String get_old_state() const { return old_state; }
	String get_new_state() const { return new_state; }
	String get_message() const { return message; }
	String get_input_name() const { return input_name; }
	Variant get_old_value() const { return old_value; }
	Variant get_new_value() const { return new_value; }
	Ref<HtmlViewTransition> get_view_transition() const;
	Ref<HtmlElement> get_source() const { return get_related_target(); } // `beforetoggle`, `toggle`: the element that invoked the popover

	// DOM `key` and `code` strings for a Godot key event (UI Events: KeyboardEvent.key / .code).
	static String dom_key_for(const Ref<InputEventKey> &p_event);
	static String dom_code_for(const Ref<InputEventKey> &p_event);
};

VARIANT_ENUM_CAST(HtmlEvent::Phase);
