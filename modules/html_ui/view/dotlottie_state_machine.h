/**************************************************************************/
/*  dotlottie_state_machine.h                                             */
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

#include "lottie_player.h"

#include "core/math/random_pcg.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

#include <functional>

// A dotLottie state machine (the JSON of `s/<id>.json`, which the dotLottie tools export and dotlottie-rs plays) running over a
// LottiePlayer. It follows dotlottie-rs 0.1.x (src/state_machine/) and the dotLottie state machine specification:
//
// - States: PlaybackState (animation, loop, loopCount, autoplay, mode, speed, segment (a marker name), backgroundColor, final, entry
//   and exit actions) and one GlobalState, whose transitions are looked at before the current state's own. Entering a PlaybackState
//   sets the player to its values (a state without a backgroundColor, 0xRRGGBBAA, clears the player's); `final` stops the machine.
// - Transitions: "Transition" (at once) and "Tweened" (the picture blends from the frame shown to the new state's first frame over
//   a duration in seconds with a cubic-bezier easing, then the state is entered). Guards (all must hold): Numeric, String, Boolean
//   and Event, compared with Equal, NotEqual, GreaterThan(OrEqual), LessThan(OrEqual) to a value or "$input" (and "@elapsedTime",
//   the seconds since start, a Numeric guard may use). Event-guarded transitions are tried first, then input-guarded, then the one
//   without guards.
// - Inputs: Numeric, String, Boolean (kept until reset) and Event (fired once). Actions (entry and exit actions and interactions):
//   Increment, Decrement, Multiply, Floor, Clamp, SetNumeric, SetRandom, SetBoolean, Toggle, SetString, Fire, Reset, SetTheme (through
//   the host's theme setter), SetFrame, SetProgress (0 to 100), FireCustomEvent and OpenUrl (an internal message "OpenUrl: <url>" when the
//   policy lets it; hosts open it with open_url_message(), as dotlottie-web opens it in the browser).
// - Interactions: Click, PointerDown, PointerUp, PointerEnter, PointerExit (with a layerName, or none for any position), PointerMove,
//   OnComplete and OnLoopComplete (of a state). A layer is hit when the point is inside its oriented bounding box as ThorVG drew it,
//   the test dotlottie-rs makes; positions are pixels of the picture's texture.
// - Everything the machine does is reported as Event records (take_events()): what dotlottie-web's `stateMachine*` events carry.
//
// Differences from dotlottie-rs: SetRandom draws from Godot's PCG, not oorandom (a seed gives other numbers: the sequence a seed makes is
// the one thing a page cannot reproduce from dotlottie-web); SetTheme needs the host's setter (set_theme_setter()); animation switching
// needs the host's loader (set_animation_loader()). Machines with the structural
// errors dotlottie-rs refuses (duplicate state names, several global states or guardless transitions in a state, a guard against an
// input that does not exist) are refused here too.

namespace HtmlUI {

class DotLottieStateMachine {
public:
	enum Status {
		STATUS_STOPPED,
		STATUS_RUNNING,
		STATUS_TWEENING,
	};
	enum PointerKind {
		POINTER_DOWN,
		POINTER_UP,
		POINTER_MOVE,
		POINTER_ENTER,
		POINTER_EXIT,
		POINTER_CLICK,
	};
	struct Event {
		enum Type {
			STARTED,
			STOPPED,
			TRANSITION, // from, to
			STATE_ENTERED, // name
			STATE_EXIT, // name
			CUSTOM, // name is the message
			ERROR, // name is the message
			INTERNAL, // name is the message ("OpenUrl: <url> | Target: <target>")
			INPUT_CHANGED, // name, old_value, new_value
			INPUT_FIRED, // name
		};
		Type type = STARTED;
		String name;
		String from;
		String to;
		Variant old_value;
		Variant new_value;
	};
	// Loads another animation of the file into the player (a state names it); true when it is there now.
	typedef std::function<bool(const String &)> AnimationLoader;
	// Puts a theme of the file on the picture ("" for the file's own values); false when the file has no such theme (the action fails).
	typedef std::function<bool(const String &)> ThemeSetter;

private:
	struct Num {
		enum Kind { NONE,
			STRING,
			NUMBER,
			BOOL };
		Kind kind = NONE;
		String s;
		float f = 0.0f;
		bool b = false;
	};
	struct Action {
		enum Type { OPEN_URL,
			INCREMENT,
			DECREMENT,
			TOGGLE,
			SET_BOOLEAN,
			SET_STRING,
			SET_NUMERIC,
			SET_RANDOM,
			MULTIPLY,
			FLOOR,
			CLAMP,
			FIRE,
			RESET,
			SET_THEME,
			SET_FRAME,
			SET_PROGRESS,
			FIRE_CUSTOM_EVENT };
		Type type = INCREMENT;
		String input;
		Num value;
		Num min, max;
		bool integer = false;
		String url, target, text;
	};
	struct Guard {
		enum Type { NUMERIC,
			STRING,
			BOOLEAN,
			EVENT };
		enum Condition { GREATER,
			GREATER_EQUAL,
			LESS,
			LESS_EQUAL,
			EQUAL,
			NOT_EQUAL };
		Type type = NUMERIC;
		Condition condition = EQUAL;
		String input;
		Num compare_to;
	};
	struct Transition {
		String to_state;
		bool has_guards = false; // "guards" given (even empty)
		Vector<Guard> guards;
		float duration = 0.0f; // seconds, 0 for an instant one
		float easing[4] = { 0, 0, 1, 1 };
		bool has_event_guard() const;
	};
	struct State {
		bool global = false;
		String name;
		Vector<Transition> transitions;
		String animation;
		bool has_loop = false, loop = false;
		bool has_loop_count = false;
		int loop_count = 0;
		bool is_final = false;
		bool has_autoplay = false, autoplay = false;
		bool has_mode = false;
		LottiePlayer::Mode mode = LottiePlayer::MODE_FORWARD;
		bool has_speed = false;
		float speed = 1.0f;
		bool has_background = false;
		uint32_t background = 0; // 0xRRGGBBAA
		String segment; // a marker's name
		Vector<Action> entry_actions;
		Vector<Action> exit_actions;
	};
	struct Interaction {
		enum Type { POINTER_UP,
			POINTER_DOWN,
			POINTER_ENTER,
			POINTER_MOVE,
			POINTER_EXIT,
			CLICK,
			ON_COMPLETE,
			ON_LOOP_COMPLETE };
		Type type = CLICK;
		String layer; // "" for any position
		String state; // OnComplete and OnLoopComplete: the state they are for
		Vector<Action> actions;
	};
	struct Input {
		enum Type { NUMERIC,
			STRING,
			BOOLEAN,
			EVENT };
		Type type = NUMERIC;
		String name;
		float num_value = 0.0f, num_default = 0.0f;
		String str_value, str_default;
		bool bool_value = false, bool_default = false;
	};

	Vector<State> states;
	String initial;
	Vector<Interaction> interactions;
	HashMap<String, Input> inputs;
	Vector<String> input_order;
	bool loaded = false;

	LottiePlayer *player = nullptr;
	AnimationLoader animation_loader;
	ThemeSetter theme_setter;
	String animation_id;
	Status status = STATUS_STOPPED;
	int current_state = -1; // index in states, -1 for none
	int global_state = -1;
	int tween_target_state = -1;
	float tween_target_frame = 0.0f;
	bool tween_source_exited = false;
	String curr_event; // the Event input fired and not yet used
	bool action_mutated_inputs = false;
	Vector<String> state_history;
	int max_cycle_count = 20;
	int cycle_count = 0;
	float elapsed_time = 0.0f;
	bool elapsed_time_in_global = false;
	HashMap<String, bool> elapsed_time_states;
	uint64_t seed = 0x853c49e6748fea9bULL;
	RandomPCG rng;
	Vector<Event> events;
	String entered_layer;
	Vector<Pair<String, Interaction::Type>> listened_layers;
	bool has_recent_pointer = false;
	bool recent_pointer_is_press = false; // the most recent event was a pointer down or a click: an OpenUrl that needs the user may go
	bool open_url_requires_user = true;
	Vector<String> open_url_whitelist;

	// What the player had before start(), put back by stop().
	struct Cache {
		LottiePlayer::Mode mode = LottiePlayer::MODE_FORWARD;
		float speed = 1.0f;
		bool loop = false;
		int loop_count = 0;
		float seg_begin = 0.0f;
		float seg_end = 0.0f;
	} cache;

	// Parsing.
	static bool _parse_num(const Variant &p_value, Num &r_out, bool p_allow_string, bool p_allow_number, bool p_allow_bool);
	static bool _parse_action(const Variant &p_value, Action &r_action, bool &r_supported);
	static bool _parse_actions(const Variant &p_value, Vector<Action> &r_actions);
	static bool _parse_transition(const Variant &p_value, Transition &r_transition);
	static bool _parse_state(const Variant &p_value, State &r_state);
	static bool _parse_interaction(const Variant &p_value, Interaction &r_interaction);

	// The engine.
	void _emit(Event::Type p_type, const String &p_name = String(), const String &p_from = String(), const String &p_to = String(), const Variant &p_old = Variant(), const Variant &p_new = Variant());
	int _find_state(const String &p_name) const;
	String _current_state_name() const;
	bool _get_numeric(const String &p_name, float &r_value) const;
	bool _resolve_number(const Num &p_value, float &r_out) const; // a number, "$input" or "@elapsedTime"
	bool _guard_satisfied(const Guard &p_guard, const String &p_event) const;
	int _evaluate_transitions(const State &p_state, const String &p_event, bool *r_event_guarded = nullptr) const;
	bool _evaluate_global_state();
	bool _set_current_state(const String &p_name, const Transition *p_causing, bool p_called_from_global);
	void _enter(int p_state);
	void _exit(int p_state);
	void _run_actions(const Vector<Action> &p_actions, bool p_run_pipeline, bool p_called_from_action);
	void _execute(const Action &p_action, bool p_run_pipeline, bool p_called_from_action);
	void _run_interactions(const Vector<int> &p_indices);
	void _resume_from_tweening();
	void _abort_tweening();
	bool _detect_cycle() const;
	bool _run_pipeline();
	void _set_numeric_input(const String &p_name, float p_value, bool p_run_pipeline, bool p_called_from_action);
	void _set_boolean_input(const String &p_name, bool p_value, bool p_run_pipeline, bool p_called_from_action);
	void _set_string_input(const String &p_name, const String &p_value, bool p_run_pipeline, bool p_called_from_action);
	bool _fire(const String &p_name, bool p_run_pipeline);
	void _reset_input(const String &p_name, bool p_run_pipeline, bool p_called_from_action);
	void _post_player_event(Interaction::Type p_type);
	void _apply_segment(const String &p_marker);
	bool _url_allowed(const String &p_url) const;

public:
	DotLottieStateMachine();

	// Reads the definition. ERR_PARSE_ERROR (r_message says why) for JSON that is not a state machine or one dotlottie-rs refuses.
	Error parse(const String &p_json, String &r_message);
	bool is_loaded() const { return loaded; }

	// The player it drives (not owned); the machine runs from start() to stop().
	void set_player(LottiePlayer *p_player) { player = p_player; }
	void set_animation_loader(const AnimationLoader &p_loader, const String &p_current_animation) {
		animation_loader = p_loader;
		animation_id = p_current_animation;
	}
	void set_theme_setter(const ThemeSetter &p_setter) { theme_setter = p_setter; }
	// What a host does with an INTERNAL event: when it is "OpenUrl: <url>" (with " | Target: <target>" after it), opens the URL
	// through OS::shell_open and returns true (the event is then not reported, as dotlottie-web opens the page and reports nothing). A
	// URL that is not http, https or mailto is left alone and false is returned (the page may handle the message itself). The policy
	// of set_open_url_policy() has already said yes by the time the machine reports one.
	static bool open_url_message(const String &p_message);
	// A test's replacement for the OS: called instead of OS::shell_open when set (null restores it).
	static void set_url_opener(Error (*p_opener)(const String &));
	// The URLs OpenUrl may report ("*" any; a glob such as "*.example.com/*"), and whether it needs a pointer press first. Nothing
	// is allowed until a list is given, as in dotlottie-web.
	void set_open_url_policy(const Vector<String> &p_whitelist, bool p_require_user_interaction);

	bool start();
	void stop();
	Status get_status() const { return status; }
	bool is_running() const { return status != STATUS_STOPPED; }
	String get_current_state() const { return _current_state_name(); }
	// Moves to a state at once (no transition), then looks for a transition when p_tick.
	bool override_state(const String &p_name, bool p_tick = false);
	void set_seed(uint64_t p_seed);

	// Inputs by name; false when there is none of that name and type.
	bool set_numeric_input(const String &p_name, float p_value);
	bool set_boolean_input(const String &p_name, bool p_value);
	bool set_string_input(const String &p_name, const String &p_value);
	bool get_numeric_input(const String &p_name, float &r_value) const;
	bool get_boolean_input(const String &p_name, bool &r_value) const;
	bool get_string_input(const String &p_name, String &r_value) const;
	bool fire(const String &p_name);
	bool reset_input(const String &p_name);
	// Input name -> "Numeric", "String", "Boolean" or "Event" (no built-in ones).
	Dictionary get_inputs() const;
	// The pointer events the definition listens to ("Click", "PointerDown" ...), sorted: what dotlottie-web wires to the canvas.
	Vector<String> get_listeners() const;
	Vector<String> get_state_names() const;
	// A pointer event at p_position (pixels of the player's texture).
	void post_pointer(PointerKind p_kind, const Vector2 &p_position);

	// Moves the player's clock p_delta seconds and the machine with it (completion, tweens, @elapsedTime). Use it in place of
	// LottiePlayer::advance() while the machine runs.
	LottiePlayer::Tick tick(double p_delta);

	Vector<Event> take_events();
};

} // namespace HtmlUI
