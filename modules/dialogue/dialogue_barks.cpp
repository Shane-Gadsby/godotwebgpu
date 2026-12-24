/**************************************************************************/
/*  dialogue_barks.cpp                                                    */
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

#include "dialogue_barks.h"

#include "dialogue_actor.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#ifndef _3D_DISABLED
#include "scene/3d/node_3d.h"
#endif
#include "scene/2d/node_2d.h"

using namespace DialogueTalk;

DialogueBarks *DialogueBarks::singleton = nullptr;

DialogueBarks::DialogueBarks() {
	singleton = this;
}

DialogueRunner *DialogueBarks::_get_runner() const {
	if (!runner) {
		runner = memnew(DialogueRunner);
		runner->connect("error_raised", callable_mp(const_cast<DialogueBarks *>(this), &DialogueBarks::_on_runner_error));
	}
	return runner;
}

void DialogueBarks::release_runner() {
	if (runner) {
		memdelete(runner);
		runner = nullptr;
	}
}

DialogueBarks::~DialogueBarks() {
	Node *h = Object::cast_to<Node>(ObjectDB::get_instance(host));
	if (h) {
		if (h->is_inside_tree()) {
			h->get_parent()->remove_child(h);
		}
		memdelete(h);
	}
	release_runner();
	if (singleton == this) {
		singleton = nullptr;
	}
}

void DialogueBarks::_on_runner_error(const String &p_message, const String &p_file, int p_line) {
	run_errors.push_back(vformat("%s:%d: %s", p_file, p_line, p_message));
}

void DialogueBarks::_ensure_host() {
	if (!host_wanted || ObjectDB::get_instance(host)) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !tree->get_root()) {
		return;
	}
	DialogueBarksHost *h = memnew(DialogueBarksHost);
	h->set_name("DialogueBarksHost");
	host = h->get_instance_id();
	tree->get_root()->call_deferred(SNAME("add_child"), h, false, Node::INTERNAL_MODE_BACK);
}

void DialogueBarksHost::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process(true);
		} break;
		case NOTIFICATION_PROCESS: {
			if (DialogueBarks::get_singleton()) {
				DialogueBarks::get_singleton()->tick(get_process_delta_time());
			}
		} break;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Pools and actors

void DialogueBarks::add_resource(const Ref<DialogueResource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	if (!resources.has(p_resource)) {
		resources.push_back(p_resource);
	}
}

void DialogueBarks::remove_resource(const Ref<DialogueResource> &p_resource) {
	resources.erase(p_resource);
}

void DialogueBarks::clear_resources() {
	resources.clear();
}

Array DialogueBarks::get_resources() const {
	Array a;
	for (const Ref<DialogueResource> &r : resources) {
		a.push_back(r);
	}
	return a;
}

bool DialogueBarks::has_pool(const String &p_concept) const {
	for (const Ref<DialogueResource> &r : resources) {
		const Vector<Stmt *> entries = r->get_entries(p_concept);
		for (const Stmt *s : entries) {
			if (s->type == ST_POOL) {
				return true;
			}
		}
	}
	return false;
}

PackedStringArray DialogueBarks::get_concepts() const {
	PackedStringArray out;
	for (const Ref<DialogueResource> &r : resources) {
		const PackedStringArray names = r->get_pool_names();
		for (const String &n : names) {
			if (!out.has(n)) {
				out.push_back(n);
			}
		}
	}
	return out;
}

void DialogueBarks::register_actor(DialogueActor *p_actor) {
	ERR_FAIL_NULL(p_actor);
	if (!actors.has(p_actor->get_instance_id())) {
		actors.push_back(p_actor->get_instance_id());
	}
	_ensure_host();
}

void DialogueBarks::unregister_actor(DialogueActor *p_actor) {
	ERR_FAIL_NULL(p_actor);
	actors.erase(p_actor->get_instance_id());
}

Array DialogueBarks::get_actors(const String &p_speaker) const {
	Array out;
	for (const ObjectID &id : actors) {
		DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(id));
		if (a && (p_speaker.is_empty() || a->get_speaker_id() == p_speaker)) {
			out.push_back(a);
		}
	}
	return out;
}

Variant DialogueBarks::_position_of(const Variant &p_thing) {
	// A place as a Vector3 (a 2D place has z = 0), or nil.
	switch (p_thing.get_type()) {
		case Variant::VECTOR3: {
			return p_thing;
		} break;
		case Variant::VECTOR2: {
			const Vector2 v = p_thing;
			return Vector3(v.x, v.y, 0);
		} break;
		default: {
		} break;
	}
	Object *o = p_thing.get_validated_object();
#ifndef _3D_DISABLED
	if (const Node3D *n3 = Object::cast_to<Node3D>(o)) {
		if (n3->is_inside_tree()) {
			return n3->get_global_position();
		}
	}
#endif
	if (const Node2D *n2 = Object::cast_to<Node2D>(o)) {
		if (n2->is_inside_tree()) {
			const Vector2 v = n2->get_global_position();
			return Vector3(v.x, v.y, 0);
		}
	}
	return Variant();
}

DialogueActor *DialogueBarks::_nearest_actor(const String &p_speaker, const Variant &p_listener) const {
	const Variant at = _position_of(p_listener);
	DialogueActor *best = nullptr;
	real_t best_d = 0;
	for (const ObjectID &id : actors) {
		DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(id));
		if (!a || !a->is_inside_tree() || (!p_speaker.is_empty() && a->get_speaker_id() != p_speaker)) {
			continue;
		}
		if (at.get_type() == Variant::NIL) {
			return a;
		}
		const real_t d = a->get_voice_position().distance_squared_to(at);
		if (!best || d < best_d) {
			best = a;
			best_d = d;
		}
	}
	return best;
}

String DialogueBarks::_actor_key(const DialogueActor *p_actor, const String &p_speaker) const {
	return p_actor ? p_actor->get_actor_key() : p_speaker;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Triggering

Dictionary DialogueBarks::_finish_trace(Dictionary &r_trace, const String &p_reason, const String &p_message) {
	r_trace["reason"] = p_reason;
	r_trace["message"] = p_message;
	r_trace["errors"] = run_errors.duplicate();
	const String name = r_trace["concept"];
	last_by_concept[name] = r_trace;
	if (trace_limit > 0) {
		history.push_back(r_trace);
		while (history.size() > trace_limit) {
			history.remove_at(0);
		}
	}
	if (!bool(r_trace["played"])) {
		emit_signal(SNAME("bark_blocked"), name, p_reason);
	}
	return r_trace;
}

static Dictionary _candidate_dict(const DialogueRunner::BarkCandidate &p_c, bool p_picked) {
	Dictionary d;
	d["id"] = p_c.stmt->get_tag("id");
	d["speaker"] = p_c.stmt->speaker;
	d["text"] = bbcode_to_plain(p_c.stmt->text);
	d["file"] = p_c.res.is_valid() ? p_c.res->get_path() : String();
	d["line"] = p_c.stmt->line;
	d["pool"] = p_c.pool->name;
	d["verdict"] = p_c.verdict;
	d["failed"] = p_c.failed;
	d["wait"] = p_c.wait;
	d["specificity"] = p_c.specificity;
	d["priority"] = p_c.priority;
	d["weight"] = p_c.weight;
	d["picked"] = p_picked;
	return d;
}

Dictionary DialogueBarks::trigger(const String &p_concept, const Variant &p_context) {
	return _run(p_concept, nullptr, p_context);
}

Dictionary DialogueBarks::bark(DialogueActor *p_actor, const String &p_concept, const Variant &p_context) {
	ERR_FAIL_NULL_V(p_actor, Dictionary());
	return _run(p_concept, p_actor, p_context);
}

Dictionary DialogueBarks::_run(const String &p_concept, DialogueActor *p_actor, const Variant &p_context) {
	Dictionary trace;
	trace["concept"] = p_concept;
	trace["time"] = clock;
	trace["played"] = false;
	trace["reason"] = String();
	trace["message"] = String();
	trace["actor"] = p_actor ? Variant(p_actor) : Variant();
	trace["line"] = Dictionary();
	run_errors.clear();
	_ensure_host();

	if (!enabled) {
		trace["pools"] = Array();
		trace["candidates"] = Array();
		return _finish_trace(trace, "disabled", "DialogueBarks.enabled is false, so no bark plays.");
	}

	struct Entry {
		Ref<DialogueResource> res;
		const Stmt *pool = nullptr;
	};
	LocalVector<Entry> entries;
	PackedStringArray files;
	for (const Ref<DialogueResource> &r : resources) {
		files.push_back(r->get_path().is_empty() ? String("(unsaved)") : r->get_path().get_file());
		const Vector<Stmt *> found = r->get_entries(p_concept);
		for (const Stmt *s : found) {
			if (s->type == ST_POOL) {
				Entry e;
				e.res = r;
				e.pool = s;
				entries.push_back(e);
			}
		}
	}
	Array pools_t;
	Array cands_t;
	trace["pools"] = pools_t;
	trace["candidates"] = cands_t;
	if (entries.is_empty()) {
		return _finish_trace(trace, "no_pool", resources.is_empty() ? String("No pool called `" + p_concept + "`: no .talk file has been added. Call DialogueBarks.add_resource(), or give a DialogueActor its barks.") : "No pool called `" + p_concept + "` in the files that were added (" + String(", ").join(files) + ").");
	}

	// What the conditions can read: what the game passed, what it always passes, then the facts of this bark.
	Variant listener;
	Array ctx;
	if (p_context.get_type() == Variant::ARRAY) {
		const Array a = p_context;
		for (int i = 0; i < a.size(); i++) {
			ctx.push_back(a[i]);
		}
	} else if (p_context.get_type() != Variant::NIL) {
		ctx.push_back(p_context);
	}
	if (default_context.get_type() == Variant::ARRAY) {
		const Array a = default_context;
		for (int i = 0; i < a.size(); i++) {
			ctx.push_back(a[i]);
		}
	} else if (default_context.get_type() != Variant::NIL) {
		ctx.push_back(default_context);
	}
	for (int i = 0; i < ctx.size(); i++) {
		if (ctx[i].get_type() == Variant::DICTIONARY && Dictionary(ctx[i]).has("listener")) {
			listener = Dictionary(ctx[i])["listener"];
			break;
		}
	}
	_get_runner()->set_context(ctx);

	// Who could say it: the actor that was asked, or every speaker the pools have a line for (each with the actor nearest the listener).
	Vector<String> speakers;
	if (p_actor) {
		speakers.push_back(p_actor->get_speaker_id());
	} else {
		for (const Entry &e : entries) {
			if (e.pool->blocks.is_empty()) {
				continue;
			}
			const Stmt::Block &b = e.pool->blocks[0];
			for (uint32_t i = 0; i < b.size(); i++) {
				if (b[i]->type == ST_LINE && !speakers.has(b[i]->speaker)) {
					speakers.push_back(b[i]->speaker);
				}
			}
		}
	}

	LocalVector<DialogueRunner::BarkCandidate> cands;
	LocalVector<ObjectID> cand_actor;
	LocalVector<String> cand_key;
	const Variant listener_at = _position_of(listener);
	for (const String &sp : speakers) {
		DialogueActor *a = p_actor ? p_actor : _nearest_actor(sp, listener);
		const String key = _actor_key(a, sp);
		Dictionary vars;
		vars["concept"] = p_concept;
		vars["actor"] = a ? Variant(a) : Variant();
		vars["speaker"] = sp;
		vars["mood"] = a ? a->get_mood() : String();
		vars["time"] = clock;
		if (a && listener_at.get_type() != Variant::NIL) {
			vars["distance"] = a->get_voice_position().distance_to(listener_at);
		}
		_get_runner()->set_variables(vars);
		for (const Entry &e : entries) {
			DialogueRunner::PoolStatus st;
			const uint32_t before = cands.size();
			_get_runner()->weigh_pool(e.res, e.pool, sp, key, st, cands);
			Dictionary pd;
			pd["file"] = e.res->get_path();
			pd["pool"] = e.pool->name;
			pd["speaker"] = sp;
			pd["verdict"] = st.verdict;
			pd["detail"] = st.detail;
			pd["wait"] = st.wait;
			pools_t.push_back(pd);
			// A line of someone else is not a candidate for this speaker (when nobody was asked, its own pass weighs it).
			LocalVector<DialogueRunner::BarkCandidate> kept;
			for (uint32_t i = before; i < cands.size(); i++) {
				if (cands[i].verdict != "speaker" || p_actor) {
					kept.push_back(cands[i]);
				}
			}
			cands.resize(before);
			for (const DialogueRunner::BarkCandidate &c : kept) {
				cands.push_back(c);
				cand_actor.push_back(a ? a->get_instance_id() : ObjectID());
				cand_key.push_back(key);
			}
		}
	}

	// Pick, then ask the actor: one that cannot speak now hands over to the next best line.
	int chosen = -1;
	String blocked_kind;
	String blocked_detail;
	while (true) {
		const int at = _get_runner()->select_candidate(cands);
		if (at < 0) {
			break;
		}
		DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(cand_actor[at]));
		if (a) {
			const String gate = a->can_bark(cands[at].priority, cands[at].interrupt);
			if (gate != "ok") {
				cands[at].verdict = "actor_" + gate;
				if (blocked_kind.is_empty()) {
					blocked_kind = gate;
					const Dictionary cur = a->get_current_bark();
					if (gate == "quiet") {
						blocked_detail = vformat("%s stays quiet between barks (bark_cooldown %s)", a->get_actor_key(), format_duration(a->get_bark_cooldown()));
					} else {
						blocked_detail = vformat("%s is saying \"%s\" (priority %d%s) and this one is priority %d%s", a->get_actor_key(), cur.get("plain", ""), cur.get("priority", 0), bool(cur.get("hold", false)) ? ", hold" : "", cands[at].priority, cands[at].interrupt ? ", interrupt" : "");
					}
				}
				continue;
			}
		}
		chosen = at;
		break;
	}

	for (uint32_t i = 0; i < cands.size(); i++) {
		cands_t.push_back(_candidate_dict(cands[i], int(i) == chosen));
	}

	if (chosen < 0) {
		bool any_viable_pool = false;
		for (int i = 0; i < pools_t.size(); i++) {
			any_viable_pool = any_viable_pool || String(Dictionary(pools_t[i])["verdict"]) == "ok";
		}
		if (!blocked_kind.is_empty()) {
			return _finish_trace(trace, blocked_kind, "A line matched, but " + blocked_detail + ".");
		}
		if (!any_viable_pool) {
			const Dictionary first = pools_t[0];
			return _finish_trace(trace, "pool_blocked", "The pool `" + p_concept + "` is closed: " + String(first["detail"]) + ".");
		}
		return _finish_trace(trace, "no_match", "No line of `" + p_concept + "` can be said now: each one's reason is in the candidates.");
	}

	DialogueActor *actor = Object::cast_to<DialogueActor>(ObjectDB::get_instance(cand_actor[chosen]));
	const DialogueRunner::BarkCandidate pick = cands[chosen];
	Dictionary line = _get_runner()->say_candidate(pick, cand_key[chosen]);
	line["concept"] = p_concept;
	line["actor"] = cand_key[chosen];
	_get_runner()->set_variables(Dictionary());
	_get_runner()->set_context(Variant());
	trace["line"] = line;
	trace["actor"] = actor ? Variant(actor) : Variant();
	trace["played"] = true;
	if (actor) {
		actor->begin_bark(line, pick.priority, pick.hold, listener);
	} else {
		Orphan o;
		o.line = line;
		o.remaining = MIN(1.2 + 0.045 * String(line.get("plain", "")).length(), 12.0);
		orphans.push_back(o);
	}
	emit_signal(SNAME("bark_started"), actor ? Variant(actor) : Variant(), line);
	return _finish_trace(trace, String(), vformat("%s says \"%s\".", actor ? actor->get_actor_key() : String(line.get("speaker_name", "")), line.get("plain", "")));
}

void DialogueBarks::stop_all() {
	for (const ObjectID &id : actors) {
		DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(id));
		if (a) {
			a->end_bark(true);
		}
	}
	for (const Orphan &o : orphans) {
		emit_signal(SNAME("bark_finished"), Variant(), o.line, true);
	}
	orphans.clear();
}

void DialogueBarks::stop_actor(DialogueActor *p_actor) {
	ERR_FAIL_NULL(p_actor);
	p_actor->end_bark(true);
}

void DialogueBarks::tick(double p_delta) {
	clock += p_delta;
	_get_runner()->tick(p_delta);
	// A copy: a bark that ends can start another from its signal.
	LocalVector<ObjectID> ids;
	for (const ObjectID &id : actors) {
		ids.push_back(id);
	}
	for (const ObjectID &id : ids) {
		DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(id));
		if (a) {
			a->tick(p_delta);
		} else {
			actors.erase(id);
		}
	}
	for (int i = orphans.size() - 1; i >= 0; i--) {
		orphans.write[i].remaining -= p_delta;
		if (orphans[i].remaining <= 0.0) {
			const Dictionary line = orphans[i].line;
			orphans.remove_at(i);
			emit_signal(SNAME("bark_finished"), Variant(), line, false);
		}
	}
}

void DialogueBarks::set_seed(int64_t p_seed) {
	_get_runner()->set_seed(p_seed);
}

void DialogueBarks::reset() {
	if (runner) {
		runner->reset_memory();
	}
	history.clear();
	last_by_concept.clear();
}

Dictionary DialogueBarks::get_save_state() const {
	Dictionary d = _get_runner()->get_save_state();
	d.erase("variables");
	return d;
}

Error DialogueBarks::set_save_state(const Dictionary &p_state) {
	const Error err = _get_runner()->set_save_state(p_state);
	clock = _get_runner()->get_clock();
	return err;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Why not

void DialogueBarks::clear_history() {
	history.clear();
	last_by_concept.clear();
}

void DialogueBarks::set_trace_limit(int p_limit) {
	trace_limit = MAX(p_limit, 0);
	while (history.size() > trace_limit) {
		history.remove_at(0);
	}
}

Dictionary DialogueBarks::get_trace(const String &p_concept) const {
	if (p_concept.is_empty()) {
		return history.is_empty() ? Dictionary() : Dictionary(history[history.size() - 1]);
	}
	return last_by_concept.get(p_concept, Dictionary());
}

String DialogueBarks::why_not(const String &p_concept) const {
	const Dictionary t = get_trace(p_concept);
	if (t.is_empty()) {
		return p_concept.is_empty() ? String("No bark has been triggered yet.") : "No bark called `" + p_concept + "` has been triggered yet.";
	}
	String out;
	const bool played = t["played"];
	out += vformat("Bark `%s` at %.1f s: %s\n", t["concept"], double(t["time"]), played ? "played" : "NOT played (" + String(t["reason"]) + ")");
	out += "  " + String(t["message"]) + "\n";
	const Array pools = t["pools"];
	for (int i = 0; i < pools.size(); i++) {
		const Dictionary p = pools[i];
		if (String(p["verdict"]) != "ok") {
			out += vformat("  pool %s%s: %s\n", p["pool"], String(p["speaker"]).is_empty() ? String() : " for " + String(p["speaker"]), p["detail"]);
		}
	}
	const Array cands = t["candidates"];
	for (int i = 0; i < cands.size(); i++) {
		const Dictionary c = cands[i];
		const String verdict = c["verdict"];
		String why;
		if (bool(c["picked"])) {
			why = "PLAYED";
		} else if (verdict == "ok") {
			why = vformat("matched but lost (priority %d, specificity %d)", int(c["priority"]), int(c["specificity"]));
		} else if (verdict == "condition") {
			why = "its condition is false: " + String(", ").join(PackedStringArray(c["failed"]));
		} else if (verdict == "once") {
			why = "it is [once] and was said";
		} else if (verdict == "cooldown") {
			why = vformat("cooling down (%.1f s left)", double(c["wait"]));
		} else if (verdict == "actor_cooldown") {
			why = vformat("this actor said it a moment ago (%.1f s left)", double(c["wait"]));
		} else if (verdict == "speaker") {
			why = "another speaker's line";
		} else if (verdict == "just_said") {
			why = "it was the last line said, and another could be";
		} else if (verdict == "pool") {
			why = "its pool is closed";
		} else if (verdict.begins_with("actor_")) {
			why = "picked, but its actor cannot speak now (" + verdict.substr(6) + ")";
		} else {
			why = verdict;
		}
		out += vformat("  %s: \"%s\"  [%s]  %s\n", c["speaker"], c["text"], String(c["id"]).is_empty() ? "line " + itos(int(c["line"])) : String(c["id"]), why);
	}
	const Array errors = t["errors"];
	for (int i = 0; i < errors.size(); i++) {
		out += "  error: " + String(errors[i]) + "\n";
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Binding

void DialogueBarks::_bind_methods() {
	ClassDB::bind_method(D_METHOD("trigger", "concept", "context"), &DialogueBarks::trigger, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("bark", "actor", "concept", "context"), &DialogueBarks::bark, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("stop_all"), &DialogueBarks::stop_all);
	ClassDB::bind_method(D_METHOD("stop_actor", "actor"), &DialogueBarks::stop_actor);
	ClassDB::bind_method(D_METHOD("add_resource", "resource"), &DialogueBarks::add_resource);
	ClassDB::bind_method(D_METHOD("remove_resource", "resource"), &DialogueBarks::remove_resource);
	ClassDB::bind_method(D_METHOD("clear_resources"), &DialogueBarks::clear_resources);
	ClassDB::bind_method(D_METHOD("get_resources"), &DialogueBarks::get_resources);
	ClassDB::bind_method(D_METHOD("has_pool", "concept"), &DialogueBarks::has_pool);
	ClassDB::bind_method(D_METHOD("get_concepts"), &DialogueBarks::get_concepts);
	ClassDB::bind_method(D_METHOD("why_not", "concept"), &DialogueBarks::why_not, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_trace", "concept"), &DialogueBarks::get_trace, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_history"), &DialogueBarks::get_history);
	ClassDB::bind_method(D_METHOD("clear_history"), &DialogueBarks::clear_history);
	ClassDB::bind_method(D_METHOD("set_trace_limit", "limit"), &DialogueBarks::set_trace_limit);
	ClassDB::bind_method(D_METHOD("get_trace_limit"), &DialogueBarks::get_trace_limit);
	ClassDB::bind_method(D_METHOD("set_voice_bank", "bank"), &DialogueBarks::set_voice_bank);
	ClassDB::bind_method(D_METHOD("get_voice_bank"), &DialogueBarks::get_voice_bank);
	ClassDB::bind_method(D_METHOD("get_actors", "speaker"), &DialogueBarks::get_actors, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &DialogueBarks::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &DialogueBarks::is_enabled);
	ClassDB::bind_method(D_METHOD("set_default_context", "context"), &DialogueBarks::set_default_context);
	ClassDB::bind_method(D_METHOD("get_default_context"), &DialogueBarks::get_default_context);
	ClassDB::bind_method(D_METHOD("tick", "delta"), &DialogueBarks::tick);
	ClassDB::bind_method(D_METHOD("get_clock"), &DialogueBarks::get_clock);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &DialogueBarks::set_seed);
	ClassDB::bind_method(D_METHOD("reset"), &DialogueBarks::reset);
	ClassDB::bind_method(D_METHOD("get_save_state"), &DialogueBarks::get_save_state);
	ClassDB::bind_method(D_METHOD("set_save_state", "state"), &DialogueBarks::set_save_state);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "context", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_default_context", "get_default_context");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "voice_bank", PROPERTY_HINT_RESOURCE_TYPE, "DialogueVoiceBank"), "set_voice_bank", "get_voice_bank");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "trace_limit"), "set_trace_limit", "get_trace_limit");

	ADD_SIGNAL(MethodInfo("bark_started", PropertyInfo(Variant::OBJECT, "actor", PROPERTY_HINT_NODE_TYPE, "DialogueActor"), PropertyInfo(Variant::DICTIONARY, "line")));
	ADD_SIGNAL(MethodInfo("bark_finished", PropertyInfo(Variant::OBJECT, "actor", PROPERTY_HINT_NODE_TYPE, "DialogueActor"), PropertyInfo(Variant::DICTIONARY, "line"), PropertyInfo(Variant::BOOL, "interrupted")));
	ADD_SIGNAL(MethodInfo("bark_blocked", PropertyInfo(Variant::STRING, "concept"), PropertyInfo(Variant::STRING, "reason")));
}
