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

#include "html_deprecation.h"

#ifdef HTML_UI_INPUT_GLYPHS
#include "input_glyphs/input_glyph_data.gen.h"
#endif

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/keyboard.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "servers/display/display_server.h"

// The namespace is declared by the generated glyph table, which a build without the bundled glyphs does not include.
namespace HtmlUI {
}
using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// The device in use

namespace {
HtmlInputDevice::Device g_device = HtmlInputDevice::DEVICE_KEYBOARD;
HtmlInputDevice::Family g_family = HtmlInputDevice::FAMILY_GENERIC;
int g_joypad = -1;
uint32_t g_serial = 1;
bool g_locked = false;
void (*g_changed_callback)() = nullptr;
// Motion that is not yet a switch (see note_event()).
float g_mouse_accum = 0.0f;
uint64_t g_mouse_last_msec = 0;
HashSet<uint32_t> g_axes_past_threshold;
// The last mouse motion counted: a view sees an event twice, as its node's input and as its control's gui_input (a copy, in the
// control's coordinates), and every view of an HtmlScreenStack sees it again, so the same motion in the same frame counts once.
// (The engine merges the motions of one frame into one event, so a second equal one is a second sight of the first.)
uint64_t g_last_motion_frame = UINT64_MAX;
Vector2 g_last_motion_relative;
Vector2 g_last_motion_position;

uint64_t g_setting_reads = 0;

float setting_float(const char *p_name, float p_default) {
	g_setting_reads++;
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps && ps->has_setting(p_name) ? (float)(double)ps->get_setting(p_name) : p_default;
}

// What the device switch reads from the project settings. A stick held over sends an event at the device's report rate, and each one asked
// the settings three times by name (an interned name and a locked lookup each); now they are read once and again when the settings change
// (ProjectSettings::settings_changed, which a game that sets one at run time causes at the end of that frame).
struct SwitchSettings {
	float axis_engage = 0.5f;
	float axis_release = 0.25f;
	float mouse_distance = 12.0f;
	bool fresh = false;
	bool watching = false;
};
SwitchSettings g_switch;

void on_settings_changed() {
	g_switch.fresh = false;
}

const SwitchSettings &switch_settings() {
	if (!g_switch.fresh) {
		g_switch.axis_engage = setting_float("html_ui/input/device_switch/axis_engage", 0.5f);
		g_switch.axis_release = setting_float("html_ui/input/device_switch/axis_release", 0.25f);
		g_switch.mouse_distance = setting_float("html_ui/input/device_switch/mouse_distance", 12.0f);
		g_switch.fresh = true;
		ProjectSettings *ps = ProjectSettings::get_singleton();
		if (ps && !g_switch.watching) {
			ps->connect("settings_changed", callable_mp_static(&on_settings_changed));
			g_switch.watching = true;
		}
	}
	return g_switch;
}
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

uint64_t HtmlInputDevice::get_setting_reads_for_test() {
	return g_setting_reads;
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
	return DEVICE_KEYBOARD; // "keyboard", and "mouse": the keyboard and mouse are one device here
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
		if (g_changed_callback) {
			g_changed_callback();
		}
	}
}

void HtmlInputDevice::set_changed_callback(void (*p_callback)()) {
	g_changed_callback = p_callback;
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
	// An action can match only through an input of the event's own kind, so is_action() (a lookup, a cast and a walk over the
	// action's inputs, about 0.1 us) is asked only of the actions that have one. Which those are is kept until the InputMap changes:
	// looking at the inputs of all of a game's actions was a fifth of a click.
	// The kinds the InputMap matches by class; any other event is asked of every action, as before.
	enum Kind { KIND_KEY,
		KIND_MOUSE_BUTTON,
		KIND_JOY_BUTTON,
		KIND_JOY_MOTION,
		KIND_TOUCH,
		KIND_OTHER,
		KIND_MAX };
	auto kind_of = [](const InputEvent *p_input) {
		if (Object::cast_to<InputEventKey>(p_input)) {
			return KIND_KEY;
		}
		if (Object::cast_to<InputEventMouseButton>(p_input)) {
			return KIND_MOUSE_BUTTON;
		}
		if (Object::cast_to<InputEventJoypadButton>(p_input)) {
			return KIND_JOY_BUTTON;
		}
		if (Object::cast_to<InputEventJoypadMotion>(p_input)) {
			return KIND_JOY_MOTION;
		}
		if (Object::cast_to<InputEventScreenTouch>(p_input)) {
			return KIND_TOUCH;
		}
		return KIND_OTHER;
	};
	const Kind kind = kind_of(p_event.ptr());
	// The map's own elements, which stay where they are until they are erased (a new version).
	static LocalVector<const KeyValue<StringName, InputMap::Action> *> candidates[KIND_MAX];
	static uint64_t candidates_version = 0;
	if (candidates_version != map->get_version()) {
		candidates_version = map->get_version();
		for (int i = 0; i < KIND_MAX; i++) {
			candidates[i].clear();
		}
		for (const KeyValue<StringName, InputMap::Action> &action : map->get_action_map()) {
			bool has[KIND_MAX] = {};
			has[KIND_OTHER] = true;
			for (const Ref<InputEvent> &input : action.value.inputs) {
				has[kind_of(input.ptr())] = true;
			}
			for (int i = 0; i < KIND_MAX; i++) {
				if (has[i]) {
					candidates[i].push_back(&action);
				}
			}
		}
	}
	for (const KeyValue<StringName, InputMap::Action> *action : candidates[kind]) {
		if (p_event->is_action(action->key)) {
			r_actions.push_back(action->key);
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

void HtmlInputDevice::set_locked(bool p_locked) {
	g_locked = p_locked;
}

bool HtmlInputDevice::is_locked() {
	return g_locked;
}

void HtmlInputDevice::reset_hysteresis() {
	g_mouse_accum = 0.0f;
	g_mouse_last_msec = 0;
	g_axes_past_threshold.clear();
	g_last_motion_frame = UINT64_MAX;
}

bool HtmlInputDevice::note_event(const Ref<InputEvent> &p_event, uint64_t p_now_msec) {
	if (p_event.is_null() || g_locked) {
		return false;
	}
	if (p_event->get_device() == InputEvent::DEVICE_ID_EMULATION) {
		return false; // the touch screen's mouse, or the mouse's touch: not a second device
	}
	if (p_now_msec == 0 && OS::get_singleton()) {
		p_now_msec = OS::get_singleton()->get_ticks_msec();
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
		// A Schmitt trigger per axis: the stick counts as moved when it goes past `engage` after it was back under `release`, so
		// one that rests off centre, or drifts around the threshold, switches the device once at most.
		const float engage = switch_settings().axis_engage;
		const float release = MIN(switch_settings().axis_release, engage);
		const float v = Math::abs(jm->get_axis_value());
		const uint32_t key = (uint32_t(jm->get_device() + 2) << 8) | uint32_t(jm->get_axis());
		if (v <= release) {
			g_axes_past_threshold.erase(key);
		} else if (v >= engage && !g_axes_past_threshold.has(key)) {
			g_axes_past_threshold.insert(key);
			set_device(DEVICE_GAMEPAD, joypad_family(jm->get_device()), jm->get_device());
		}
		return g_serial != before;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		if (g_device == DEVICE_KEYBOARD) {
			g_mouse_accum = 0.0f;
			return false;
		}
		const uint64_t frame = Engine::get_singleton()->get_process_frames();
		if (frame == g_last_motion_frame && mm->get_relative() == g_last_motion_relative && mm->get_position() == g_last_motion_position) {
			return false;
		}
		g_last_motion_frame = frame;
		g_last_motion_relative = mm->get_relative();
		g_last_motion_position = mm->get_position();
		// A burst of motion, not a nudge: a desk that shakes, a hand brushing the mouse or a cursor that warps moves a few pixels.
		if (p_now_msec - g_mouse_last_msec > 300) {
			g_mouse_accum = 0.0f;
		}
		g_mouse_last_msec = p_now_msec;
		g_mouse_accum += mm->get_relative().length();
		if (g_mouse_accum >= switch_settings().mouse_distance) {
			g_mouse_accum = 0.0f;
			set_device(DEVICE_KEYBOARD, g_family);
		}
		return g_serial != before;
	}
	Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		if (key->is_pressed() && !key->is_echo()) {
			set_device(DEVICE_KEYBOARD, g_family);
		}
		return g_serial != before;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (mb->is_pressed()) {
			set_device(DEVICE_KEYBOARD, g_family);
		}
		return g_serial != before;
	}
	if (p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventScreenDrag")) {
		set_device(DEVICE_TOUCH, g_family);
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

// The character a punctuation key has on its cap, for the engine's name of it (the token stays the name: "BracketLeft" is "[").
// Any other token is returned as it is.
static String key_cap(const String &p_token) {
	static const HashMap<String, String> caps = [] {
		static const Key punctuation[] = { Key::EXCLAM, Key::QUOTEDBL, Key::NUMBERSIGN, Key::DOLLAR, Key::PERCENT, Key::AMPERSAND, Key::APOSTROPHE,
			Key::PARENLEFT, Key::PARENRIGHT, Key::ASTERISK, Key::PLUS, Key::COMMA, Key::MINUS, Key::PERIOD, Key::SLASH, Key::COLON, Key::SEMICOLON,
			Key::LESS, Key::EQUAL, Key::GREATER, Key::QUESTION, Key::AT, Key::BRACKETLEFT, Key::BACKSLASH, Key::BRACKETRIGHT, Key::ASCIICIRCUM,
			Key::UNDERSCORE, Key::QUOTELEFT, Key::BRACELEFT, Key::BAR, Key::BRACERIGHT, Key::ASCIITILDE };
		HashMap<String, String> m;
		for (Key k : punctuation) {
			m[keycode_get_string(k)] = String::chr((char32_t)k); // a printable key's code is its character
		}
		return m;
	}();
	const String *cap = caps.getptr(p_token);
	return cap ? *cap : p_token;
}

String HtmlInputGlyphs::builtin_label(const String &p_family, const String &p_token) {
	if (p_family == "keyboard") {
		return key_cap(p_token); // key names are the label, punctuation is its character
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
	ClassDB::bind_method(D_METHOD("set_svgs", "svgs"), &HtmlInputGlyphs::set_svgs);
	ClassDB::bind_method(D_METHOD("get_svgs"), &HtmlInputGlyphs::get_svgs);
	ClassDB::bind_method(D_METHOD("set_svg", "family", "token", "svg"), &HtmlInputGlyphs::set_svg);
	ClassDB::bind_method(D_METHOD("get_svg", "family", "token"), &HtmlInputGlyphs::get_svg);
	ClassDB::bind_method(D_METHOD("set_labels", "labels"), &HtmlInputGlyphs::set_labels);
	ClassDB::bind_method(D_METHOD("get_labels"), &HtmlInputGlyphs::get_labels);
	ClassDB::bind_method(D_METHOD("set_texture", "family", "token", "texture"), &HtmlInputGlyphs::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture", "family", "token"), &HtmlInputGlyphs::get_texture);
	ClassDB::bind_method(D_METHOD("set_label", "family", "token", "label"), &HtmlInputGlyphs::set_label);
	ClassDB::bind_method(D_METHOD("get_label", "family", "token"), &HtmlInputGlyphs::get_label);
	ClassDB::bind_method(D_METHOD("describe_action", "action", "device", "family"), &HtmlInputGlyphs::_describe_action_bind);
	ClassDB::bind_method(D_METHOD("describe_bindings", "action", "device", "family", "all"), &HtmlInputGlyphs::_describe_bindings_bind, DEFVAL(true));
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("get_default"), &HtmlInputGlyphs::get_default);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("get_active"), &HtmlInputGlyphs::get_active);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("token_for_event", "event"), &HtmlInputGlyphs::token_for_event);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("builtin_svg", "family", "token"), &HtmlInputGlyphs::builtin_svg);
	ClassDB::bind_static_method("HtmlInputGlyphs", D_METHOD("action_verb", "action"), &HtmlInputGlyphs::action_verb);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "textures"), "set_textures", "get_textures");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "svgs"), "set_svgs", "get_svgs");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "labels"), "set_labels", "get_labels");
}

void HtmlInputGlyphs::set_textures(const Dictionary &p_textures) {
	textures = p_textures;
	revision++;
	emit_changed();
}

void HtmlInputGlyphs::set_svgs(const Dictionary &p_svgs) {
	svgs = p_svgs;
	revision++;
	emit_changed();
}

void HtmlInputGlyphs::set_labels(const Dictionary &p_labels) {
	labels = p_labels;
	revision++;
	emit_changed();
}

void HtmlInputGlyphs::set_svg(const String &p_family, const String &p_token, const String &p_svg) {
	const String key = p_family + "/" + p_token;
	if (p_svg.is_empty()) {
		svgs.erase(key);
	} else {
		svgs[key] = p_svg;
	}
	revision++;
	emit_changed();
}

String HtmlInputGlyphs::get_svg(const String &p_family, const String &p_token) const {
	const String key = p_family + "/" + p_token;
	return svgs.has(key) ? String(svgs[key]) : String();
}

void HtmlInputGlyphs::set_texture(const String &p_family, const String &p_token, const Ref<Texture2D> &p_texture) {
	const String key = p_family + "/" + p_token;
	if (p_texture.is_null()) {
		textures.erase(key);
	} else {
		textures[key] = p_texture;
	}
	revision++;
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
	revision++;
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

static String active_path;
static Ref<HtmlInputGlyphs> active_set;

void HtmlInputGlyphs::free_default() {
	default_glyphs.unref();
	active_set.unref();
}

Ref<HtmlInputGlyphs> HtmlInputGlyphs::get_active() {
	// Every view asks every frame (a prompt notices a changed set), so the answer for one path is kept.
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/input/glyphs")) {
		const String path = GLOBAL_GET("html_ui/input/glyphs");
		if (!path.is_empty()) {
			if (path == active_path && active_set.is_valid()) {
				return active_set;
			}
			if (ResourceLoader::exists(path)) {
				Ref<HtmlInputGlyphs> set = ResourceLoader::load(path, "HtmlInputGlyphs");
				if (set.is_valid()) {
					active_path = path;
					active_set = set;
					return set;
				}
			}
		}
	}
	active_path = String();
	active_set.unref();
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

// Whether the display server can say what a physical key prints on the keyboard layout in use. There is no feature flag for it
// (the base DisplayServer answers keyboard_get_keycode_from_physical() with an error, "Not supported by this display server", on
// every call: the web, headless and Android servers have no layout to ask), but a server that has layouts counts at least one
// (the base one counts none), and that count asks the question without logging. A server that has them keeps them, so a "yes" is
// remembered for that server; a "no" is asked again, as it costs nothing on the servers that answer it.
static bool has_keyboard_layout(const DisplayServer *p_ds) {
	static const DisplayServer *known = nullptr;
	if (!p_ds) {
		return false;
	}
	if (p_ds == known) {
		return true;
	}
	if (p_ds->keyboard_get_layout_count() > 0) {
		known = p_ds;
		return true;
	}
	return false;
}

static uint64_t g_physical_lookups = 0;

uint64_t HtmlInputGlyphs::physical_key_lookups() {
	return g_physical_lookups;
}

int HtmlInputGlyphs::keyboard_layout() {
	const DisplayServer *ds = DisplayServer::get_singleton();
	return has_keyboard_layout(ds) ? ds->keyboard_get_current_layout() : -1;
}

// The key the player sees on the cap: the keycode, else the physical key as the current layout prints it (an AZERTY player who
// bound the physical W sees Z), else the key label. Without modifiers; those are drawn as keys of their own. A display server
// with no keyboard layout (the web) has nothing to translate with, so the physical key stands as it is.
static Key resolved_key(const Ref<InputEventKey> &p_key) {
	Key code = p_key->get_keycode();
	if (code == Key::NONE) {
		code = p_key->get_physical_keycode();
		const DisplayServer *ds = DisplayServer::get_singleton();
		if (code != Key::NONE) {
			g_physical_lookups++;
		}
		if (code != Key::NONE && has_keyboard_layout(ds)) {
			const Key printed = ds->keyboard_get_keycode_from_physical(code);
			if (printed != Key::NONE) {
				code = printed;
			}
		}
	}
	if (code == Key::NONE) {
		code = p_key->get_key_label();
	}
	return (Key)((int64_t)code & (int64_t)KeyModifierMask::CODE_MASK);
}

// Which keyboard the prompts speak: the machine's by default, or the one a test names (HtmlInputGlyphs::set_platform_override()).
enum PlatformLayout {
	LAYOUT_OS,
	LAYOUT_APPLE,
	LAYOUT_WINDOWS,
	LAYOUT_OTHER,
};
static PlatformLayout g_layout = LAYOUT_OS;

static PlatformLayout current_layout() {
	if (g_layout != LAYOUT_OS) {
		return g_layout;
	}
	const String name = OS::get_singleton() ? OS::get_singleton()->get_name() : String();
	return name == "macOS" ? LAYOUT_APPLE : (name == "Windows" ? LAYOUT_WINDOWS : LAYOUT_OTHER);
}

void HtmlInputGlyphs::set_platform_override(const String &p_os_name) {
	g_layout = p_os_name.is_empty() ? LAYOUT_OS : (p_os_name == "macOS" ? LAYOUT_APPLE : (p_os_name == "Windows" ? LAYOUT_WINDOWS : LAYOUT_OTHER));
}

// What a key is called on the keyboard in front of the player. The engine's own name for it is fixed when the engine is compiled
// (Meta, Windows or Command), so the layout is chosen here: an Apple keyboard has Command and Option, the others a Meta or Windows
// key and an Alt key. Command and Option have their own glyphs (keyboard_command, keyboard_option).
static String key_name(Key p_key) {
	const PlatformLayout layout = current_layout();
	if (p_key == Key::META) {
		return layout == LAYOUT_APPLE ? "Command" : (layout == LAYOUT_WINDOWS ? "Windows" : "Meta");
	}
	if (p_key == Key::ALT) {
		return layout == LAYOUT_APPLE ? "Option" : "Alt";
	}
	return keycode_get_string(p_key);
}

static void key_modifier_tokens(const Ref<InputEventKey> &p_key, Vector<String> &r_tokens) {
	const bool apple = current_layout() == LAYOUT_APPLE;
	// "Command or Control" is one setting that means Ctrl on most keyboards and Command on an Apple one, whichever the machine that
	// recorded the event stored in its flags, so the layout decides and the flags it set are not read.
	const bool autoremap = p_key->is_command_or_control_autoremap();
	if (autoremap ? !apple : p_key->is_ctrl_pressed()) {
		r_tokens.push_back(keycode_get_string(Key::CTRL));
	}
	if (p_key->is_shift_pressed()) {
		r_tokens.push_back(keycode_get_string(Key::SHIFT));
	}
	if (p_key->is_alt_pressed()) {
		r_tokens.push_back(key_name(Key::ALT));
	}
	if (autoremap ? apple : p_key->is_meta_pressed()) {
		r_tokens.push_back(key_name(Key::META));
	}
}

String HtmlInputGlyphs::token_for_event(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> k = p_event;
	if (k.is_valid()) {
		return key_name(resolved_key(k));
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

// ---------------------------------------------------------------------------------------------------------------------
// The built-in vector glyphs (Kenney's Input Prompts, CC0; view/input_glyphs/input_glyphs_gen.py)

#ifdef HTML_UI_INPUT_GLYPHS
bool HtmlInputGlyphs::has_builtin_glyphs() {
	return true;
}

String HtmlInputGlyphs::builtin_svg(const String &p_family, const String &p_token) {
	static const HashMap<String, int> index = [] {
		HashMap<String, int> m;
		for (int i = 0; i < (int)(sizeof(input_glyph_table) / sizeof(input_glyph_table[0])); i++) {
			m[String(input_glyph_table[i].family) + "/" + String(input_glyph_table[i].token)] = i;
		}
		return m;
	}();
	// A pad that is none of the three families (SDL's standard layout, named after the Xbox one) draws the Xbox art.
	HashMap<String, int>::ConstIterator it = index.find((p_family == "generic" ? String("xbox") : p_family) + "/" + (p_family == "keyboard" ? key_cap(p_token) : p_token));
	if (!it) {
		return String();
	}
	String svg = String("<svg viewBox=\"") + input_glyph_view_box + "\">";
	for (const String &line : String(input_glyph_table[it->value].paths).split("\n")) {
		const int colon = line.find_char(':');
		if (colon < 0) {
			continue;
		}
		svg += "<path d=\"" + line.substr(colon + 1) + "\"" + (colon > 0 ? " fill=\"#" + line.substr(0, colon) + "\"" : String()) + "/>";
	}
	return svg + "</svg>";
}
#else
// Built with html_ui_input_glyphs=no: the art is not in the binary, so every prompt that is not given a glyph by a set is text.
bool HtmlInputGlyphs::has_builtin_glyphs() {
	return false;
}

String HtmlInputGlyphs::builtin_svg(const String &p_family, const String &p_token) {
	return String();
}
#endif

bool HtmlInputGlyphs::icons_enabled() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return !(ps && ps->has_setting("html_ui/input/glyph_style") && (int)ps->get_setting("html_ui/input/glyph_style") == 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// Describing bindings

static bool is_pad_event(const Ref<InputEvent> &p_event) {
	return p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion");
}

static bool is_key_or_mouse_event(const Ref<InputEvent> &p_event) {
	return p_event->is_class("InputEventKey") || p_event->is_class("InputEventMouseButton");
}

Dictionary HtmlInputGlyphs::_describe_glyph(const String &p_family, const String &p_token, bool p_pad) const {
	Dictionary d;
	d["family"] = p_family;
	d["token"] = p_token;
	d["kind"] = "none";
	String label = get_label(p_family, p_token);
	if (label.is_empty() && p_pad) {
		label = get_label("generic", p_token);
	}
	const bool have_label = !label.is_empty();
	d["label"] = have_label ? label : p_token;
	const String key = p_family + "/" + p_token;
	Ref<Texture2D> tex = get_texture(p_family, p_token);
	if (tex.is_null() && p_pad && p_family != "generic") {
		tex = get_texture("generic", p_token);
	}
	if (tex.is_valid()) {
		d["kind"] = "texture";
		d["texture"] = tex;
		return d;
	}
	String svg = get_svg(p_family, p_token);
	if (svg.is_empty() && p_pad && p_family != "generic") {
		svg = get_svg("generic", p_token);
	}
	if (svg.is_empty() && !labels.has(key) && icons_enabled()) {
		svg = builtin_svg(p_family, p_token); // a set that spells the input out in text keeps its text
	}
	if (!svg.is_empty()) {
		d["kind"] = "svg";
		d["svg"] = svg;
		return d;
	}
	d["kind"] = have_label ? "text" : "none";
	return d;
}

Dictionary HtmlInputGlyphs::_describe_event(const Ref<InputEvent> &p_event, const String &p_pad_family) const {
	const bool pad = is_pad_event(p_event);
	Ref<InputEventKey> k = p_event;
	const String family = pad ? (p_pad_family.is_empty() ? String("generic") : p_pad_family) : (p_event->is_class("InputEventMouseButton") ? String("mouse") : String("keyboard"));
	Dictionary d = _describe_glyph(family, token_for_event(p_event), pad);
	d["device"] = pad ? "gamepad" : "keyboard";
	Array modifiers;
	if (k.is_valid()) {
		Vector<String> tokens;
		key_modifier_tokens(k, tokens);
		for (const String &t : tokens) {
			modifiers.push_back(_describe_glyph("keyboard", t, false));
		}
	}
	d["modifiers"] = modifiers;
	return d;
}

static String binding_identity(const Dictionary &p_binding) {
	String id = String(p_binding["family"]) + "/" + String(p_binding["token"]);
	for (const Variant &m : Array(p_binding["modifiers"])) {
		id += "+" + String(Dictionary(m)["token"]);
	}
	return id;
}

Array HtmlInputGlyphs::describe_bindings(const String &p_action, const String &p_device, const String &p_family, bool p_all) const {
	Array result;
	InputMap *map = InputMap::get_singleton();
	if (!map || !map->has_action(p_action)) {
		return result;
	}
	const bool want_pad = p_device == "gamepad";
	Vector<Ref<InputEvent>> primary; // on the device asked for
	Vector<Ref<InputEvent>> other; // on the other one: shown when the action has nothing for this device, rather than nothing
	const List<Ref<InputEvent>> *events = map->action_get_events(p_action);
	if (events) {
		for (const Ref<InputEvent> &e : *events) {
			const bool pad = is_pad_event(e);
			if ((!pad && !is_key_or_mouse_event(e)) || token_for_event(e).is_empty()) {
				continue;
			}
			(pad == want_pad ? primary : other).push_back(e);
		}
	}
	if (want_pad && primary.is_empty()) {
		Ref<InputEvent> implied = HtmlInputDevice::implied_gamepad_event(p_action);
		if (implied.is_valid()) {
			primary.push_back(implied);
		}
	}
	const Vector<Ref<InputEvent>> &use = primary.is_empty() ? other : primary;
	HashSet<String> seen;
	for (const Ref<InputEvent> &e : use) {
		const Dictionary d = _describe_event(e, p_family);
		if (!seen.has(binding_identity(d))) {
			seen.insert(binding_identity(d));
			result.push_back(d);
			if (!p_all) {
				break;
			}
		}
	}
	return result;
}

Dictionary HtmlInputGlyphs::describe_action(const String &p_action, const String &p_device, const String &p_family) const {
	const Array first = describe_bindings(p_action, p_device, p_family, false);
	if (!first.is_empty()) {
		return first[0];
	}
	Dictionary none;
	none["kind"] = "none";
	none["label"] = String();
	none["token"] = String();
	none["family"] = String();
	none["modifiers"] = Array();
	return none;
}

// The name of an HtmlUI.InputDevice (p_family false) or HtmlUI.GamepadFamily value. A String is the old form: it warns and passes
// as written, so a family only a game's own glyph set knows still works.
static bool glyph_argument(const Variant &p_value, bool p_family, const char *p_method, String &r_name) {
	if (p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME) {
		HtmlUI::warn_deprecated(vformat("HtmlInputGlyphs.%s() with a String device or family", p_method).utf8().get_data(), "the HtmlUI.INPUT_DEVICE_* and HtmlUI.GAMEPAD_FAMILY_* values");
		r_name = p_value;
		return true;
	}
	ERR_FAIL_COND_V_MSG(p_value.get_type() != Variant::INT, false, vformat("%s(): the device and family are HtmlUI.INPUT_DEVICE_* and HtmlUI.GAMEPAD_FAMILY_* values.", p_method));
	const int value = p_value;
	ERR_FAIL_INDEX_V(value, p_family ? HtmlInputDevice::FAMILY_SWITCH + 1 : HtmlInputDevice::DEVICE_TOUCH + 1, false);
	r_name = p_family ? HtmlInputDevice::family_name((HtmlInputDevice::Family)value) : HtmlInputDevice::device_name((HtmlInputDevice::Device)value);
	return true;
}

Dictionary HtmlInputGlyphs::_describe_action_bind(const String &p_action, const Variant &p_device, const Variant &p_family) const {
	String device;
	String family;
	if (!glyph_argument(p_device, false, "describe_action", device) || !glyph_argument(p_family, true, "describe_action", family)) {
		return Dictionary();
	}
	return describe_action(p_action, device, family);
}

Array HtmlInputGlyphs::_describe_bindings_bind(const String &p_action, const Variant &p_device, const Variant &p_family, bool p_all) const {
	String device;
	String family;
	if (!glyph_argument(p_device, false, "describe_bindings", device) || !glyph_argument(p_family, true, "describe_bindings", family)) {
		return Array();
	}
	return describe_bindings(p_action, device, family, p_all);
}

uint32_t HtmlInputGlyphs::bindings_signature(const StringName &p_action) {
	InputMap *map = InputMap::get_singleton();
	if (!map || !map->has_action(p_action)) {
		return 0;
	}
	uint32_t h = 17;
	const List<Ref<InputEvent>> *events = map->action_get_events(p_action);
	if (!events) {
		return h;
	}
	for (const Ref<InputEvent> &e : *events) {
		uint32_t v = (uint32_t)e->get_device();
		Ref<InputEventKey> k = e;
		Ref<InputEventMouseButton> mb = e;
		Ref<InputEventJoypadButton> jb = e;
		Ref<InputEventJoypadMotion> jm = e;
		if (k.is_valid()) {
			v = hash_murmur3_one_32((uint32_t)k->get_keycode(), v);
			v = hash_murmur3_one_32((uint32_t)k->get_physical_keycode(), v);
			v = hash_murmur3_one_32((uint32_t)k->get_key_label(), v);
			v = hash_murmur3_one_32((uint32_t)(int64_t)k->get_modifiers_mask(), v);
			v = hash_murmur3_one_32(k->is_command_or_control_autoremap() ? 1 : 0, v);
		} else if (mb.is_valid()) {
			v = hash_murmur3_one_32((uint32_t)mb->get_button_index() + 1000, v);
		} else if (jb.is_valid()) {
			v = hash_murmur3_one_32((uint32_t)jb->get_button_index() + 2000, v);
		} else if (jm.is_valid()) {
			v = hash_murmur3_one_32((uint32_t)jm->get_axis() + 3000, v);
			v = hash_murmur3_one_32(jm->get_axis_value() < 0 ? 1 : 2, v);
		} else {
			v = hash_murmur3_one_32(e->as_text().hash(), v);
		}
		h = hash_murmur3_one_32(v, h);
	}
	return hash_murmur3_one_32((uint32_t)events->size(), h);
}

String HtmlInputGlyphs::action_verb(const StringName &p_action) {
	static const char *verbs[][2] = {
		{ "ui_accept", "accept" },
		{ "ui_select", "select" },
		{ "ui_cancel", "cancel" },
		{ "ui_up", "move up" },
		{ "ui_down", "move down" },
		{ "ui_left", "move left" },
		{ "ui_right", "move right" },
		{ "ui_focus_next", "go to the next item" },
		{ "ui_focus_prev", "go to the previous item" },
		{ "ui_page_up", "page up" },
		{ "ui_page_down", "page down" },
		{ "ui_home", "go to the start" },
		{ "ui_end", "go to the end" },
		{ "ui_menu", "open the menu" },
	};
	const String action = p_action;
	for (const auto &v : verbs) {
		if (action == v[0]) {
			return v[1];
		}
	}
	return (action.begins_with("ui_") ? action.substr(3) : action).replace("_", " ");
}
