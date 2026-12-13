/**************************************************************************/
/*  dotlottie_state_machine.cpp                                           */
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

#include "dotlottie_state_machine.h"

#include "core/io/json.h"
#include "core/os/os.h"

namespace HtmlUI {

static const char *ELAPSED_TIME = "@elapsedTime";

// ---- Parsing (what dotlottie-rs reads: an entry that does not fit is dropped, a wrong value in a known field drops its entry) ----

static bool is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

static bool get_string_field(const Dictionary &p_dict, const char *p_key, String &r_out) {
	const Variant v = p_dict.get(p_key, Variant());
	if (v.get_type() != Variant::STRING) {
		return false;
	}
	r_out = v;
	return true;
}

bool DotLottieStateMachine::_parse_num(const Variant &p_value, Num &r_out, bool p_allow_string, bool p_allow_number, bool p_allow_bool) {
	if (p_value.get_type() == Variant::STRING && p_allow_string) {
		r_out.kind = Num::STRING;
		r_out.s = p_value;
		return true;
	}
	if (is_number(p_value) && p_allow_number) {
		r_out.kind = Num::NUMBER;
		r_out.f = (float)(double)p_value;
		return true;
	}
	if (p_value.get_type() == Variant::BOOL && p_allow_bool) {
		r_out.kind = Num::BOOL;
		r_out.b = p_value;
		return true;
	}
	return false;
}

// An optional field: absent or null is fine (r_out stays NONE), a present one must parse.
static bool optional_field(const Dictionary &p_dict, const char *p_key, bool &r_present, Variant &r_value) {
	r_present = p_dict.has(p_key) && p_dict[p_key].get_type() != Variant::NIL;
	if (r_present) {
		r_value = p_dict[p_key];
	}
	return true;
}

bool DotLottieStateMachine::_parse_action(const Variant &p_value, Action &r_action, bool &r_supported) {
	r_supported = false;
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_value;
	String type;
	if (!get_string_field(d, "type", type)) {
		return false;
	}
	Action &a = r_action;
	bool present = false;
	Variant v;
	auto need_input = [&]() { return get_string_field(d, "inputName", a.input); };
	auto optional_num = [&](const char *p_key, Num &r_out) {
		optional_field(d, p_key, present, v);
		return !present || _parse_num(v, r_out, true, true, false);
	};
	if (type == "OpenUrl") {
		a.type = Action::OPEN_URL;
		return get_string_field(d, "url", a.url) && get_string_field(d, "target", a.target) && (r_supported = true);
	}
	if (type == "Increment" || type == "Decrement") {
		a.type = type == "Increment" ? Action::INCREMENT : Action::DECREMENT;
		a.value.kind = Num::NUMBER;
		a.value.f = 1.0f;
		return need_input() && optional_num("value", a.value) && (r_supported = true);
	}
	if (type == "Toggle" || type == "Floor" || type == "Fire" || type == "Reset") {
		a.type = type == "Toggle" ? Action::TOGGLE : (type == "Floor" ? Action::FLOOR : (type == "Fire" ? Action::FIRE : Action::RESET));
		return need_input() && (r_supported = true);
	}
	if (type == "SetBoolean") {
		a.type = Action::SET_BOOLEAN;
		return need_input() && _parse_num(d.get("value", Variant()), a.value, true, false, true) && (r_supported = true);
	}
	if (type == "SetString") {
		a.type = Action::SET_STRING;
		return need_input() && get_string_field(d, "value", a.text) && (r_supported = true);
	}
	if (type == "SetNumeric" || type == "Multiply") {
		a.type = type == "SetNumeric" ? Action::SET_NUMERIC : Action::MULTIPLY;
		return need_input() && _parse_num(d.get("value", Variant()), a.value, true, true, false) && (r_supported = true);
	}
	if (type == "SetRandom") {
		a.type = Action::SET_RANDOM;
		optional_field(d, "integer", present, v);
		if (present && v.get_type() != Variant::BOOL) {
			return false;
		}
		a.integer = present && (bool)v;
		return need_input() && optional_num("min", a.min) && optional_num("max", a.max) && (r_supported = true);
	}
	if (type == "Clamp") {
		a.type = Action::CLAMP;
		return need_input() && optional_num("min", a.min) && optional_num("max", a.max) && (r_supported = true);
	}
	if (type == "SetTheme") {
		a.type = Action::SET_THEME;
		return get_string_field(d, "value", a.text) && (r_supported = true);
	}
	if (type == "SetFrame" || type == "SetProgress") {
		a.type = type == "SetFrame" ? Action::SET_FRAME : Action::SET_PROGRESS;
		return _parse_num(d.get("value", Variant()), a.value, true, true, false) && (r_supported = true);
	}
	if (type == "FireCustomEvent") {
		a.type = Action::FIRE_CUSTOM_EVENT;
		return get_string_field(d, "value", a.text) && (r_supported = true);
	}
	return false;
}

bool DotLottieStateMachine::_parse_actions(const Variant &p_value, Vector<Action> &r_actions) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	for (const Variant &item : Array(p_value)) {
		Action a;
		bool supported = false;
		if (_parse_action(item, a, supported)) {
			r_actions.push_back(a);
		}
	}
	return true;
}

bool DotLottieStateMachine::_parse_transition(const Variant &p_value, Transition &r_transition) {
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_value;
	String type;
	if (!get_string_field(d, "type", type) || !get_string_field(d, "toState", r_transition.to_state)) {
		return false;
	}
	if (type == "Tweened") {
		const Variant duration = d.get("duration", Variant());
		const Variant easing = d.get("easing", Variant());
		if (!is_number(duration) || easing.get_type() != Variant::ARRAY || Array(easing).size() != 4) {
			return false;
		}
		r_transition.duration = (float)(double)duration;
		for (int i = 0; i < 4; i++) {
			if (!is_number(Array(easing)[i])) {
				return false;
			}
			r_transition.easing[i] = (float)(double)Array(easing)[i];
		}
	} else if (type != "Transition") {
		return false;
	}
	bool present = false;
	Variant gv;
	optional_field(d, "guards", present, gv);
	if (present) {
		if (gv.get_type() != Variant::ARRAY) {
			return false;
		}
		r_transition.has_guards = true;
		for (const Variant &item : Array(gv)) {
			if (item.get_type() != Variant::DICTIONARY) {
				return false;
			}
			const Dictionary g = item;
			Guard guard;
			String gtype, condition;
			if (!get_string_field(g, "type", gtype) || !get_string_field(g, "inputName", guard.input)) {
				return false;
			}
			if (gtype == "Event") {
				guard.type = Guard::EVENT;
			} else {
				if (!get_string_field(g, "conditionType", condition)) {
					return false;
				}
				if (condition == "GreaterThan") {
					guard.condition = Guard::GREATER;
				} else if (condition == "GreaterThanOrEqual") {
					guard.condition = Guard::GREATER_EQUAL;
				} else if (condition == "LessThan") {
					guard.condition = Guard::LESS;
				} else if (condition == "LessThanOrEqual") {
					guard.condition = Guard::LESS_EQUAL;
				} else if (condition == "Equal") {
					guard.condition = Guard::EQUAL;
				} else if (condition == "NotEqual") {
					guard.condition = Guard::NOT_EQUAL;
				} else {
					return false;
				}
				const Variant to = g.get("compareTo", Variant());
				if (gtype == "Numeric") {
					guard.type = Guard::NUMERIC;
				} else if (gtype == "String") {
					guard.type = Guard::STRING;
				} else if (gtype == "Boolean") {
					guard.type = Guard::BOOLEAN;
				} else {
					return false;
				}
				const bool allow_number = gtype != "Boolean";
				if (!_parse_num(to, guard.compare_to, true, allow_number, true)) {
					return false;
				}
				if (gtype == "Boolean" && guard.compare_to.kind == Num::NUMBER) {
					return false;
				}
			}
			r_transition.guards.push_back(guard);
		}
	}
	return true;
}

bool DotLottieStateMachine::_parse_state(const Variant &p_value, State &r_state) {
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_value;
	String type;
	if (!get_string_field(d, "type", type) || !get_string_field(d, "name", r_state.name)) {
		return false;
	}
	if (type != "PlaybackState" && type != "GlobalState") {
		return false;
	}
	r_state.global = type == "GlobalState";
	if (d.get("transitions", Variant()).get_type() != Variant::ARRAY) {
		return false;
	}
	for (const Variant &item : Array(d["transitions"])) {
		Transition t;
		if (_parse_transition(item, t)) {
			r_state.transitions.push_back(t);
		}
	}
	bool present = false;
	Variant v;
	optional_field(d, "entryActions", present, v);
	if (present && !_parse_actions(v, r_state.entry_actions)) {
		return false;
	}
	optional_field(d, "exitActions", present, v);
	if (present && !_parse_actions(v, r_state.exit_actions)) {
		return false;
	}
	if (r_state.global) {
		return true;
	}
	if (d.has("animation") && !get_string_field(d, "animation", r_state.animation)) {
		return false;
	}
	optional_field(d, "loop", present, v);
	if (present) {
		if (v.get_type() != Variant::BOOL) {
			return false;
		}
		r_state.has_loop = true;
		r_state.loop = v;
	}
	optional_field(d, "loopCount", present, v);
	if (present) {
		if (!is_number(v) || (double)v < 0.0 || Math::floor((double)v) != (double)v) {
			return false;
		}
		r_state.has_loop_count = true;
		r_state.loop_count = (int)(double)v;
	}
	optional_field(d, "final", present, v);
	if (present) {
		if (v.get_type() != Variant::BOOL) {
			return false;
		}
		r_state.is_final = v;
	}
	optional_field(d, "autoplay", present, v);
	if (present) {
		if (v.get_type() != Variant::BOOL) {
			return false;
		}
		r_state.has_autoplay = true;
		r_state.autoplay = v;
	}
	String mode;
	if (get_string_field(d, "mode", mode)) {
		// dotlottie-rs spells them "Forward", "Reverse", "Bounce" and "ReverseBounce"; anything else is the default.
		if (mode == "Forward" || mode == "Reverse" || mode == "Bounce" || mode == "ReverseBounce") {
			r_state.has_mode = true;
			r_state.mode = mode == "Forward" ? LottiePlayer::MODE_FORWARD : (mode == "Reverse" ? LottiePlayer::MODE_REVERSE : (mode == "Bounce" ? LottiePlayer::MODE_BOUNCE : LottiePlayer::MODE_REVERSE_BOUNCE));
		}
	}
	optional_field(d, "speed", present, v);
	if (present) {
		if (!is_number(v)) {
			return false;
		}
		r_state.has_speed = true;
		r_state.speed = (float)(double)v;
	}
	optional_field(d, "backgroundColor", present, v);
	if (present) {
		if (!is_number(v) || (double)v < 0.0 || (double)v > 4294967295.0 || Math::floor((double)v) != (double)v) {
			return false;
		}
		r_state.has_background = true;
		r_state.background = (uint32_t)(double)v;
	}
	optional_field(d, "segment", present, v);
	if (present) {
		if (v.get_type() != Variant::STRING) {
			return false;
		}
		r_state.segment = v;
	}
	return true;
}

bool DotLottieStateMachine::_parse_interaction(const Variant &p_value, Interaction &r_interaction) {
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_value;
	String type;
	if (!get_string_field(d, "type", type)) {
		return false;
	}
	static const char *names[] = { "PointerUp", "PointerDown", "PointerEnter", "PointerMove", "PointerExit", "Click", "OnComplete", "OnLoopComplete" };
	int found = -1;
	for (int i = 0; i < 8; i++) {
		if (type == names[i]) {
			found = i;
		}
	}
	if (found < 0) {
		return false;
	}
	r_interaction.type = (Interaction::Type)found;
	if (!_parse_actions(d.get("actions", Variant()), r_interaction.actions)) {
		return false;
	}
	if (r_interaction.type == Interaction::ON_COMPLETE || r_interaction.type == Interaction::ON_LOOP_COMPLETE) {
		return get_string_field(d, "stateName", r_interaction.state);
	}
	if (r_interaction.type != Interaction::POINTER_MOVE) {
		bool present = false;
		Variant v;
		optional_field(d, "layerName", present, v);
		if (present) {
			if (v.get_type() != Variant::STRING) {
				return false;
			}
			r_interaction.layer = v;
		}
	}
	return true;
}

bool DotLottieStateMachine::Transition::has_event_guard() const {
	for (int i = 0; i < guards.size(); i++) {
		if (guards[i].type == Guard::EVENT) {
			return true;
		}
	}
	return false;
}

DotLottieStateMachine::DotLottieStateMachine() {
	rng.seed(seed);
}

Error DotLottieStateMachine::parse(const String &p_json, String &r_message) {
	loaded = false;
	states.clear();
	interactions.clear();
	inputs.clear();
	input_order.clear();
	initial = String();
	global_state = -1;
	listened_layers.clear();
	elapsed_time_states.clear();
	elapsed_time_in_global = false;

	Variant root = JSON::parse_string(p_json);
	if (root.get_type() != Variant::DICTIONARY) {
		r_message = "Parsing error: invalid state machine definition";
		return ERR_PARSE_ERROR;
	}
	const Dictionary d = root;
	if (!get_string_field(d, "initial", initial) || d.get("states", Variant()).get_type() != Variant::ARRAY) {
		r_message = "Parsing error: invalid state machine definition";
		return ERR_PARSE_ERROR;
	}
	for (const Variant &item : Array(d["states"])) {
		State s;
		if (_parse_state(item, s)) {
			states.push_back(s);
		}
	}
	if (d.has("interactions") && d["interactions"].get_type() != Variant::NIL) {
		if (d["interactions"].get_type() != Variant::ARRAY) {
			r_message = "Parsing error: invalid state machine definition";
			return ERR_PARSE_ERROR;
		}
		for (const Variant &item : Array(d["interactions"])) {
			Interaction in;
			if (_parse_interaction(item, in)) {
				interactions.push_back(in);
			}
		}
	}
	if (d.has("inputs") && d["inputs"].get_type() != Variant::NIL) {
		if (d["inputs"].get_type() != Variant::ARRAY) {
			r_message = "Parsing error: invalid state machine definition";
			return ERR_PARSE_ERROR;
		}
		for (const Variant &item : Array(d["inputs"])) {
			if (item.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary in = item;
			Input input;
			String type;
			if (!get_string_field(in, "type", type) || !get_string_field(in, "name", input.name) || input.name.begins_with("@")) {
				continue; // the @ names are the machine's own
			}
			const Variant value = in.get("value", Variant());
			if (type == "Numeric" && is_number(value)) {
				input.type = Input::NUMERIC;
				input.num_value = input.num_default = (float)(double)value;
			} else if (type == "String" && value.get_type() == Variant::STRING) {
				input.type = Input::STRING;
				input.str_default = String(value);
				input.str_value = input.str_default;
			} else if (type == "Boolean" && value.get_type() == Variant::BOOL) {
				input.type = Input::BOOLEAN;
				input.bool_value = input.bool_default = value;
			} else if (type == "Event") {
				input.type = Input::EVENT;
			} else {
				continue;
			}
			if (!inputs.has(input.name)) {
				input_order.push_back(input.name);
			}
			inputs[input.name] = input;
		}
	}

	// The checks dotlottie-rs makes when it loads.
	HashMap<String, bool> seen;
	bool has_global = false;
	for (int i = 0; i < states.size(); i++) {
		const State &s = states[i];
		if (s.global) {
			if (has_global) {
				r_message = "Load: multiple global states";
				return ERR_PARSE_ERROR;
			}
			has_global = true;
			global_state = i;
		}
		if (seen.has(s.name)) {
			r_message = "Load: duplicate state name";
			return ERR_PARSE_ERROR;
		}
		seen[s.name] = true;
		int guardless = 0;
		for (const Transition &t : s.transitions) {
			if (!t.has_guards) {
				guardless++;
			}
			for (const Guard &g : t.guards) {
				bool declared = true;
				const String ref = g.compare_to.s;
				const String trimmed = ref.lstrip("$");
				auto has_type = [&](const String &p_name, Input::Type p_type) {
					const Input *in = inputs.getptr(p_name);
					return in && in->type == p_type;
				};
				if (g.type == Guard::BOOLEAN && g.compare_to.kind == Num::STRING) {
					declared = has_type(trimmed, Input::BOOLEAN);
				} else if (g.type == Guard::NUMERIC && g.compare_to.kind == Num::STRING) {
					declared = ref.begins_with("@") || has_type(trimmed, Input::NUMERIC);
				} else if (g.type == Guard::STRING && g.compare_to.kind == Num::STRING) {
					declared = !ref.begins_with("$") || has_type(trimmed, Input::STRING);
				} else if (g.type == Guard::EVENT) {
					declared = has_type(g.input, Input::EVENT);
				}
				if (!declared) {
					r_message = "Load: guard compares against an unknown input";
					return ERR_PARSE_ERROR;
				}
				if (g.type == Guard::NUMERIC && (g.input == ELAPSED_TIME || (g.compare_to.kind == Num::STRING && g.compare_to.s == ELAPSED_TIME))) {
					if (s.global) {
						elapsed_time_in_global = true;
					} else {
						elapsed_time_states[s.name] = true;
					}
				}
			}
		}
		if (guardless > 1) {
			r_message = "Load: state has multiple guardless transitions";
			return ERR_PARSE_ERROR;
		}
	}
	for (const Interaction &in : interactions) {
		if (!in.layer.is_empty() && (in.type == Interaction::POINTER_ENTER || in.type == Interaction::POINTER_EXIT || in.type == Interaction::POINTER_UP || in.type == Interaction::POINTER_DOWN)) {
			listened_layers.push_back(Pair<String, Interaction::Type>(in.layer, in.type));
		}
	}
	loaded = true;
	return OK;
}

// ---- Events ----

void DotLottieStateMachine::_emit(Event::Type p_type, const String &p_name, const String &p_from, const String &p_to, const Variant &p_old, const Variant &p_new) {
	Event e;
	e.type = p_type;
	e.name = p_name;
	e.from = p_from;
	e.to = p_to;
	e.old_value = p_old;
	e.new_value = p_new;
	events.push_back(e);
}

Vector<DotLottieStateMachine::Event> DotLottieStateMachine::take_events() {
	Vector<Event> out = events;
	events.clear();
	return out;
}

int DotLottieStateMachine::_find_state(const String &p_name) const {
	for (int i = 0; i < states.size(); i++) {
		if (states[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

String DotLottieStateMachine::_current_state_name() const {
	return current_state >= 0 ? states[current_state].name : String();
}

void DotLottieStateMachine::set_seed(uint64_t p_seed) {
	seed = p_seed;
	rng.seed(seed);
}

// ---- Inputs ----

bool DotLottieStateMachine::_get_numeric(const String &p_name, float &r_value) const {
	if (p_name == ELAPSED_TIME) {
		r_value = elapsed_time;
		return true;
	}
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::NUMERIC) {
		return false;
	}
	r_value = in->num_value;
	return true;
}

bool DotLottieStateMachine::_resolve_number(const Num &p_value, float &r_out) const {
	if (p_value.kind == Num::NUMBER) {
		r_out = p_value.f;
		return true;
	}
	if (p_value.kind == Num::STRING) {
		if (p_value.s.begins_with("@")) {
			return _get_numeric(p_value.s, r_out);
		}
		if (p_value.s.begins_with("$")) {
			return _get_numeric(p_value.s.lstrip("$"), r_out);
		}
	}
	return false;
}

void DotLottieStateMachine::_set_numeric_input(const String &p_name, float p_value, bool p_run_pipeline, bool p_called_from_action) {
	if (p_name.begins_with("@")) {
		return;
	}
	Input *in = inputs.getptr(p_name);
	if (in && in->type == Input::NUMERIC) {
		const float old = in->num_value;
		in->num_value = p_value;
		if (old != p_value) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, p_value);
		}
	}
	if (p_called_from_action) {
		action_mutated_inputs = true;
	}
	if (p_run_pipeline) {
		_run_pipeline();
	}
}

void DotLottieStateMachine::_set_boolean_input(const String &p_name, bool p_value, bool p_run_pipeline, bool p_called_from_action) {
	if (p_name.begins_with("@")) {
		return;
	}
	Input *in = inputs.getptr(p_name);
	if (in && in->type == Input::BOOLEAN) {
		const bool old = in->bool_value;
		in->bool_value = p_value;
		if (old != p_value) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, p_value);
		}
	}
	if (p_called_from_action) {
		action_mutated_inputs = true;
	}
	if (p_run_pipeline) {
		_run_pipeline();
	}
}

void DotLottieStateMachine::_set_string_input(const String &p_name, const String &p_value, bool p_run_pipeline, bool p_called_from_action) {
	if (p_name.begins_with("@")) {
		return;
	}
	Input *in = inputs.getptr(p_name);
	if (in && in->type == Input::STRING) {
		const String old = in->str_value;
		in->str_value = p_value;
		if (old != p_value) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, p_value);
		}
	}
	if (p_called_from_action) {
		action_mutated_inputs = true;
	}
	if (p_run_pipeline) {
		_run_pipeline();
	}
}

bool DotLottieStateMachine::_fire(const String &p_name, bool p_run_pipeline) {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::EVENT) {
		return false;
	}
	_emit(Event::INPUT_FIRED, p_name);
	curr_event = p_name;
	if (p_run_pipeline) {
		_run_pipeline();
	}
	return true;
}

void DotLottieStateMachine::_reset_input(const String &p_name, bool p_run_pipeline, bool p_called_from_action) {
	if (p_name.begins_with("@")) {
		return;
	}
	Input *in = inputs.getptr(p_name);
	if (!in) {
		return;
	}
	if (in->type == Input::NUMERIC) {
		const float old = in->num_value;
		in->num_value = in->num_default;
		if (old != in->num_default) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, in->num_default);
		}
	} else if (in->type == Input::BOOLEAN) {
		const bool old = in->bool_value;
		in->bool_value = in->bool_default;
		if (old != in->bool_default) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, in->bool_default);
		}
	} else if (in->type == Input::STRING) {
		const String old = in->str_value;
		in->str_value = in->str_default;
		if (old != in->str_default) {
			_emit(Event::INPUT_CHANGED, p_name, String(), String(), old, in->str_default);
		}
	} else {
		return;
	}
	if (p_called_from_action) {
		action_mutated_inputs = true;
	}
	if (p_run_pipeline) {
		_run_pipeline();
	}
}

bool DotLottieStateMachine::set_numeric_input(const String &p_name, float p_value) {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::NUMERIC) {
		return false;
	}
	_set_numeric_input(p_name, p_value, true, false);
	return true;
}

bool DotLottieStateMachine::set_boolean_input(const String &p_name, bool p_value) {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::BOOLEAN) {
		return false;
	}
	_set_boolean_input(p_name, p_value, true, false);
	return true;
}

bool DotLottieStateMachine::set_string_input(const String &p_name, const String &p_value) {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::STRING) {
		return false;
	}
	_set_string_input(p_name, p_value, true, false);
	return true;
}

bool DotLottieStateMachine::get_numeric_input(const String &p_name, float &r_value) const {
	return _get_numeric(p_name, r_value);
}

bool DotLottieStateMachine::get_boolean_input(const String &p_name, bool &r_value) const {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::BOOLEAN) {
		return false;
	}
	r_value = in->bool_value;
	return true;
}

bool DotLottieStateMachine::get_string_input(const String &p_name, String &r_value) const {
	const Input *in = inputs.getptr(p_name);
	if (!in || in->type != Input::STRING) {
		return false;
	}
	r_value = in->str_value;
	return true;
}

bool DotLottieStateMachine::fire(const String &p_name) {
	return _fire(p_name, true);
}

bool DotLottieStateMachine::reset_input(const String &p_name) {
	if (!inputs.has(p_name)) {
		return false;
	}
	_reset_input(p_name, true, false);
	return true;
}

Dictionary DotLottieStateMachine::get_inputs() const {
	Dictionary out;
	for (const String &name : input_order) {
		const Input *in = inputs.getptr(name);
		out[name] = in->type == Input::NUMERIC ? "Numeric" : (in->type == Input::STRING ? "String" : (in->type == Input::BOOLEAN ? "Boolean" : "Event"));
	}
	return out;
}

Vector<String> DotLottieStateMachine::get_state_names() const {
	Vector<String> out;
	for (const State &s : states) {
		out.push_back(s.name);
	}
	return out;
}

static const char *interaction_name(int p_type) {
	static const char *names[] = { "PointerUp", "PointerDown", "PointerEnter", "PointerMove", "PointerExit", "Click", "OnComplete", "OnLoopComplete" };
	return names[p_type];
}

Vector<String> DotLottieStateMachine::get_listeners() const {
	Vector<String> out;
	for (const Interaction &in : interactions) {
		out.push_back(interaction_name(in.type));
		if (in.type == Interaction::POINTER_ENTER || in.type == Interaction::POINTER_EXIT) {
			out.push_back("PointerMove");
		}
	}
	out.sort();
	Vector<String> unique;
	for (const String &s : out) {
		if (unique.is_empty() || unique[unique.size() - 1] != s) {
			unique.push_back(s);
		}
	}
	return unique;
}

// ---- Guards and transitions ----

template <typename T>
static bool compare_ordered(int p_condition, T a, T b) {
	switch (p_condition) {
		case 0: // GREATER
			return a > b;
		case 1: // GREATER_EQUAL
			return a >= b;
		case 2: // LESS
			return a < b;
		case 3: // LESS_EQUAL
			return a <= b;
		case 4: // EQUAL
			return a == b;
		default: // NOT_EQUAL
			return a != b;
	}
}

template <typename T>
static bool compare_equality(int p_condition, const T &a, const T &b) {
	if (p_condition == 4) {
		return a == b;
	}
	if (p_condition == 5) {
		return a != b;
	}
	return false;
}

bool DotLottieStateMachine::_guard_satisfied(const Guard &p_guard, const String &p_event) const {
	switch (p_guard.type) {
		case Guard::EVENT:
			return !p_event.is_empty() && p_guard.input == p_event;
		case Guard::NUMERIC: {
			float lhs = 0.0f, rhs = 0.0f;
			if (!_get_numeric(p_guard.input, lhs)) {
				return false;
			}
			if (p_guard.compare_to.kind == Num::BOOL || !_resolve_number(p_guard.compare_to, rhs)) {
				return false;
			}
			return compare_ordered<float>((int)p_guard.condition, lhs, rhs);
		}
		case Guard::STRING: {
			const Input *in = inputs.getptr(p_guard.input);
			if (!in || in->type != Input::STRING || p_guard.compare_to.kind != Num::STRING) {
				return false;
			}
			String rhs = p_guard.compare_to.s;
			if (rhs.begins_with("$")) {
				const Input *ref = inputs.getptr(rhs.lstrip("$"));
				if (!ref || ref->type != Input::STRING) {
					return false;
				}
				rhs = ref->str_value;
			}
			return compare_equality<String>((int)p_guard.condition, in->str_value, rhs);
		}
		case Guard::BOOLEAN: {
			const Input *in = inputs.getptr(p_guard.input);
			if (!in || in->type != Input::BOOLEAN) {
				return false;
			}
			bool rhs = false;
			if (p_guard.compare_to.kind == Num::BOOL) {
				rhs = p_guard.compare_to.b;
			} else if (p_guard.compare_to.kind == Num::STRING) {
				const Input *ref = inputs.getptr(p_guard.compare_to.s.lstrip("$"));
				if (!ref || ref->type != Input::BOOLEAN) {
					return false;
				}
				rhs = ref->bool_value;
			} else {
				return false;
			}
			return compare_equality<bool>((int)p_guard.condition, in->bool_value, rhs);
		}
	}
	return false;
}

// The transition of p_state to take: event-guarded ones first, then the ones guarded by inputs, then the one without guards; the
// first whose guards all hold. -1 for none.
int DotLottieStateMachine::_evaluate_transitions(const State &p_state, const String &p_event, bool *r_event_guarded) const {
	for (int pass = 0; pass < 3; pass++) {
		for (int i = 0; i < p_state.transitions.size(); i++) {
			const Transition &t = p_state.transitions[i];
			const bool event_guarded = t.has_event_guard();
			const bool unguarded = t.guards.is_empty();
			const bool wanted = pass == 0 ? event_guarded : (pass == 1 ? (!unguarded && !event_guarded) : unguarded);
			if (!wanted) {
				continue;
			}
			bool ok = true;
			for (const Guard &g : t.guards) {
				if (!_guard_satisfied(g, p_event)) {
					ok = false;
					break;
				}
			}
			if (ok) {
				if (r_event_guarded) {
					*r_event_guarded = event_guarded;
				}
				return i;
			}
		}
	}
	return -1;
}

bool DotLottieStateMachine::_evaluate_global_state() {
	if (global_state < 0) {
		return false;
	}
	bool event_guarded = false;
	const State &global = states[global_state];
	const int ti = _evaluate_transitions(global, curr_event, &event_guarded);
	if (ti < 0) {
		return false;
	}
	const Transition t = global.transitions[ti];
	int settled = current_state;
	if (status == STATUS_TWEENING && tween_target_state >= 0) {
		settled = tween_target_state;
	}
	if (settled >= 0 && states[settled].name == t.to_state) {
		if (event_guarded) {
			curr_event = String();
		}
		return false;
	}
	return _set_current_state(t.to_state, &t, true);
}

bool DotLottieStateMachine::_detect_cycle() const {
	if (state_history.size() < 2) {
		return false;
	}
	const String &last = state_history[state_history.size() - 1];
	for (int i = 0; i < state_history.size() - 1; i++) {
		if (state_history[i] == last) {
			return true;
		}
	}
	return false;
}

bool DotLottieStateMachine::_run_pipeline() {
	cycle_count = 0;
	if (status == STATUS_STOPPED || (current_state < 0 && global_state < 0)) {
		return false;
	}
	bool tick = true;
	bool ignore_global = false;
	while (tick) {
		tick = false;
		bool ignore_child = false;
		if (_detect_cycle()) {
			cycle_count++;
			if (cycle_count >= max_cycle_count) {
				stop();
				_emit(Event::ERROR, "InfiniteLoop");
				return false;
			}
			state_history.clear();
		}
		if (current_state >= 0) {
			state_history.push_back(states[current_state].name);
		}
		if (!ignore_global) {
			if (_evaluate_global_state()) {
				if (status == STATUS_TWEENING) {
					break;
				}
				if (action_mutated_inputs) {
					ignore_global = false;
					ignore_child = true;
					tick = true;
					action_mutated_inputs = false;
				}
				if (!curr_event.is_empty()) {
					ignore_global = false;
					ignore_child = true;
					tick = true;
				}
			}
		}
		if (!ignore_child && current_state >= 0) {
			const int ti = _evaluate_transitions(states[current_state], curr_event);
			if (ti >= 0) {
				const Transition t = states[current_state].transitions[ti];
				if (!_set_current_state(t.to_state, &t, false)) {
					break;
				}
				if (status == STATUS_TWEENING) {
					break;
				}
				if (action_mutated_inputs) {
					tick = true;
					ignore_global = false;
					action_mutated_inputs = false;
				} else if (!curr_event.is_empty()) {
					tick = true;
					ignore_global = false;
				} else {
					tick = true;
					ignore_global = true;
				}
			}
		}
	}
	return true;
}

// ---- States ----

void DotLottieStateMachine::_run_actions(const Vector<Action> &p_actions, bool p_run_pipeline, bool p_called_from_action) {
	for (int i = 0; i < p_actions.size(); i++) {
		_execute(p_actions[i], p_run_pipeline, p_called_from_action);
	}
}

void DotLottieStateMachine::_exit(int p_state) {
	const Vector<Action> actions = states[p_state].exit_actions;
	_run_actions(actions, false, true);
}

void DotLottieStateMachine::_apply_segment(const String &p_marker) {
	player->clear_segment(true);
	if (!p_marker.is_empty()) {
		player->set_marker(p_marker, true);
	}
}

void DotLottieStateMachine::_enter(int p_index) {
	const State state = states[p_index]; // a copy: an entry action may start a transition that moves on
	if (state.global) {
		_run_actions(state.entry_actions, false, true);
		return;
	}
	if (!player) {
		return;
	}
	player->set_background(state.has_background ? Color((state.background >> 24) / 255.0f, ((state.background >> 16) & 0xFF) / 255.0f, ((state.background >> 8) & 0xFF) / 255.0f, (state.background & 0xFF) / 255.0f) : Color(0, 0, 0, 0));
	player->set_loop(state.has_loop ? state.loop : false);
	player->set_loop_count(state.has_loop_count ? state.loop_count : 0);
	const float speed = state.has_speed ? state.speed : 1.0f;
	if (speed > 0.0f) {
		player->set_speed(speed);
	}
	if (!state.animation.is_empty() && state.animation != animation_id) {
		if (animation_loader && animation_loader(state.animation)) {
			animation_id = state.animation;
		}
	}
	_apply_segment(state.segment);
	player->set_mode(state.has_mode ? state.mode : LottiePlayer::MODE_FORWARD);
	if (state.has_autoplay && state.autoplay) {
		player->play();
	} else {
		player->pause();
	}
	_run_actions(state.entry_actions, false, true);
	if (state.is_final) {
		stop();
	}
}

bool DotLottieStateMachine::_set_current_state(const String &p_name, const Transition *p_causing, bool p_called_from_global) {
	const bool interrupting = status == STATUS_TWEENING;
	if (interrupting && p_causing && tween_target_state >= 0 && states[tween_target_state].name == p_name) {
		return true;
	}
	const bool source_already_exited = interrupting && tween_source_exited;
	const int idx = _find_state(p_name);
	if (idx < 0) {
		return false;
	}
	const Transition causing = p_causing ? *p_causing : Transition();
	_emit(Event::TRANSITION, String(), _current_state_name(), p_name);
	if (current_state >= 0 && !source_already_exited && !p_called_from_global) {
		_exit(current_state);
	}
	if (!source_already_exited) {
		_emit(Event::STATE_EXIT, _current_state_name());
	}
	curr_event = String();
	if (p_causing && causing.duration > 0.0f && player) {
		const State &target = states[idx];
		if (target.global) {
			return true;
		}
		const bool same_animation = current_state >= 0 && states[current_state].animation == target.animation;
		if (same_animation) {
			const bool reverse = target.has_mode && (target.mode == LottiePlayer::MODE_REVERSE || target.mode == LottiePlayer::MODE_REVERSE_BOUNCE);
			const float last = MAX(0.0f, player->get_frame_count() - 1.0f);
			bool have_frame = false;
			float frame = 0.0f;
			if (!target.segment.is_empty()) {
				for (int i = 0; i < player->get_marker_count(); i++) {
					const LottiePlayer::Marker m = player->get_marker(i);
					if (m.name == target.segment) {
						frame = reverse ? MIN(m.end, last) : m.begin;
						have_frame = true;
						break;
					}
				}
			} else {
				frame = reverse ? last : 0.0f;
				have_frame = true;
			}
			if (have_frame && player->start_tween(frame, causing.duration, causing.easing)) {
				tween_target_state = idx;
				tween_target_frame = frame;
				tween_source_exited = source_already_exited || !p_called_from_global;
				status = STATUS_TWEENING;
				return true;
			}
		}
	}
	if (interrupting) {
		if (player) {
			player->cancel_tween();
		}
		_abort_tweening();
	}
	current_state = idx;
	_emit(Event::STATE_ENTERED, p_name);
	_enter(idx);
	return true;
}

void DotLottieStateMachine::_resume_from_tweening() {
	if (status != STATUS_TWEENING) {
		return;
	}
	status = STATUS_RUNNING;
	if (tween_target_state >= 0) {
		current_state = tween_target_state;
		tween_target_state = -1;
		_emit(Event::STATE_ENTERED, _current_state_name());
		_enter(current_state);
		if (player) {
			player->set_frame(tween_target_frame);
		}
	}
}

void DotLottieStateMachine::_abort_tweening() {
	if (status != STATUS_TWEENING) {
		return;
	}
	status = STATUS_RUNNING;
	tween_target_state = -1;
}

bool DotLottieStateMachine::override_state(const String &p_name, bool p_tick) {
	if (status == STATUS_STOPPED || !_set_current_state(p_name, nullptr, false)) {
		return false;
	}
	return p_tick ? _run_pipeline() : true;
}

// ---- Actions ----

bool DotLottieStateMachine::_url_allowed(const String &p_url) const {
	String bare = p_url;
	const int scheme = bare.find("://");
	if (scheme >= 0) {
		bare = bare.substr(scheme + 3);
	}
	for (const String &pattern : open_url_whitelist) {
		if (pattern == "*" || p_url.match(pattern) || bare.match(pattern)) {
			return true;
		}
	}
	return false;
}

static Error (*url_opener)(const String &) = nullptr;

void DotLottieStateMachine::set_url_opener(Error (*p_opener)(const String &)) {
	url_opener = p_opener;
}

bool DotLottieStateMachine::open_url_message(const String &p_message) {
	if (!p_message.begins_with("OpenUrl: ")) {
		return false;
	}
	String url = p_message.substr(9);
	const int target = url.find(" | Target: ");
	if (target >= 0) {
		url = url.substr(0, target);
	}
	url = url.strip_edges();
	const String lower = url.to_lower();
	if (!(lower.begins_with("http://") || lower.begins_with("https://") || lower.begins_with("mailto:"))) {
		return false;
	}
	if (url_opener) {
		url_opener(url);
	} else if (OS::get_singleton()) {
		OS::get_singleton()->shell_open(url);
	}
	return true;
}

void DotLottieStateMachine::set_open_url_policy(const Vector<String> &p_whitelist, bool p_require_user_interaction) {
	open_url_whitelist = p_whitelist;
	open_url_requires_user = p_require_user_interaction;
}

void DotLottieStateMachine::_execute(const Action &p_action, bool p_run_pipeline, bool p_called_from_action) {
	const Action &a = p_action;
	switch (a.type) {
		case Action::INCREMENT:
		case Action::DECREMENT: {
			float current = 0.0f;
			if (!_get_numeric(a.input, current)) {
				return;
			}
			float operand = 1.0f;
			if (a.value.kind == Num::NUMBER) {
				operand = a.value.f;
			} else if (!_resolve_number(a.value, operand)) {
				operand = 1.0f;
			}
			_set_numeric_input(a.input, a.type == Action::DECREMENT ? current - operand : current + operand, p_run_pipeline, p_called_from_action);
		} break;
		case Action::TOGGLE: {
			bool v = false;
			if (get_boolean_input(a.input, v)) {
				_set_boolean_input(a.input, !v, p_run_pipeline, p_called_from_action);
			}
		} break;
		case Action::SET_BOOLEAN: {
			bool v = false;
			if (!get_boolean_input(a.input, v)) {
				return;
			}
			if (a.value.kind == Num::BOOL) {
				_set_boolean_input(a.input, a.value.b, p_run_pipeline, p_called_from_action);
			} else if (a.value.kind == Num::STRING) {
				bool other = false;
				if (get_boolean_input(a.value.s.lstrip("$"), other)) {
					_set_boolean_input(a.input, other, p_run_pipeline, p_called_from_action);
				}
			}
		} break;
		case Action::SET_NUMERIC: {
			float cur = 0.0f, v = 0.0f;
			if (_get_numeric(a.input, cur) && _resolve_number(a.value, v)) {
				_set_numeric_input(a.input, v, p_run_pipeline, p_called_from_action);
			}
		} break;
		case Action::SET_RANDOM: {
			float cur = 0.0f;
			if (!_get_numeric(a.input, cur)) {
				return;
			}
			float lo = 0.0f, hi = 1.0f;
			if (a.min.kind != Num::NONE && !_resolve_number(a.min, lo)) {
				return;
			}
			if (a.max.kind != Num::NONE && !_resolve_number(a.max, hi)) {
				return;
			}
			if (lo > hi) {
				return;
			}
			const float r = (float)rng.randf();
			const float value = a.integer ? lo + Math::floor(r * (hi - lo + 1.0f)) : lo + r * (hi - lo);
			_set_numeric_input(a.input, value, p_run_pipeline, p_called_from_action);
		} break;
		case Action::MULTIPLY: {
			float cur = 0.0f, operand = 0.0f;
			if (_get_numeric(a.input, cur) && _resolve_number(a.value, operand) && cur * operand != cur) {
				_set_numeric_input(a.input, cur * operand, p_run_pipeline, p_called_from_action);
			}
		} break;
		case Action::FLOOR: {
			float cur = 0.0f;
			if (_get_numeric(a.input, cur) && Math::floor(cur) != cur) {
				_set_numeric_input(a.input, Math::floor(cur), p_run_pipeline, p_called_from_action);
			}
		} break;
		case Action::CLAMP: {
			float cur = 0.0f, lo = 0.0f, hi = 0.0f;
			if (!_get_numeric(a.input, cur)) {
				return;
			}
			const bool has_lo = a.min.kind != Num::NONE;
			const bool has_hi = a.max.kind != Num::NONE;
			if ((has_lo && !_resolve_number(a.min, lo)) || (has_hi && !_resolve_number(a.max, hi)) || (!has_lo && !has_hi) || (has_lo && has_hi && lo > hi)) {
				return;
			}
			float result = cur;
			if (has_lo) {
				result = MAX(result, lo);
			}
			if (has_hi) {
				result = MIN(result, hi);
			}
			if (result != cur) {
				_set_numeric_input(a.input, result, p_run_pipeline, p_called_from_action);
			}
		} break;
		case Action::SET_STRING: {
			String cur;
			if (!get_string_input(a.input, cur)) {
				return;
			}
			String value = a.text;
			if (value.begins_with("$")) {
				String other;
				if (get_string_input(value.substr(1), other)) {
					value = other;
				}
			}
			_set_string_input(a.input, value, p_run_pipeline, p_called_from_action);
		} break;
		case Action::FIRE:
			_fire(a.input, p_run_pipeline);
			break;
		case Action::RESET:
			_reset_input(a.input, p_run_pipeline, p_called_from_action);
			break;
		case Action::SET_THEME: {
			String theme = a.text;
			if (theme.begins_with("$")) {
				String other;
				if (get_string_input(theme.substr(1), other)) {
					theme = other;
				}
			}
			if (theme_setter) {
				theme_setter(theme);
			}
		} break;
		case Action::OPEN_URL: {
			String url = a.url;
			if (url.begins_with("$")) {
				String other;
				if (get_string_input(url.lstrip("$"), other)) {
					url = other;
				}
			}
			if (!_url_allowed(url)) {
				return;
			}
			if (open_url_requires_user && !(has_recent_pointer && recent_pointer_is_press)) {
				return;
			}
			_emit(Event::INTERNAL, a.target.is_empty() ? "OpenUrl: " + url : "OpenUrl: " + url + " | Target: " + a.target);
		} break;
		case Action::FIRE_CUSTOM_EVENT:
			_emit(Event::CUSTOM, a.text);
			break;
		case Action::SET_FRAME:
		case Action::SET_PROGRESS: {
			float v = 0.0f;
			if (!_resolve_number(a.value, v) || !player) {
				return;
			}
			const float last = MAX(0.0f, player->get_frame_count() - 1.0f);
			const float frame = a.type == Action::SET_FRAME ? CLAMP(v, 0.0f, last) : last * (CLAMP(v, 0.0f, 100.0f) / 100.0f);
			player->set_frame(frame);
		} break;
	}
}

// ---- Interactions ----

void DotLottieStateMachine::_run_interactions(const Vector<int> &p_indices) {
	for (int index : p_indices) {
		const Vector<Action> actions = interactions[index].actions;
		_run_actions(actions, true, false);
	}
}

void DotLottieStateMachine::_post_player_event(Interaction::Type p_type) {
	if (current_state < 0) {
		return;
	}
	Vector<int> matched;
	for (int i = 0; i < interactions.size(); i++) {
		if (interactions[i].type == p_type && interactions[i].state == states[current_state].name) {
			matched.push_back(i);
		}
	}
	_run_interactions(matched);
}

void DotLottieStateMachine::post_pointer(PointerKind p_kind, const Vector2 &p_position) {
	if (status == STATUS_STOPPED || !player) {
		return;
	}
	has_recent_pointer = true;
	recent_pointer_is_press = p_kind == POINTER_DOWN || p_kind == POINTER_CLICK;
	static const Interaction::Type types[] = { Interaction::POINTER_DOWN, Interaction::POINTER_UP, Interaction::POINTER_MOVE, Interaction::POINTER_ENTER, Interaction::POINTER_EXIT, Interaction::CLICK };
	const Interaction::Type type = types[p_kind];

	// The events named after what happened: an interaction of the same kind, for any position or for a layer under the pointer.
	if (p_kind != POINTER_MOVE) {
		Vector<int> matched;
		String entered = entered_layer;
		for (int i = 0; i < interactions.size(); i++) {
			const Interaction &in = interactions[i];
			if (in.type != type) {
				continue;
			}
			if (in.layer.is_empty()) {
				matched.push_back(i);
				continue;
			}
			const bool hit = player->hit_test_layer(in.layer, p_position);
			if (p_kind == POINTER_EXIT) {
				if (entered_layer == in.layer && !hit) {
					entered = String();
					matched.push_back(i);
				}
			} else if (hit) {
				entered = in.layer;
				matched.push_back(i);
			}
		}
		entered_layer = entered;
		_run_interactions(matched);
	}

	// Enter and exit follow the pointer over the layers that are listened to.
	if (p_kind == POINTER_MOVE || p_kind == POINTER_DOWN || p_kind == POINTER_UP) {
		Vector<int> matched;
		if (p_kind == POINTER_MOVE) {
			for (int i = 0; i < interactions.size(); i++) {
				if (interactions[i].type == Interaction::POINTER_MOVE) {
					matched.push_back(i);
				}
			}
		}
		bool hit = false;
		const String old_layer = entered_layer;
		for (int i = 0; i < listened_layers.size(); i++) {
			const String layer = listened_layers[i].first;
			const Interaction::Type kind = listened_layers[i].second;
			if ((kind != Interaction::POINTER_ENTER && kind != Interaction::POINTER_EXIT) || !player->hit_test_layer(layer, p_position)) {
				continue;
			}
			hit = true;
			if (entered_layer == layer) {
				break;
			}
			entered_layer = layer;
			for (int j = 0; j < interactions.size(); j++) {
				if (interactions[j].type == Interaction::POINTER_ENTER && interactions[j].layer == layer) {
					matched.push_back(j);
				}
			}
		}
		if (!hit && !old_layer.is_empty()) {
			entered_layer = String();
			for (int j = 0; j < interactions.size(); j++) {
				if (interactions[j].type == Interaction::POINTER_EXIT && interactions[j].layer == old_layer) {
					matched.push_back(j);
				}
			}
		}
		_run_interactions(matched);
	}
}

// ---- Running ----

bool DotLottieStateMachine::start() {
	if (!loaded || !player || !player->is_loaded() || states.is_empty() || initial.is_empty()) {
		return false;
	}
	if (status != STATUS_STOPPED) {
		return true;
	}
	cache.mode = player->get_mode();
	cache.speed = player->get_speed();
	cache.loop = player->get_loop();
	cache.loop_count = player->get_loop_count();
	cache.seg_begin = player->get_segment_begin();
	cache.seg_end = player->get_segment_end();

	player->pause();
	player->cancel_tween();
	player->set_mode(LottiePlayer::MODE_FORWARD);
	player->set_speed(1.0f);
	player->set_loop(false);
	player->set_loop_count(0);
	player->clear_segment();
	elapsed_time = 0.0f;
	rng.seed(seed);
	curr_event = String();
	entered_layer = String();
	state_history.clear();
	current_state = -1;
	tween_target_state = -1;
	action_mutated_inputs = false;
	for (const String &name : input_order) {
		Input &in = inputs[name];
		in.num_value = in.num_default;
		in.bool_value = in.bool_default;
		in.str_value = in.str_default;
	}
	status = STATUS_RUNNING; // _set_current_state() is happy with a machine that is about to run; the start event comes after the state's
	if (!_set_current_state(initial, nullptr, false)) {
		status = STATUS_STOPPED;
		_emit(Event::ERROR, "Error setting initial state: " + initial);
		return false;
	}
	if (status == STATUS_STOPPED) {
		return true; // the initial state was a final one and stopped the machine itself
	}
	_emit(Event::STARTED);
	_run_pipeline();
	return true;
}

void DotLottieStateMachine::stop() {
	if (status == STATUS_STOPPED) {
		return;
	}
	status = STATUS_STOPPED;
	curr_event = String();
	tween_target_state = -1;
	_emit(Event::STOPPED);
	if (player) {
		player->cancel_tween();
		player->set_mode(cache.mode);
		player->set_speed(cache.speed);
		player->set_loop(cache.loop);
		player->set_loop_count(cache.loop_count);
		player->set_segment(cache.seg_begin, cache.seg_end, true);
	}
}

LottiePlayer::Tick DotLottieStateMachine::tick(double p_delta) {
	LottiePlayer::Tick t;
	if (!player) {
		return t;
	}
	t = player->advance(p_delta);
	if (status == STATUS_STOPPED) {
		return t;
	}
	if (t.ended) {
		_post_player_event(Interaction::ON_COMPLETE);
	} else if (t.looped) {
		_post_player_event(Interaction::ON_LOOP_COMPLETE);
	}
	if (status == STATUS_TWEENING && t.tween_done) {
		// dotlottie-rs looks at the frame the tween ended on against the segment of the state being left (its player still has that
		// segment), so a tween to a frame beyond that segment's end is a finished play of it: a loop event, or a complete one.
		const LottiePlayer::Mode mode = player->get_mode();
		const bool reverse = mode == LottiePlayer::MODE_REVERSE;
		if (player->is_playing() && (mode == LottiePlayer::MODE_FORWARD || reverse) && (reverse ? tween_target_frame <= player->get_segment_begin() : tween_target_frame >= player->get_segment_end())) {
			_post_player_event(player->get_loop() ? Interaction::ON_LOOP_COMPLETE : Interaction::ON_COMPLETE);
		}
		_resume_from_tweening();
		_run_pipeline();
	}
	if (status != STATUS_STOPPED) {
		elapsed_time += (float)MAX(0.0, p_delta);
		const bool needs = elapsed_time_in_global || (current_state >= 0 && elapsed_time_states.has(states[current_state].name));
		if (needs) {
			_run_pipeline();
		}
	}
	return t;
}

} // namespace HtmlUI
