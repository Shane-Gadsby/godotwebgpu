/**************************************************************************/
/*  test_html_ui_lottie_state_machine.h                                   */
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

#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/dotlottie.h"
#include "modules/html_ui/view/dotlottie_state_machine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/lottie_json.h"
#include "modules/html_ui/view/lottie_texture.h"

// Task 375: dotLottie state machines (view/dotlottie_state_machine.*, the machine of dotlottie-rs 0.1.x), the player's bounce mode and
// loop count and its tweens (view/lottie_player.*). tests/lottie/samples/statemachine.lottie holds a machine called "demo" over a 100x100
// animation of three markers (a, b, c: a third of a second each) and a 40x40 "button" layer at 10,10; state_machine_scenarios.json lists
// steps that dotlottie-web played in Chrome (state_machine_reference.mjs) to make state_machine_reference.json: the events and states
// that must come out here, in order. A build without the `lottie` option or the zip module skips what needs them.

namespace TestHtmlUILottieStateMachine {

using namespace HtmlUI;

static const char *SAMPLES = "res://modules/html_ui/tests/lottie/samples/";
static const char *TESTS = "res://modules/html_ui/tests/lottie/";

#define SKIP_WITHOUT_MACHINES() \
	if (!LottiePlayer::is_supported() || !DotLottie::is_supported()) { \
		MESSAGE("built without the lottie option or the zip module: skipped"); \
		return; \
	}

// A player on the sample's animation, drawn once so its layers have boxes, and the machine the file names.
struct Rig {
	LottiePlayer player;
	DotLottie::Info info;
	DotLottieStateMachine machine;
	Vector<String> log;

	bool load(const String &p_machine_json = String()) {
		Vector<uint8_t> json;
		if (DotLottie::read(String(SAMPLES) + "statemachine.lottie", json, &info) != OK || player.load(json.ptr(), json.size()) != OK) {
			return false;
		}
		player.get_texture(Vector2i(100, 100));
		String message;
		const String text = p_machine_json.is_empty() ? info.state_machines["demo"] : p_machine_json;
		if (machine.parse(text, message) != OK) {
			MESSAGE(message.utf8().get_data());
			return false;
		}
		machine.set_player(&player);
		return true;
	}

	static String fmt(const Variant &p_value) {
		if (p_value.get_type() == Variant::BOOL) {
			return bool(p_value) ? "true" : "false";
		}
		if (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) {
			const double rounded = Math::round((double)p_value * 1000.0) / 1000.0;
			return rounded == Math::floor(rounded) ? String::num_int64((int64_t)rounded) : String::num(rounded);
		}
		return String(p_value);
	}

	// What the machine made since the last call, as the references write it (the start and stop events are left out: dotlottie-web
	// delivers those through a microtask, so their place among the others is not the machine's).
	void collect() {
		for (const DotLottieStateMachine::Event &e : machine.take_events()) {
			switch (e.type) {
				case DotLottieStateMachine::Event::TRANSITION:
					log.push_back("transition:" + e.from + ">" + e.to);
					break;
				case DotLottieStateMachine::Event::STATE_ENTERED:
					log.push_back("enter:" + e.name);
					break;
				case DotLottieStateMachine::Event::STATE_EXIT:
					log.push_back("exit:" + e.name);
					break;
				case DotLottieStateMachine::Event::INPUT_CHANGED:
					log.push_back("input:" + e.name + ":" + fmt(e.old_value) + ">" + fmt(e.new_value));
					break;
				case DotLottieStateMachine::Event::INPUT_FIRED:
					log.push_back("fired:" + e.name);
					break;
				case DotLottieStateMachine::Event::CUSTOM:
					log.push_back("custom:" + e.name);
					break;
				case DotLottieStateMachine::Event::ERROR:
					log.push_back("error:" + e.name);
					break;
				default:
					break;
			}
		}
	}

	// Frames of the page's clock (60 a second), each one drawn, as the media host does.
	void advance_ms(int p_ms) {
		const int frames = (int)Math::round(p_ms / (1000.0 / 60.0));
		for (int i = 0; i < frames; i++) {
			machine.tick(1.0 / 60.0);
			player.render_current();
			collect();
		}
	}
};

static DotLottieStateMachine::PointerKind pointer_kind(const String &p_kind) {
	if (p_kind == "down") {
		return DotLottieStateMachine::POINTER_DOWN;
	}
	if (p_kind == "up") {
		return DotLottieStateMachine::POINTER_UP;
	}
	if (p_kind == "move") {
		return DotLottieStateMachine::POINTER_MOVE;
	}
	if (p_kind == "enter") {
		return DotLottieStateMachine::POINTER_ENTER;
	}
	if (p_kind == "exit") {
		return DotLottieStateMachine::POINTER_EXIT;
	}
	return DotLottieStateMachine::POINTER_CLICK;
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] the events and states follow dotlottie-web in Chrome, scenario by scenario") {
	SKIP_WITHOUT_MACHINES();
	Ref<JSON> scenarios_json, reference_json;
	scenarios_json.instantiate();
	reference_json.instantiate();
	REQUIRE(scenarios_json->parse(FileAccess::get_file_as_string(String(TESTS) + "state_machine_scenarios.json")) == OK);
	REQUIRE(reference_json->parse(FileAccess::get_file_as_string(String(TESTS) + "state_machine_reference.json")) == OK);
	const Array scenarios = Dictionary(scenarios_json->get_data())["scenarios"];
	const Dictionary reference = Dictionary(reference_json->get_data())["scenarios"];
	REQUIRE(scenarios.size() >= 7);
	for (const Variant &sv : scenarios) {
		const Dictionary scenario = sv;
		const String name = scenario["name"];
		CAPTURE(name);
		REQUIRE(reference.has(name));
		Rig rig;
		REQUIRE(rig.load());
		Vector<String> states;
		for (const Variant &stv : Array(scenario["steps"])) {
			const Dictionary step = stv;
			const String op = step["op"];
			if (op == "start") {
				rig.machine.start();
			} else if (op == "stop") {
				rig.machine.stop();
			} else if (op == "input") {
				const Variant v = step["value"];
				if (v.get_type() == Variant::BOOL) {
					rig.machine.set_boolean_input(step["name"], v);
				} else if (v.get_type() == Variant::STRING) {
					rig.machine.set_string_input(step["name"], v);
				} else {
					rig.machine.set_numeric_input(step["name"], (float)(double)v);
				}
			} else if (op == "reset") {
				rig.machine.reset_input(step["name"]);
			} else if (op == "fire") {
				rig.machine.fire(step["name"]);
			} else if (op == "override") {
				rig.machine.override_state(step["state"]);
			} else if (op == "pointer") {
				rig.machine.post_pointer(pointer_kind(step["kind"]), Vector2((float)(double)step["x"], (float)(double)step["y"]));
			} else if (op == "wait") {
				rig.advance_ms((int)step["ms"]);
			}
			rig.collect();
			states.push_back(op + (step.has("name") ? ":" + String(step["name"]) : String()) + "=" + rig.machine.get_current_state());
		}
		// The reference's start and stop events are in its list too; ours are not (see Rig::collect()).
		Vector<String> expected;
		const Dictionary ref = reference[name];
		for (const Variant &e : Array(ref["events"])) {
			if (String(e) != "start" && String(e) != "stop") {
				expected.push_back(e);
			}
		}
		CHECK(rig.log == expected);
		Vector<String> expected_states;
		for (const Variant &s : Array(ref["states"])) {
			expected_states.push_back(s);
		}
		CHECK(states == expected_states);
	}
}

// ---- A state's backgroundColor, SetTheme and OpenUrl, against dotlottie-web (state_machine_extras_*) ----

// What the test's URL opener was asked to open (in place of the OS), in order.
static Vector<String> opened_urls;
static Error record_opened_url(const String &p_url) {
	opened_urls.push_back(p_url);
	return OK;
}

// A rig on statemachine_extras.lottie: a theme setter like the hosts', and a collect() that opens what OpenUrl allowed.
struct ExtrasRig : Rig {
	String theme;
	String applied;
	bool load_extras() {
		Vector<uint8_t> json;
		if (DotLottie::read(String(SAMPLES) + "statemachine_extras.lottie", json, &info) != OK || player.load(json.ptr(), json.size()) != OK) {
			return false;
		}
		player.get_texture(Vector2i(100, 100));
		String message;
		if (machine.parse(info.state_machines["extras"], message) != OK) {
			return false;
		}
		machine.set_player(&player);
		machine.set_theme_setter([this](const String &p_theme) {
			const String *slots = p_theme.is_empty() ? nullptr : info.themes.getptr(p_theme);
			if (!p_theme.is_empty() && !slots) {
				return false;
			}
			// dotLottie's setTheme() lays the theme over what the last one left
			applied = slots ? DotLottie::merge_slots(applied, *slots) : String();
			player.set_slots(applied);
			theme = p_theme;
			return true;
		});
		machine.set_open_url_policy(Vector<String>({ "example.com/*" }), true);
		DotLottieStateMachine::set_url_opener(record_opened_url);
		opened_urls.clear();
		return true;
	}
	void collect_with_urls() {
		for (const DotLottieStateMachine::Event &e : machine.take_events()) {
			if (e.type == DotLottieStateMachine::Event::INTERNAL) {
				const int before = opened_urls.size();
				DotLottieStateMachine::open_url_message(e.name);
				if (opened_urls.size() > before) {
					log.push_back("open:" + opened_urls[opened_urls.size() - 1]);
				}
				continue;
			}
			// the others, as Rig::collect() writes them
			switch (e.type) {
				case DotLottieStateMachine::Event::TRANSITION:
					log.push_back("transition:" + e.from + ">" + e.to);
					break;
				case DotLottieStateMachine::Event::STATE_ENTERED:
					log.push_back("enter:" + e.name);
					break;
				case DotLottieStateMachine::Event::STATE_EXIT:
					log.push_back("exit:" + e.name);
					break;
				case DotLottieStateMachine::Event::INPUT_CHANGED:
					log.push_back("input:" + e.name + ":" + fmt(e.old_value) + ">" + fmt(e.new_value));
					break;
				case DotLottieStateMachine::Event::INPUT_FIRED:
					log.push_back("fired:" + e.name);
					break;
				default:
					break;
			}
		}
	}
};

TEST_CASE("[HtmlUI][Lottie][StateMachine] a state's backgroundColor, SetTheme and OpenUrl act as in dotlottie-web in Chrome") {
	SKIP_WITHOUT_MACHINES();
	Ref<JSON> scenarios_json, reference_json;
	scenarios_json.instantiate();
	reference_json.instantiate();
	REQUIRE(scenarios_json->parse(FileAccess::get_file_as_string(String(TESTS) + "state_machine_extras_scenarios.json")) == OK);
	REQUIRE(reference_json->parse(FileAccess::get_file_as_string(String(TESTS) + "state_machine_extras_reference.json")) == OK);
	const Array scenarios = Dictionary(scenarios_json->get_data())["scenarios"];
	const Dictionary reference = Dictionary(reference_json->get_data())["scenarios"];
	REQUIRE(scenarios.size() == 2);
	for (const Variant &sv : scenarios) {
		const Dictionary scenario = sv;
		const String name = scenario["name"];
		CAPTURE(name);
		REQUIRE(reference.has(name));
		ExtrasRig rig;
		REQUIRE(rig.load_extras());
		const Dictionary ref = reference[name];
		const Array ref_probes = ref.has("probes") ? Array(ref["probes"]) : Array();
		int probe_index = 0;
		Vector<String> states;
		for (const Variant &stv : Array(scenario["steps"])) {
			const Dictionary step = stv;
			const String op = step["op"];
			if (op == "start") {
				rig.machine.start();
			} else if (op == "stop") {
				rig.machine.stop();
			} else if (op == "input") {
				const Variant v = step["value"];
				if (v.get_type() == Variant::STRING) {
					rig.machine.set_string_input(step["name"], v);
				}
			} else if (op == "fire") {
				rig.machine.fire(step["name"]);
			} else if (op == "pointer") {
				rig.machine.post_pointer(pointer_kind(step["kind"]), Vector2((float)(double)step["x"], (float)(double)step["y"]));
			} else if (op == "probe") {
				rig.player.render_current();
				REQUIRE(probe_index < ref_probes.size());
				const Dictionary want = ref_probes[probe_index++];
				CHECK(rig.theme == String(want["theme"]));
				const Array points = step["points"];
				const Array want_px = want["px"];
				Ref<Image> image = rig.player.get_image();
				REQUIRE(image.is_valid());
				for (int i = 0; i < points.size(); i++) {
					const Array pt = points[i];
					const Array rgba = want_px[i];
					const Color c = image->get_pixel((int)(double)pt[0], (int)(double)pt[1]);
					const int got[4] = { int(Math::round(c.r * 255.0f)), int(Math::round(c.g * 255.0f)), int(Math::round(c.b * 255.0f)), int(Math::round(c.a * 255.0f)) };
					for (int ch = 0; ch < 4; ch++) {
						INFO("probe ", probe_index - 1, " point ", i, " channel ", ch);
						CHECK(Math::abs(got[ch] - (int)(double)rgba[ch]) <= 3);
					}
				}
			}
			rig.collect_with_urls();
			states.push_back(op + (step.has("name") ? ":" + String(step["name"]) : String()) + "=" + rig.machine.get_current_state());
		}
		Vector<String> expected;
		for (const Variant &e : Array(ref["events"])) {
			String text = e;
			if (text != "start" && text != "stop") {
				if (text.begins_with("open:") && text.contains("|")) {
					text = text.substr(0, text.rfind("|")); // window.open takes a target; the OS has none
				}
				expected.push_back(text);
			}
		}
		CHECK(rig.log == expected);
		Vector<String> expected_states;
		for (const Variant &st : Array(ref["states"])) {
			expected_states.push_back(st);
		}
		CHECK(states == expected_states);
	}
	DotLottieStateMachine::set_url_opener(nullptr);
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] only a web or mail address is opened, and the policy still decides") {
	opened_urls.clear();
	DotLottieStateMachine::set_url_opener(record_opened_url);
	CHECK(DotLottieStateMachine::open_url_message("OpenUrl: https://example.com/a | Target: _self"));
	CHECK(DotLottieStateMachine::open_url_message("OpenUrl: HTTP://example.com/b"));
	CHECK(DotLottieStateMachine::open_url_message("OpenUrl: mailto:me@example.com"));
	CHECK_FALSE(DotLottieStateMachine::open_url_message("OpenUrl: file:///etc/passwd"));
	CHECK_FALSE(DotLottieStateMachine::open_url_message("OpenUrl: javascript:alert(1)"));
	CHECK_FALSE(DotLottieStateMachine::open_url_message("OpenUrl: ssh://host"));
	CHECK_FALSE(DotLottieStateMachine::open_url_message("a custom message"));
	CHECK(opened_urls == Vector<String>({ "https://example.com/a", "HTTP://example.com/b", "mailto:me@example.com" }));
	DotLottieStateMachine::set_url_opener(nullptr);
	// The machine itself reports nothing for a URL the policy refuses, so nothing reaches open_url_message() at all.
	DotLottieStateMachine m;
	String message;
	REQUIRE(m.parse("{\"initial\":\"a\",\"states\":[{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[],\"entryActions\":[{\"type\":\"OpenUrl\",\"url\":\"https://example.com/x\",\"target\":\"\"}]}]}", message) == OK);
	LottiePlayer player;
	Vector<uint8_t> json;
	DotLottie::Info info;
	if (LottiePlayer::is_supported() && DotLottie::is_supported() && DotLottie::read(String(SAMPLES) + "statemachine.lottie", json, &info) == OK && player.load(json.ptr(), json.size()) == OK) {
		m.set_player(&player);
		m.set_open_url_policy(Vector<String>(), false);
		m.start();
		for (const DotLottieStateMachine::Event &e : m.take_events()) {
			CHECK(e.type != DotLottieStateMachine::Event::INTERNAL);
		}
	}
}

// ---- Definitions: what is refused and what is dropped ----

static String parse_error(const String &p_json) {
	DotLottieStateMachine m;
	String message;
	if (m.parse(p_json, message) == OK) {
		return String();
	}
	return message;
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] a definition dotlottie-rs would refuse is refused, and an entry it cannot read is dropped") {
	ERR_PRINT_OFF; // the JSON parser reports what is wrong with the text it is given
	CHECK(parse_error("not json").contains("Parsing error"));
	ERR_PRINT_ON;
	CHECK(parse_error("{\"states\":[]}").contains("Parsing error")); // no initial state
	CHECK(parse_error("{\"initial\":\"a\"}").contains("Parsing error"));
	const String two_global = "{\"initial\":\"a\",\"states\":[{\"type\":\"GlobalState\",\"name\":\"g\",\"transitions\":[]},{\"type\":\"GlobalState\",\"name\":\"h\",\"transitions\":[]}]}";
	CHECK(parse_error(two_global).contains("multiple global"));
	const String duplicate = "{\"initial\":\"a\",\"states\":[{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[]},{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[]}]}";
	CHECK(parse_error(duplicate).contains("duplicate"));
	const String guardless = "{\"initial\":\"a\",\"states\":[{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[{\"type\":\"Transition\",\"toState\":\"a\"},{\"type\":\"Transition\",\"toState\":\"a\"}]}]}";
	CHECK(parse_error(guardless).contains("guardless"));
	const String unknown_input = "{\"initial\":\"a\",\"states\":[{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[{\"type\":\"Transition\",\"toState\":\"a\",\"guards\":[{\"type\":\"Event\",\"inputName\":\"nope\"}]}]}]}";
	CHECK(parse_error(unknown_input).contains("unknown input"));
	// A state of a type that is not known, a transition with no toState and an action that is not understood are dropped, the rest stays.
	DotLottieStateMachine m;
	String message;
	REQUIRE(m.parse("{\"initial\":\"a\",\"states\":[{\"type\":\"Mystery\",\"name\":\"x\",\"transitions\":[]},{\"type\":\"PlaybackState\",\"name\":\"a\",\"transitions\":[{\"type\":\"Transition\"}],\"entryActions\":[{\"type\":\"Dance\"}]}],"
					"\"inputs\":[{\"type\":\"Numeric\",\"name\":\"n\",\"value\":3},{\"type\":\"Numeric\",\"name\":\"@own\",\"value\":1},{\"type\":\"Bogus\",\"name\":\"b\"}]}",
					message) == OK);
	CHECK(m.get_state_names() == Vector<String>({ "a" }));
	CHECK(m.get_inputs().size() == 1); // the @ names are the machine's own and the bogus type is not an input
	CHECK(String(m.get_inputs()["n"]) == "Numeric");
}

// ---- Inputs, guards and actions, on a machine that has no animation to wait for ----

static const char *MACHINE_FRAME = "{\"initial\":\"a\",\"inputs\":[%s],\"states\":[%s],\"interactions\":[%s]}";

static String machine_text(const String &p_inputs, const String &p_states, const String &p_interactions = String()) {
	return vformat(MACHINE_FRAME, p_inputs, p_states, p_interactions);
}

static String state_json(const String &p_name, const String &p_transitions = "", const String &p_extra = "") {
	return "{\"type\":\"PlaybackState\",\"name\":\"" + p_name + "\",\"animation\":\"\",\"transitions\":[" + p_transitions + "]" + (p_extra.is_empty() ? "" : "," + p_extra) + "}";
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] guards compare numbers, strings and booleans, to values and to other inputs, and @elapsedTime counts seconds") {
	SKIP_WITHOUT_MACHINES();
	const String inputs = "{\"type\":\"Numeric\",\"name\":\"n\",\"value\":0},{\"type\":\"Numeric\",\"name\":\"limit\",\"value\":5},{\"type\":\"String\",\"name\":\"s\",\"value\":\"x\"},"
						  "{\"type\":\"String\",\"name\":\"t\",\"value\":\"y\"},{\"type\":\"Boolean\",\"name\":\"b\",\"value\":false},{\"type\":\"Boolean\",\"name\":\"c\",\"value\":true}";
	const String states = state_json("a",
								  "{\"type\":\"Transition\",\"toState\":\"num\",\"guards\":[{\"type\":\"Numeric\",\"inputName\":\"n\",\"conditionType\":\"GreaterThan\",\"compareTo\":\"$limit\"}]},"
								  "{\"type\":\"Transition\",\"toState\":\"str\",\"guards\":[{\"type\":\"String\",\"inputName\":\"s\",\"conditionType\":\"Equal\",\"compareTo\":\"$t\"}]},"
								  "{\"type\":\"Transition\",\"toState\":\"bool\",\"guards\":[{\"type\":\"Boolean\",\"inputName\":\"b\",\"conditionType\":\"Equal\",\"compareTo\":\"$c\"}]},"
								  "{\"type\":\"Transition\",\"toState\":\"time\",\"guards\":[{\"type\":\"Numeric\",\"inputName\":\"@elapsedTime\",\"conditionType\":\"GreaterThanOrEqual\",\"compareTo\":0.5}]}") +
			"," + state_json("num") + "," + state_json("str") + "," + state_json("bool") + "," + state_json("time");
	Rig rig;
	REQUIRE(rig.load(machine_text(inputs, states)));
	REQUIRE(rig.machine.start());
	CHECK(rig.machine.get_current_state() == "a");
	rig.machine.set_numeric_input("n", 5);
	CHECK(rig.machine.get_current_state() == "a"); // 5 is not more than the input limit (5)
	rig.machine.set_numeric_input("limit", 4);
	CHECK(rig.machine.get_current_state() == "num"); // and now it is: the guard reads the other input when it is looked at
	rig.machine.override_state("a");
	rig.machine.set_numeric_input("n", 0);
	rig.machine.set_string_input("s", "y");
	CHECK(rig.machine.get_current_state() == "str");
	rig.machine.override_state("a");
	rig.machine.set_string_input("s", "x");
	rig.machine.set_boolean_input("b", true);
	CHECK(rig.machine.get_current_state() == "bool");
	rig.machine.override_state("a");
	rig.machine.set_boolean_input("b", false);
	rig.advance_ms(400);
	CHECK(rig.machine.get_current_state() == "a");
	rig.advance_ms(200); // the guard on @elapsedTime is looked at as the clock moves, with no input changing
	CHECK(rig.machine.get_current_state() == "time");
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] actions change inputs: arithmetic, clamping, random, toggles, strings, events and custom events") {
	SKIP_WITHOUT_MACHINES();
	const String inputs = "{\"type\":\"Numeric\",\"name\":\"n\",\"value\":1},{\"type\":\"Numeric\",\"name\":\"m\",\"value\":10},{\"type\":\"Boolean\",\"name\":\"b\",\"value\":false},"
						  "{\"type\":\"String\",\"name\":\"s\",\"value\":\"one\"},{\"type\":\"String\",\"name\":\"s2\",\"value\":\"two\"},{\"type\":\"Event\",\"name\":\"e\"}";
	const String entry = "\"entryActions\":[{\"type\":\"Increment\",\"inputName\":\"n\",\"value\":2.5},{\"type\":\"Multiply\",\"inputName\":\"n\",\"value\":\"$m\"},"
						 "{\"type\":\"Decrement\",\"inputName\":\"n\"},{\"type\":\"Floor\",\"inputName\":\"n\"},{\"type\":\"Toggle\",\"inputName\":\"b\"},"
						 "{\"type\":\"SetString\",\"inputName\":\"s\",\"value\":\"$s2\"},{\"type\":\"FireCustomEvent\",\"value\":\"hello\"},"
						 "{\"type\":\"Clamp\",\"inputName\":\"m\",\"min\":2,\"max\":7}]";
	Rig rig;
	REQUIRE(rig.load(machine_text(inputs, state_json("a", "", entry))));
	REQUIRE(rig.machine.start());
	float n = 0.0f, m = 0.0f;
	bool b = false;
	String s;
	CHECK(rig.machine.get_numeric_input("n", n));
	CHECK(n == 34.0f); // (1 + 2.5) * 10 - 1 = 34, already whole
	CHECK(rig.machine.get_numeric_input("m", m));
	CHECK(m == 7.0f);
	CHECK(rig.machine.get_boolean_input("b", b));
	CHECK(b);
	CHECK(rig.machine.get_string_input("s", s));
	CHECK(s == "two"); // "$s2" names an input: its value
	bool custom = false;
	for (const DotLottieStateMachine::Event &e : rig.machine.take_events()) {
		custom = custom || (e.type == DotLottieStateMachine::Event::CUSTOM && e.name == "hello");
	}
	CHECK(custom);
	// An Event input only exists as long as it is being used: fired, it shows in the log; setting a value of the wrong type is refused.
	CHECK(rig.machine.fire("e"));
	CHECK_FALSE(rig.machine.fire("n"));
	CHECK_FALSE(rig.machine.set_string_input("n", "text"));
	CHECK_FALSE(rig.machine.set_numeric_input("nope", 1));
	rig.machine.reset_input("m");
	CHECK(rig.machine.get_numeric_input("m", m));
	CHECK(m == 10.0f);
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] SetRandom stays inside its bounds, whole when asked, and a seed repeats it") {
	SKIP_WITHOUT_MACHINES();
	const String inputs = "{\"type\":\"Numeric\",\"name\":\"r\",\"value\":0},{\"type\":\"Event\",\"name\":\"go\"}";
	const String entry = "\"entryActions\":[{\"type\":\"SetRandom\",\"inputName\":\"r\",\"min\":3,\"max\":6,\"integer\":true}]";
	const String states = state_json("a", "{\"type\":\"Transition\",\"toState\":\"b\",\"guards\":[{\"type\":\"Event\",\"inputName\":\"go\"}]}", entry) + "," +
			state_json("b", "{\"type\":\"Transition\",\"toState\":\"a\",\"guards\":[{\"type\":\"Event\",\"inputName\":\"go\"}]}", entry);
	Vector<float> first;
	for (int run = 0; run < 2; run++) {
		Rig rig;
		REQUIRE(rig.load(machine_text(inputs, states)));
		rig.machine.set_seed(42);
		REQUIRE(rig.machine.start());
		for (int i = 0; i < 24; i++) {
			float r = 0.0f;
			REQUIRE(rig.machine.get_numeric_input("r", r));
			CHECK(r >= 3.0f);
			CHECK(r <= 6.0f);
			CHECK(r == Math::floor(r));
			if (run == 0) {
				first.push_back(r);
			} else {
				CHECK(r == first[i]);
			}
			rig.machine.fire("go");
		}
	}
	CHECK(first.has(3.0f));
	CHECK(first.has(6.0f)); // 24 draws over four whole numbers reach both ends
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] an Event guard goes first, and an event nothing uses waits for the next state") {
	SKIP_WITHOUT_MACHINES();
	const String inputs = "{\"type\":\"Boolean\",\"name\":\"b\",\"value\":true},{\"type\":\"Event\",\"name\":\"e\"}";
	const String states = state_json("a",
								  "{\"type\":\"Transition\",\"toState\":\"by_input\",\"guards\":[{\"type\":\"Boolean\",\"inputName\":\"b\",\"conditionType\":\"Equal\",\"compareTo\":true}]},"
								  "{\"type\":\"Transition\",\"toState\":\"by_event\",\"guards\":[{\"type\":\"Event\",\"inputName\":\"e\"}]}") +
			"," + state_json("by_input") + "," + state_json("by_event");
	Rig rig;
	REQUIRE(rig.load(machine_text(inputs, states)));
	REQUIRE(rig.machine.start());
	CHECK(rig.machine.get_current_state() == "by_input"); // b is true from the start, and with no event the input guard holds
	rig.machine.override_state("a");
	CHECK(rig.machine.get_current_state() == "a");
	rig.machine.fire("e");
	CHECK(rig.machine.get_current_state() == "by_event"); // with the event fired the event-guarded transition is tried before the input one
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] a machine that only goes round in circles stops with an error") {
	SKIP_WITHOUT_MACHINES();
	const String states = state_json("a", "{\"type\":\"Transition\",\"toState\":\"b\"}") + "," + state_json("b", "{\"type\":\"Transition\",\"toState\":\"a\"}");
	Rig rig;
	REQUIRE(rig.load(machine_text("", states)));
	rig.machine.start();
	CHECK_FALSE(rig.machine.is_running());
	bool error = false;
	for (const DotLottieStateMachine::Event &e : rig.machine.take_events()) {
		error = error || (e.type == DotLottieStateMachine::Event::ERROR && e.name == "InfiniteLoop");
	}
	CHECK(error);
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] OpenUrl is reported only for a URL the policy allows and, by default, after a press") {
	SKIP_WITHOUT_MACHINES();
	const String interactions = "{\"type\":\"PointerDown\",\"layerName\":\"button\",\"actions\":[{\"type\":\"OpenUrl\",\"url\":\"https://example.com/a\",\"target\":\"_blank\"}]},"
								"{\"type\":\"PointerUp\",\"layerName\":\"button\",\"actions\":[{\"type\":\"OpenUrl\",\"url\":\"https://example.com/b\",\"target\":\"\"}]}";
	Rig rig;
	REQUIRE(rig.load(machine_text("", state_json("a"), interactions)));
	rig.machine.start();
	rig.machine.take_events();
	rig.machine.post_pointer(DotLottieStateMachine::POINTER_DOWN, Vector2(30, 30));
	CHECK(rig.machine.take_events().is_empty()); // nothing is allowed until a list says so
	rig.machine.set_open_url_policy(Vector<String>({ "example.com/*" }), true);
	rig.machine.post_pointer(DotLottieStateMachine::POINTER_DOWN, Vector2(30, 30));
	Vector<DotLottieStateMachine::Event> events = rig.machine.take_events();
	REQUIRE(events.size() == 1);
	CHECK(events[0].type == DotLottieStateMachine::Event::INTERNAL);
	CHECK(events[0].name == "OpenUrl: https://example.com/a | Target: _blank");
	rig.machine.post_pointer(DotLottieStateMachine::POINTER_UP, Vector2(30, 30));
	CHECK(rig.machine.take_events().is_empty()); // the most recent event was a release, not a press, and the policy asks for one
	rig.machine.set_open_url_policy(Vector<String>({ "*" }), false);
	rig.machine.post_pointer(DotLottieStateMachine::POINTER_UP, Vector2(30, 30));
	events = rig.machine.take_events();
	REQUIRE(events.size() == 1);
	CHECK(events[0].name == "OpenUrl: https://example.com/b");
}

// ---- Pointer tests on the layers ThorVG drew ----

TEST_CASE("[HtmlUI][Lottie][StateMachine] a layer is hit inside its box as drawn, at any size, and not outside") {
	SKIP_WITHOUT_MACHINES();
	Rig rig;
	REQUIRE(rig.load());
	Vector2 box[4];
	REQUIRE(rig.player.layer_obb("button", box));
	CHECK(box[0].is_equal_approx(Vector2(10, 10)));
	CHECK(box[2].is_equal_approx(Vector2(50, 50)));
	CHECK(rig.player.hit_test_layer("button", Vector2(30, 30)));
	CHECK(rig.player.hit_test_layer("button", Vector2(11, 49)));
	CHECK_FALSE(rig.player.hit_test_layer("button", Vector2(9, 30)));
	CHECK_FALSE(rig.player.hit_test_layer("button", Vector2(60, 30)));
	CHECK_FALSE(rig.player.hit_test_layer("no such layer", Vector2(30, 30)));
	// Drawn at twice the size the box is twice as big: the test is in the texture's own pixels.
	rig.player.get_texture(Vector2i(200, 200));
	CHECK(rig.player.hit_test_layer("button", Vector2(60, 60)));
	CHECK_FALSE(rig.player.hit_test_layer("button", Vector2(110, 60)));
	// The dot moves; its box follows the frame that was drawn last.
	rig.player.get_texture(Vector2i(100, 100));
	rig.player.set_frame(0.0f);
	rig.player.render_current();
	CHECK(rig.player.hit_test_layer("dot", Vector2(20, 80)));
	CHECK_FALSE(rig.player.hit_test_layer("dot", Vector2(80, 80)));
	rig.player.set_frame(59.0f);
	rig.player.render_current();
	CHECK(rig.player.hit_test_layer("dot", Vector2(79, 80)));
	CHECK_FALSE(rig.player.hit_test_layer("dot", Vector2(20, 80)));
}

// ---- The player's own additions: modes, loop counts, tweens ----

static Ref<Image> draw(LottiePlayer &p_player) {
	p_player.render_current();
	return p_player.get_image();
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] bounce plays forward and back, a loop count stops it, reverse-bounce starts at the end") {
	SKIP_WITHOUT_MACHINES();
	Rig rig;
	REQUIRE(rig.load());
	LottiePlayer &p = rig.player;
	p.set_mode(LottiePlayer::MODE_BOUNCE);
	p.set_loop(false);
	p.play();
	p.advance(0.5); // 30 frames of the 60: on the way out
	CHECK(p.get_frame() == 30.0f);
	LottiePlayer::Tick t = p.advance(0.6); // 66 frames in: 54 on the way back, no round yet
	CHECK_FALSE(t.looped);
	CHECK_FALSE(t.ended);
	CHECK(p.get_frame() == 54.0f);
	CHECK(p.is_reversed());
	t = p.advance(0.9); // down past the start: one round, and a bounce that does not loop ends there
	CHECK(t.ended);
	CHECK_FALSE(p.is_playing());
	CHECK(p.get_frame() == 0.0f);
	CHECK(p.has_ended());

	// Looped with a count of two rounds: the second round's end ends it, with a loop event for each.
	p.set_loop(true);
	p.set_loop_count(2);
	p.play();
	int loops = 0;
	bool ended = false;
	for (int i = 0; i < 400 && !ended; i++) {
		t = p.advance(1.0 / 60.0);
		loops += t.looped ? 1 : 0;
		ended = t.ended;
	}
	CHECK(ended);
	CHECK(loops == 2);
	CHECK(p.get_rounds() == 2);

	// A forward animation with a count of three plays three times.
	p.set_mode(LottiePlayer::MODE_FORWARD);
	p.set_loop_count(3);
	p.play();
	loops = 0;
	ended = false;
	for (int i = 0; i < 400 && !ended; i++) {
		t = p.advance(1.0 / 60.0);
		loops += t.looped ? 1 : 0;
		ended = t.ended;
	}
	CHECK(loops == 3);
	CHECK(ended);

	// Reverse-bounce goes down first.
	p.set_mode(LottiePlayer::MODE_REVERSE_BOUNCE);
	p.set_loop(false);
	p.set_segment(0.0f, -1.0f);
	p.play();
	CHECK(p.get_frame() == 59.0f);
	p.advance(0.5);
	CHECK(p.get_frame() == 30.0f);
	CHECK(p.is_reversed());
	p.advance(0.6); // past the start at frame 0 and back up 6 frames
	CHECK_FALSE(p.is_reversed());
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] a tween blends the picture from one frame to another with the easing, and stands the clock still") {
	SKIP_WITHOUT_MACHINES();
	Rig rig;
	REQUIRE(rig.load());
	LottiePlayer &p = rig.player;
	p.set_frame(0.0f);
	p.render_current();
	const float linear[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
	CHECK_FALSE(p.start_tween(59.0f, 0.0, linear)); // a tween takes time
	const float bad[4] = { 2.0f, 0.0f, 1.0f, 1.0f };
	CHECK_FALSE(p.start_tween(59.0f, 1.0, bad)); // and an easing whose x is within 0 and 1
	REQUIRE(p.start_tween(59.0f, 1.0, linear));
	CHECK(p.is_tweening());
	p.advance(0.5);
	CHECK(p.is_tweening());
	Ref<Image> half = draw(p);
	REQUIRE(half.is_valid());
	// The dot (a 16 px circle on the bottom line, x from 20 to 80) is half way: x = 50. Frame 0 would have it at 20.
	CHECK(half->get_pixel(50, 80).a > 0.9f);
	CHECK(half->get_pixel(20, 80).a < 0.1f);
	LottiePlayer::Tick t = p.advance(0.6);
	CHECK(t.tween_done);
	CHECK_FALSE(p.is_tweening());
	CHECK(p.get_frame() == 59.0f);
	CHECK(draw(p)->get_pixel(79, 80).a > 0.9f);
	// An easing that starts slowly is behind a linear one at the same moment.
	REQUIRE(p.start_tween(0.0f, 1.0, linear));
	p.advance(1.1);
	p.set_frame(0.0f);
	const float slow[4] = { 0.9f, 0.0f, 1.0f, 0.5f };
	REQUIRE(p.start_tween(59.0f, 1.0, slow));
	p.advance(0.25);
	CHECK(draw(p)->get_pixel(20, 80).a > 0.9f); // barely moved
	p.cancel_tween();
	CHECK_FALSE(p.is_tweening());
	CHECK(p.get_frame() == 0.0f);
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] a tweened transition blends to the new state's first frame, then enters it and plays on from there") {
	SKIP_WITHOUT_MACHINES();
	Rig rig;
	REQUIRE(rig.load());
	rig.machine.start();
	rig.advance_ms(100);
	rig.machine.fire("go");
	CHECK(rig.machine.get_status() == DotLottieStateMachine::STATUS_TWEENING);
	CHECK(rig.machine.get_current_state() == "start"); // the state being left is still the machine's until the tween is over
	CHECK(rig.player.is_tweening());
	rig.advance_ms(150);
	CHECK(rig.machine.get_status() == DotLottieStateMachine::STATUS_TWEENING);
	rig.advance_ms(100);
	CHECK(rig.machine.get_status() == DotLottieStateMachine::STATUS_RUNNING);
	CHECK(rig.machine.get_current_state() == "tweened");
	CHECK(rig.player.get_segment_begin() == 40.0f); // marker c
	CHECK(rig.player.get_frame() >= 40.0f);
	CHECK(rig.player.is_playing());
	// Interrupted by another transition, the tween is cancelled and the new state entered at once.
	rig.machine.override_state("start");
	rig.machine.fire("go");
	rig.advance_ms(50);
	rig.machine.fire("reset");
	CHECK(rig.machine.get_current_state() == "start");
	CHECK_FALSE(rig.player.is_tweening());
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] stopping puts back what the player had, and a final state stops the machine") {
	SKIP_WITHOUT_MACHINES();
	Rig rig;
	REQUIRE(rig.load());
	rig.player.set_speed(3.0f);
	rig.player.set_loop(true);
	rig.player.set_mode(LottiePlayer::MODE_REVERSE);
	rig.player.set_segment(10.0f, 40.0f);
	rig.machine.start();
	CHECK(rig.player.get_speed() == 1.0f);
	CHECK(rig.player.get_mode() == LottiePlayer::MODE_FORWARD);
	CHECK(rig.player.get_segment_end() == 20.0f); // marker a
	rig.machine.stop();
	CHECK(rig.player.get_speed() == 3.0f);
	CHECK(rig.player.get_loop());
	CHECK(rig.player.get_mode() == LottiePlayer::MODE_REVERSE);
	CHECK(rig.player.get_segment_begin() == 10.0f);
	CHECK(rig.player.get_segment_end() == 40.0f);
	CHECK_FALSE(rig.machine.is_running());
}

// ---- Theme rules of the kinds a plain value cannot fill: gradients, pictures, text ----

static String solid_layer(const String &p_shape, int p_ind = 1) {
	return "{\"ddd\":0,\"ind\":" + itos(p_ind) + ",\"ty\":4,\"nm\":\"l\",\"sr\":1,\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},\"p\":{\"a\":0,\"k\":[0,0,0]},\"a\":{\"a\":0,\"k\":[0,0,0]},\"s\":{\"a\":0,\"k\":[100,100,100]}},"
												 "\"ao\":0,\"shapes\":[{\"ty\":\"gr\",\"it\":[{\"ty\":\"rc\",\"d\":1,\"s\":{\"a\":0,\"k\":[100,100]},\"p\":{\"a\":0,\"k\":[50,50]},\"r\":{\"a\":0,\"k\":0}}," +
			p_shape + ",{\"ty\":\"tr\",\"p\":{\"a\":0,\"k\":[0,0]},\"a\":{\"a\":0,\"k\":[0,0]},\"s\":{\"a\":0,\"k\":[100,100]},\"r\":{\"a\":0,\"k\":0},\"o\":{\"a\":0,\"k\":100}}]}],\"ip\":0,\"op\":30,\"st\":0,\"bm\":0}";
}

static String lottie_with(const String &p_assets, const String &p_layers) {
	return "{\"v\":\"5.7.0\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":100,\"h\":100,\"nm\":\"t\",\"ddd\":0,\"assets\":[" + p_assets + "],\"layers\":[" + p_layers + "]}";
}

static Color pixel_of(LottiePlayer &p_player, int p_x, int p_y) {
	p_player.get_texture(Vector2i(100, 100));
	p_player.render_current();
	return p_player.get_image()->get_pixel(p_x, p_y);
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a Gradient theme rule replaces the stops of a gradient slot, with a value or with keyframes") {
	SKIP_WITHOUT_MACHINES();
	const String gradient = "{\"ty\":\"gf\",\"o\":{\"a\":0,\"k\":100},\"r\":1,\"t\":1,\"s\":{\"a\":0,\"k\":[0,50]},\"e\":{\"a\":0,\"k\":[100,50]},"
							"\"g\":{\"p\":2,\"k\":{\"a\":0,\"k\":[0,1,0,0,1,1,0,0,0,1,1,1]},\"sid\":\"grad\"}}";
	const String text = lottie_with("", solid_layer(gradient));
	LottiePlayer p;
	REQUIRE(p.load((const uint8_t *)text.utf8().get_data(), text.utf8().length()) == OK);
	const Color own = pixel_of(p, 5, 50);
	CHECK(own.r > 0.9f); // the file's own gradient is red on both ends
	CHECK(pixel_of(p, 95, 50).r > 0.9f);
	const String rules = "{\"rules\":[{\"id\":\"grad\",\"type\":\"Gradient\",\"value\":[{\"offset\":0,\"color\":[0,1,0,1]},{\"offset\":1,\"color\":[0,0,1,1]}]}]}";
	const String slots = DotLottie::theme_to_slots(JSON::parse_string(rules), "");
	CHECK_FALSE(slots.is_empty());
	REQUIRE(p.set_slots(slots));
	const Color left = pixel_of(p, 5, 50);
	const Color right = pixel_of(p, 95, 50);
	CHECK(left.g > 0.8f);
	CHECK(left.r < 0.2f);
	CHECK(right.b > 0.8f);
	CHECK(right.g < 0.2f);
	// Keyframes ({frame, value}) are converted to Lottie's ({t, s}), so the colours change with the clock.
	const String animated = "{\"rules\":[{\"id\":\"grad\",\"type\":\"Gradient\",\"keyframes\":["
							"{\"frame\":0,\"value\":[{\"offset\":0,\"color\":[1,0,0,1]},{\"offset\":1,\"color\":[1,0,0,1]}]},"
							"{\"frame\":20,\"value\":[{\"offset\":0,\"color\":[0,0,1,1]},{\"offset\":1,\"color\":[0,0,1,1]}]}]}]}";
	REQUIRE(p.set_slots(DotLottie::theme_to_slots(JSON::parse_string(animated), "")));
	p.set_frame(0.0f);
	CHECK(pixel_of(p, 50, 50).r > 0.9f);
	p.set_frame(19.0f);
	CHECK(pixel_of(p, 50, 50).b > 0.9f);
	// A gradient rule with no stops has nothing to put.
	CHECK(DotLottie::theme_to_slots(JSON::parse_string("{\"rules\":[{\"id\":\"grad\",\"type\":\"Gradient\",\"value\":[]}]}"), "").is_empty());
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] an Image theme rule swaps the picture of an image slot for an embedded one") {
	SKIP_WITHOUT_MACHINES();
	auto png_uri = [](const Color &p_colour) {
		Ref<Image> img = Image::create_empty(20, 20, false, Image::FORMAT_RGBA8);
		img->fill(p_colour);
		const Vector<uint8_t> bytes = img->save_png_to_buffer();
		return "data:image/png;base64," + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
	};
	const String asset = "{\"id\":\"img_0\",\"w\":20,\"h\":20,\"u\":\"\",\"p\":\"" + png_uri(Color(1, 0, 0)) + "\",\"e\":1,\"sid\":\"pic\"}";
	const String layer = "{\"ddd\":0,\"ind\":1,\"ty\":2,\"nm\":\"picture\",\"refId\":\"img_0\",\"sr\":1,\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},\"p\":{\"a\":0,\"k\":[50,50,0]},"
						 "\"a\":{\"a\":0,\"k\":[10,10,0]},\"s\":{\"a\":0,\"k\":[400,400,100]}},\"ao\":0,\"ip\":0,\"op\":30,\"st\":0,\"bm\":0}";
	const String text = lottie_with(asset, layer);
	LottiePlayer p;
	REQUIRE(p.load((const uint8_t *)text.utf8().get_data(), text.utf8().length()) == OK);
	CHECK(pixel_of(p, 50, 50).r > 0.9f);
	Dictionary rule;
	rule["id"] = "pic";
	rule["type"] = "Image";
	Dictionary value;
	value["src"] = png_uri(Color(0, 1, 0));
	value["width"] = 20;
	value["height"] = 20;
	rule["value"] = value;
	Dictionary theme;
	Array rules;
	rules.push_back(rule);
	theme["rules"] = rules;
	const String slots = DotLottie::theme_to_slots(theme, "");
	CHECK_FALSE(slots.is_empty());
	CHECK(p.set_slots(slots));
	const Color swapped = pixel_of(p, 50, 50);
	CHECK(swapped.g > 0.9f);
	CHECK(swapped.r < 0.1f);
	// A picture that is a file or a URL cannot be read by ThorVG, so the rule is left out.
	value["src"] = "https://example.com/a.png";
	rule["value"] = value;
	rules[0] = rule;
	theme["rules"] = rules;
	CHECK(DotLottie::theme_to_slots(theme, "").is_empty());
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a Text theme rule replaces the document of a text slot") {
	SKIP_WITHOUT_MACHINES();
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(FileAccess::get_file_as_string(String(SAMPLES) + "text.json")) == OK);
	Dictionary root = json->get_data();
	Array layers = root["layers"];
	Dictionary layer = layers[0];
	Dictionary t = layer["t"];
	Dictionary d = t["d"];
	d["sid"] = "label";
	t["d"] = d;
	layer["t"] = t;
	layers[0] = layer;
	root["layers"] = layers;
	const Vector<uint8_t> text = LottieJson::stringify(root); // Godot's own JSON writer turns the whole numbers into floats, which ThorVG does not read in these places
	LottiePlayer p;
	REQUIRE(p.load(text.ptr(), text.size()) == OK);
	p.get_texture(Vector2i(100, 100));
	p.render_current();
	// Somewhere in the picture is the red the file's text is drawn in; with the rule it is green.
	auto dominant = [](const Ref<Image> &p_image, bool &r_found) {
		int red = 0, green = 0;
		for (int y = 0; y < p_image->get_height(); y++) {
			for (int x = 0; x < p_image->get_width(); x++) {
				const Color c = p_image->get_pixel(x, y);
				if (c.a > 0.5f) {
					red += c.r > 0.8f && c.g < 0.3f ? 1 : 0;
					green += c.g > 0.8f && c.r < 0.3f ? 1 : 0;
				}
			}
		}
		r_found = red + green > 0;
		return red > green ? String("red") : String("green");
	};
	bool found = false;
	CHECK(dominant(p.get_image(), found) == "red");
	CHECK(found);
	const String rules = "{\"rules\":[{\"id\":\"label\",\"type\":\"Text\",\"value\":{\"text\":\"IL\",\"fontName\":\"Blocky-Regular\",\"fontSize\":100,\"fillColor\":[0,1,0],\"justify\":\"Left\"}}]}";
	const String slots = DotLottie::theme_to_slots(JSON::parse_string(rules), "");
	CHECK_FALSE(slots.is_empty());
	REQUIRE(p.set_slots(slots));
	p.render_current();
	CHECK(dominant(p.get_image(), found) == "green");
	CHECK(found);
}

// ---- The element ----

static Ref<InputEventMouseMotion> motion(const Vector2 &p_position) {
	Ref<InputEventMouseMotion> m;
	m.instantiate();
	m->set_position(p_position);
	m->set_global_position(p_position);
	return m;
}

static Ref<InputEventMouseButton> button(const Vector2 &p_position, bool p_pressed) {
	Ref<InputEventMouseButton> b;
	b.instantiate();
	b->set_position(p_position);
	b->set_global_position(p_position);
	b->set_button_index(MouseButton::LEFT);
	b->set_pressed(p_pressed);
	if (p_pressed) {
		b->set_button_mask(MouseButtonMask::LEFT);
	}
	return b;
}

struct EventLog : public Object {
	Vector<String> names;
	Vector<Ref<HtmlEvent>> events;
	void on_event(const Ref<HtmlEvent> &p_event) {
		names.push_back(p_event->get_type());
		events.push_back(p_event);
	}
};

TEST_CASE("[HtmlUI][Lottie][StateMachine] <lottie state-machine> plays a machine of its file, reads the pointer on its layers and reports with events") {
	SKIP_WITHOUT_MACHINES();
	const String src = String(SAMPLES) + "statemachine.lottie";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><div style='height:30px'></div><lottie id=a src='" + src + "' state-machine=demo style='display:block;margin-left:20px'></lottie></body>");
	view->set_manual_clock(true);
	view->update_now();
	view->process_frame_for_test(0.0);
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	EventLog log;
	for (const char *type : { "statemachinestart", "statemachinestateenter", "statemachinetransition", "statemachineinput", "statemachinestop", "statemachinecustom" }) {
		a->add_event_listener(type, callable_mp(&log, &EventLog::on_event));
	}
	CHECK(a->get_state_machine_status() == "running");
	CHECK(a->get_state_machine_state() == "start");
	CHECK(a->get_state_machine_ids() == PackedStringArray({ "demo" }));
	CHECK(String(a->get_state_machine_inputs()["count"]) == "Numeric");
	CHECK(a->get_current_frame() == 0.0);

	// The machine has the clock: "start" plays marker a (frames 0 to 19) and loops, whatever the element's own attributes say.
	view->process_frame_for_test(0.2);
	CHECK(a->get_current_frame() == 12.0);

	// A press on the button layer: the element sits at x 20, y 30 and is 100 px wide, so the layer (10,10 to 50,50) is at 30,40 to 70,80.
	view->gui_input(motion(Vector2(50, 60)));
	CHECK(String(a->state_machine_get_input("mode")) == "hover");
	view->gui_input(button(Vector2(50, 60), true));
	CHECK(float(a->state_machine_get_input("count")) == 1.0f);
	view->gui_input(button(Vector2(50, 60), false)); // the click that follows: Toggle on
	CHECK(a->get_state_machine_state() == "active");
	CHECK(bool(a->state_machine_get_input("on")));
	view->gui_input(motion(Vector2(300, 250))); // away from it
	CHECK(String(a->state_machine_get_input("mode")) == "idle");
	view->process_frame_for_test(0.4); // marker b at speed 2 is a sixth of a second: done, which turns "on" off
	CHECK(a->get_state_machine_state() == "start");
	CHECK(log.names.has("statemachinetransition"));
	bool saw_input = false;
	bool saw_enter = false;
	for (const Ref<HtmlEvent> &e : log.events) {
		if (e->get_type() == "statemachineinput" && e->get_input_name() == "on" && bool(e->get_new_value()) && !bool(e->get_old_value())) {
			saw_input = true;
		}
		if (e->get_type() == "statemachinestateenter" && e->get_new_state() == "active") {
			saw_enter = true;
		}
	}
	CHECK(saw_input);
	CHECK(saw_enter);

	// Scripts can drive it as well, and stop it; removing the attribute stops it too.
	CHECK(a->state_machine_set_input("on", true));
	CHECK(a->get_state_machine_state() == "active");
	a->state_machine_post_pointer("click", Vector2(50, 60));
	CHECK_FALSE(bool(a->state_machine_get_input("on")));
	a->state_machine_stop();
	CHECK(a->get_state_machine_status() == "stopped");
	CHECK(log.names.has("statemachinestop"));
	CHECK(a->state_machine_start());
	CHECK(a->get_state_machine_status() == "running");
	CHECK(log.names.has("statemachinestart"));
	a->remove_attribute("state-machine");
	view->update_now();
	view->process_frame_for_test(0.1);
	CHECK(a->get_state_machine_status() == "stopped");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] a pointer over a <lottie> with a CSS transform is mapped back to the picture") {
	SKIP_WITHOUT_MACHINES();
	const String src = String(SAMPLES) + "statemachine.lottie";
	// The button layer is (10,10) to (50,50) of the 100 px picture, which sits at x 20, y 30 before the transform is applied.
	struct Case {
		const char *style;
		Vector2 inside; // over the button as drawn
		Vector2 outside; // where the button would be with no transform, and is not
	};
	const Case cases[] = {
		{ "transform:scale(2);transform-origin:0 0", Vector2(110, 120), Vector2(35, 45) },
		// rotate(90deg) about the centre (70,80) takes the button's centre (picture 30,30: 50,60 on the page) to (90,60)
		{ "transform:rotate(90deg)", Vector2(90, 60), Vector2(50, 60) },
		{ "transform:translate(100px,50px)", Vector2(150, 110), Vector2(50, 60) },
	};
	for (const Case &c : cases) {
		CAPTURE(c.style);
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->set_raster_scale(1.0f);
		view->load_html_string("<body style='margin:0'><div style='height:30px'></div><lottie id=a src='" + src + "' state-machine=demo style='display:block;margin-left:20px;" + String(c.style) + "'></lottie></body>");
		view->set_manual_clock(true);
		view->update_now();
		view->process_frame_for_test(0.0);
		view->update_now();
		Ref<HtmlElement> a = view->get_element_by_id("a");
		REQUIRE(a.is_valid());
		CHECK(a->get_state_machine_status() == "running");
		view->gui_input(motion(c.outside));
		CHECK(String(a->state_machine_get_input("mode")) != "hover");
		view->gui_input(motion(c.inside));
		CHECK(String(a->state_machine_get_input("mode")) == "hover");
		view->gui_input(motion(Vector2(390, 290)));
		CHECK(String(a->state_machine_get_input("mode")) == "idle");
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Lottie][StateMachine] autoplay=\"false\" and loop=\"false\" switch off what a manifest turned on, and mode and loop-count steer the clock") {
	SKIP_WITHOUT_MACHINES();
	const String themed = String(SAMPLES) + "themed.lottie"; // its manifest says autoplay, loop and speed 2
	const String circle = String(SAMPLES) + "circle.json"; // 60 frames at 30 fps
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><lottie id=on src='" + themed + "'></lottie><lottie id=off src='" + themed + "' autoplay=false></lottie>"
																																"<lottie id=noloop src='" +
			themed + "' loop=false></lottie><lottie id=bounce src='" + circle + "' autoplay mode=bounce></lottie>"
																				"<lottie id=count src='" +
			circle + "' autoplay loop loop-count=2></lottie><lottie id=plain src='" + circle + "' autoplay loop></lottie></body>");
	view->set_manual_clock(true);
	view->update_now();
	view->process_frame_for_test(0.0);
	view->update_now();
	view->process_frame_for_test(0.25);
	CHECK(view->get_element_by_id("on")->get_current_frame() == 15.0); // the manifest's autoplay at its speed 2
	CHECK(view->get_element_by_id("off")->get_current_frame() == 0.0); // autoplay="false" wins over the manifest
	view->process_frame_for_test(2.0);
	CHECK(view->get_element_by_id("on")->get_current_frame() == 15.0); // looping, as the manifest says
	CHECK(view->get_element_by_id("noloop")->get_current_frame() == 59.0); // loop="false": it stopped on the last frame (the file has 60)
	// circle.json is 60 frames at 30 fps, two seconds. At 2.25 s the plain loop has wrapped (frame 7), the bounce is 0.25 s into its way back
	// (frame 52) and the loop with a count of two is in its second play.
	CHECK(view->get_element_by_id("plain")->get_current_frame() == 7.0);
	CHECK(view->get_element_by_id("bounce")->get_current_frame() == 52.0);
	CHECK(view->get_element_by_id("count")->get_current_frame() == 7.0);
	view->process_frame_for_test(2.0); // 4.25 s: the second play of the counted loop is over, and it stopped on the last frame
	CHECK(view->get_element_by_id("count")->get_current_frame() == 59.0);
	CHECK(view->get_element_by_id("plain")->get_current_frame() == 7.0);
	CHECK(view->get_element_by_id("bounce")->get_current_frame() == 0.0); // a bounce without loop is over after one round, back at the start
	memdelete(view);
}

} // namespace TestHtmlUILottieStateMachine
