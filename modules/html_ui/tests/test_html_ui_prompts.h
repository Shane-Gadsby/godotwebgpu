/**************************************************************************/
/*  test_html_ui_prompts.h                                                */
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

#pragma once

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "servers/display/display_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_screens.h"
#include "modules/html_ui/view/html_accessibility.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

// Controller button prompts (task 290): which binding an action shows on which device, the built-in vector glyphs, the device
// switching rules (last input wins, with hysteresis), live remapping, the accessible name, the script and CSS hooks.

namespace TestHtmlUIPrompts {

using namespace HtmlUI;
using TestHtmlUIScreens::ActionGuard;
using TestHtmlUIScreens::joy_button;
using TestHtmlUIScreens::key;
using TestHtmlUIScreens::make_view;

static Ref<InputEventMouseMotion> motion(float p_dx, float p_dy = 0.0f) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_relative(Vector2(p_dx, p_dy));
	return mm;
}

static Ref<InputEventJoypadMotion> stick(JoyAxis p_axis, float p_value, int p_device = 0) {
	Ref<InputEventJoypadMotion> jm;
	jm.instantiate();
	jm->set_axis(p_axis);
	jm->set_axis_value(p_value);
	jm->set_device(p_device);
	return jm;
}

static Ref<InputEventMouseButton> click(MouseButton p_button, bool p_pressed = true) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_button_index(p_button);
	mb->set_pressed(p_pressed);
	return mb;
}

static Ref<InputEventKey> key_with_ctrl(Key p_key) {
	Ref<InputEventKey> k = key(p_key);
	k->set_ctrl_pressed(true);
	return k;
}

struct DeviceRecorder : public Object {
	Vector<String> log;
	void on(const String &p_device, const String &p_family) {
		log.push_back(p_device + "/" + p_family);
	}
	String joined() const { return String(",").join(log); }
};

// Puts the process-wide device back the way a test found it.
struct DeviceGuard {
	DeviceGuard() {
		HtmlInputDevice::set_locked(false);
		HtmlInputDevice::reset_hysteresis();
		HtmlInputDevice::set_device(HtmlInputDevice::DEVICE_KEYBOARD, HtmlInputDevice::FAMILY_GENERIC);
	}
	~DeviceGuard() {
		HtmlInputDevice::set_locked(false);
		HtmlInputDevice::reset_hysteresis();
		HtmlInputDevice::set_device(HtmlInputDevice::DEVICE_KEYBOARD, HtmlInputDevice::FAMILY_GENERIC);
	}
};

TEST_CASE("[HtmlUI][Prompts] an action shows its binding for the device in use, the first one or all of them") {
	ActionGuard guard;
	guard.add("p_act", key(Key::SPACE));
	guard.add("p_act", click(MouseButton::LEFT));
	guard.add("p_act", joy_button(JoyButton::A, true));
	guard.add("p_act", joy_button(JoyButton::X, true));
	Ref<HtmlInputGlyphs> g;
	g.instantiate();

	Array kb = g->describe_bindings("p_act", "keyboard", "xbox", true);
	REQUIRE(kb.size() == 2);
	CHECK(String(Dictionary(kb[0])["token"]) == "Space");
	CHECK(String(Dictionary(kb[0])["family"]) == "keyboard");
	CHECK(String(Dictionary(kb[1])["token"]) == "mouse_left");
	CHECK(String(Dictionary(kb[1])["family"]) == "mouse");
	CHECK(g->describe_bindings("p_act", "keyboard", "xbox", false).size() == 1);
	CHECK(g->describe_bindings("p_act", "touch", "xbox", false).size() == 1); // touch has no glyphs of its own: the keyboard's

	// The pad's own family picks the art and the names: the bottom button is A, Cross or B.
	Array xbox = g->describe_bindings("p_act", "gamepad", "xbox", true);
	REQUIRE(xbox.size() == 2);
	CHECK(String(Dictionary(xbox[0])["token"]) == "south");
	CHECK(String(Dictionary(xbox[0])["label"]) == "A");
	CHECK(String(Dictionary(xbox[1])["label"]) == "X");
	CHECK(String(Dictionary(g->describe_action("p_act", "gamepad", "playstation"))["label"]) == "Cross");
	CHECK(String(Dictionary(g->describe_action("p_act", "gamepad", "switch"))["label"]) == "B");
	CHECK(String(Dictionary(g->describe_action("p_act", "gamepad", "generic"))["label"]) == "A");
	CHECK(String(Dictionary(g->describe_action("p_act", "gamepad", ""))["family"]) == "generic");
	// With the art bundled a prompt is vector art, without it (html_ui_input_glyphs=no) the text of the same input.
	CHECK(String(Dictionary(xbox[0])["kind"]) == (HtmlInputGlyphs::has_builtin_glyphs() ? "svg" : "text"));
	CHECK(String(Dictionary(xbox[0])["svg"]).begins_with("<svg viewBox=") == HtmlInputGlyphs::has_builtin_glyphs());

	// No binding on the device in use: the other device's, rather than an empty prompt.
	guard.add("p_pad_only", joy_button(JoyButton::Y, true));
	guard.add("p_key_only", key(Key::F7));
	CHECK(String(Dictionary(g->describe_action("p_pad_only", "keyboard", "xbox"))["label"]) == "Y");
	CHECK(String(Dictionary(g->describe_action("p_key_only", "gamepad", "xbox"))["label"]) == "F7");
	CHECK(String(Dictionary(g->describe_action("p_key_only", "gamepad", "xbox"))["device"]) == "keyboard");

	// A chord is its modifiers and its key.
	guard.add("p_chord", key_with_ctrl(Key::S));
	Dictionary chord = g->describe_action("p_chord", "keyboard", "xbox");
	CHECK(String(chord["token"]) == "S");
	REQUIRE(Array(chord["modifiers"]).size() == 1);
	CHECK(String(Dictionary(Array(chord["modifiers"])[0])["token"]) == "Ctrl");

	// Two bindings that draw the same glyph are one prompt; an unknown action, none.
	guard.add("p_twin", joy_button(JoyButton::B, true, 0));
	guard.add("p_twin", joy_button(JoyButton::B, true, 1));
	CHECK(g->describe_bindings("p_twin", "gamepad", "xbox", true).size() == 1);
	CHECK(g->describe_bindings("p_no_such", "gamepad", "xbox", true).size() == 0);
	CHECK(String(g->describe_action("p_no_such", "gamepad", "xbox")["kind"]) == "none");

	// Without a gamepad binding the bottom button accepts and the right one cancels (HtmlView treats them so).
	CHECK(String(Dictionary(g->describe_action("ui_accept", "gamepad", "playstation"))["token"]) == "south");
	CHECK(String(Dictionary(g->describe_action("ui_cancel", "gamepad", "xbox"))["token"]) == "east");
}

TEST_CASE("[HtmlUI][Prompts] the built-in glyphs: vector art for every family, tinted by the element, text when asked for") {
	if (!HtmlInputGlyphs::has_builtin_glyphs()) {
		MESSAGE("built without the bundled glyphs (html_ui_input_glyphs=no): the text fallback is tested by the glyph build option case");
		return;
	}
	Ref<HtmlInputGlyphs> g;
	g.instantiate();
	const char *families[] = { "xbox", "playstation", "switch" };
	const char *tokens[] = { "south", "east", "west", "north", "left_shoulder", "right_shoulder", "left_trigger", "right_trigger", "start", "left_stick", "dpad_up", "dpad_left", "left_stick_up" };
	for (const char *f : families) {
		for (const char *t : tokens) {
			const String svg = HtmlInputGlyphs::builtin_svg(f, t);
			INFO(f << "/" << t);
			CHECK(svg.begins_with("<svg viewBox=\""));
			CHECK(svg.contains("<path d=\""));
			CHECK(svg.ends_with("</svg>"));
		}
	}
	const char *keys[] = { "A", "Z", "0", "9", "F1", "F12", "Enter", "Escape", "Space", "Tab", "Shift", "Ctrl", "Alt", "Left", "Up", "PageUp", ",", "-" };
	for (const char *k : keys) {
		INFO("keyboard/" << k);
		CHECK_FALSE(HtmlInputGlyphs::builtin_svg("keyboard", k).is_empty());
	}
	CHECK_FALSE(HtmlInputGlyphs::builtin_svg("mouse", "mouse_left").is_empty());
	// Art differs by family, and a pad that is none of them draws the Xbox set (SDL's standard layout names it after the Xbox pad).
	CHECK(HtmlInputGlyphs::builtin_svg("xbox", "south") != HtmlInputGlyphs::builtin_svg("playstation", "south"));
	CHECK(HtmlInputGlyphs::builtin_svg("xbox", "south") != HtmlInputGlyphs::builtin_svg("switch", "south"));
	CHECK(HtmlInputGlyphs::builtin_svg("generic", "south") == HtmlInputGlyphs::builtin_svg("xbox", "south"));
	CHECK(HtmlInputGlyphs::builtin_svg("xbox", "no_such_token").is_empty());
	// The white of Kenney's art is currentColor (no fill, the element's fill); only its accents carry a colour of their own.
	const String dpad = HtmlInputGlyphs::builtin_svg("xbox", "dpad_up");
	CHECK(dpad.contains("fill=\"#"));
	CHECK_FALSE(dpad.contains("fill=\"#FFFFFF\""));
	CHECK_FALSE(HtmlInputGlyphs::builtin_svg("xbox", "south").contains("fill="));

	// A set's own SVG wins over the built-in one, its label over both, its texture over all.
	g->set_svg("xbox", "south", "<svg viewBox=\"0 0 8 8\"><path d=\"M0 0 L8 8\"/></svg>");
	CHECK(g->get_svg("xbox", "south").contains("M0 0 L8 8"));
	ActionGuard guard;
	guard.add("p_glyph", joy_button(JoyButton::A, true));
	CHECK(String(Dictionary(g->describe_action("p_glyph", "gamepad", "xbox"))["svg"]).contains("M0 0 L8 8"));
	CHECK(String(Dictionary(g->describe_action("p_glyph", "gamepad", "playstation"))["svg"]).contains("M0 0 L8 8") == false);
	g->set_label("xbox", "south", "Go");
	Dictionary d = g->describe_action("p_glyph", "gamepad", "xbox");
	CHECK(String(d["kind"]) == "svg"); // the SVG of the set still beats a label
	g->set_svg("xbox", "south", String());
	d = g->describe_action("p_glyph", "gamepad", "xbox");
	CHECK(String(d["kind"]) == "text"); // a label the set wrote spells the input out in text
	CHECK(String(d["label"]) == "Go");

	// The project setting turns the built-in art off: the text caps of before.
	ProjectSettings::get_singleton()->set_setting("html_ui/input/glyph_style", 1);
	Ref<HtmlInputGlyphs> plain;
	plain.instantiate();
	d = plain->describe_action("p_glyph", "gamepad", "playstation");
	CHECK(String(d["kind"]) == "text");
	CHECK(String(d["label"]) == "Cross");
	ProjectSettings::get_singleton()->set_setting("html_ui/input/glyph_style", 0);
	CHECK(String(plain->describe_action("p_glyph", "gamepad", "playstation")["kind"]) == "svg");
}

TEST_CASE("[HtmlUI][Prompts] a prompt is an inline SVG sized by font-size and coloured by color") {
	if (!HtmlInputGlyphs::has_builtin_glyphs()) {
		MESSAGE("built without the bundled glyphs (html_ui_input_glyphs=no): the text fallback is tested by the glyph build option case");
		return;
	}
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_draw", joy_button(JoyButton::A, true));
	guard.add("p_draw", key(Key::ENTER));
	HtmlView::set_input_device("gamepad", "playstation");
	HtmlView *view = make_view("<style>godot-input { color: #33cc66; font-size: 20px } #big { font-size: 40px }</style><godot-input id='p' action='p_draw'></godot-input><godot-input id='big' action='p_draw'></godot-input>");
	Ref<HtmlElement> glyph = view->query_selector("#p > svg");
	REQUIRE(glyph.is_valid());
	CHECK(glyph->get_attribute("class") == "-godot-glyph");
	CHECK(glyph->get_attribute("aria-hidden") == "true");
	const Rect2 small_glyph = glyph->get_bounding_rect();
	const Rect2 big = view->query_selector("#big > svg")->get_bounding_rect();
	CHECK(small_glyph.size.y == doctest::Approx(40.0f));
	CHECK(big.size.y == doctest::Approx(80.0f)); // 2em at each font size
	CHECK(glyph->get_computed_style("fill") == "currentcolor"); // inherited from the prompt, and so drawn in its color
	CHECK(view->get_element_by_id("p")->get_computed_style("color") == "rgb(51, 204, 102)");
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-kind") == "svg");
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-family") == "playstation");
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-token") == "south");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] last input wins, with hysteresis: a nudge or a drifting stick does not flip the prompts") {
	DeviceGuard device;
	using D = HtmlInputDevice;
	uint64_t t = 10000;
	D::set_device(D::DEVICE_GAMEPAD, D::FAMILY_XBOX, 0);

	SUBCASE("the mouse has to move, not twitch") {
		CHECK_FALSE(D::note_event(motion(3), t));
		CHECK_FALSE(D::note_event(motion(4), t + 100)); // 7 px in one burst: still under 12
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		CHECK_FALSE(D::note_event(motion(5), t + 1000)); // a second later: the burst is over, counting starts again
		CHECK_FALSE(D::note_event(motion(5.25f), t + 1100)); // 10.25
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		CHECK(D::note_event(motion(4), t + 1200)); // 14: the player moved the mouse
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		CHECK(D::get_family() == D::FAMILY_XBOX); // the pad family is remembered for the next switch back
	}
	SUBCASE("a motion the view sees twice (its input and its gui_input) counts once") {
		CHECK_FALSE(D::note_event(motion(7), t));
		CHECK_FALSE(D::note_event(motion(7), t)); // the same motion in the same frame, a second sight of it: 7, not 14
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		HtmlView *view = make_view("<p>x</p>");
		D::reset_hysteresis();
		Ref<InputEventMouseMotion> a = motion(7);
		view->input(a);
		view->gui_input(a->duplicate());
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		view->input(motion(6)); // a different motion: 13 px
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		memdelete(view);
	}
	SUBCASE("a press switches at once, a release or an echo does not") {
		CHECK(D::note_event(key(Key::A), t));
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		D::set_device(D::DEVICE_GAMEPAD, D::FAMILY_XBOX, 0);
		CHECK_FALSE(D::note_event(key(Key::A, false), t));
		Ref<InputEventKey> echo = key(Key::A);
		echo->set_echo(true);
		CHECK_FALSE(D::note_event(echo, t));
		CHECK_FALSE(D::note_event(click(MouseButton::LEFT, false), t));
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		CHECK(D::note_event(click(MouseButton::LEFT), t));
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		CHECK(D::note_event(joy_button(JoyButton::B, true), t));
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		CHECK_FALSE(D::note_event(joy_button(JoyButton::B, false), t));
	}
	SUBCASE("a stick that rests or drifts past the threshold flips the device once, not every frame") {
		D::set_device(D::DEVICE_KEYBOARD, D::FAMILY_XBOX, 0);
		CHECK_FALSE(D::note_event(stick(JoyAxis::LEFT_X, 0.3f), t)); // under 0.5: drift
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		CHECK(D::note_event(stick(JoyAxis::LEFT_X, 0.6f), t)); // pushed
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		CHECK(D::note_event(key(Key::W), t)); // the player goes back to the keyboard ...
		CHECK_FALSE(D::note_event(stick(JoyAxis::LEFT_X, 0.62f), t)); // ... and the stick, still off centre, does not take it back
		CHECK_FALSE(D::note_event(stick(JoyAxis::LEFT_X, 0.4f), t)); // between the two thresholds: no change
		CHECK_FALSE(D::note_event(stick(JoyAxis::LEFT_X, 0.8f), t)); // back over 0.5 without ever settling under 0.25
		CHECK(D::get_device() == D::DEVICE_KEYBOARD);
		CHECK_FALSE(D::note_event(stick(JoyAxis::LEFT_X, 0.1f), t)); // settles ...
		CHECK(D::note_event(stick(JoyAxis::LEFT_X, 0.7f), t)); // ... and is pushed again
		CHECK(D::get_device() == D::DEVICE_GAMEPAD);
		// Each axis has its own trigger.
		CHECK(D::note_event(key(Key::W), t));
		CHECK(D::note_event(stick(JoyAxis::TRIGGER_RIGHT, 1.0f), t));
	}
	SUBCASE("touch, the events it emulates, and a locked device") {
		CHECK(D::note_event(TestHtmlUIScreens::mouse(Vector2(1, 1), true), t)); // a mouse press from the gamepad: keyboard
		D::set_device(D::DEVICE_TOUCH, D::FAMILY_GENERIC);
		Ref<InputEventMouseButton> emulated = click(MouseButton::LEFT);
		emulated->set_device(InputEvent::DEVICE_ID_EMULATION);
		CHECK_FALSE(D::note_event(emulated, t)); // the touch screen's own mouse
		CHECK(D::get_device() == D::DEVICE_TOUCH);
		D::set_locked(true);
		CHECK_FALSE(D::note_event(key(Key::A), t));
		CHECK(D::get_device() == D::DEVICE_TOUCH);
		D::set_device(D::DEVICE_GAMEPAD, D::FAMILY_SWITCH); // a script still can
		CHECK(D::get_family() == D::FAMILY_SWITCH);
		D::set_locked(false);
		CHECK(D::note_event(key(Key::A), t));
	}
}

TEST_CASE("[HtmlUI][Prompts] prompts follow remapping, device changes and the glyph set while the view idles") {
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_remap", key(Key::F1));
	guard.add("p_remap", joy_button(JoyButton::LEFT_SHOULDER, true));
	HtmlView *view = make_view("<godot-input id='p' action='p_remap'></godot-input>");
	Ref<HtmlElement> prompt = view->get_element_by_id("p");
	CHECK(prompt->get_attribute("data-glyph-label") == "F1");

	// A remap in the InputMap shows on the next frame, with no event and no DOM change to wake the view.
	InputMap *map = InputMap::get_singleton();
	map->action_erase_events("p_remap");
	map->action_add_event("p_remap", key(Key::F5));
	map->action_add_event("p_remap", joy_button(JoyButton::RIGHT_SHOULDER, true));
	view->process_frame_for_test(0.016);
	CHECK(prompt->get_attribute("data-glyph-label") == "F5");
	CHECK(prompt->get_attribute("data-glyph-token") == "F5");

	// Changing a binding's event in place (the key rebinding screen does) counts too.
	Ref<InputEventKey> live = key(Key::F6);
	map->action_erase_events("p_remap");
	map->action_add_event("p_remap", live);
	view->process_frame_for_test(0.016);
	CHECK(prompt->get_attribute("data-glyph-label") == "F6");
	live->set_keycode(Key::F7);
	view->process_frame_for_test(0.016);
	CHECK(prompt->get_attribute("data-glyph-label") == "F7");

	// The player picks up the pad: the same prompt, the pad's glyph; and a pad of another family redraws it.
	map->action_add_event("p_remap", joy_button(JoyButton::LEFT_SHOULDER, true));
	HtmlView::set_input_device("gamepad", "xbox");
	view->process_frame_for_test(0.016);
	CHECK(prompt->get_attribute("data-glyph-label") == "LB");
	HtmlView::set_input_device("gamepad", "playstation");
	view->process_frame_for_test(0.016);
	CHECK(prompt->get_attribute("data-glyph-label") == "L1");
	CHECK(prompt->get_attribute("data-glyph-family") == "playstation");

	// An edit to the glyph set in use is a redraw too.
	Ref<HtmlInputGlyphs> glyphs = HtmlInputGlyphs::get_default();
	glyphs->set_svg("playstation", "left_shoulder", "<svg viewBox=\"0 0 4 4\"><path d=\"M0 0 L4 0 L4 4 Z\"/></svg>");
	view->process_frame_for_test(0.016);
	Ref<HtmlElement> svg = view->query_selector("#p > svg path");
	REQUIRE(svg.is_valid());
	CHECK(svg->get_attribute("d") == "M0 0 L4 0 L4 4 Z");
	glyphs->set_svg("playstation", "left_shoulder", String());
	view->process_frame_for_test(0.016);
	Ref<HtmlElement> after = view->query_selector("#p > svg path");
	if (HtmlInputGlyphs::has_builtin_glyphs()) {
		REQUIRE(after.is_valid());
		CHECK(after->get_attribute("d") != "M0 0 L4 0 L4 4 Z"); // back to the bundled art
	} else {
		CHECK(after.is_null()); // no bundled art to go back to: the text cap
		CHECK(prompt->get_attribute("data-glyph-kind") == "text");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] bindings=\"all\" shows every binding, a chord shows its modifiers, device and family pin a prompt") {
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_multi", key(Key::E));
	guard.add("p_multi", key(Key::ENTER));
	guard.add("p_multi", joy_button(JoyButton::Y, true));
	guard.add("p_chord2", key_with_ctrl(Key::S));
	HtmlView *view = make_view(
			"<godot-input id='one' action='p_multi'></godot-input>"
			"<godot-input id='all' action='p_multi' bindings='all'></godot-input>"
			"<godot-input id='chord' action='p_chord2'></godot-input>"
			"<godot-input id='pin' action='p_multi' device='gamepad' family='switch'></godot-input>");
	// A prompt's glyph is an <svg>, or a text cap in a build without the bundled art (html_ui_input_glyphs=no).
	const String glyph = HtmlInputGlyphs::has_builtin_glyphs() ? "svg" : "span.-godot-glyph";
	CHECK(view->query_selector_all("#one > " + glyph).size() == 1);
	CHECK(view->query_selector_all("#all > " + glyph).size() == 2);
	CHECK(view->query_selector_all("#all > .-godot-glyph-separator").size() == 1);
	CHECK(view->get_element_by_id("all")->get_attribute("data-glyph-label") == "E / Enter");
	CHECK(view->query_selector_all("#chord > " + glyph).size() == 2); // Ctrl and S
	CHECK(view->get_element_by_id("chord")->get_attribute("data-glyph-label") == "Ctrl+S");
	CHECK(view->get_element_by_id("pin")->get_attribute("data-glyph-label") == "X"); // the Switch's north button is X
	HtmlView::set_input_device("gamepad", "playstation");
	view->update_now();
	CHECK(view->get_element_by_id("pin")->get_attribute("data-glyph-label") == "X"); // pinned: the device in use does not matter
	CHECK(view->get_element_by_id("all")->get_attribute("data-glyph-label") == "Triangle");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] the accessible name says what to press and what it does, in the project's language") {
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_jump", key(Key::SPACE));
	guard.add("p_jump", joy_button(JoyButton::A, true));
	guard.add("p_two", key(Key::E));
	guard.add("p_two", key(Key::ENTER));
	HtmlView *view = make_view("<godot-input id='two' action='p_two' bindings='all'></godot-input><godot-input id='a' action='ui_accept'></godot-input><godot-input id='j' action='p_jump' bindings='all'></godot-input><godot-input id='own' action='p_jump' aria-label='Jump, please'></godot-input><godot-input id='none' action='p_no_such'></godot-input>");
	auto name_of = [&](const String &p_id) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		const A11yTree &t = view->get_accessibility().get_tree(true);
		const int i = t.find(e->get_node());
		return i >= 0 ? t.nodes[i].name : String("<none>");
	};
	CHECK(name_of("a") == "Press Enter to accept");
	CHECK(name_of("j") == "Press Space to p jump");
	CHECK(name_of("two") == "Press E or Enter to p two");
	CHECK(view->get_element_by_id("a")->get_attribute("role") == "img");
	CHECK(name_of("own") == "Jump, please"); // the author's name wins, and stays through a device change
	HtmlView::set_input_device("gamepad", "playstation");
	view->update_now();
	CHECK(name_of("a") == "Press Cross to accept");
	CHECK(name_of("own") == "Jump, please");
	CHECK(view->get_element_by_id("none")->get_attribute("aria-label") == "");

	// A translation of the sentence, the action and the key names, picked from the locale.
	Ref<Translation> fr;
	fr.instantiate();
	fr->set_locale("fr");
	fr->add_message("Press {keys} to {action}", "Appuyez sur {keys} pour {action}");
	fr->add_message("accept", "valider");
	fr->add_message("Cross", "Croix");
	TranslationServer *ts = TranslationServer::get_singleton();
	const String old_locale = ts->get_locale();
	ts->add_translation(fr);
	ts->set_locale("fr");
	view->process_frame_for_test(0.016);
	CHECK(name_of("a") == "Appuyez sur Croix pour valider");
	ts->set_locale(old_locale);
	ts->remove_translation(fr);
	view->process_frame_for_test(0.016);
	CHECK(name_of("a") == "Press Cross to accept");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] :-godot-device() knows the families, and input_device_changed says when the device or its family changes") {
	DeviceGuard device;
	HtmlView *view = make_view(
			"<style>#probe { color: rgb(1, 1, 1) }"
			":-godot-device(keyboard) #probe { color: rgb(10, 0, 0) } :-godot-device(gamepad) #probe { color: rgb(0, 10, 0) }"
			":-godot-device(xbox) #probe { color: rgb(0, 0, 11) } :-godot-device(playstation) #probe { color: rgb(0, 0, 12) }"
			":-godot-device(switch) #probe { color: rgb(0, 0, 13) } :-godot-device(generic) #probe { color: rgb(0, 0, 14) }"
			":-godot-device(touch) #probe { color: rgb(0, 0, 15) }</style><div id='probe'>x</div>");
	DeviceRecorder rec;
	view->connect("input_device_changed", callable_mp(&rec, &DeviceRecorder::on));
	Ref<HtmlElement> probe = view->get_element_by_id("probe");
	CHECK(probe->get_computed_style("color") == "rgb(10, 0, 0)");
	struct Case {
		const char *device;
		const char *family;
		const char *color;
	} cases[] = {
		{ "gamepad", "xbox", "rgb(0, 0, 11)" },
		{ "gamepad", "playstation", "rgb(0, 0, 12)" },
		{ "gamepad", "switch", "rgb(0, 0, 13)" },
		{ "gamepad", "generic", "rgb(0, 0, 14)" },
		{ "touch", "generic", "rgb(0, 0, 15)" },
		{ "keyboard", "playstation", "rgb(10, 0, 0)" }, // a pad family means nothing while the keyboard is in use
	};
	for (const Case &c : cases) {
		HtmlView::set_input_device(c.device, c.family);
		view->update_now();
		INFO(c.device << "/" << c.family);
		CHECK(probe->get_computed_style("color") == c.color);
	}
	// Once per change, family included; setting what is already set says nothing.
	CHECK(rec.joined() == "gamepad/xbox,gamepad/playstation,gamepad/switch,gamepad/generic,touch/generic,keyboard/playstation");
	HtmlView::set_input_device("keyboard", "playstation");
	view->update_now();
	CHECK(rec.log.size() == 6);
	// The game can hold the device (a console build, a tutorial): what the player presses is ignored until it lets go.
	HtmlView::set_input_device_locked(true);
	CHECK(HtmlView::is_input_device_locked());
	view->gui_input(TestHtmlUIScreens::joy_button(JoyButton::A, true));
	CHECK(HtmlView::get_input_device() == "keyboard");
	HtmlView::set_input_device_locked(false);
	view->gui_input(TestHtmlUIScreens::joy_button(JoyButton::A, true));
	CHECK(HtmlView::get_input_device() == "gamepad");
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Task 300: the glyph build option, the Apple keyboard, the clock of the hysteresis

// Puts the keyboard the prompts speak back to the machine's own.
struct PlatformGuard {
	explicit PlatformGuard(const String &p_os) { HtmlInputGlyphs::set_platform_override(p_os); }
	~PlatformGuard() { HtmlInputGlyphs::set_platform_override(String()); }
};

TEST_CASE("[HtmlUI][Prompts] the glyph build option: without the bundled art a prompt is text, with it a prompt is vector art") {
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_opt_pad", joy_button(JoyButton::A, true));
	guard.add("p_opt_key", key(Key::ENTER));
	guard.add("p_opt_mod", key(Key::META));
	Ref<HtmlInputGlyphs> g;
	g.instantiate();
	Dictionary pad = g->describe_action("p_opt_pad", "gamepad", "playstation");
	Dictionary kb = g->describe_action("p_opt_key", "keyboard", "generic");
	HtmlView::set_input_device("gamepad", "playstation");
	HtmlView *view = make_view("<godot-input id='pad' action='p_opt_pad'></godot-input><godot-input id='kb' action='p_opt_key' device='keyboard'></godot-input>");
	if (HtmlInputGlyphs::has_builtin_glyphs()) {
		// The default build (html_ui_input_glyphs=yes) carries the art.
		CHECK_FALSE(HtmlInputGlyphs::builtin_svg("keyboard", "Enter").is_empty());
		CHECK(String(pad["kind"]) == "svg");
		CHECK(String(kb["kind"]) == "svg");
		CHECK(view->get_element_by_id("pad")->get_attribute("data-glyph-kind") == "svg");
		CHECK(view->query_selector_all("#pad > svg").size() == 1);
	} else {
		// html_ui_input_glyphs=no: no table in the binary, the text caps of the Text glyph style, the label still names the input.
		CHECK(HtmlInputGlyphs::builtin_svg("keyboard", "Enter").is_empty());
		CHECK(HtmlInputGlyphs::builtin_svg("xbox", "south").is_empty());
		CHECK(HtmlInputGlyphs::builtin_svg("mouse", "mouse_left").is_empty());
		CHECK(String(pad["kind"]) == "text");
		CHECK(String(pad["label"]) == "Cross");
		CHECK(String(kb["kind"]) == "text");
		CHECK(String(kb["label"]) == "Enter");
		CHECK(view->get_element_by_id("pad")->get_attribute("data-glyph-kind") == "text");
		CHECK(view->get_element_by_id("pad")->get_attribute("data-glyph-label") == "Cross");
		CHECK(view->query_selector_all("#pad > svg").size() == 0);
		CHECK(view->query_selector_all("#pad > span.-godot-glyph").size() == 1);
		CHECK(view->query_selector_all("#kb > span.-godot-glyph").size() == 1);
		// A set that brings its own art still draws it.
		g->set_svg("playstation", "south", "<svg viewBox=\"0 0 8 8\"><path d=\"M0 0 L8 8\"/></svg>");
		CHECK(String(g->describe_action("p_opt_pad", "gamepad", "playstation")["kind"]) == "svg");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] an Apple keyboard has Command and Option, with glyphs of their own; other keyboards keep Meta, Windows and Alt") {
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_cmd_key", key(Key::META));
	guard.add("p_opt_key", key(Key::ALT));
	Ref<InputEventKey> chord = key(Key::K);
	chord->set_meta_pressed(true);
	chord->set_alt_pressed(true);
	guard.add("p_chord_mac", chord);
	Ref<InputEventKey> autoremap = key(Key::S);
	autoremap->set_command_or_control_autoremap(true);
	guard.add("p_save", autoremap);
	Ref<HtmlInputGlyphs> g;
	g.instantiate();
	const auto modifier_labels = [&](const char *p_action) {
		Vector<String> out;
		Dictionary d = g->describe_action(p_action, "keyboard", "generic");
		Array mods = d["modifiers"];
		for (int i = 0; i < mods.size(); i++) {
			out.push_back(String(Dictionary(mods[i])["token"]));
		}
		return String(",").join(out);
	};

	SUBCASE("macOS") {
		PlatformGuard mac("macOS");
		CHECK(HtmlInputGlyphs::token_for_event(key(Key::META)) == "Command");
		CHECK(HtmlInputGlyphs::token_for_event(key(Key::ALT)) == "Option");
		Dictionary cmd = g->describe_action("p_cmd_key", "keyboard", "generic");
		Dictionary opt = g->describe_action("p_opt_key", "keyboard", "generic");
		CHECK(String(cmd["token"]) == "Command");
		CHECK(String(cmd["label"]) == "Command");
		CHECK(String(opt["token"]) == "Option");
		CHECK(String(opt["label"]) == "Option");
		CHECK(modifier_labels("p_chord_mac") == "Option,Command"); // Alt then Meta, as the key caps read on a Mac keyboard
		CHECK(modifier_labels("p_save") == "Command"); // Ctrl or Cmd on every platform is Command here
		Dictionary save = g->describe_action("p_save", "keyboard", "generic");
		CHECK(String(save["token"]) == "S");
		if (HtmlInputGlyphs::has_builtin_glyphs()) {
			// Their own art, not the Windows logo or the plain Alt key.
			const String command_svg = HtmlInputGlyphs::builtin_svg("keyboard", "Command");
			const String option_svg = HtmlInputGlyphs::builtin_svg("keyboard", "Option");
			CHECK_FALSE(command_svg.is_empty());
			CHECK_FALSE(option_svg.is_empty());
			CHECK(command_svg != HtmlInputGlyphs::builtin_svg("keyboard", "Meta"));
			CHECK(option_svg != HtmlInputGlyphs::builtin_svg("keyboard", "Alt"));
			CHECK(String(cmd["kind"]) == "svg");
			CHECK(String(cmd["svg"]) == command_svg);
			CHECK(String(opt["svg"]) == option_svg);
			Array mods = Dictionary(g->describe_action("p_chord_mac", "keyboard", "generic"))["modifiers"];
			REQUIRE(mods.size() == 2);
			CHECK(String(Dictionary(mods[0])["svg"]) == option_svg);
			CHECK(String(Dictionary(mods[1])["svg"]) == command_svg);
		}
		// In a view: the glyph element carries the token and the accessible name speaks it.
		HtmlView::set_input_device("keyboard", "generic");
		HtmlView *view = make_view("<godot-input id='c' action='p_cmd_key'></godot-input><godot-input id='save' action='p_save'></godot-input>");
		CHECK(view->get_element_by_id("c")->get_attribute("data-glyph-token") == "Command");
		CHECK(view->get_element_by_id("c")->get_attribute("data-glyph-label") == "Command");
		CHECK(view->get_element_by_id("save")->get_attribute("data-glyph-label") == "Command+S");
		memdelete(view);
	}
	SUBCASE("Linux and Windows") {
		PlatformGuard other("Linux");
		CHECK(HtmlInputGlyphs::token_for_event(key(Key::META)) == "Meta");
		CHECK(HtmlInputGlyphs::token_for_event(key(Key::ALT)) == "Alt");
		CHECK(modifier_labels("p_chord_mac") == "Alt,Meta");
		CHECK(modifier_labels("p_save") == "Ctrl"); // the autoremapped Ctrl or Cmd is Ctrl
		PlatformGuard windows("Windows");
		CHECK(HtmlInputGlyphs::token_for_event(key(Key::META)) == "Windows");
		CHECK(modifier_labels("p_chord_mac") == "Alt,Windows");
		if (HtmlInputGlyphs::has_builtin_glyphs()) {
			CHECK(HtmlInputGlyphs::builtin_svg("keyboard", "Windows") == HtmlInputGlyphs::builtin_svg("keyboard", "Meta"));
		}
	}
}

namespace {
// Counts what the engine logs as an error, to tell a quiet lookup from one that prints "Not supported by this display server".
struct ErrorCounter {
	int errors = 0;
	String last;
	ErrorHandlerList handler;
	ErrorCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCounter() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorCounter *self = (ErrorCounter *)p_self;
		if (p_type == ERR_HANDLER_ERROR) {
			self->errors++;
			self->last = String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error);
		}
	}
};

static Ref<InputEventKey> physical_key(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_physical_keycode(p_key); // what the key map of a project saves: the position, with no keycode
	return k;
}
} //namespace

TEST_CASE("[HtmlUI][Prompts][SceneTree] a display server with no keyboard layout names a physical key as it is, without an error, and a page that changes does not ask again") {
	// The test display server has no layouts, as the web, headless and Android ones have none: the base DisplayServer answers
	// keyboard_get_keycode_from_physical() with an error on every call (the web console filled with 285 of them in 20 seconds).
	REQUIRE(DisplayServer::get_singleton() != nullptr);
	REQUIRE(DisplayServer::get_singleton()->keyboard_get_layout_count() == 0);
	DeviceGuard device;
	ActionGuard guard;
	guard.add("p_phys", physical_key(Key::W));
	guard.add("p_phys_b", physical_key(Key::SPACE));
	ErrorCounter errors;

	CHECK(HtmlInputGlyphs::token_for_event(physical_key(Key::W)) == "W");
	CHECK(HtmlInputGlyphs::keyboard_layout() == -1);
	CHECK(errors.errors == 0);

	HtmlView *view = make_view("<p id='hud'>0</p><godot-input id='a' action='p_phys'></godot-input><godot-input id='b' action='p_phys_b'></godot-input>");
	CHECK(view->get_element_by_id("a")->get_attribute("data-glyph-token") == "W");
	CHECK(view->get_element_by_id("b")->get_attribute("data-glyph-token") == "Space");
	CHECK(errors.errors == 0);

	// A HUD that changes the page every frame brings the prompts into the sync every frame; the prompts themselves are the same,
	// so their keys are not named again.
	const uint64_t before = HtmlInputGlyphs::physical_key_lookups();
	Ref<HtmlElement> hud = view->get_element_by_id("hud");
	for (int i = 1; i <= 40; i++) {
		hud->set_text_content(itos(i));
		view->process_frame_for_test(0.016);
	}
	CHECK(HtmlInputGlyphs::physical_key_lookups() == before);
	CHECK(errors.errors == 0);

	// A remap is still noticed, and names the new key once.
	InputMap *map = InputMap::get_singleton();
	map->action_erase_events("p_phys");
	map->action_add_event("p_phys", physical_key(Key::A));
	view->process_frame_for_test(0.016);
	CHECK(view->get_element_by_id("a")->get_attribute("data-glyph-token") == "A");
	CHECK(HtmlInputGlyphs::physical_key_lookups() - before <= 4);
	CHECK(errors.errors == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Prompts] the hysteresis runs on the wall clock: a paused or slowed game does not stretch the burst window") {
	// The window exists to tell a hand's burst of movement from a desk's shake, so it counts the player's time, not the game's:
	// the pause menu is where prompts matter most, and it runs with the game's clock stopped. note_event() defaults to the
	// operating system's tick count, which Engine::time_scale does not touch.
	DeviceGuard device;
	using D = HtmlInputDevice;
	struct TimeScaleGuard {
		double saved = Engine::get_singleton()->get_time_scale();
		~TimeScaleGuard() { Engine::get_singleton()->set_time_scale(saved); }
	} time_scale;
	Engine::get_singleton()->set_time_scale(0.0); // as a pause menu that stops the game's time leaves it
	D::set_device(D::DEVICE_GAMEPAD, D::FAMILY_XBOX, 0);
	CHECK_FALSE(D::note_event(motion(7))); // the default clock
	OS::get_singleton()->delay_usec(350 * 1000); // past the 300 ms window on the wall clock; the game clock has not moved
	CHECK_FALSE(D::note_event(motion(7.5f))); // a new burst: 7.5, not 14.5
	CHECK(D::get_device() == D::DEVICE_GAMEPAD);
	CHECK(D::note_event(motion(6))); // the same burst, straight away: 13.5, the player moved the mouse
	CHECK(D::get_device() == D::DEVICE_KEYBOARD);
}

} // namespace TestHtmlUIPrompts
