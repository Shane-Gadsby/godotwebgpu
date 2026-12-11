/**************************************************************************/
/*  html_input_glyphs.cpp                                                 */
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

#include "html_input_glyphs.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

// ---------------------------------------------------------------------------------------------------------------------
// The device in use

namespace {
HtmlInputDevice::Device g_device = HtmlInputDevice::DEVICE_KEYBOARD;
HtmlInputDevice::Family g_family = HtmlInputDevice::FAMILY_GENERIC;
int g_joypad = -1;
uint32_t g_serial = 1;
} // namespace

HtmlInputDevice::Device HtmlInputDevice::get_device() {
	return g_device;
}

HtmlInputDevice::Family HtmlInputDevice::get_family() {
	return g_family;
}

int HtmlInputDevice::get_joypad() {
	return g_joypad;
}

uint32_t HtmlInputDevice::get_serial() {
	return g_serial;
}

String HtmlInputDevice::device_name(Device p_device) {
	switch (p_device) {
		case DEVICE_GAMEPAD:
			return "gamepad";
		case DEVICE_TOUCH:
			return "touch";
		default:
			return "keyboard";
	}
}

String HtmlInputDevice::family_name(Family p_family) {
	switch (p_family) {
		case FAMILY_XBOX:
			return "xbox";
		case FAMILY_PLAYSTATION:
			return "playstation";
		case FAMILY_SWITCH:
			return "switch";
		default:
			return "generic";
	}
}

HtmlInputDevice::Device HtmlInputDevice::device_from_name(const String &p_name) {
	const String n = p_name.to_lower();
	if (n == "gamepad") {
		return DEVICE_GAMEPAD;
	}
	if (n == "touch") {
		return DEVICE_TOUCH;
	}
	return DEVICE_KEYBOARD;
}

HtmlInputDevice::Family HtmlInputDevice::family_from_name(const String &p_name) {
	const String n = p_name.to_lower();
	if (n == "xbox") {
		return FAMILY_XBOX;
	}
	if (n == "playstation") {
		return FAMILY_PLAYSTATION;
	}
	if (n == "switch") {
		return FAMILY_SWITCH;
	}
	return FAMILY_GENERIC;
}

void HtmlInputDevice::set_device(Device p_device, Family p_family, int p_joypad) {
	if (p_device != g_device || p_family != g_family || (p_joypad >= 0 && p_joypad != g_joypad)) {
		g_device = p_device;
		g_family = p_family;
		if (p_joypad >= 0) {
			g_joypad = p_joypad;
		}
		g_serial++;
	}
}

static bool action_has_gamepad_event(const StringName &p_action) {
	InputMap *map = InputMap::get_singleton();
	const List<Ref<InputEvent>> *events = map && map->has_action(p_action) ? map->action_get_events(p_action) : nullptr;
	if (events) {
		for (const Ref<InputEvent> &e : *events) {
			if (e->is_class("InputEventJoypadButton") || e->is_class("InputEventJoypadMotion")) {
				return true;
			}
		}
	}
	return false;
}

Ref<InputEvent> HtmlInputDevice::implied_gamepad_event(const StringName &p_action) {
	JoyButton button;
	if (p_action == SNAME("ui_accept")) {
		button = JoyButton::A;
	} else if (p_action == SNAME("ui_cancel")) {
		button = JoyButton::B;
	} else {
		return Ref<InputEvent>();
	}
	if (action_has_gamepad_event(p_action)) {
		return Ref<InputEvent>();
	}
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(button);
	return jb;
}

void HtmlInputDevice::actions_for_event(const Ref<InputEvent> &p_event, Vector<StringName> &r_actions) {
	InputMap *map = InputMap::get_singleton();
	if (!map || p_event.is_null()) {
		return;
	}
	const TypedArray<StringName> names = map->get_actions();
	for (int i = 0; i < names.size(); i++) {
		if (p_event->is_action(names[i])) {
			r_actions.push_back(names[i]);
		}
	}
	Ref<InputEventJoypadButton> jb = p_event;
	if (jb.is_valid()) {
		static const StringName implied[2] = { SNAME("ui_accept"), SNAME("ui_cancel") };
		const JoyButton buttons[2] = { JoyButton::A, JoyButton::B };
		for (int i = 0; i < 2; i++) {
			if (jb->get_button_index() == buttons[i] && !r_actions.has(implied[i]) && !action_has_gamepad_event(implied[i])) {
				r_actions.push_back(implied[i]);
			}
		}
	}
}

HtmlInputDevice::Family HtmlInputDevice::family_for(const String &p_name, const String &p_guid) {
	const String name = p_name.to_lower();
	// SDL GUIDs hold the USB vendor id little endian in bytes 4 and 5: "030000005e040000..." is Microsoft's 045e.
	String vendor;
	const String guid = p_guid.to_lower();
	if (guid.length() >= 12) {
		vendor = guid.substr(10, 2) + guid.substr(8, 2);
	}
	if (vendor == "045e" || name.contains("xbox") || name.contains("xinput") || name.contains("microsoft")) {
		return FAMILY_XBOX;
	}
	if (vendor == "054c" || name.contains("playstation") || name.contains("dualsense") || name.contains("dualshock") || name.contains("ps5") || name.contains("ps4") || name.contains("ps3") || name.contains("sony")) {
		return FAMILY_PLAYSTATION;
	}
	if (vendor == "057e" || name.contains("nintendo") || name.contains("switch") || name.contains("joy-con") || name.contains("joycon") || name.contains("pro controller")) {
		return FAMILY_SWITCH;
	}
	return FAMILY_GENERIC;
}

HtmlInputDevice::Family HtmlInputDevice::family_for_joypad(int p_device) {
	Input *input = Input::get_singleton();
	if (!input || p_device < 0 || !input->get_connected_joypads().has(p_device)) {
		return FAMILY_GENERIC;
	}
	return family_for(input->get_joy_name(p_device), input->get_joy_guid(p_device));
}

// The family of the pad an event came from; a pad the engine does not know (a synthetic event, a pad that has gone) leaves
// the family as it was.
static HtmlInputDevice::Family joypad_family(int p_device) {
	Input *input = Input::get_singleton();
	if (input && p_device >= 0 && input->get_connected_joypads().has(p_device)) {
		return HtmlInputDevice::family_for_joypad(p_device);
	}
	return HtmlInputDevice::get_family();
}

bool HtmlInputDevice::note_event(const Ref<InputEvent> &p_event) {
	if (p_event.is_null()) {
		return false;
	}
	const uint32_t before = g_serial;
	Ref<InputEventJoypadButton> jb = p_event;
	if (jb.is_valid()) {
		if (jb->is_pressed()) {
			set_device(DEVICE_GAMEPAD, joypad_family(jb->get_device()), jb->get_device());
		}
		return g_serial != before;
	}
	Ref<InputEventJoypadMotion> jm = p_event;
	if (jm.is_valid()) {
		if (Math::abs(jm->get_axis_value()) > 0.5f) { // stick drift is not the player
			set_device(DEVICE_GAMEPAD, joypad_family(jm->get_device()), jm->get_device());
		}
		return g_serial != before;
	}
	if (p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventScreenDrag")) {
		set_device(DEVICE_TOUCH, g_family);
	} else if (p_event->is_class("InputEventKey") || p_event->is_class("InputEventMouseButton") || p_event->is_class("InputEventMouseMotion")) {
		set_device(DEVICE_KEYBOARD, g_family);
	}
	return g_serial != before;
}

// ---------------------------------------------------------------------------------------------------------------------
// Glyph sets

struct GlyphLabel {
	const char *token;
	const char *xbox;
	const char *playstation;
	const char *nintendo;
	const char *generic;
};

static const GlyphLabel gamepad_labels[] = {
	{ "south", "A", "Cross", "B", "A" },
	{ "east", "B", "Circle", "A", "B" },
	{ "west", "X", "Square", "Y", "X" },
	{ "north", "Y", "Triangle", "X", "Y" },
	{ "back", "View", "Create", "-", "Back" },
	{ "start", "Menu", "Options", "+", "Start" },
	{ "guide", "Xbox", "PS", "Home", "Guide" },
	{ "left_shoulder", "LB", "L1", "L", "LB" },
	{ "right_shoulder", "RB", "R1", "R", "RB" },
	{ "left_trigger", "LT", "L2", "ZL", "LT" },
	{ "right_trigger", "RT", "R2", "ZR", "RT" },
	{ "left_stick", "LS", "L3", "LS", "LS" },
	{ "right_stick", "RS", "R3", "RS", "RS" },
	{ "dpad_up", "D-Up", "D-Up", "D-Up", "D-Up" },
	{ "dpad_down", "D-Down", "D-Down", "D-Down", "D-Down" },
	{ "dpad_left", "D-Left", "D-Left", "D-Left", "D-Left" },
	{ "dpad_right", "D-Right", "D-Right", "D-Right", "D-Right" },
	{ "touchpad", "Touchpad", "Touchpad", "Touchpad", "Touchpad" },
	{ "misc1", "Share", "Mute", "Capture", "Misc" },
	{ "left_stick_left", "LS Left", "LS Left", "LS Left", "LS Left" },
	{ "left_stick_right", "LS Right", "LS Right", "LS Right", "LS Right" },
	{ "left_stick_up", "LS Up", "LS Up", "LS Up", "LS Up" },
	{ "left_stick_down", "LS Down", "LS Down", "LS Down", "LS Down" },
	{ "right_stick_left", "RS Left", "RS Left", "RS Left", "RS Left" },
	{ "right_stick_right", "RS Right", "RS Right", "RS Right", "RS Right" },
	{ "right_stick_up", "RS Up", "RS Up", "RS Up", "RS Up" },
	{ "right_stick_down", "RS Down", "RS Down", "RS Down", "RS Down" },
};

static const char *mouse_labels[][2] = {
	{ "mouse_left", "Left Click" },
	{ "mouse_right", "Right Click" },
	{ "mouse_middle", "Middle Click" },
	{ "mouse_wheel_up", "Wheel Up" },
	{ "mouse_wheel_down", "Wheel Down" },
};

String HtmlInputGlyphs::builtin_label(const String &p_family, const String &p_token) {
	if (p_family == "keyboard") {
		return p_token; // key names are the label
	}
	if (p_family == "mouse") {
		for (const auto &m : mouse_labels) {
			if (p_token == m[0]) {
				return m[1];
			}
		}
		return String();
	}
	for (const GlyphLabel &g : gamepad_labels) {
		if (p_token == g.token) {
			if (p_family == "xbox") {
				return g.xbox;
			}
			if (p_family == "playstation") {
				return g.playstation;
			}
			if (p_family == "switch") {
				return g.nintendo;
			}
			return g.generic;
		}
	}
	return String();
}

void HtmlInputGlyphs::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_textures", "textures"), &HtmlInputGlyphs::set_textures);
	ClassDB::bind_method(D_METHOD("get_textures"), &HtmlInputGlyphs::get_textures);
	ClassDB::bind_method(D_METHOD("set_labels", "labels"), &HtmlInputGlyphs::set_labels);
	ClassDB::bind_method(D_METHOD("get_labels"), &HtmlInputGlyphs::get_labels);
	ClassDB::bind_method(D_METHOD("set_texture", "family", "token", "texture"), &HtmlInputGlyphs::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture", "family", "token"), &HtmlInputGlyphs::get_texture);
	ClassDB::bind_method(D_METHOD("set_label", "family", "token", "label"), &HtmlInputGlyphs::set_label);
	ClassDB::bind_method(D_METHOD("get_label", "family", "token"), &HtmlInputGlyphs::get_label);
	ClassDB::bind_method(D_METHOD("describe_action", "action", "device", "family"), &HtmlInputGlyphs::describe_action);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("get_default"), &HtmlInputGlyphs::get_default);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("get_active"), &HtmlInputGlyphs::get_active);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("token_for_event", "event"), &HtmlInputGlyphs::token_for_event);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "textures"), "set_textures", "get_textures");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "labels"), "set_labels", "get_labels");
}

void HtmlInputGlyphs::set_textures(const Dictionary &p_textures) {
	textures = p_textures;
	emit_changed();
}

void HtmlInputGlyphs::set_labels(const Dictionary &p_labels) {
	labels = p_labels;
	emit_changed();
}

void HtmlInputGlyphs::set_texture(const String &p_family, const String &p_token, const Ref<Texture2D> &p_texture) {
	const String key = p_family + "/" + p_token;
	if (p_texture.is_null()) {
		textures.erase(key);
	} else {
		textures[key] = p_texture;
	}
	emit_changed();
}

Ref<Texture2D> HtmlInputGlyphs::get_texture(const String &p_family, const String &p_token) const {
	const String key = p_family + "/" + p_token;
	if (textures.has(key)) {
		return textures[key];
	}
	return Ref<Texture2D>();
}

void HtmlInputGlyphs::set_label(const String &p_family, const String &p_token, const String &p_label) {
	labels[p_family + "/" + p_token] = p_label;
	emit_changed();
}

String HtmlInputGlyphs::get_label(const String &p_family, const String &p_token) const {
	const String key = p_family + "/" + p_token;
	if (labels.has(key)) {
		return labels[key];
	}
	return builtin_label(p_family, p_token);
}

static Ref<HtmlInputGlyphs> default_glyphs;

Ref<HtmlInputGlyphs> HtmlInputGlyphs::get_default() {
	if (default_glyphs.is_null()) {
		default_glyphs.instantiate();
	}
	return default_glyphs;
}

void HtmlInputGlyphs::free_default() {
	default_glyphs.unref();
}

Ref<HtmlInputGlyphs> HtmlInputGlyphs::get_active() {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/input/glyphs")) {
		const String path = GLOBAL_GET("html_ui/input/glyphs");
		if (!path.is_empty() && ResourceLoader::exists(path)) {
			Ref<HtmlInputGlyphs> set = ResourceLoader::load(path, "HtmlInputGlyphs");
			if (set.is_valid()) {
				return set;
			}
		}
	}
	return get_default();
}

static const char *joy_button_token(JoyButton p_button) {
	switch (p_button) {
		case JoyButton::A:
			return "south";
		case JoyButton::B:
			return "east";
		case JoyButton::X:
			return "west";
		case JoyButton::Y:
			return "north";
		case JoyButton::BACK:
			return "back";
		case JoyButton::GUIDE:
			return "guide";
		case JoyButton::START:
			return "start";
		case JoyButton::LEFT_STICK:
			return "left_stick";
		case JoyButton::RIGHT_STICK:
			return "right_stick";
		case JoyButton::LEFT_SHOULDER:
			return "left_shoulder";
		case JoyButton::RIGHT_SHOULDER:
			return "right_shoulder";
		case JoyButton::DPAD_UP:
			return "dpad_up";
		case JoyButton::DPAD_DOWN:
			return "dpad_down";
		case JoyButton::DPAD_LEFT:
			return "dpad_left";
		case JoyButton::DPAD_RIGHT:
			return "dpad_right";
		case JoyButton::MISC1:
			return "misc1";
		case JoyButton::TOUCHPAD:
			return "touchpad";
		default:
			return "";
	}
}

String HtmlInputGlyphs::token_for_event(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> k = p_event;
	if (k.is_valid()) {
		if (k->get_keycode() != Key::NONE) {
			return k->as_text_keycode();
		}
		if (k->get_physical_keycode() != Key::NONE) {
			return k->as_text_physical_keycode();
		}
		return k->as_text_key_label();
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		switch (mb->get_button_index()) {
			case MouseButton::LEFT:
				return "mouse_left";
			case MouseButton::RIGHT:
				return "mouse_right";
			case MouseButton::MIDDLE:
				return "mouse_middle";
			case MouseButton::WHEEL_UP:
				return "mouse_wheel_up";
			case MouseButton::WHEEL_DOWN:
				return "mouse_wheel_down";
			default:
				return String();
		}
	}
	Ref<InputEventJoypadButton> jb = p_event;
	if (jb.is_valid()) {
		return joy_button_token(jb->get_button_index());
	}
	Ref<InputEventJoypadMotion> jm = p_event;
	if (jm.is_valid()) {
		const float v = jm->get_axis_value();
		switch (jm->get_axis()) {
			case JoyAxis::LEFT_X:
				return v < 0 ? "left_stick_left" : "left_stick_right";
			case JoyAxis::LEFT_Y:
				return v < 0 ? "left_stick_up" : "left_stick_down";
			case JoyAxis::RIGHT_X:
				return v < 0 ? "right_stick_left" : "right_stick_right";
			case JoyAxis::RIGHT_Y:
				return v < 0 ? "right_stick_up" : "right_stick_down";
			case JoyAxis::TRIGGER_LEFT:
				return "left_trigger";
			case JoyAxis::TRIGGER_RIGHT:
				return "right_trigger";
			default:
				return String();
		}
	}
	return String();
}

Dictionary HtmlInputGlyphs::describe_action(const String &p_action, const String &p_device, const String &p_family) const {
	Dictionary result;
	result["kind"] = "none";
	result["label"] = String();
	result["token"] = String();
	result["family"] = String();
	InputMap *map = InputMap::get_singleton();
	if (!map || !map->has_action(p_action)) {
		return result;
	}
	const bool want_gamepad = p_device == "gamepad";
	const List<Ref<InputEvent>> *events = map->action_get_events(p_action);
	Ref<InputEvent> chosen;
	Ref<InputEvent> fallback;
	if (events) {
		for (const Ref<InputEvent> &e : *events) {
			const bool is_pad = e->is_class("InputEventJoypadButton") || e->is_class("InputEventJoypadMotion");
			const bool is_kb = e->is_class("InputEventKey") || e->is_class("InputEventMouseButton");
			if (!is_pad && !is_kb) {
				continue;
			}
			if (is_pad == want_gamepad) {
				if (chosen.is_null() && !token_for_event(e).is_empty()) {
					chosen = e;
				}
			} else if (fallback.is_null() && !token_for_event(e).is_empty()) {
				fallback = e;
			}
		}
	}
	if (chosen.is_null() && want_gamepad) {
		chosen = HtmlInputDevice::implied_gamepad_event(p_action);
	}
	if (chosen.is_null()) {
		chosen = fallback; // an action with no binding for this device shows the other one rather than nothing
	}
	if (chosen.is_null()) {
		return result;
	}
	const bool pad = chosen->is_class("InputEventJoypadButton") || chosen->is_class("InputEventJoypadMotion");
	const String family = pad ? (p_family.is_empty() ? String("generic") : p_family) : (chosen->is_class("InputEventMouseButton") ? String("mouse") : String("keyboard"));
	const String token = token_for_event(chosen);
	result["token"] = token;
	result["family"] = family;
	Ref<Texture2D> tex = get_texture(family, token);
	if (tex.is_null() && pad && family != "generic") {
		tex = get_texture("generic", token);
	}
	if (tex.is_valid()) {
		result["kind"] = "texture";
		result["texture"] = tex;
		result["label"] = get_label(family, token);
		return result;
	}
	String label = get_label(family, token);
	if (label.is_empty() && pad) {
		label = get_label("generic", token);
	}
	result["kind"] = label.is_empty() ? "none" : "text";
	result["label"] = label.is_empty() ? token : label;
	return result;
}
