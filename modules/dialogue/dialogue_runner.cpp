/**************************************************************************/
/*  dialogue_runner.cpp                                                   */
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

#include "dialogue_runner.h"

#include "dialogue_actor.h"
#include "dialogue_barks.h"
#include "dialogue_localisation.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

using namespace DialogueTalk;

// ---------------------------------------------------------------------------------------------------------------------------
// DialogueScope

void DialogueScope::_bind_methods() {
	ClassDB::bind_method(D_METHOD("seen", "node"), &DialogueScope::seen);
}

bool DialogueScope::_get(const StringName &p_name, Variant &r_ret) const {
	if (!runner) {
		return false;
	}
	return runner->_lookup_name(p_name, r_ret);
}

int DialogueScope::seen(const String &p_name) const {
	return runner ? runner->_seen(p_name) : 0;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Names and files

DialogueRunner::DialogueRunner() {
	rng.instantiate();
	rng->randomize();
	scope.instantiate();
	scope->set_runner(this);
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("dialogue/analytics/variables")) {
		analytics_variables = ProjectSettings::get_singleton()->get_setting("dialogue/analytics/variables");
	}
}

String DialogueRunner::_key(const Ref<DialogueResource> &p_res) const {
	return p_res.is_valid() ? p_res->get_path() : String();
}

String DialogueRunner::_stmt_key(const Ref<DialogueResource> &p_res, const Stmt *p_stmt) const {
	const String id = p_stmt->get_tag("id");
	return _key(p_res) + "#" + (id.is_empty() ? "s" + itos(p_stmt->id) : id);
}

String DialogueRunner::get_file() const {
	return _key(current_res.is_valid() ? current_res : main_res);
}

Ref<DialogueResource> DialogueRunner::_load_file(const Ref<DialogueResource> &p_from, const String &p_file) {
	// What the game handed over comes first: by the name as written, with `.talk`, or by the file name.
	const String names[] = { p_file, p_file + ".talk", p_file.get_file(), p_file.get_file().get_basename() };
	for (const String &n : names) {
		if (resources.has(n)) {
			Ref<DialogueResource> r = resources[n];
			if (r.is_valid()) {
				return r;
			}
		}
	}
	const String path = DialogueResource::resolve_path(_key(p_from), p_file);
	if (path.is_empty()) {
		return Ref<DialogueResource>();
	}
	HashMap<String, Ref<DialogueResource>>::Iterator it = loaded.find(path);
	if (it && it->value.is_valid()) {
		return it->value;
	}
	Ref<DialogueResource> r = ResourceLoader::load(path, "DialogueResource");
	if (r.is_valid()) {
		loaded[path] = r;
	}
	return r;
}

Ref<DialogueResource> DialogueRunner::_resource_for_key(const String &p_key, const Ref<DialogueResource> &p_fallback) {
	if (p_key.is_empty()) {
		return p_fallback;
	}
	if (p_fallback.is_valid() && p_fallback->get_path() == p_key) {
		return p_fallback;
	}
	if (main_res.is_valid() && main_res->get_path() == p_key) {
		return main_res;
	}
	const Array vals = resources.values();
	for (int i = 0; i < vals.size(); i++) {
		Ref<DialogueResource> r = vals[i];
		if (r.is_valid() && r->get_path() == p_key) {
			return r;
		}
	}
	HashMap<String, Ref<DialogueResource>>::Iterator it = loaded.find(p_key);
	if (it && it->value.is_valid()) {
		return it->value;
	}
	Ref<DialogueResource> r = ResourceLoader::load(p_key, "DialogueResource");
	if (r.is_valid()) {
		loaded[p_key] = r;
	}
	return r;
}

bool DialogueRunner::_resolve_target(const Ref<DialogueResource> &p_from, const String &p_target, Ref<DialogueResource> &r_res, String &r_node) {
	String file, node;
	split_target(p_target, file, node);
	if (file.is_empty()) {
		r_res = p_from;
		r_node = node;
		return r_res.is_valid();
	}
	r_res = _load_file(p_from, file);
	r_node = node.is_empty() ? String("start") : node;
	return r_res.is_valid();
}

String DialogueRunner::_current_node_name() const {
	for (int i = frames.size() - 1; i >= 0; i--) {
		if (frames[i].root) {
			return frames[i].node;
		}
	}
	return String();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Expressions

bool DialogueRunner::_lookup_name(const StringName &p_name, Variant &r_value) const {
	if (variables.has(String(p_name))) {
		r_value = variables[String(p_name)];
		return true;
	}
	// What the game passed to start(): a Dictionary's keys and an Object's properties are bare names.
	Vector<Variant> items;
	if (context.get_type() == Variant::ARRAY) {
		const Array a = context;
		for (int i = 0; i < a.size(); i++) {
			items.push_back(a[i]);
		}
	} else if (context.get_type() != Variant::NIL) {
		items.push_back(context);
	}
	for (const Variant &item : items) {
		if (item.get_type() == Variant::DICTIONARY) {
			const Dictionary d = item;
			if (d.has(String(p_name))) {
				r_value = d[String(p_name)];
				return true;
			}
		} else if (item.get_type() == Variant::OBJECT) {
			Object *o = item;
			if (o) {
				bool valid = false;
				const Variant v = o->get(p_name, &valid);
				if (valid) {
					r_value = v;
					return true;
				}
			}
		}
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("autoload/" + String(p_name))) {
		SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
		if (tree && tree->get_root()) {
			Node *n = tree->get_root()->get_node_or_null(NodePath(String(p_name)));
			if (n) {
				r_value = n;
				return true;
			}
		}
	}
	if (Engine::get_singleton()->has_singleton(p_name)) {
		r_value = Engine::get_singleton()->get_singleton_object(p_name);
		return true;
	}
	r_value = Variant(); // A name nobody has is nothing: `[if steve == "yes"]` is false when the game gave no `steve`.
	return true;
}

int DialogueRunner::_seen(const String &p_name) const {
	String file, node;
	split_target(p_name, file, node);
	Ref<DialogueResource> res = eval_res.is_valid() ? eval_res : main_res;
	if (!file.is_empty()) {
		res = const_cast<DialogueRunner *>(this)->_load_file(res, file);
		if (node.is_empty()) {
			node = "start";
		}
	}
	if (res.is_null()) {
		return 0;
	}
	int count = int(memory.get(_key(res) + "#node#" + node, 0));
	// Inside the node itself, this visit is not one that came before.
	for (int i = 0; i < frames.size(); i++) {
		if (frames[i].root && frames[i].node == node && frames[i].res == res) {
			count--;
			break;
		}
	}
	return MAX(count, 0);
}

void DialogueRunner::_report(const String &p_message, const Ref<DialogueResource> &p_res, const Stmt *p_where) {
	if (quiet_depth > 0) {
		return;
	}
	if (observer) {
		observer->on_error(p_message, p_res, p_where);
		return;
	}
	const String file = _key(p_res);
	const int line_no = p_where ? p_where->line : 0;
	if (has_connections(SNAME("error_raised"))) {
		emit_signal(SNAME("error_raised"), p_message, file, line_no);
	} else {
		ERR_PRINT(vformat("Dialogue %s:%d: %s", file, line_no, p_message));
	}
}

bool DialogueRunner::_eval(const String &p_expr, Variant &r_value, const Ref<DialogueResource> &p_res, const Stmt *p_where) {
	if (observer && observer->on_external(p_expr, p_res, p_where, r_value)) {
		return true;
	}
	Ref<Expression> e;
	HashMap<String, Ref<Expression>>::Iterator it = expressions.find(p_expr);
	if (it) {
		e = it->value;
	} else {
		e.instantiate();
		if (e->parse(p_expr, Vector<String>()) != OK) {
			_report(vformat("The expression `%s` is not valid: %s", p_expr, e->get_error_text()), p_res, p_where);
			return false;
		}
		if (expressions.size() > 4096) {
			expressions.clear();
		}
		expressions[p_expr] = e;
	}
	Ref<DialogueResource> saved = eval_res;
	eval_res = p_res;
	const Variant v = e->execute(Array(), scope.ptr(), false);
	eval_res = saved;
	if (e->has_execute_failed()) {
		_report(vformat("The expression `%s` failed: %s", p_expr, e->get_error_text()), p_res, p_where);
		return false;
	}
	r_value = v;
	return true;
}

bool DialogueRunner::_condition(const String &p_expr, const Ref<DialogueResource> &p_res, const Stmt *p_where) {
	Variant v;
	if (!_eval(p_expr, v, p_res, p_where)) {
		return false;
	}
	const bool result = v.booleanize();
	if (observer && p_where) {
		observer->on_condition(p_res, p_where, result);
	}
	return result;
}

String DialogueRunner::_interpolate(const String &p_text, const Ref<DialogueResource> &p_res, const Stmt *p_where) {
	Vector<Interpolation> found;
	find_interpolations(p_text, found);
	String out;
	int at = 0;
	int next = 0;
	const int n = p_text.length();
	while (at < n) {
		if (next < found.size() && found[next].start == at) {
			Variant v;
			if (_eval(found[next].expr, v, p_res, p_where)) {
				out += String(v);
			} else {
				out += p_text.substr(found[next].start, found[next].end - found[next].start);
			}
			at = found[next].end;
			next++;
			continue;
		}
		const char32_t c = p_text[at];
		if (c == '\\' && at + 1 < n && (p_text[at + 1] == '{' || p_text[at + 1] == '}' || p_text[at + 1] == '\\')) {
			out += p_text[at + 1];
			at += 2;
			continue;
		}
		out += c;
		at++;
	}
	return out;
}

bool DialogueRunner::_assign(const Stmt *p_stmt, const Ref<DialogueResource> &p_res) {
	Variant rhs;
	if (!_eval(p_stmt->expr, rhs, p_res, p_stmt)) {
		return false;
	}
	const String op = p_stmt->op.is_empty() ? String("=") : p_stmt->op;
	Variant::Operator vop = Variant::OP_MAX;
	if (op == "+=") {
		vop = Variant::OP_ADD;
	} else if (op == "-=") {
		vop = Variant::OP_SUBTRACT;
	} else if (op == "*=") {
		vop = Variant::OP_MULTIPLY;
	} else if (op == "/=") {
		vop = Variant::OP_DIVIDE;
	}
	const String name = p_stmt->name;
	const int dot = name.rfind_char('.');

	auto combine = [&](const Variant &p_old, Variant &r_new) -> bool {
		if (vop == Variant::OP_MAX) {
			r_new = rhs;
			return true;
		}
		bool valid = false;
		Variant::evaluate(vop, p_old, rhs, r_new, valid);
		if (!valid) {
			_report(vformat("`set %s %s ...` cannot combine %s with %s.", name, op, Variant::get_type_name(p_old.get_type()), Variant::get_type_name(rhs.get_type())), p_res, p_stmt);
		}
		return valid;
	};

	if (dot < 0) {
		Variant old;
		Object *owner_obj = nullptr;
		if (variables.has(name)) {
			old = variables[name];
		} else {
			// A property of something the game passed in is set there; anything else is a conversation variable.
			Vector<Variant> items;
			if (context.get_type() == Variant::ARRAY) {
				const Array a = context;
				for (int i = 0; i < a.size(); i++) {
					items.push_back(a[i]);
				}
			} else if (context.get_type() == Variant::OBJECT) {
				items.push_back(context);
			}
			for (const Variant &item : items) {
				if (item.get_type() == Variant::OBJECT) {
					Object *o = item;
					bool valid = false;
					if (o) {
						const Variant v = o->get(name, &valid);
						if (valid) {
							old = v;
							owner_obj = o;
							break;
						}
					}
				}
			}
		}
		Variant result;
		if (!combine(old, result)) {
			return false;
		}
		if (owner_obj) {
			owner_obj->set(name, result);
		} else {
			variables[name] = result;
		}
		return true;
	}

	Variant base;
	if (!_eval(name.substr(0, dot), base, p_res, p_stmt)) {
		return false;
	}
	const String member = name.substr(dot + 1);
	if (base.get_type() == Variant::OBJECT && base.operator Object *() != nullptr) {
		Object *o = base;
		bool valid = false;
		Variant old = o->get(member, &valid);
		if (!valid && vop != Variant::OP_MAX) {
			_report(vformat("`%s` has no property `%s` to change.", name.substr(0, dot), member), p_res, p_stmt);
			return false;
		}
		Variant result;
		if (!combine(old, result)) {
			return false;
		}
		o->set(member, result, &valid);
		if (!valid) {
			_report(vformat("`%s` has no property `%s` to set.", name.substr(0, dot), member), p_res, p_stmt);
		}
		return valid;
	}
	if (base.get_type() == Variant::DICTIONARY) {
		Dictionary d = base;
		Variant result;
		if (!combine(d.get(member, Variant()), result)) {
			return false;
		}
		d[member] = result;
		return true;
	}
	_report(vformat("`%s` is not something that has properties to set.", name.substr(0, dot)), p_res, p_stmt);
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Lines, choices and pools

Dictionary DialogueRunner::_speaker_info(const Ref<DialogueResource> &p_res, const String &p_id) {
	Dictionary info;
	const Stmt *decl = p_res.is_valid() ? p_res->find_speaker(p_id) : nullptr;
	Vector<String> casts;
	if (!decl && p_res.is_valid()) {
		casts = p_res->get_cast_paths();
		for (const String &c : casts) {
			Ref<DialogueResource> cast = _load_file(p_res, c);
			if (cast.is_valid()) {
				decl = cast->find_speaker(p_id);
				if (decl) {
					break;
				}
			}
		}
	}
	if (decl) {
		info["name"] = decl->display;
		for (int i = 0; i < decl->props.size(); i++) {
			info[decl->props[i].key] = decl->props[i].value;
		}
	}
	return info;
}

void DialogueRunner::_present_line(const Ref<DialogueResource> &p_res, const Stmt *p_stmt, bool p_replay) {
	current_res = p_res;
	current_stmt = p_stmt;
	current_node = _current_node_name();
	presented.clear();
	choices_array.clear();
	line.clear();
	const Dictionary info = _speaker_info(p_res, p_stmt->speaker);
	const String mood = p_stmt->mood.is_empty() ? p_stmt->get_tag("mood") : p_stmt->mood;
	bool translated = false;
	const String text = _interpolate(_localise(p_stmt->get_tag("id"), p_stmt->text, &translated), p_res, p_stmt);
	String name = info.get("name", "");
	if (name.is_empty()) {
		name = p_stmt->speaker.capitalize();
	}
	if (use_translations && !p_stmt->speaker.is_empty()) {
		name = DialogueLocalisation::translate("speaker." + p_stmt->speaker, name);
	}
	String portrait = info.get("portrait", "");
	if (!mood.is_empty() && info.has("portrait_" + mood)) {
		portrait = info["portrait_" + mood];
	}
	Dictionary tags;
	for (int i = 0; i < p_stmt->tags.size(); i++) {
		tags[p_stmt->tags[i].key] = p_stmt->tags[i].value;
	}
	last_line_id = p_stmt->get_tag("id");
	if (observer) {
		observer->on_line(p_res, p_stmt);
	}
	line["id"] = p_stmt->get_tag("id");
	line["speaker"] = p_stmt->speaker;
	line["speaker_name"] = name;
	line["text"] = text;
	line["plain"] = bbcode_to_plain(text);
	line["html"] = bbcode_to_html(text);
	line["translated"] = translated;
	line["mood"] = mood;
	line["portrait"] = portrait;
	line["color"] = info.get("color", "");
	line["voice"] = info.get("voice", "");
	// The speaker's other properties (`side:left sprite:res://a.png sprite_afraid:...`) ride along, for a template that draws more than a portrait.
	for (const KeyValue<Variant, Variant> &kv : info) {
		if (kv.key != "name" && !line.has(kv.key)) {
			line[kv.key] = kv.value;
		}
	}
	line["tags"] = tags;
	line["notes"] = p_stmt->notes;
	line["file"] = _key(p_res);
	line["line"] = p_stmt->line;
	line["node"] = current_node;
	if (!p_replay && p_stmt->once) {
		memory[_stmt_key(p_res, p_stmt) + "#once"] = true;
	}
}

bool DialogueRunner::_present_choices(const Ref<DialogueResource> &p_res, const Stmt *p_group) {
	Vector<Presented> normal;
	Vector<Presented> fallbacks;
	const Stmt::Block &block = p_group->blocks[0];
	for (uint32_t i = 0; i < block.size(); i++) {
		const Stmt *c = block[i];
		if (c->type != ST_CHOICE) {
			continue;
		}
		if (c->once && bool(memory.get(_stmt_key(p_res, c) + "#once", false))) {
			continue;
		}
		Presented p;
		p.stmt = c;
		const bool cond_ok = c->cond.is_empty() || _condition(c->cond, p_res, c);
		if (!cond_ok) {
			if (!c->locked) {
				continue;
			}
			p.enabled = false;
			p.reason = c->locked_reason;
		} else if (c->locked && c->cond.is_empty()) {
			p.enabled = false;
			p.reason = c->locked_reason;
		}
		(c->fallback ? fallbacks : normal).push_back(p);
	}
	bool any_enabled = false;
	for (const Presented &p : normal) {
		any_enabled = any_enabled || p.enabled;
	}
	Vector<Presented> list = normal;
	if (!any_enabled) {
		list.append_array(fallbacks);
	}
	bool have_enabled = false;
	for (const Presented &p : list) {
		have_enabled = have_enabled || p.enabled;
	}
	if (!have_enabled) {
		if (observer) {
			observer->on_choices_none(p_res, p_group);
		}
		return false; // Nothing the player could pick: the group is skipped rather than shown as a dead end.
	}
	if (observer) {
		for (const Presented &p : list) {
			observer->on_choice_shown(p_res, p.stmt, p.enabled);
		}
	}
	choices_shown_usec = OS::get_singleton()->get_ticks_usec();
	current_res = p_res;
	current_stmt = p_group;
	current_node = _current_node_name();
	presented = list;
	choices_array.clear();
	for (int i = 0; i < list.size(); i++) {
		const Stmt *c = list[i].stmt;
		Dictionary d;
		bool translated = false;
		const String text = _interpolate(_localise(c->get_tag("id"), c->text, &translated), p_res, c);
		Dictionary tags;
		for (int t = 0; t < c->tags.size(); t++) {
			tags[c->tags[t].key] = c->tags[t].value;
		}
		d["index"] = i;
		d["id"] = c->get_tag("id");
		d["text"] = text;
		d["plain"] = bbcode_to_plain(text);
		d["html"] = bbcode_to_html(text);
		d["enabled"] = list[i].enabled;
		d["available"] = list[i].enabled;
		d["locked"] = !list[i].enabled;
		d["reason"] = list[i].reason.is_empty() ? list[i].reason : _localise(c->get_tag("id").is_empty() ? String() : c->get_tag("id") + ".locked", list[i].reason);
		d["translated"] = translated;
		d["fallback"] = c->fallback;
		d["tags"] = tags;
		d["line"] = c->line;
		choices_array.push_back(d);
	}
	return true;
}

PackedStringArray DialogueRunner::_failed_parts(const String &p_expr, const Ref<DialogueResource> &p_res, const Stmt *p_where) {
	PackedStringArray failed;
	const Vector<String> parts = split_conditions(p_expr);
	quiet_depth++;
	for (const String &part : parts) {
		Variant v;
		if (!_eval(part, v, p_res, p_where)) {
			failed.push_back(part + " (could not be worked out)");
		} else if (!v.booleanize()) {
			failed.push_back(part);
		}
	}
	quiet_depth--;
	if (failed.is_empty() && !parts.is_empty()) {
		failed.push_back(p_expr);
	}
	return failed;
}

double DialogueRunner::get_pool_wait(const Ref<DialogueResource> &p_res, const Stmt *p_pool, const String &p_actor) const {
	double wait = 0.0;
	if (p_pool->cooldown > 0.0) {
		const String k = _key(p_res) + "#cooldown#" + p_pool->name;
		if (memory.has(k)) {
			wait = MAX(wait, p_pool->cooldown - (clock - double(memory[k])));
		}
	}
	if (p_pool->actor_cooldown > 0.0 && !p_actor.is_empty()) {
		const String k = _key(p_res) + "#acd#" + p_pool->name + "#" + p_actor;
		if (memory.has(k)) {
			wait = MAX(wait, p_pool->actor_cooldown - (clock - double(memory[k])));
		}
	}
	return MAX(wait, 0.0);
}

void DialogueRunner::weigh_pool(const Ref<DialogueResource> &p_res, const Stmt *p_pool, const String &p_speaker, const String &p_actor, PoolStatus &r_status, LocalVector<BarkCandidate> &r_candidates) {
	r_status.res = p_res;
	r_status.pool = p_pool;
	r_status.verdict = "ok";
	r_status.detail = String();
	r_status.wait = 0.0;
	if (!p_pool->expr.is_empty() && !_condition(p_pool->expr, p_res, p_pool)) {
		r_status.verdict = "when";
		r_status.detail = "its `when` is false: " + p_pool->expr;
		const PackedStringArray f = _failed_parts(p_pool->expr, p_res, p_pool);
		if (!f.is_empty()) {
			r_status.detail = "its `when` is false: " + String(", ").join(f);
		}
	} else {
		const double shared = p_pool->cooldown > 0.0 ? get_pool_wait(p_res, p_pool, String()) : 0.0;
		const double per_actor = (p_pool->actor_cooldown > 0.0 && !p_actor.is_empty()) ? get_pool_wait(p_res, p_pool, p_actor) : 0.0;
		if (shared > 0.0) {
			r_status.verdict = "cooldown";
			r_status.wait = shared;
			r_status.detail = vformat("the pool is cooling down (%.1f s left of %s)", shared, format_duration(p_pool->cooldown));
		} else if (per_actor > 0.0) {
			r_status.verdict = "actor_cooldown";
			r_status.wait = per_actor;
			r_status.detail = vformat("%s used this pool a moment ago (%.1f s left of %s)", p_actor, per_actor, format_duration(p_pool->actor_cooldown));
		}
	}
	if (p_pool->blocks.is_empty()) {
		return;
	}
	const Stmt::Block &block = p_pool->blocks[0];
	for (uint32_t i = 0; i < block.size(); i++) {
		const Stmt *l = block[i];
		if (l->type != ST_LINE) {
			continue;
		}
		const String k = _stmt_key(p_res, l);
		BarkCandidate c;
		c.res = p_res;
		c.pool = p_pool;
		c.stmt = l;
		c.said = int(memory.get(k + "#said", -1));
		c.priority = l->has_priority ? l->priority : (p_pool->has_priority ? p_pool->priority : 0);
		c.weight = l->weight;
		c.interrupt = l->interrupt || p_pool->interrupt;
		c.hold = l->hold || p_pool->hold;
		c.specificity = (l->once ? 1 : 0);
		if (!l->cond.is_empty()) {
			c.specificity += MAX(split_conditions(l->cond).size(), 1);
		}
		if (r_status.verdict != "ok") {
			c.verdict = "pool";
			r_candidates.push_back(c);
			continue;
		}
		if (!p_speaker.is_empty() && l->speaker != p_speaker) {
			c.verdict = "speaker";
		} else if (l->once && bool(memory.get(k + "#once", false))) {
			c.verdict = "once";
		} else if (l->cooldown > 0.0 && memory.has(k + "#cd") && clock - double(memory[k + "#cd"]) < l->cooldown) {
			c.verdict = "cooldown";
			c.wait = l->cooldown - (clock - double(memory[k + "#cd"]));
		} else if (l->actor_cooldown > 0.0 && !p_actor.is_empty() && memory.has(k + "#acd#" + p_actor) && clock - double(memory[k + "#acd#" + p_actor]) < l->actor_cooldown) {
			c.verdict = "actor_cooldown";
			c.wait = l->actor_cooldown - (clock - double(memory[k + "#acd#" + p_actor]));
		} else if (!l->cond.is_empty() && !_condition(l->cond, p_res, l)) {
			c.verdict = "condition";
			c.failed = _failed_parts(l->cond, p_res, l);
		}
		r_candidates.push_back(c);
	}
}

int DialogueRunner::select_candidate(LocalVector<BarkCandidate> &r_candidates) {
	LocalVector<int> viable;
	for (uint32_t i = 0; i < r_candidates.size(); i++) {
		if (r_candidates[i].verdict == "ok") {
			viable.push_back(i);
		}
	}
	if (viable.is_empty()) {
		return -1;
	}
	// Not the line just said, when there is another to say.
	if (viable.size() > 1) {
		int newest = -1;
		for (uint32_t i = 0; i < viable.size(); i++) {
			const BarkCandidate &c = r_candidates[viable[i]];
			if (c.said >= 0 && (newest < 0 || c.said > r_candidates[viable[newest]].said)) {
				newest = i;
			}
		}
		if (newest >= 0 && r_candidates[viable[newest]].said == said_counter) {
			r_candidates[viable[newest]].verdict = "just_said";
			viable.remove_at(newest);
		}
	}
	int best_priority = INT32_MIN;
	for (int v : viable) {
		best_priority = MAX(best_priority, r_candidates[v].priority);
	}
	int best_specificity = -1;
	for (int v : viable) {
		if (r_candidates[v].priority == best_priority) {
			best_specificity = MAX(best_specificity, r_candidates[v].specificity);
		}
	}
	int oldest = INT32_MAX;
	for (int v : viable) {
		if (r_candidates[v].priority == best_priority && r_candidates[v].specificity == best_specificity) {
			oldest = MIN(oldest, r_candidates[v].said);
		}
	}
	LocalVector<int> tied;
	double total = 0.0;
	for (int v : viable) {
		const BarkCandidate &c = r_candidates[v];
		if (c.priority == best_priority && c.specificity == best_specificity && c.said == oldest) {
			tied.push_back(v);
			total += c.weight;
		}
	}
	double roll = rng->randf() * total;
	for (int v : tied) {
		roll -= r_candidates[v].weight;
		if (roll < 0.0) {
			return v;
		}
	}
	return tied[tied.size() - 1];
}

Dictionary DialogueRunner::say_candidate(const BarkCandidate &p_candidate, const String &p_actor) {
	const Ref<DialogueResource> &res = p_candidate.res;
	const Stmt *l = p_candidate.stmt;
	const Stmt *pool = p_candidate.pool;
	const String k = _stmt_key(res, l);
	said_counter++;
	memory[k + "#said"] = said_counter;
	if (l->cooldown > 0.0) {
		memory[k + "#cd"] = clock;
	}
	const String visits = _key(res) + "#node#" + pool->name;
	memory[visits] = int(memory.get(visits, 0)) + 1;
	if (l->actor_cooldown > 0.0 && !p_actor.is_empty()) {
		memory[k + "#acd#" + p_actor] = clock;
	}
	if (pool->cooldown > 0.0) {
		memory[_key(res) + "#cooldown#" + pool->name] = clock;
	}
	if (pool->actor_cooldown > 0.0 && !p_actor.is_empty()) {
		memory[_key(res) + "#acd#" + pool->name + "#" + p_actor] = clock;
	}
	_present_line(res, l);
	Dictionary d = line.duplicate();
	d["pool"] = pool->name;
	d["priority"] = p_candidate.priority;
	d["hold"] = p_candidate.hold;
	d["interrupt"] = p_candidate.interrupt;
	return d;
}

const Stmt *DialogueRunner::_pick_pool_line(const Ref<DialogueResource> &p_res, const Stmt *p_pool) {
	PoolStatus status;
	LocalVector<BarkCandidate> cands;
	weigh_pool(p_res, p_pool, String(), String(), status, cands);
	const int at = select_candidate(cands);
	if (at < 0) {
		return nullptr;
	}
	const Stmt *picked = cands[at].stmt;
	const String k = _stmt_key(p_res, picked);
	said_counter++;
	memory[k + "#said"] = said_counter;
	if (picked->cooldown > 0.0) {
		memory[k + "#cd"] = clock;
	}
	if (p_pool->cooldown > 0.0) {
		memory[_key(p_res) + "#cooldown#" + p_pool->name] = clock;
	}
	return picked;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Running

Error DialogueRunner::_enter(const Ref<DialogueResource> &p_res, const String &p_name, bool p_call, bool p_jump) {
	const Vector<Stmt *> entries = p_res->get_entries(p_name);
	if (entries.is_empty()) {
		return ERR_DOES_NOT_EXIST;
	}
	const Stmt *chosen = nullptr;
	for (const Stmt *e : entries) {
		if (e->expr.is_empty() || _condition(e->expr, p_res, e)) {
			chosen = e;
			break;
		}
	}
	if (!chosen) {
		return ERR_UNAVAILABLE;
	}
	if (chosen->type == ST_POOL && chosen->cooldown > 0.0) {
		const String k = _key(p_res) + "#cooldown#" + chosen->name;
		if (memory.has(k) && clock - double(memory[k]) < chosen->cooldown) {
			return ERR_UNAVAILABLE;
		}
	}
	bool call = p_call;
	if (p_jump) {
		// A jump replaces the node it is in, but stays inside a call: the end of the new node still returns.
		while (!frames.is_empty()) {
			const Frame f = frames[frames.size() - 1];
			frames.resize(frames.size() - 1);
			if (f.root) {
				call = f.call;
				break;
			}
		}
	}
	const String vk = _key(p_res) + "#node#" + p_name;
	memory[vk] = int(memory.get(vk, 0)) + 1;
	if (observer) {
		observer->on_enter(p_res, chosen);
	}
	Frame f;
	f.res = p_res;
	f.owner = chosen;
	f.block = 0;
	f.pc = 0;
	f.root = true;
	f.call = call;
	f.node = p_name;
	frames.push_back(f);
	return OK;
}

Error DialogueRunner::_jump(const Ref<DialogueResource> &p_from, const String &p_target, bool p_call, bool &r_ended) {
	r_ended = false;
	if (!p_call && p_target.strip_edges() == "END") {
		r_ended = true;
		finish_reason = "end";
		return OK;
	}
	Ref<DialogueResource> res;
	String node;
	if (!_resolve_target(p_from, p_target, res, node)) {
		_report(vformat("`%s`: that file was not found.", p_target), p_from, nullptr);
		r_ended = !p_call;
		if (r_ended) {
			finish_reason = "error";
		}
		return ERR_FILE_NOT_FOUND;
	}
	const Error err = _enter(res, node, p_call, !p_call);
	if (err == ERR_DOES_NOT_EXIST) {
		_report(vformat("There is no node or pool called `%s`.", p_target), p_from, nullptr);
		r_ended = !p_call;
		if (r_ended) {
			finish_reason = "error";
		}
	} else if (err == ERR_UNAVAILABLE) {
		r_ended = !p_call;
		if (r_ended) {
			finish_reason = "unavailable";
		}
	}
	return err;
}

void DialogueRunner::_run() {
	if (running || state != STATE_RUNNING) {
		return;
	}
	running = true;
	const uint64_t gen = generation;
	Pending pending = PENDING_NONE;
	int steps = 0;
	while (true) {
		if (gen != generation) {
			running = false;
			return;
		}
		if (++steps > 200000) {
			_report("This conversation ran for 200,000 steps without stopping to show anything. Is there a jump loop?", main_res, nullptr);
			finish_reason = "error";
			pending = PENDING_FINISH;
			break;
		}
		if (frames.is_empty()) {
			if (finish_reason.is_empty()) {
				finish_reason = "end";
			}
			pending = PENDING_FINISH;
			break;
		}
		const int fi = frames.size() - 1;
		const Frame f = frames[fi];
		const Stmt::Block &block = f.owner->blocks[f.block];
		if (f.owner->type == ST_POOL && f.pc == 0) {
			frames.write[fi].pc = MAX(1, (int)block.size());
			const Stmt *picked = _pick_pool_line(f.res, f.owner);
			if (!picked) {
				if (frames.size() == 1) {
					finish_reason = "no_line";
					if (observer) {
						observer->on_dead_end(f.res, f.owner, "no_line");
					}
				}
				continue;
			}
			_present_line(f.res, picked);
			state = STATE_LINE;
			pending = PENDING_LINE;
			break;
		}
		if (f.pc >= (int)block.size()) {
			frames.resize(fi);
			continue;
		}
		const Stmt *s = block[f.pc];
		frames.write[fi].pc++;
		bool paused = false;
		switch (s->type) {
			case ST_LINE: {
				if (!s->cond.is_empty() && !_condition(s->cond, f.res, s)) {
					break;
				}
				if (s->once && bool(memory.get(_stmt_key(f.res, s) + "#once", false))) {
					break;
				}
				_present_line(f.res, s);
				state = STATE_LINE;
				pending = PENDING_LINE;
				paused = true;
			} break;
			case ST_CHOICES: {
				if (_present_choices(f.res, s)) {
					state = STATE_CHOICES;
					pending = PENDING_CHOICES;
					paused = true;
				}
			} break;
			case ST_IF: {
				const bool yes = _condition(s->expr, f.res, s);
				const int b = yes ? 0 : 1;
				if (b < (int)s->blocks.size()) {
					Frame nf;
					nf.res = f.res;
					nf.owner = s;
					nf.block = b;
					frames.push_back(nf);
				}
			} break;
			case ST_SET: {
				_assign(s, f.res);
			} break;
			case ST_DO: {
				if (observer && observer->on_do(f.res, s)) {
					break;
				}
				Variant result;
				if (_eval(s->expr, result, f.res, s)) {
					wait_token++;
					_start_waiting(result);
					if (wait_holder.get_type() != Variant::NIL) {
						state = STATE_WAITING;
						pending = PENDING_WAIT;
						paused = true;
					}
				}
			} break;
			case ST_CUE: {
				Array args;
				for (int i = 0; i < s->args.size(); i++) {
					args.push_back(s->args[i]);
				}
				emit_signal(SNAME("cue"), s->name, args);
				if (gen != generation || state != STATE_RUNNING) {
					running = false;
					return;
				}
			} break;
			case ST_JUMP:
			case ST_CALL: {
				bool ended = false;
				const Error jumped = _jump(f.res, s->target, s->type == ST_CALL, ended);
				if (observer && jumped == ERR_UNAVAILABLE && s->type == ST_JUMP) {
					observer->on_dead_end(f.res, s, "unavailable");
				}
				if (ended) {
					frames.clear();
					pending = PENDING_FINISH;
					paused = true;
				}
			} break;
			default:
				break; // comments, speakers and `use` lines do nothing when reached.
		}
		if (paused) {
			break;
		}
	}
	running = false;
	switch (pending) {
		case PENDING_LINE: {
			_start_voice();
			_changed();
			emit_signal(SNAME("line_started"), line);
		} break;
		case PENDING_CHOICES: {
			_changed();
			emit_signal(SNAME("choices_presented"), choices_array);
		} break;
		case PENDING_WAIT: {
			_changed();
		} break;
		case PENDING_FINISH: {
			_finish(finish_reason.is_empty() ? String("end") : finish_reason);
		} break;
		default:
			break;
	}
}

int DialogueRunner::_signal_arg_count(Object *p_object, const StringName &p_signal) {
	List<MethodInfo> signals;
	p_object->get_signal_list(&signals);
	for (const MethodInfo &mi : signals) {
		if (mi.name == p_signal) {
			return mi.arguments.size();
		}
	}
	return 0;
}

void DialogueRunner::_start_waiting(const Variant &p_result) {
	wait_holder = Variant();
	Object *o = nullptr;
	StringName sig;
	if (p_result.get_type() == Variant::SIGNAL) {
		const Signal s = p_result;
		o = s.get_object();
		sig = s.get_name();
	} else if (p_result.get_type() == Variant::OBJECT) {
		o = p_result;
		if (o && o->has_signal(SNAME("completed"))) {
			sig = SNAME("completed"); // A GDScript coroutine that has not finished: `do wait_for_door()`.
		} else {
			o = nullptr;
		}
	}
	if (!o || sig == StringName()) {
		return;
	}
	Callable cb = callable_mp(this, &DialogueRunner::_on_wait_done).bind((uint64_t)wait_token);
	const int argc = _signal_arg_count(o, sig);
	if (argc > 0) {
		cb = cb.unbind(argc);
	}
	if (o->connect(sig, cb, CONNECT_ONE_SHOT) != OK) {
		return;
	}
	wait_holder = p_result;
}

void DialogueRunner::_on_wait_done(uint64_t p_token) {
	if (p_token != wait_token || state != STATE_WAITING) {
		return;
	}
	wait_holder = Variant();
	state = STATE_RUNNING;
	_run();
}

void DialogueRunner::_clear_presentation() {
	line.clear();
	presented.clear();
	choices_array.clear();
	current_stmt = nullptr;
	current_node = String();
	wait_holder = Variant();
}

void DialogueRunner::_changed() {
	emit_signal(SNAME("changed"));
}

void DialogueRunner::_finish(const String &p_reason) {
	if (state == STATE_IDLE) {
		return;
	}
	state = STATE_IDLE;
	stop_voice();
	voice_stream.unref();
	last_reason = p_reason;
	finish_reason = String();
	frames.clear();
	wait_token++;
	_clear_presentation();
	_changed();
	emit_signal(SNAME("finished"), p_reason);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The public side

Error DialogueRunner::start(const Ref<DialogueResource> &p_resource, const String &p_node, const Variant &p_context) {
	ERR_FAIL_COND_V_MSG(p_resource.is_null(), ERR_INVALID_PARAMETER, "DialogueRunner.start(): the resource is null.");
	if (state != STATE_IDLE) {
		stop();
	}
	if (p_resource->has_errors()) {
		_report("This file has syntax errors, so it cannot be played. Its problems list says where.", p_resource, nullptr);
		return ERR_PARSE_ERROR;
	}
	generation++;
	frames.clear();
	_clear_presentation();
	finish_reason = String();
	if (p_context.get_type() != Variant::NIL) {
		context = p_context;
	}
	main_res = p_resource;
	current_res = p_resource;
	Ref<DialogueResource> target;
	String node;
	if (!_resolve_target(p_resource, p_node, target, node)) {
		_report(vformat("`%s`: that file was not found.", p_node), p_resource, nullptr);
		return ERR_FILE_NOT_FOUND;
	}
	conversation_file = _key(target);
	conversation_node = node;
	choices_made_count = 0;
	last_line_id = String();
	state = STATE_RUNNING;
	const Error err = _enter(target, node, false, false);
	if (err != OK) {
		state = STATE_IDLE;
		if (err == ERR_DOES_NOT_EXIST) {
			_report(vformat("There is no node or pool called `%s`.", p_node), p_resource, nullptr);
		}
		return err;
	}
	const uint64_t gen = generation;
	emit_signal(SNAME("started"), _key(target), node);
	if (gen != generation || state != STATE_RUNNING) {
		return OK;
	}
	_run();
	return OK;
}

void DialogueRunner::stop() {
	if (state == STATE_IDLE) {
		return;
	}
	generation++;
	_finish("stopped");
}

void DialogueRunner::advance() {
	if (state != STATE_LINE) {
		return;
	}
	if (voice_cut_on_advance) {
		stop_voice();
	}
	state = STATE_RUNNING;
	_run();
}

bool DialogueRunner::choose(int p_index) {
	if (state != STATE_CHOICES || p_index < 0 || p_index >= presented.size() || !presented[p_index].enabled) {
		return false;
	}
	const Stmt *c = presented[p_index].stmt;
	const Ref<DialogueResource> res = current_res;
	const Dictionary chosen = choices_array[p_index];
	Dictionary analytics;
	if (has_connections(SNAME("choice_analytics"))) {
		analytics = _analytics_event(p_index);
	}
	if (observer) {
		observer->on_choice_taken(res, c);
	}
	choices_made_count++;
	if (c->once) {
		memory[_stmt_key(res, c) + "#once"] = true;
	}
	const String ck = _stmt_key(res, c) + "#chosen";
	memory[ck] = int(memory.get(ck, 0)) + 1;
	if (c->braced && c->blocks.size() > 0 && c->blocks[0].size() > 0) {
		Frame f;
		f.res = res;
		f.owner = c;
		f.block = 0;
		f.pc = 0;
		frames.push_back(f);
	}
	presented.clear();
	choices_array.clear();
	state = STATE_RUNNING;
	if (voice_cut_on_advance) {
		stop_voice();
	}
	const uint64_t gen = generation;
	emit_signal(SNAME("choice_made"), chosen);
	if (gen == generation && !analytics.is_empty()) {
		emit_signal(SNAME("choice_analytics"), analytics);
	}
	if (gen != generation || state != STATE_RUNNING) {
		return true;
	}
	_run();
	return true;
}

void DialogueRunner::set_variables(const Dictionary &p_variables) {
	variables = p_variables.duplicate();
}

void DialogueRunner::set_variable(const String &p_name, const Variant &p_value) {
	variables[p_name] = p_value;
}

void DialogueRunner::reset_memory() {
	memory.clear();
	said_counter = 0;
}

void DialogueRunner::set_context(const Variant &p_context) {
	context = p_context;
}

int DialogueRunner::get_visit_count(const String &p_node, const Ref<DialogueResource> &p_resource) const {
	Ref<DialogueResource> res = p_resource.is_valid() ? p_resource : main_res;
	return int(memory.get(_key(res) + "#node#" + p_node, 0));
}

void DialogueRunner::set_seed(int64_t p_seed) {
	rng->set_seed(p_seed);
}

void DialogueRunner::tick(double p_delta) {
	clock += p_delta;
}

Dictionary DialogueRunner::_analytics_event(int p_index) {
	const Stmt *c = presented[p_index].stmt;
	const Dictionary shown = choices_array[p_index];
	Dictionary e;
	e["conversation"] = conversation_file;
	e["start_node"] = conversation_node;
	e["file"] = _key(current_res);
	e["node"] = current_node;
	e["line"] = c->line;
	e["line_id"] = last_line_id;
	e["choice_index"] = p_index;
	e["choice_id"] = c->get_tag("id");
	e["choice_text"] = shown.get("plain", "");
	e["sequence"] = choices_made_count;
	Array options;
	int locked = 0;
	for (int i = 0; i < presented.size(); i++) {
		Dictionary o;
		o["index"] = i;
		o["id"] = presented[i].stmt->get_tag("id");
		o["locked"] = !presented[i].enabled;
		if (!presented[i].enabled) {
			locked++;
		}
		options.push_back(o);
	}
	e["options"] = options;
	e["options_shown"] = presented.size();
	e["options_locked"] = locked;
	e["time_to_choose"] = double(OS::get_singleton()->get_ticks_usec() - choices_shown_usec) / 1000000.0;
	Dictionary vars;
	for (const String &raw : analytics_variables) {
		const String name = raw.strip_edges();
		Variant v;
		if (name.is_empty() || !_eval(name, v, current_res, c)) {
			continue;
		}
		switch (v.get_type()) {
			case Variant::OBJECT:
			case Variant::CALLABLE:
			case Variant::SIGNAL:
			case Variant::RID:
				break; // plain data only
			case Variant::DICTIONARY:
				vars[name] = Dictionary(v).duplicate(true);
				break;
			case Variant::ARRAY:
				vars[name] = Array(v).duplicate(true);
				break;
			default:
				vars[name] = v;
				break;
		}
	}
	e["variables"] = vars;
	return e;
}

Dictionary DialogueRunner::get_save_state() const {
	Dictionary d;
	d["version"] = 1;
	d["active"] = state != STATE_IDLE;
	d["variables"] = variables.duplicate(true);
	d["memory"] = memory.duplicate(true);
	d["said_counter"] = said_counter;
	d["clock"] = clock;
	if (state == STATE_IDLE) {
		return d;
	}
	Array fr;
	for (int i = 0; i < frames.size(); i++) {
		Dictionary f;
		f["file"] = _key(frames[i].res);
		f["owner"] = frames[i].owner->id;
		f["block"] = frames[i].block;
		f["pc"] = frames[i].pc;
		f["root"] = frames[i].root;
		f["call"] = frames[i].call;
		f["node"] = frames[i].node;
		fr.push_back(f);
	}
	d["frames"] = fr;
	d["main"] = _key(main_res);
	if ((state == STATE_LINE || state == STATE_CHOICES) && current_stmt) {
		d["kind"] = state == STATE_LINE ? "line" : "choices";
		d["current"] = current_stmt->id;
		d["current_file"] = _key(current_res);
	} else {
		d["kind"] = "running";
	}
	return d;
}

Error DialogueRunner::set_save_state(const Dictionary &p_state, const Ref<DialogueResource> &p_resource, const Variant &p_context) {
	if (state != STATE_IDLE) {
		stop();
	}
	generation++;
	frames.clear();
	_clear_presentation();
	if (p_context.get_type() != Variant::NIL) {
		context = p_context;
	}
	variables = Dictionary(p_state.get("variables", Dictionary())).duplicate(true);
	memory = Dictionary(p_state.get("memory", Dictionary())).duplicate(true);
	said_counter = p_state.get("said_counter", 0);
	clock = p_state.get("clock", 0.0);
	if (!bool(p_state.get("active", false))) {
		return OK;
	}
	// A save is only good for the file it was made from: a file passed with a different path is not it, even if the saved numbers happen to fit.
	const String saved_main = p_state.get("main", "");
	ERR_FAIL_COND_V_MSG(p_resource.is_valid() && !saved_main.is_empty() && p_resource->get_path() != saved_main, ERR_INVALID_DATA,
			vformat("DialogueRunner.set_save_state(): the save was made from '%s', not from the file passed ('%s').", saved_main, p_resource->get_path()));
	main_res = _resource_for_key(saved_main, p_resource);
	ERR_FAIL_COND_V_MSG(main_res.is_null(), ERR_FILE_NOT_FOUND, "DialogueRunner.set_save_state(): the conversation's file could not be found. Pass the resource it was started with.");
	const Array fr = p_state.get("frames", Array());
	for (int i = 0; i < fr.size(); i++) {
		const Dictionary f = fr[i];
		Frame nf;
		nf.res = _resource_for_key(String(f.get("file", "")), main_res);
		ERR_FAIL_COND_V(nf.res.is_null(), ERR_FILE_NOT_FOUND);
		nf.owner = nf.res->get_tree().get(int(f.get("owner", 0)));
		ERR_FAIL_NULL_V_MSG(nf.owner, ERR_INVALID_DATA, "DialogueRunner.set_save_state(): the saved place is not in the file any more. The file changed after the save.");
		nf.block = f.get("block", 0);
		ERR_FAIL_COND_V(nf.block < 0 || nf.block >= (int)nf.owner->blocks.size(), ERR_INVALID_DATA);
		nf.pc = f.get("pc", 0);
		nf.root = f.get("root", false);
		nf.call = f.get("call", false);
		nf.node = f.get("node", "");
		frames.push_back(nf);
	}
	state = STATE_RUNNING;
	const String kind = p_state.get("kind", "running");
	if (kind == "line" || kind == "choices") {
		Ref<DialogueResource> res = _resource_for_key(String(p_state.get("current_file", "")), main_res);
		ERR_FAIL_COND_V(res.is_null(), ERR_FILE_NOT_FOUND);
		const Stmt *cur = res->get_tree().get(int(p_state.get("current", 0)));
		ERR_FAIL_NULL_V(cur, ERR_INVALID_DATA);
		if (kind == "line") {
			_present_line(res, cur, true);
			state = STATE_LINE;
			_changed();
			emit_signal(SNAME("line_started"), line);
			return OK;
		}
		if (_present_choices(res, cur)) {
			state = STATE_CHOICES;
			_changed();
			emit_signal(SNAME("choices_presented"), choices_array);
			return OK;
		}
	}
	_run();
	return OK;
}

String DialogueRunner::_localise(const String &p_id, const String &p_text, bool *r_translated) const {
	String out = p_text;
	bool found = false;
	if (use_translations && !p_id.is_empty()) {
		out = DialogueLocalisation::translate(p_id, p_text, String(), &found);
	}
	if (r_translated) {
		*r_translated = found;
	}
	if (pseudo_mode != DialogueLocalisation::PSEUDO_OFF) {
		out = DialogueLocalisation::pseudo_localise(out, pseudo_mode);
	}
	return out;
}

void DialogueRunner::_start_voice() {
	stop_voice();
	voice_stream.unref();
	voice_line_id = line.get("id", "");
	const uint64_t serial = ++voice_serial;
	if (voice_bank.is_null() || voice_line_id.is_empty()) {
		return;
	}
	const String id = voice_line_id;
	const Ref<AudioStream> stream = voice_bank->get_stream(id, voice_locale);
	if (stream.is_null()) {
		emit_signal(SNAME("voice_missing"), id); // no audio is not an error: the line shows as text
		return;
	}
	voice_stream = stream;
	emit_signal(SNAME("voice_started"), id, stream);
	if (serial != voice_serial || !voice_auto_play || !is_inside_tree()) {
		return; // a listener moved on from the line, or the game plays the audio itself
	}
	if (voice_from_actors && DialogueBarks::get_singleton()) {
		// The speaker's actor plays it from its voice anchor, so the voice comes from the character in the world.
		const Array actors = DialogueBarks::get_singleton()->get_actors(String(line.get("speaker", "")));
		for (int i = 0; i < actors.size(); i++) {
			DialogueActor *actor = Object::cast_to<DialogueActor>(actors[i]);
			if (actor && actor->play_voice(id, stream, voice_bus)) {
				voice_actor = actor->get_instance_id();
				actor->connect(SNAME("voice_finished"), callable_mp(this, &DialogueRunner::_on_actor_voice_finished), CONNECT_ONE_SHOT);
				return;
			}
		}
	}
	if (!voice_player) {
		voice_player = memnew(AudioStreamPlayer);
		voice_player->connect(SNAME("finished"), callable_mp(this, &DialogueRunner::_on_voice_finished));
		add_child(voice_player, false, INTERNAL_MODE_BACK);
	}
	voice_player->set_bus(voice_bus);
	voice_player->set_stream(stream);
	voice_player->play();
}

void DialogueRunner::_on_voice_finished() {
	emit_signal(SNAME("voice_finished"), voice_line_id);
}

void DialogueRunner::set_mouth_state(const String &p_shape, float p_open) {
	mouth_open = p_open;
	if (p_shape != mouth_shape) {
		mouth_shape = p_shape;
		_changed();
	}
}

void DialogueRunner::_on_actor_voice_finished(const String &p_line_id) {
	voice_actor = ObjectID();
	emit_signal(SNAME("voice_finished"), p_line_id);
}

bool DialogueRunner::is_voice_playing() const {
	const DialogueActor *actor = Object::cast_to<DialogueActor>(ObjectDB::get_instance(voice_actor));
	if (actor && actor->is_voice_playing()) {
		return true;
	}
	return voice_player && voice_player->is_playing();
}

void DialogueRunner::stop_voice() {
	DialogueActor *actor = Object::cast_to<DialogueActor>(ObjectDB::get_instance(voice_actor));
	if (actor) {
		actor->disconnect(SNAME("voice_finished"), callable_mp(this, &DialogueRunner::_on_actor_voice_finished));
		actor->stop_voice();
		voice_actor = ObjectID();
	}
	if (voice_player && voice_player->is_playing()) {
		voice_player->stop();
	}
}

void DialogueRunner::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			clock += get_process_delta_time();
		} break;
	}
}

void DialogueRunner::_bind_methods() {
	ClassDB::bind_method(D_METHOD("start", "resource", "node", "context"), &DialogueRunner::start, DEFVAL("start"), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("stop"), &DialogueRunner::stop);
	ClassDB::bind_method(D_METHOD("advance"), &DialogueRunner::advance);
	ClassDB::bind_method(D_METHOD("choose", "index"), &DialogueRunner::choose);
	ClassDB::bind_method(D_METHOD("is_active"), &DialogueRunner::is_active);
	ClassDB::bind_method(D_METHOD("get_state_id"), &DialogueRunner::get_state_id);

	ClassDB::bind_method(D_METHOD("get_speaker"), &DialogueRunner::get_speaker);
	ClassDB::bind_method(D_METHOD("get_speaker_id"), &DialogueRunner::get_speaker_id);
	ClassDB::bind_method(D_METHOD("get_text"), &DialogueRunner::get_text);
	ClassDB::bind_method(D_METHOD("get_html"), &DialogueRunner::get_html);
	ClassDB::bind_method(D_METHOD("get_plain"), &DialogueRunner::get_plain);
	ClassDB::bind_method(D_METHOD("get_mood"), &DialogueRunner::get_mood);
	ClassDB::bind_method(D_METHOD("get_portrait"), &DialogueRunner::get_portrait);
	ClassDB::bind_method(D_METHOD("get_color"), &DialogueRunner::get_color);
	ClassDB::bind_method(D_METHOD("get_voice"), &DialogueRunner::get_voice);
	ClassDB::bind_method(D_METHOD("get_line_id"), &DialogueRunner::get_line_id);
	ClassDB::bind_method(D_METHOD("get_tags"), &DialogueRunner::get_tags);
	ClassDB::bind_method(D_METHOD("get_line"), &DialogueRunner::get_line);
	ClassDB::bind_method(D_METHOD("get_choices"), &DialogueRunner::get_choices);
	ClassDB::bind_method(D_METHOD("get_has_choices"), &DialogueRunner::has_choices);
	ClassDB::bind_method(D_METHOD("get_can_advance"), &DialogueRunner::can_advance);
	ClassDB::bind_method(D_METHOD("get_node_name"), &DialogueRunner::get_node_name);
	ClassDB::bind_method(D_METHOD("get_file"), &DialogueRunner::get_file);
	ClassDB::bind_method(D_METHOD("get_finish_reason"), &DialogueRunner::get_finish_reason);

	ClassDB::bind_method(D_METHOD("set_analytics_variables", "names"), &DialogueRunner::set_analytics_variables);
	ClassDB::bind_method(D_METHOD("get_analytics_variables"), &DialogueRunner::get_analytics_variables);

	ClassDB::bind_method(D_METHOD("set_use_translations", "enabled"), &DialogueRunner::set_use_translations);
	ClassDB::bind_method(D_METHOD("is_using_translations"), &DialogueRunner::is_using_translations);
	ClassDB::bind_method(D_METHOD("set_pseudo_localisation", "mode"), &DialogueRunner::set_pseudo_localisation);
	ClassDB::bind_method(D_METHOD("get_pseudo_localisation"), &DialogueRunner::get_pseudo_localisation);
	ClassDB::bind_method(D_METHOD("set_voice_bank", "bank"), &DialogueRunner::set_voice_bank);
	ClassDB::bind_method(D_METHOD("get_voice_bank"), &DialogueRunner::get_voice_bank);
	ClassDB::bind_method(D_METHOD("set_voice_locale", "locale"), &DialogueRunner::set_voice_locale);
	ClassDB::bind_method(D_METHOD("get_voice_locale"), &DialogueRunner::get_voice_locale);
	ClassDB::bind_method(D_METHOD("set_voice_auto_play", "enabled"), &DialogueRunner::set_voice_auto_play);
	ClassDB::bind_method(D_METHOD("is_voice_auto_play"), &DialogueRunner::is_voice_auto_play);
	ClassDB::bind_method(D_METHOD("set_mouth_state", "shape", "open"), &DialogueRunner::set_mouth_state);
	ClassDB::bind_method(D_METHOD("get_mouth_shape"), &DialogueRunner::get_mouth_shape);
	ClassDB::bind_method(D_METHOD("get_mouth_open"), &DialogueRunner::get_mouth_open);
	ClassDB::bind_method(D_METHOD("get_mouth_class"), &DialogueRunner::get_mouth_class);
	ClassDB::bind_method(D_METHOD("set_voice_from_actors", "enabled"), &DialogueRunner::set_voice_from_actors);
	ClassDB::bind_method(D_METHOD("is_voice_from_actors"), &DialogueRunner::is_voice_from_actors);
	ClassDB::bind_method(D_METHOD("set_voice_cut_on_advance", "enabled"), &DialogueRunner::set_voice_cut_on_advance);
	ClassDB::bind_method(D_METHOD("is_voice_cut_on_advance"), &DialogueRunner::is_voice_cut_on_advance);
	ClassDB::bind_method(D_METHOD("set_voice_bus", "bus"), &DialogueRunner::set_voice_bus);
	ClassDB::bind_method(D_METHOD("get_voice_bus"), &DialogueRunner::get_voice_bus);
	ClassDB::bind_method(D_METHOD("get_voice_stream"), &DialogueRunner::get_voice_stream);
	ClassDB::bind_method(D_METHOD("is_voice_playing"), &DialogueRunner::is_voice_playing);
	ClassDB::bind_method(D_METHOD("stop_voice"), &DialogueRunner::stop_voice);

	ClassDB::bind_method(D_METHOD("set_resources", "resources"), &DialogueRunner::set_resources);
	ClassDB::bind_method(D_METHOD("get_resources"), &DialogueRunner::get_resources);
	ClassDB::bind_method(D_METHOD("set_variables", "variables"), &DialogueRunner::set_variables);
	ClassDB::bind_method(D_METHOD("get_variables"), &DialogueRunner::get_variables);
	ClassDB::bind_method(D_METHOD("set_variable", "name", "value"), &DialogueRunner::set_variable);
	ClassDB::bind_method(D_METHOD("get_variable", "name"), &DialogueRunner::get_variable);
	ClassDB::bind_method(D_METHOD("set_memory", "memory"), &DialogueRunner::set_memory);
	ClassDB::bind_method(D_METHOD("get_memory"), &DialogueRunner::get_memory);
	ClassDB::bind_method(D_METHOD("reset_memory"), &DialogueRunner::reset_memory);
	ClassDB::bind_method(D_METHOD("set_context", "context"), &DialogueRunner::set_context);
	ClassDB::bind_method(D_METHOD("get_context"), &DialogueRunner::get_context);
	ClassDB::bind_method(D_METHOD("get_visit_count", "node", "resource"), &DialogueRunner::get_visit_count, DEFVAL(Ref<DialogueResource>()));
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &DialogueRunner::set_seed);
	ClassDB::bind_method(D_METHOD("tick", "delta"), &DialogueRunner::tick);
	ClassDB::bind_method(D_METHOD("get_clock"), &DialogueRunner::get_clock);
	ClassDB::bind_method(D_METHOD("get_save_state"), &DialogueRunner::get_save_state);
	ClassDB::bind_method(D_METHOD("set_save_state", "state", "resource", "context"), &DialogueRunner::set_save_state, DEFVAL(Ref<DialogueResource>()), DEFVAL(Variant()));

	// The model of a bound HtmlView: read-only, announced by `changed`.
	const uint32_t ro = PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY;
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "active", PROPERTY_HINT_NONE, "", ro), "", "is_active");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "Idle,Running,Line,Choices,Waiting", ro), "", "get_state_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "speaker", PROPERTY_HINT_NONE, "", ro), "", "get_speaker");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "speaker_id", PROPERTY_HINT_NONE, "", ro), "", "get_speaker_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_NONE, "", ro), "", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "html", PROPERTY_HINT_NONE, "", ro), "", "get_html");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "plain", PROPERTY_HINT_NONE, "", ro), "", "get_plain");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mood", PROPERTY_HINT_NONE, "", ro), "", "get_mood");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "portrait", PROPERTY_HINT_NONE, "", ro), "", "get_portrait");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "color", PROPERTY_HINT_NONE, "", ro), "", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice", PROPERTY_HINT_NONE, "", ro), "", "get_voice");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "line_id", PROPERTY_HINT_NONE, "", ro), "", "get_line_id");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "tags", PROPERTY_HINT_NONE, "", ro), "", "get_tags");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "choices", PROPERTY_HINT_NONE, "", ro), "", "get_choices");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "has_choices", PROPERTY_HINT_NONE, "", ro), "", "get_has_choices");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "can_advance", PROPERTY_HINT_NONE, "", ro), "", "get_can_advance");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "node_name", PROPERTY_HINT_NONE, "", ro), "", "get_node_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "finish_reason", PROPERTY_HINT_NONE, "", ro), "", "get_finish_reason");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "resources", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_resources", "get_resources");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "variables", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_variables", "get_variables");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "memory", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_memory", "get_memory");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "context", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_context", "get_context");

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "analytics_variables"), "set_analytics_variables", "get_analytics_variables");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_translations"), "set_use_translations", "is_using_translations");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pseudo_localisation", PROPERTY_HINT_ENUM, "Off:0,Accents:1,Long:2,Accents and long:3"), "set_pseudo_localisation", "get_pseudo_localisation");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "voice_bank", PROPERTY_HINT_RESOURCE_TYPE, "DialogueVoiceBank"), "set_voice_bank", "get_voice_bank");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice_locale"), "set_voice_locale", "get_voice_locale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "voice_auto_play"), "set_voice_auto_play", "is_voice_auto_play");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mouth_shape", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mouth_open", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_open");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mouth_class", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_class");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "voice_from_actors"), "set_voice_from_actors", "is_voice_from_actors");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "voice_cut_on_advance"), "set_voice_cut_on_advance", "is_voice_cut_on_advance");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "voice_bus"), "set_voice_bus", "get_voice_bus");

	ADD_SIGNAL(MethodInfo("started", PropertyInfo(Variant::STRING, "file"), PropertyInfo(Variant::STRING, "node")));
	ADD_SIGNAL(MethodInfo("line_started", PropertyInfo(Variant::DICTIONARY, "line")));
	ADD_SIGNAL(MethodInfo("choices_presented", PropertyInfo(Variant::ARRAY, "choices")));
	ADD_SIGNAL(MethodInfo("choice_made", PropertyInfo(Variant::DICTIONARY, "choice")));
	ADD_SIGNAL(MethodInfo("choice_analytics", PropertyInfo(Variant::DICTIONARY, "event")));
	ADD_SIGNAL(MethodInfo("cue", PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::ARRAY, "args")));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("error_raised", PropertyInfo(Variant::STRING, "message"), PropertyInfo(Variant::STRING, "file"), PropertyInfo(Variant::INT, "line")));
	ADD_SIGNAL(MethodInfo("voice_started", PropertyInfo(Variant::STRING, "line_id"), PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, "AudioStream")));
	ADD_SIGNAL(MethodInfo("voice_missing", PropertyInfo(Variant::STRING, "line_id")));
	ADD_SIGNAL(MethodInfo("voice_finished", PropertyInfo(Variant::STRING, "line_id")));
	ADD_SIGNAL(MethodInfo("changed"));

	BIND_ENUM_CONSTANT(STATE_IDLE);
	BIND_ENUM_CONSTANT(STATE_RUNNING);
	BIND_ENUM_CONSTANT(STATE_LINE);
	BIND_ENUM_CONSTANT(STATE_CHOICES);
	BIND_ENUM_CONSTANT(STATE_WAITING);
}
