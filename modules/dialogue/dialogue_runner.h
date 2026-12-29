/**************************************************************************/
/*  dialogue_runner.h                                                     */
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

#include "dialogue_resource.h"
#include "dialogue_voice_bank.h"

#include "core/math/expression.h"
#include "core/math/random_number_generator.h"
#include "scene/main/node.h"

class AudioStreamPlayer;
class DialogueRunner;

// Lets a tool watch a conversation as it runs (the fuzzer, task 762). It changes nothing a conversation does, except that the tool may
// answer an expression that calls into the game (`Lighthouse.has_oil()`) and may skip a `do`, since a tool has no game to call. Every
// hook has a default that does nothing, so a runner with no observer pays for one pointer test.
class DialogueObserver {
public:
	virtual ~DialogueObserver() {}
	virtual void on_enter(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_entry) {}
	virtual void on_line(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_line) {}
	virtual void on_choice_shown(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_choice, bool p_enabled) {}
	virtual void on_choice_taken(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_choice) {}
	// A group of choices where nothing could be picked (all hidden, locked or taken) and the conversation went on after it.
	virtual void on_choices_none(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_group) {}
	// A condition was read: a node's `when`, an `if`, a line's or choice's `[if]`.
	virtual void on_condition(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt, bool p_result) {}
	// The conversation ended where nobody could go on: p_reason is `unavailable` (every `when` of a target failed) or `no_line`.
	virtual void on_dead_end(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt, const String &p_reason) {}
	virtual void on_error(const String &p_message, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt) {}
	// Return true and set r_value to answer the expression instead of running it.
	virtual bool on_external(const String &p_expr, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where, Variant &r_value) { return false; }
	// Return true to skip a `do`.
	virtual bool on_do(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt) { return false; }
};

// The object every dialogue expression runs against (Expression's base instance): a bare name is a conversation variable first,
// then a property of what the game passed to start(), then an autoload or engine singleton; a bare call is one of the methods below.
class DialogueScope : public RefCounted {
	GDCLASS(DialogueScope, RefCounted);

	DialogueRunner *runner = nullptr;

protected:
	static void _bind_methods();
	bool _get(const StringName &p_name, Variant &r_ret) const;

public:
	void set_runner(DialogueRunner *p_runner) { runner = p_runner; }
	int seen(const String &p_name) const;
};

class DialogueRunner : public Node {
	GDCLASS(DialogueRunner, Node);

public:
	enum State {
		STATE_IDLE,
		STATE_RUNNING,
		STATE_LINE,
		STATE_CHOICES,
		STATE_WAITING,
	};

private:
	friend class DialogueScope;

	struct Frame {
		Ref<DialogueResource> res;
		const DialogueTalk::Stmt *owner = nullptr; // the node, pool, choice or if whose block this is
		int block = 0;
		int pc = 0;
		bool root = false; // the first frame of a node entered by start, a jump or a call
		bool call = false; // ...and this one was entered by `call`, so the end of it returns
		String node; // the name it was entered by
	};

	struct Presented {
		const DialogueTalk::Stmt *stmt = nullptr;
		bool enabled = true;
		String reason;
	};

	enum Pending {
		PENDING_NONE,
		PENDING_LINE,
		PENDING_CHOICES,
		PENDING_WAIT,
		PENDING_FINISH,
	};

	State state = STATE_IDLE;
	Vector<Frame> frames;
	bool running = false; // inside _run()
	uint64_t generation = 0; // changes on stop() and start(): a run that finds it changed gives up
	String finish_reason;
	String last_reason;

	Ref<DialogueResource> main_res;
	Variant context;
	Dictionary resources; // name or path -> DialogueResource, looked up before the file system
	HashMap<String, Ref<DialogueResource>> loaded;

	Dictionary variables;
	Dictionary memory;
	int said_counter = 0;
	double clock = 0.0;
	Ref<RandomNumberGenerator> rng;
	Ref<DialogueScope> scope;
	HashMap<String, Ref<Expression>> expressions;

	// What the box shows.
	Ref<DialogueResource> current_res;
	Ref<DialogueResource> eval_res; // the file an expression is being read for (seen() looks there)
	const DialogueTalk::Stmt *current_stmt = nullptr;
	String current_node;
	Dictionary line;
	Vector<Presented> presented;
	Array choices_array;

	DialogueObserver *observer = nullptr;

	// Choice analytics (task 765).
	PackedStringArray analytics_variables;
	uint64_t choices_shown_usec = 0;
	String last_line_id;
	String conversation_file;
	String conversation_node;
	int choices_made_count = 0;
	Dictionary _analytics_event(int p_index);

	// Translation, pseudo-localisation and voice-over (task 759).
	bool use_translations = true;
	int pseudo_mode = 0;
	Ref<DialogueVoiceBank> voice_bank;
	String voice_locale;
	bool voice_auto_play = true;
	bool voice_cut_on_advance = true;
	bool voice_from_actors = true;
	ObjectID voice_actor;
	String mouth_shape = "X";
	float mouth_open = 0.0f;
	StringName voice_bus = "Master";
	AudioStreamPlayer *voice_player = nullptr;
	Ref<AudioStream> voice_stream;
	String voice_line_id;
	uint64_t voice_serial = 0;

	String _localise(const String &p_id, const String &p_text, bool *r_translated = nullptr) const;
	void _start_voice();
	void _on_voice_finished();
	void _on_actor_voice_finished(const String &p_line_id);

	// `do` waiting for a signal or a coroutine.
	Variant wait_holder;
	uint64_t wait_token = 0;

	String _key(const Ref<DialogueResource> &p_res) const;
	String _stmt_key(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt) const;
	Ref<DialogueResource> _load_file(const Ref<DialogueResource> &p_from, const String &p_file);
	bool _resolve_target(const Ref<DialogueResource> &p_from, const String &p_target, Ref<DialogueResource> &r_res, String &r_node);

	bool _eval(const String &p_expr, Variant &r_value, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where);
	bool _condition(const String &p_expr, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where);
	String _interpolate(const String &p_text, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where);
	void _report(const String &p_message, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where);
	bool _assign(const DialogueTalk::Stmt *p_stmt, const Ref<DialogueResource> &p_res);

	int _visits(const String &p_key) const;
	Dictionary _speaker_info(const Ref<DialogueResource> &p_res, const String &p_id);
	void _present_line(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_stmt, bool p_replay = false);
	bool _present_choices(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_group);
	const DialogueTalk::Stmt *_pick_pool_line(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_pool);
	PackedStringArray _failed_parts(const String &p_expr, const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_where);
	int quiet_depth = 0; // above 0, a failing expression is not reported (it already was, or the trace is only asking which part failed)

	// Returns OK, ERR_DOES_NOT_EXIST (no such node) or ERR_UNAVAILABLE (every `when` failed, or the pool is cooling down).
	Error _enter(const Ref<DialogueResource> &p_res, const String &p_name, bool p_call, bool p_jump);
	Error _jump(const Ref<DialogueResource> &p_from, const String &p_target, bool p_call, bool &r_ended);
	void _run();
	void _finish(const String &p_reason);
	void _clear_presentation();
	void _changed();
	void _on_wait_done(uint64_t p_token);
	void _start_waiting(const Variant &p_result);

	bool _lookup_name(const StringName &p_name, Variant &r_value) const;
	int _seen(const String &p_name) const;
	Ref<DialogueResource> _resource_for_key(const String &p_key, const Ref<DialogueResource> &p_fallback);
	String _current_node_name() const;

	static int _signal_arg_count(Object *p_object, const StringName &p_signal);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	Error start(const Ref<DialogueResource> &p_resource, const String &p_node = "start", const Variant &p_context = Variant());
	void stop();
	void advance();
	bool choose(int p_index);

	bool is_active() const { return state != STATE_IDLE; }
	int get_state_id() const { return state; }
	String get_speaker() const { return line.get("speaker_name", ""); }
	String get_speaker_id() const { return line.get("speaker", ""); }
	String get_text() const { return line.get("text", ""); }
	String get_html() const { return line.get("html", ""); }
	String get_plain() const { return line.get("plain", ""); }
	String get_mood() const { return line.get("mood", ""); }
	String get_portrait() const { return line.get("portrait", ""); }
	String get_color() const { return line.get("color", ""); }
	String get_voice() const { return line.get("voice", ""); }
	String get_line_id() const { return line.get("id", ""); }
	Dictionary get_tags() const { return line.get("tags", Dictionary()); }
	Dictionary get_line() const { return line; }
	Array get_choices() const { return choices_array; }
	bool has_choices() const { return state == STATE_CHOICES; }
	bool can_advance() const { return state == STATE_LINE; }
	String get_node_name() const { return current_node; }
	String get_file() const;
	String get_finish_reason() const { return last_reason; }

	void set_observer(DialogueObserver *p_observer) { observer = p_observer; }
	DialogueObserver *get_observer() const { return observer; }
	void set_analytics_variables(const PackedStringArray &p_names) { analytics_variables = p_names; }
	PackedStringArray get_analytics_variables() const { return analytics_variables; }

	void set_use_translations(bool p_enabled) { use_translations = p_enabled; }
	bool is_using_translations() const { return use_translations; }
	void set_pseudo_localisation(int p_mode) { pseudo_mode = CLAMP(p_mode, 0, 3); }
	int get_pseudo_localisation() const { return pseudo_mode; }
	void set_voice_bank(const Ref<DialogueVoiceBank> &p_bank) { voice_bank = p_bank; }
	Ref<DialogueVoiceBank> get_voice_bank() const { return voice_bank; }
	void set_voice_locale(const String &p_locale) { voice_locale = p_locale; }
	String get_voice_locale() const { return voice_locale; }
	void set_voice_auto_play(bool p_enabled) { voice_auto_play = p_enabled; }
	bool is_voice_auto_play() const { return voice_auto_play; }
	void set_voice_cut_on_advance(bool p_enabled) { voice_cut_on_advance = p_enabled; }
	bool is_voice_cut_on_advance() const { return voice_cut_on_advance; }
	// The mouth (a DialogueLipSync sets it): the kit's portrait can bind `dialogue.mouth_class`.
	void set_mouth_state(const String &p_shape, float p_open);
	String get_mouth_shape() const { return mouth_shape; }
	float get_mouth_open() const { return mouth_open; }
	String get_mouth_class() const { return "mouth-" + mouth_shape.to_lower(); }
	void set_voice_from_actors(bool p_enabled) { voice_from_actors = p_enabled; }
	bool is_voice_from_actors() const { return voice_from_actors; }
	void set_voice_bus(const StringName &p_bus) { voice_bus = p_bus; }
	StringName get_voice_bus() const { return voice_bus; }
	Ref<AudioStream> get_voice_stream() const { return voice_stream; }
	bool is_voice_playing() const;
	void stop_voice();

	void set_resources(const Dictionary &p_resources) { resources = p_resources; }
	Dictionary get_resources() const { return resources; }
	void set_variables(const Dictionary &p_variables);
	Dictionary get_variables() const { return variables; }
	void set_variable(const String &p_name, const Variant &p_value);
	Variant get_variable(const String &p_name) const { return variables.get(p_name, Variant()); }
	void set_memory(const Dictionary &p_memory) { memory = p_memory; }
	Dictionary get_memory() const { return memory; }
	void reset_memory();
	void set_context(const Variant &p_context);
	Variant get_context() const { return context; }
	int get_visit_count(const String &p_node, const Ref<DialogueResource> &p_resource = Ref<DialogueResource>()) const;
	void set_seed(int64_t p_seed);
	void tick(double p_delta);
	double get_clock() const { return clock; }

	// Barks: the lines of a pool, weighed one by one (what DialogueBarks does; a pool entered in a conversation takes the same road).
	struct BarkCandidate {
		Ref<DialogueResource> res;
		const DialogueTalk::Stmt *pool = nullptr;
		const DialogueTalk::Stmt *stmt = nullptr;
		String verdict = "ok"; // "ok", or why not: speaker, once, cooldown, actor_cooldown, condition, just_said
		PackedStringArray failed; // the parts of its condition that were false
		double wait = 0.0; // seconds until the cooldown that stops it ends
		int specificity = 0; // how many things it asks of the moment: parts of its condition, and `once`
		int priority = 0;
		double weight = 1.0;
		bool interrupt = false;
		bool hold = false;
		int said = -1; // the order it was last said in (-1: never)
	};
	struct PoolStatus {
		Ref<DialogueResource> res;
		const DialogueTalk::Stmt *pool = nullptr;
		String verdict = "ok"; // "ok", "when", "cooldown", "actor_cooldown"
		String detail;
		double wait = 0.0;
	};
	// Weighs every line of one pool for p_speaker (empty: anyone) and p_actor (a name for cooldowns kept per actor; empty: none). Changes nothing.
	void weigh_pool(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_pool, const String &p_speaker, const String &p_actor, PoolStatus &r_status, LocalVector<BarkCandidate> &r_candidates);
	// The one to say among the candidates with verdict "ok": highest priority, then most specific, then said longest ago, then by weight. -1 when none.
	// Not the line said last, when there is another: that one gets the verdict "just_said".
	int select_candidate(LocalVector<BarkCandidate> &r_candidates);
	// Records that a candidate is being said: its cooldowns, once, the visit count of its pool and the order. Returns the line as a conversation shows it.
	Dictionary say_candidate(const BarkCandidate &p_candidate, const String &p_actor);
	// The wait left on a pool's cooldown (0: none).
	double get_pool_wait(const Ref<DialogueResource> &p_res, const DialogueTalk::Stmt *p_pool, const String &p_actor) const;

	Dictionary get_save_state() const;
	Error set_save_state(const Dictionary &p_state, const Ref<DialogueResource> &p_resource = Ref<DialogueResource>(), const Variant &p_context = Variant());

	DialogueRunner();
};

VARIANT_ENUM_CAST(DialogueRunner::State);
