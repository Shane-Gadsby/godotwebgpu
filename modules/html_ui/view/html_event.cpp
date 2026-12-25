/**************************************************************************/
/*  html_event.cpp                                                        */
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

#include "html_event.h"

#include "html_element.h"
#include "html_view.h"
#include "html_view_transition.h"

#include "core/object/class_db.h"

Ref<HtmlElement> HtmlEvent::_handle(HtmlUI::NodeId p_node, uint32_t p_generation) const {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	if (!view || p_node == HtmlUI::INVALID_NODE) {
		return Ref<HtmlElement>();
	}
	return view->get_element_handle(p_node, p_generation);
}

Ref<HtmlEvent> HtmlEvent::create(const String &p_type, bool p_bubbles, bool p_cancelable) {
	Ref<HtmlEvent> ev;
	ev.instantiate();
	ev->type = p_type;
	ev->bubbles = p_bubbles;
	ev->cancelable = p_cancelable;
	return ev;
}

void HtmlEvent::set_modifiers_from(const Ref<InputEventWithModifiers> &p_event) {
	if (p_event.is_null()) {
		return;
	}
	shift_key = p_event->is_shift_pressed();
	ctrl_key = p_event->is_ctrl_pressed();
	alt_key = p_event->is_alt_pressed();
	meta_key = p_event->is_meta_pressed();
}

String HtmlEvent::dom_key_for(const Ref<InputEventKey> &p_event) {
	switch (p_event->get_keycode()) {
		case Key::ENTER:
		case Key::KP_ENTER:
			return "Enter";
		case Key::ESCAPE:
			return "Escape";
		case Key::TAB:
		case Key::BACKTAB:
			return "Tab";
		case Key::BACKSPACE:
			return "Backspace";
		case Key::KEY_DELETE:
			return "Delete";
		case Key::INSERT:
			return "Insert";
		case Key::HOME:
			return "Home";
		case Key::END:
			return "End";
		case Key::LEFT:
			return "ArrowLeft";
		case Key::RIGHT:
			return "ArrowRight";
		case Key::UP:
			return "ArrowUp";
		case Key::DOWN:
			return "ArrowDown";
		case Key::PAGEUP:
			return "PageUp";
		case Key::PAGEDOWN:
			return "PageDown";
		case Key::SHIFT:
			return "Shift";
		case Key::CTRL:
			return "Control";
		case Key::ALT:
			return "Alt";
		case Key::META:
			return "Meta";
		case Key::CAPSLOCK:
			return "CapsLock";
		case Key::MENU:
			return "ContextMenu";
		default:
			break;
	}
	const int kc = (int)p_event->get_keycode();
	if (kc >= (int)Key::F1 && kc <= (int)Key::F35) {
		return "F" + itos(kc - (int)Key::F1 + 1);
	}
	const char32_t u = p_event->get_unicode();
	if (u >= 32 && u != 127) {
		return String::chr(u);
	}
	if (p_event->get_key_label() != Key::NONE && ((int)p_event->get_key_label() & (int)Key::SPECIAL) == 0) {
		return String::chr((char32_t)p_event->get_key_label());
	}
	return "Unidentified";
}

String HtmlEvent::dom_code_for(const Ref<InputEventKey> &p_event) {
	Key k = p_event->get_physical_keycode();
	if (k == Key::NONE) {
		k = p_event->get_keycode();
	}
	const int v = (int)k;
	if (v >= (int)Key::A && v <= (int)Key::Z) {
		return String("Key") + String::chr((char32_t)v);
	}
	if (v >= (int)Key::KEY_0 && v <= (int)Key::KEY_9) {
		return String("Digit") + String::chr((char32_t)v);
	}
	if (v >= (int)Key::F1 && v <= (int)Key::F35) {
		return "F" + itos(v - (int)Key::F1 + 1);
	}
	switch (k) {
		case Key::SPACE:
			return "Space";
		case Key::ENTER:
			return "Enter";
		case Key::KP_ENTER:
			return "NumpadEnter";
		case Key::ESCAPE:
			return "Escape";
		case Key::TAB:
			return "Tab";
		case Key::BACKSPACE:
			return "Backspace";
		case Key::KEY_DELETE:
			return "Delete";
		case Key::INSERT:
			return "Insert";
		case Key::HOME:
			return "Home";
		case Key::END:
			return "End";
		case Key::PAGEUP:
			return "PageUp";
		case Key::PAGEDOWN:
			return "PageDown";
		case Key::LEFT:
			return "ArrowLeft";
		case Key::RIGHT:
			return "ArrowRight";
		case Key::UP:
			return "ArrowUp";
		case Key::DOWN:
			return "ArrowDown";
		case Key::SHIFT:
			return "ShiftLeft";
		case Key::CTRL:
			return "ControlLeft";
		case Key::ALT:
			return "AltLeft";
		case Key::META:
			return "MetaLeft";
		case Key::COMMA:
			return "Comma";
		case Key::PERIOD:
			return "Period";
		case Key::SLASH:
			return "Slash";
		case Key::SEMICOLON:
			return "Semicolon";
		case Key::APOSTROPHE:
			return "Quote";
		case Key::BRACKETLEFT:
			return "BracketLeft";
		case Key::BRACKETRIGHT:
			return "BracketRight";
		case Key::BACKSLASH:
			return "Backslash";
		case Key::MINUS:
			return "Minus";
		case Key::EQUAL:
			return "Equal";
		case Key::QUOTELEFT:
			return "Backquote";
		default:
			break;
	}
	return keycode_get_string(k);
}

Ref<HtmlViewTransition> HtmlEvent::get_view_transition() const {
	return Ref<HtmlViewTransition>(Object::cast_to<HtmlViewTransition>(view_transition.ptr()));
}

void HtmlEvent::_bind_methods() {
	ClassDB::bind_static_method("HtmlEvent", D_METHOD("create", "type", "bubbles", "cancelable"), &HtmlEvent::create, DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_type"), &HtmlEvent::get_type);
	ClassDB::bind_method(D_METHOD("get_target"), &HtmlEvent::get_target);
	ClassDB::bind_method(D_METHOD("get_current_target"), &HtmlEvent::get_current_target);
	ClassDB::bind_method(D_METHOD("get_related_target"), &HtmlEvent::get_related_target);
	ClassDB::bind_method(D_METHOD("get_snap_target_block"), &HtmlEvent::get_snap_target_block);
	ClassDB::bind_method(D_METHOD("get_snap_target_inline"), &HtmlEvent::get_snap_target_inline);
	ClassDB::bind_method(D_METHOD("get_event_phase"), &HtmlEvent::get_event_phase);
	ClassDB::bind_method(D_METHOD("get_bubbles"), &HtmlEvent::get_bubbles);
	ClassDB::bind_method(D_METHOD("get_cancelable"), &HtmlEvent::get_cancelable);
	ClassDB::bind_method(D_METHOD("get_default_prevented"), &HtmlEvent::get_default_prevented);
	ClassDB::bind_method(D_METHOD("stop_propagation"), &HtmlEvent::stop_propagation);
	ClassDB::bind_method(D_METHOD("stop_immediate_propagation"), &HtmlEvent::stop_immediate_propagation);
	ClassDB::bind_method(D_METHOD("prevent_default"), &HtmlEvent::prevent_default);
	ClassDB::bind_method(D_METHOD("get_position"), &HtmlEvent::get_position);
	ClassDB::bind_method(D_METHOD("get_button"), &HtmlEvent::get_button);
	ClassDB::bind_method(D_METHOD("get_buttons"), &HtmlEvent::get_buttons);
	ClassDB::bind_method(D_METHOD("get_detail"), &HtmlEvent::get_detail);
	ClassDB::bind_method(D_METHOD("get_key"), &HtmlEvent::get_key);
	ClassDB::bind_method(D_METHOD("get_code"), &HtmlEvent::get_code);
	ClassDB::bind_method(D_METHOD("get_keycode"), &HtmlEvent::get_keycode_typed);
	ClassDB::bind_method(D_METHOD("get_repeat"), &HtmlEvent::get_repeat);
	ClassDB::bind_method(D_METHOD("get_shift_key"), &HtmlEvent::get_shift_key);
	ClassDB::bind_method(D_METHOD("get_ctrl_key"), &HtmlEvent::get_ctrl_key);
	ClassDB::bind_method(D_METHOD("get_alt_key"), &HtmlEvent::get_alt_key);
	ClassDB::bind_method(D_METHOD("get_meta_key"), &HtmlEvent::get_meta_key);
	ClassDB::bind_method(D_METHOD("get_delta"), &HtmlEvent::get_delta);
	ClassDB::bind_method(D_METHOD("get_input_event"), &HtmlEvent::get_input_event);
	ClassDB::bind_method(D_METHOD("get_pointer_id"), &HtmlEvent::get_pointer_id);
	ClassDB::bind_method(D_METHOD("get_pointer_type"), &HtmlEvent::get_pointer_type);
	ClassDB::bind_method(D_METHOD("get_pressure"), &HtmlEvent::get_pressure);
	ClassDB::bind_method(D_METHOD("get_is_primary"), &HtmlEvent::get_is_primary);
	ClassDB::bind_method(D_METHOD("get_data_transfer"), &HtmlEvent::get_data_transfer);
	ClassDB::bind_method(D_METHOD("get_scale"), &HtmlEvent::get_scale);
	ClassDB::bind_method(D_METHOD("get_scale_delta"), &HtmlEvent::get_scale_delta);
	ClassDB::bind_method(D_METHOD("get_rotation"), &HtmlEvent::get_rotation);
	ClassDB::bind_method(D_METHOD("get_rotation_delta"), &HtmlEvent::get_rotation_delta);
	ClassDB::bind_method(D_METHOD("get_velocity"), &HtmlEvent::get_velocity);
	ClassDB::bind_method(D_METHOD("get_direction"), &HtmlEvent::get_direction);
	ClassDB::bind_method(D_METHOD("get_touch_count"), &HtmlEvent::get_touch_count);
	ClassDB::bind_method(D_METHOD("get_action"), &HtmlEvent::get_action);
	ClassDB::bind_method(D_METHOD("get_strength"), &HtmlEvent::get_strength);
	ClassDB::bind_method(D_METHOD("get_player"), &HtmlEvent::get_player);
	ClassDB::bind_method(D_METHOD("get_progress"), &HtmlEvent::get_progress);
	ClassDB::bind_method(D_METHOD("get_return_value"), &HtmlEvent::get_return_value);
	ClassDB::bind_method(D_METHOD("get_old_state"), &HtmlEvent::get_old_state);
	ClassDB::bind_method(D_METHOD("get_new_state"), &HtmlEvent::get_new_state);
	ClassDB::bind_method(D_METHOD("get_message"), &HtmlEvent::get_message);
	ClassDB::bind_method(D_METHOD("get_input_name"), &HtmlEvent::get_input_name);
	ClassDB::bind_method(D_METHOD("get_old_value"), &HtmlEvent::get_old_value);
	ClassDB::bind_method(D_METHOD("get_new_value"), &HtmlEvent::get_new_value);
	ClassDB::bind_method(D_METHOD("get_source"), &HtmlEvent::get_source);
	ClassDB::bind_method(D_METHOD("get_view_transition"), &HtmlEvent::get_view_transition);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "type"), "", "get_type");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "current_target", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_current_target");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "related_target", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_related_target");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "snap_target_block", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_snap_target_block");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "snap_target_inline", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_snap_target_inline");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "event_phase"), "", "get_event_phase");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bubbles"), "", "get_bubbles");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cancelable"), "", "get_cancelable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "default_prevented"), "", "get_default_prevented");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position"), "", "get_position");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "button"), "", "get_button");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "buttons"), "", "get_buttons");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "detail"), "", "get_detail");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "key"), "", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "code"), "", "get_code");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "keycode"), "", "get_keycode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "repeat"), "", "get_repeat");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shift_key"), "", "get_shift_key");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ctrl_key"), "", "get_ctrl_key");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "alt_key"), "", "get_alt_key");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "meta_key"), "", "get_meta_key");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "delta"), "", "get_delta");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "input_event", PROPERTY_HINT_RESOURCE_TYPE, "InputEvent"), "", "get_input_event");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pointer_id"), "", "get_pointer_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "pointer_type"), "", "get_pointer_type");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pressure"), "", "get_pressure");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_primary"), "", "get_is_primary");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "data_transfer", PROPERTY_HINT_RESOURCE_TYPE, "HtmlDataTransfer"), "", "get_data_transfer");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scale"), "", "get_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scale_delta"), "", "get_scale_delta");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation"), "", "get_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation_delta"), "", "get_rotation_delta");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "velocity"), "", "get_velocity");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "direction"), "", "get_direction");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "touch_count"), "", "get_touch_count");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "action"), "", "get_action");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strength"), "", "get_strength");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "player"), "", "get_player");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "progress"), "", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "return_value"), "", "get_return_value");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "old_state"), "", "get_old_state");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "new_state"), "", "get_new_state");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "message"), "", "get_message");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "input_name"), "", "get_input_name");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "old_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_old_value");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "new_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_new_value");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "view_transition", PROPERTY_HINT_RESOURCE_TYPE, "HtmlViewTransition"), "", "get_view_transition");

	BIND_ENUM_CONSTANT(PHASE_NONE);
	BIND_ENUM_CONSTANT(PHASE_CAPTURING);
	BIND_ENUM_CONSTANT(PHASE_AT_TARGET);
	BIND_ENUM_CONSTANT(PHASE_BUBBLING);
}
