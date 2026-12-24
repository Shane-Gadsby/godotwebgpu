/**************************************************************************/
/*  dialogue_barks.h                                                      */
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

#include "dialogue_runner.h"
#include "dialogue_voice_bank.h"

#include "core/object/object.h"

class DialogueActor;
class DialogueBarksHost;

// Barks: the lines of a pool that the game triggers (`DialogueBarks.trigger("dockhand_passing", {...})`) instead of a conversation
// that is played in order. A trigger weighs every line of every pool of that name (the most specific one that matches wins), checks
// cooldowns and what the actor is doing (priority, interrupt, hold), and says one line over an actor or tells why it did not.
// The weighing is DialogueRunner's (an internal one, so a bark's conditions read the game as a conversation's do).
class DialogueBarks : public Object {
	GDCLASS(DialogueBarks, Object);

	static DialogueBarks *singleton;

	struct Orphan {
		Dictionary line;
		double remaining = 0.0;
	};

	// Made on first use: a DialogueRunner is a Node, so one made with the singleton was a stray node in every project (task 811).
	mutable DialogueRunner *runner = nullptr;
	Vector<Ref<DialogueResource>> resources;
	Variant default_context;
	bool enabled = true;
	int trace_limit = 40;
	double clock = 0.0;
	LocalVector<ObjectID> actors;
	Vector<Orphan> orphans; // barks said with nobody to show them: the game still hears bark_finished
	Dictionary last_by_concept;
	Array history;
	Array run_errors; // what the expressions of the bark being weighed reported
	ObjectID host;
	bool host_wanted = true;
	Ref<DialogueVoiceBank> voice_bank;

	void _on_runner_error(const String &p_message, const String &p_file, int p_line);
	void _ensure_host();
	DialogueRunner *_get_runner() const;
	Dictionary _run(const String &p_concept, DialogueActor *p_actor, const Variant &p_context);
	Dictionary _finish_trace(Dictionary &r_trace, const String &p_reason, const String &p_message);
	static Variant _position_of(const Variant &p_thing);
	DialogueActor *_nearest_actor(const String &p_speaker, const Variant &p_listener) const;
	String _actor_key(const DialogueActor *p_actor, const String &p_speaker) const;

protected:
	static void _bind_methods();

public:
	static DialogueBarks *get_singleton() { return singleton; }

	// What the game says, once per kind of thing
	Dictionary trigger(const String &p_concept, const Variant &p_context = Variant());
	Dictionary bark(DialogueActor *p_actor, const String &p_concept, const Variant &p_context = Variant());
	void stop_all();
	void stop_actor(DialogueActor *p_actor);

	// The pools: every `.talk` file that has barks has to be added once (an actor's `barks` does that when it enters the tree)
	void add_resource(const Ref<DialogueResource> &p_resource);
	void remove_resource(const Ref<DialogueResource> &p_resource);
	void clear_resources();
	Array get_resources() const;
	bool has_pool(const String &p_concept) const;
	PackedStringArray get_concepts() const;

	// Why not
	String why_not(const String &p_concept = String()) const;
	Dictionary get_trace(const String &p_concept = String()) const;
	Array get_history() const { return history; }
	void clear_history();
	void set_trace_limit(int p_limit);
	int get_trace_limit() const { return trace_limit; }

	// Actors
	void register_actor(DialogueActor *p_actor);
	void unregister_actor(DialogueActor *p_actor);
	Array get_actors(const String &p_speaker = String()) const;

	void set_enabled(bool p_enabled) { enabled = p_enabled; }
	bool is_enabled() const { return enabled; }
	void set_voice_bank(const Ref<DialogueVoiceBank> &p_bank) { voice_bank = p_bank; }
	Ref<DialogueVoiceBank> get_voice_bank() const { return voice_bank; }
	void set_default_context(const Variant &p_context) { default_context = p_context; }
	Variant get_default_context() const { return default_context; }

	// Time: cooldowns and how long a bark shows run on this clock, which the scene tree advances (and a pause stops)
	void tick(double p_delta);
	double get_clock() const { return clock; }
	void set_seed(int64_t p_seed);
	void reset();
	Dictionary get_save_state() const;
	Error set_save_state(const Dictionary &p_state);
	void set_host_enabled(bool p_enabled) { host_wanted = p_enabled; }

	void _bark_ended_for_orphans(const Dictionary &p_line);
	DialogueRunner *get_runner() const { return _get_runner(); }
	// Frees the private runner and what it remembers. The next use makes another. For tests, which share one process.
	void release_runner();

	DialogueBarks();
	~DialogueBarks();
};

// A node in the scene root that gives the barks their time, one process call a frame.
class DialogueBarksHost : public Node {
	GDCLASS(DialogueBarksHost, Node);

protected:
	void _notification(int p_what);
};
