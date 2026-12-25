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
	// Called after the device or the family changed (the HtmlUI singleton's signal).
	static void set_changed_callback(void (*p_callback)());
	// How many times a project setting was read to judge an event (tests: a stick held over must not read them per event).
	static uint64_t get_setting_reads_for_test();
	static String device_name(Device p_device);
	static String family_name(Family p_family);
	static Device device_from_name(const String &p_name);
	static Family family_from_name(const String &p_name);

	// Sets the device explicitly (tests, scripts, a game that knows better). p_joypad -1 keeps the last one.
	static void set_device(Device p_device, Family p_family = FAMILY_GENERIC, int p_joypad = -1);
	// Looks at an input event and switches the device when it says the player moved to another one: last input wins. True when it
	// changed. A press (key, mouse button, pad button, touch) switches at once; the signals that also happen without a player do
	// not: a mouse moves only after `html_ui/input/device_switch/mouse_distance` pixels in one burst, and a stick or trigger only
	// by crossing `axis_engage` after it was back under `axis_release` (a Schmitt trigger, so a stick that rests off centre or
	// drifts around the threshold cannot flip prompts back and forth). Events a touch screen emulates (the emulation device) are
	// ignored, and so is everything while the device is locked. p_now_msec is the clock (0: the engine's), for tests.
	static bool note_event(const Ref<InputEvent> &p_event, uint64_t p_now_msec = 0);
	// While locked, input events no longer change the device; set_device() still does. A game that wants one glyph family
	// whatever the player uses (a console build, a tutorial) locks it.
	static void set_locked(bool p_locked);
	static bool is_locked();
	// Forgets the half-seen motion (the mouse distance and which stick axes are past their threshold).
	static void reset_hysteresis();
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
//
// A glyph is, in the order the element tries them: a texture of the set; an SVG of the set (markup with `currentColor`, so `color`
// tints it); the label of the set when it overrides one; the built-in Kenney vector glyph (unless the project setting
// `html_ui/input/glyph_style` says Text); the label as text.
class HtmlInputGlyphs : public Resource {
	GDCLASS(HtmlInputGlyphs, Resource);

	Dictionary textures; // "<family>/<token>" -> Texture2D
	Dictionary svgs; // "<family>/<token>" -> String (inline <svg> markup)
	Dictionary labels; // "<family>/<token>" -> String
	uint32_t revision = 1;

	Dictionary _describe_glyph(const String &p_family, const String &p_token, bool p_pad) const;
	Dictionary _describe_event(const Ref<InputEvent> &p_event, const String &p_pad_family) const;
	// What scripts call: HtmlUI.InputDevice and HtmlUI.GamepadFamily values, or the names they replace (deprecated).
	Dictionary _describe_action_bind(const String &p_action, const Variant &p_device, const Variant &p_family) const;
	Array _describe_bindings_bind(const String &p_action, const Variant &p_device, const Variant &p_family, bool p_all) const;

protected:
	static void _bind_methods();

public:
	void set_textures(const Dictionary &p_textures);
	Dictionary get_textures() const { return textures; }
	void set_labels(const Dictionary &p_labels);
	Dictionary get_labels() const { return labels; }
	void set_svgs(const Dictionary &p_svgs);
	Dictionary get_svgs() const { return svgs; }
	// Bumped by every change, so a view knows to redraw its prompts.
	uint32_t get_revision() const { return revision; }

	void set_texture(const String &p_family, const String &p_token, const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture(const String &p_family, const String &p_token) const;
	void set_svg(const String &p_family, const String &p_token, const String &p_svg);
	String get_svg(const String &p_family, const String &p_token) const;
	void set_label(const String &p_family, const String &p_token, const String &p_label);
	// This set's label, else the built-in one (the empty string when neither knows the input).
	String get_label(const String &p_family, const String &p_token) const;

	// What to draw for an action on a device: {"kind": "svg" | "texture" | "text" | "none", "texture": Texture2D, "svg": String,
	// "label": String, "token": String, "family": String, "device": "keyboard" | "gamepad", "modifiers": Array of the same for
	// Ctrl, Shift, Alt and Meta}. p_device is "keyboard", "gamepad" or "touch"; p_family names the gamepad family. The first
	// binding of that device (an action with none for it shows its first one on the other device, rather than nothing).
	Dictionary describe_action(const String &p_action, const String &p_device, const String &p_family) const;
	// The same for every binding of the action on that device (p_all) or just the first, as an Array of those dictionaries.
	// Bindings that show the same glyph appear once; an action without bindings gives an empty Array.
	Array describe_bindings(const String &p_action, const String &p_device, const String &p_family, bool p_all = true) const;

	static Ref<HtmlInputGlyphs> get_default();
	static void free_default(); // at module shutdown
	// The set the project setting names, else the default one.
	static Ref<HtmlInputGlyphs> get_active();
	// The glyph token of an input event (a key's name without modifiers, `mouse_left`, `south`, `left_stick_up`, ...), or "".
	static String token_for_event(const Ref<InputEvent> &p_event);
	static String builtin_label(const String &p_family, const String &p_token);
	// The built-in Kenney vector glyph as inline <svg> markup (paths in `currentColor`), or "" when the token has none.
	static String builtin_svg(const String &p_family, const String &p_token);
	// Whether this build carries the built-in glyphs (the `html_ui_input_glyphs` scons option, on by default). Without them every
	// prompt that no glyph set supplies art for is text.
	static bool has_builtin_glyphs();
	// Names the operating system whose keyboard the prompts speak ("macOS" has Command and Option; anything else Meta or Windows and
	// Alt), or "" for the machine's own. For tests of a layout the machine does not have.
	static void set_platform_override(const String &p_os_name);
	// Whether the built-in set draws icons (project setting `html_ui/input/glyph_style`: Icons, the default, or Text).
	static bool icons_enabled();
	// The index of the keyboard layout in use, or -1 when the display server has none to ask (the web): a prompt that shows a
	// physical key as the layout prints it reads it again when this changes.
	static int keyboard_layout();
	// How many times a key that is bound by its physical position has been named for a glyph, whether the display server was asked
	// or has no layout to ask (a count for tests and profiling).
	static uint64_t physical_key_lookups();
	// Changes whenever the bindings of an action do (an InputMap edit, a remap), so a view can notice without a signal.
	static uint32_t bindings_signature(const StringName &p_action);
	// "accept" for ui_accept, "jump" for jump, "move up" for ui_up: what the action is called in "Press A to accept".
	static String action_verb(const StringName &p_action);
};
