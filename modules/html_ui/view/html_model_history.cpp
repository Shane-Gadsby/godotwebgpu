/**************************************************************************/
/*  html_model_history.cpp                                                */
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

#include "html_model_history.h"

#include "core/config/engine.h"
#include "core/object/object.h"
#include "core/os/os.h"

namespace HtmlUI {

String ModelHistory::_text(const Variant &p_value) {
	String s = p_value.get_type() == Variant::NIL ? String("null") : p_value.stringify();
	if (s.length() > 200) {
		s = s.left(200) + "...";
	}
	return s;
}

Dictionary ModelHistory::snapshot(const Variant &p_model) {
	Dictionary out;
	if (Object *o = p_model.get_validated_object()) {
		List<PropertyInfo> props;
		o->get_property_list(&props);
		for (const PropertyInfo &p : props) {
			if (!(p.usage & PROPERTY_USAGE_SCRIPT_VARIABLE) || p.name.begins_with("_")) {
				continue;
			}
			bool valid = false;
			const Variant v = o->get(p.name, &valid);
			if (valid) {
				out[p.name] = v.get_type() == Variant::ARRAY || v.get_type() == Variant::DICTIONARY ? v.duplicate(true) : v;
			}
		}
	} else if (p_model.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_model;
		for (const Variant &k : d.get_key_list()) {
			const Variant v = d[k];
			out[k] = v.get_type() == Variant::ARRAY || v.get_type() == Variant::DICTIONARY ? v.duplicate(true) : v;
		}
	}
	return out;
}

PackedStringArray ModelHistory::apply(const Variant &p_model, const Dictionary &p_state) {
	PackedStringArray written;
	const Dictionary now = snapshot(p_model);
	if (Object *o = p_model.get_validated_object()) {
		for (const Variant &k : p_state.get_key_list()) {
			if (now.has(k) && now[k] == p_state[k]) {
				continue;
			}
			bool valid = false;
			const Variant v = p_state[k];
			o->set(StringName(k), v.get_type() == Variant::ARRAY || v.get_type() == Variant::DICTIONARY ? v.duplicate(true) : v, &valid);
			if (valid) {
				written.push_back(String(k));
			}
		}
	} else if (p_model.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_model;
		for (const Variant &k : p_state.get_key_list()) {
			if (d.has(k) && d[k] == p_state[k]) {
				continue;
			}
			const Variant v = p_state[k];
			d[k] = v.get_type() == Variant::ARRAY || v.get_type() == Variant::DICTIONARY ? v.duplicate(true) : v;
			written.push_back(String(k));
		}
		for (const Variant &k : d.get_key_list()) {
			if (!p_state.has(k)) {
				d.erase(k);
				written.push_back(String(k));
			}
		}
	}
	return written;
}

void ModelHistory::_diff(const Dictionary &p_before, const Dictionary &p_after, Vector<Change> &r_changes) {
	for (const Variant &k : p_after.get_key_list()) {
		const bool had = p_before.has(k);
		if (!had || !(p_before[k] == p_after[k])) {
			Change c;
			c.name = String(k);
			c.before = had ? _text(p_before[k]) : String("(not there)");
			c.after = _text(p_after[k]);
			r_changes.push_back(c);
		}
	}
	for (const Variant &k : p_before.get_key_list()) {
		if (!p_after.has(k)) {
			Change c;
			c.name = String(k);
			c.before = _text(p_before[k]);
			c.after = "(gone)";
			r_changes.push_back(c);
		}
	}
}

ModelHistory::Entry *ModelHistory::_find(uint64_t p_seq) {
	for (Entry &e : entries) {
		if (e.seq == p_seq) {
			return &e;
		}
	}
	return nullptr;
}

void ModelHistory::set_enabled(bool p_enabled, const Variant &p_model) {
	if (p_enabled == enabled) {
		return;
	}
	enabled = p_enabled;
	cause.clear();
	open.clear();
	restoring = false;
	if (enabled) {
		entries.clear();
		start_usec = OS::get_singleton()->get_ticks_usec();
		base = snapshot(p_model);
		prev = base;
		cursor = 0;
		live = true;
	}
}

void ModelHistory::set_cap(int p_cap) {
	cap = MAX(p_cap, 1);
	while (entries.size() > cap) {
		base = entries[0].state;
		entries.remove_at(0);
		cursor = MAX(cursor - 1, 0);
	}
}

void ModelHistory::begin(const Variant &p_model, const String &p_kind, const String &p_detail) {
	if (!enabled || restoring) {
		return;
	}
	Entry e;
	e.seq = next_seq++;
	e.kind = p_kind;
	e.detail = p_detail;
	e.time_usec = OS::get_singleton()->get_ticks_usec() - start_usec;
	e.frame = Engine::get_singleton()->get_process_frames();
	e.state = snapshot(p_model);
	_diff(prev, e.state, e.changes);
	prev = e.state;
	current_cause = e.seq;
	open.push_back(e.seq);
	entries.push_back(e);
	if (entries.size() > cap) {
		base = entries[0].state;
		entries.remove_at(0);
	}
	cursor = entries.size();
	live = true;
}

void ModelHistory::note_mark(uint32_t p_binding) {
	if (enabled && !restoring) {
		cause[p_binding] = current_cause;
	}
}

void ModelHistory::note_run(const Run &p_run) {
	if (!enabled || restoring) {
		return;
	}
	uint64_t seq = 0;
	if (HashMap<uint32_t, uint64_t>::Iterator it = cause.find(p_run.binding)) {
		seq = it->value;
		cause.remove(it);
	}
	Entry *e = seq ? _find(seq) : nullptr;
	if (!e && !open.is_empty()) {
		e = _find(open[open.size() - 1]);
	}
	if (e) {
		e->runs.push_back(p_run);
	}
}

void ModelHistory::flush_done() {
	restoring = false;
	open.clear();
	cause.clear();
	current_cause = 0;
}

void ModelHistory::clear(const Variant &p_model) {
	entries.clear();
	cause.clear();
	open.clear();
	base = snapshot(p_model);
	prev = base;
	cursor = 0;
	live = true;
	start_usec = OS::get_singleton()->get_ticks_usec();
}

Array ModelHistory::to_array(uint64_t p_since) const {
	Array out;
	for (int i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		if (e.seq <= p_since) {
			continue;
		}
		Dictionary d;
		d["seq"] = (int64_t)e.seq;
		d["kind"] = e.kind;
		d["detail"] = e.detail;
		d["time_ms"] = double(e.time_usec) / 1000.0;
		d["frame"] = (int64_t)e.frame;
		d["current"] = !live && cursor == i + 1;
		Array changes;
		for (const Change &c : e.changes) {
			Dictionary cd;
			cd["name"] = c.name;
			cd["before"] = c.before;
			cd["after"] = c.after;
			changes.push_back(cd);
		}
		d["changes"] = changes;
		Array runs;
		for (const Run &r : e.runs) {
			Dictionary rd;
			rd["binding"] = (int64_t)r.binding;
			rd["kind"] = r.kind;
			rd["element"] = r.element;
			rd["expression"] = r.expression;
			rd["where"] = r.where;
			rd["before"] = r.before;
			rd["after"] = r.after;
			rd["wrote"] = r.wrote;
			runs.push_back(rd);
		}
		d["bindings"] = runs;
		out.push_back(d);
	}
	return out;
}

Dictionary ModelHistory::get_state() const {
	Dictionary d;
	d["enabled"] = enabled;
	d["count"] = entries.size();
	d["cap"] = cap;
	d["live"] = live;
	d["cursor"] = (int64_t)get_cursor_seq();
	d["first"] = entries.is_empty() ? (int64_t)0 : (int64_t)entries[0].seq;
	d["last"] = entries.is_empty() ? (int64_t)0 : (int64_t)entries[entries.size() - 1].seq;
	return d;
}

bool ModelHistory::step_to(uint64_t p_seq, const Variant &p_model, PackedStringArray *r_written) {
	if (!enabled) {
		return false;
	}
	int pos = -1;
	if (p_seq == 0) {
		pos = 0;
	} else {
		for (int i = 0; i < entries.size(); i++) {
			if (entries[i].seq == p_seq) {
				pos = i + 1;
			}
		}
	}
	if (pos < 0) {
		return false;
	}
	restoring = true; // until the bindings it marks have run
	const Dictionary &target = pos == 0 ? base : entries[pos - 1].state;
	const PackedStringArray written = apply(p_model, target);
	prev = target;
	if (r_written) {
		*r_written = written;
	}
	cursor = pos;
	live = pos == entries.size(); // the newest state is the one the model had: nothing to go forward to
	return true;
}

bool ModelHistory::step(int p_delta, const Variant &p_model, uint64_t *r_seq) {
	if (!enabled) {
		return false;
	}
	const int target = CLAMP(cursor + p_delta, 0, entries.size());
	if (target == cursor) {
		if (r_seq) {
			*r_seq = get_cursor_seq();
		}
		return false;
	}
	const uint64_t seq = target == 0 ? 0 : entries[target - 1].seq;
	if (!step_to(seq, p_model)) {
		return false;
	}
	if (r_seq) {
		*r_seq = seq;
	}
	return true;
}

} // namespace HtmlUI
