/**************************************************************************/
/*  html_input_glyphs.h                                                   */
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
#include "core/io/resource.h"
#include "scene/resources/texture.h"

// Which device the player last used, process-wide (every HtmlView reads it, every view that sees an input event writes it),
// and which family of gamepad that is. Prompts (<godot-input>), the `:-godot-device()` pseudo-class and haptics follow it.
class HtmlInputDevice {
public:
	enum Device {
		DEVICE_KEYBOARD, // keyboard and mouse
		DEVICE_GAMEPAD,
		DEVICE_TOUCH,
	};
	enum Family {
		FAMILY_GENERIC,
		FAMILY_XBOX,
		FAMILY_PLAYSTATION,
		FAMILY_SWITCH,
	};

	static Device get_device();
	static Family get_family();
	static int get_joypad();
	// Bumped every time the device or the family changes, so a view knows when to refresh its prompts.
	static uint32_t get_serial();
	static String device_name(Device p_device);
	static String family_name(Family p_family);
	static Device device_from_name(const String &p_name);
	static Family family_from_name(const String &p_name);

	// Sets the device explicitly (tests, scripts, a game that knows better). p_joypad -1 keeps the last one.
	static void set_device(Device p_device, Family p_family = FAMILY_GENERIC, int p_joypad = -1);
	// Looks at an input event and switches the device when it says the player moved to another one. True when it changed.
	static bool note_event(const Ref<InputEvent> &p_event);
	// The InputMap actions an input event presses or releases. The engine's default map has no gamepad button for `ui_accept` and
	// `ui_cancel`, so while the project has none either, the bottom face button counts as `ui_accept` and the right one as
	// `ui_cancel`, as HtmlView has always treated the bottom one.
	static void actions_for_event(const Ref<InputEvent> &p_event, Vector<StringName> &r_actions);
	// The button that stands for an action without a gamepad binding of its own, or null.
	static Ref<InputEvent> implied_gamepad_event(const StringName &p_action);
	// Family from a joypad's name and its SDL GUID (vendor id in bytes 4 and 5).
	static Family family_for(const String &p_name, const String &p_guid);
	static Family family_for_joypad(int p_device);
};

// A set of input glyphs: for each device family a texture and a label per input. HtmlView's <godot-input> element draws
// the label of the built-in set (a key cap made of text and CSS), or the texture when the set has one. The set in use is the
// resource named by the project setting `html_ui/input/glyphs`; a set only needs the glyphs it wants to replace.
//
// Families are `keyboard`, `mouse`, `xbox`, `playstation`, `switch` and `generic` (any other gamepad). Tokens name the input:
// the key's name (`Enter`, `Escape`, `A`), `mouse_left`, `mouse_right`, `mouse_middle`, `mouse_wheel_up`, `mouse_wheel_down`,
// and for gamepads `south`, `east`, `west`, `north` (the face buttons by position), `back`, `start`, `guide`, `left_shoulder`,
// `right_shoulder`, `left_stick`, `right_stick`, `dpad_up`, `dpad_down`, `dpad_left`, `dpad_right`, `touchpad`, `misc1`,
// `left_trigger`, `right_trigger` and `left_stick_left` ... `right_stick_down`.
class HtmlInputGlyphs : public Resource {
	GDCLASS(HtmlInputGlyphs, Resource);

	Dictionary textures; // "<family>/<token>" -> Texture2D
	Dictionary labels; // "<family>/<token>" -> String

protected:
	static void _bind_methods();

public:
	void set_textures(const Dictionary &p_textures);
	Dictionary get_textures() const { return textures; }
	void set_labels(const Dictionary &p_labels);
	Dictionary get_labels() const { return labels; }

	void set_texture(const String &p_family, const String &p_token, const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture(const String &p_family, const String &p_token) const;
	void set_label(const String &p_family, const String &p_token, const String &p_label);
	// This set's label, else the built-in one (the empty string when neither knows the input).
	String get_label(const String &p_family, const String &p_token) const;

	// What to draw for an action on a device: {"kind": "texture" | "text" | "none", "texture": Texture2D, "label": String,
	// "token": String, "family": String}. p_device is "keyboard", "gamepad" or "touch"; p_family names the gamepad family.
	Dictionary describe_action(const String &p_action, const String &p_device, const String &p_family) const;

	static Ref<HtmlInputGlyphs> get_default();
	static void free_default(); // at module shutdown
	// The set the project setting names, else the default one.
	static Ref<HtmlInputGlyphs> get_active();
	static String token_for_event(const Ref<InputEvent> &p_event);
	static String builtin_label(const String &p_family, const String &p_token);
};
