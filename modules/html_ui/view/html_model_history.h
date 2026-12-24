/**************************************************************************/
/*  html_model_history.h                                                  */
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

#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// The model history of a view (task 664): while it is on, each announcement of a change (notify_changed(), notify_list_changed(), a model's
// `changed` and `property_changed(name)`) becomes an entry that holds the bindings it ran (which element, which expression, the page line,
// the value before and after), the members of the model that now differ from the entry before (name, before, after), and the model's state
// at that moment. Stepping back or forward writes a state into the model again, so the page can be looked at as it was; the writes make no
// entries of their own. A cap keeps the oldest entries from growing without end. Off by default: a view that nobody looks at pays one
// pointer test in the binding code.
//
// Reads it for scripts and for DevTools (HtmlView.get_model_history(), the ModelHistory domain, editor/cdp/cdp_model_history.cpp).
namespace HtmlUI {

class ModelHistory {
public:
	struct Run {
		uint32_t binding = 0;
		String kind; // text, attribute src, class, show, for, if, value, ...
		String element; // button#buy.primary
		String expression;
		String where; // file:line
		String before;
		String after;
		bool wrote = false; // the page was changed (the new value differed from what it showed)
	};
	struct Change {
		String name;
		String before;
		String after;
	};
	struct Entry {
		uint64_t seq = 0;
		String kind; // notify_changed, notify_list_changed, changed, property_changed
		String detail; // the path or the property's name
		uint64_t time_usec = 0; // since the history was turned on
		uint64_t frame = 0;
		Vector<Run> runs;
		Vector<Change> changes;
		Dictionary state; // the model after the change (members, values copied)
	};

private:
	bool enabled = false;
	bool restoring = false; // writes made by a step: no entries, and none of what runs until the next flush
	int cap = 500;
	uint64_t next_seq = 1;
	uint64_t start_usec = 0;
	Vector<Entry> entries;
	Dictionary prev; // the state the model was last known to be in: what the next entry is compared with
	Dictionary base; // the state when the history was turned on (position 0)
	int cursor = 0; // the position the model was last put in: 0 is the base, i is the state after entries[i - 1]
	bool live = true; // the model is as the last change left it (no step since)
	HashMap<uint32_t, uint64_t> cause; // binding id -> the entry that marked it
	uint64_t current_cause = 0;
	Vector<uint64_t> open; // entries whose bindings have not run yet

	Entry *_find(uint64_t p_seq);
	static String _text(const Variant &p_value);
	static void _diff(const Dictionary &p_before, const Dictionary &p_after, Vector<Change> &r_changes);

public:
	// The members a model has as a history sees them: script variables of an Object, the keys of a Dictionary; a copy.
	static Dictionary snapshot(const Variant &p_model);
	// Writes a state into the model: what differs, with no entry made for it. Returns the names written.
	static PackedStringArray apply(const Variant &p_model, const Dictionary &p_state);

	bool is_enabled() const { return enabled; }
	void set_enabled(bool p_enabled, const Variant &p_model);
	void set_cap(int p_cap);
	int get_cap() const { return cap; }
	bool is_restoring() const { return restoring; }

	// An announcement: starts an entry (the state of the model is read now). The bindings it marks are credited to it.
	void begin(const Variant &p_model, const String &p_kind, const String &p_detail);
	void note_mark(uint32_t p_binding);
	// A binding ran: credits it to the entry that marked it (or the last one that is open).
	void note_run(const Run &p_run);
	// The bindings of the frame are done: the open entries are closed, and writes made by a step are over.
	void flush_done();

	void clear(const Variant &p_model);
	int size() const { return entries.size(); }
	Array to_array(uint64_t p_since = 0) const;
	Dictionary get_state() const;
	// Puts the model in the state after entry p_seq (0: the state when the history was turned on). False when there is no such entry.
	bool step_to(uint64_t p_seq, const Variant &p_model, PackedStringArray *r_written = nullptr);
	// p_delta positions from where the model was last put (from the newest entry when live); stops at the ends. Returns the entry it is at.
	bool step(int p_delta, const Variant &p_model, uint64_t *r_seq = nullptr);
	uint64_t get_cursor_seq() const { return cursor == 0 ? 0 : entries[cursor - 1].seq; }
	bool is_live() const { return live; }
};

} // namespace HtmlUI
