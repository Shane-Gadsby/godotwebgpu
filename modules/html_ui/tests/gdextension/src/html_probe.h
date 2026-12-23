/**************************************************************************/
/*  html_probe.h                                                          */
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

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/string.hpp>

using namespace godot;

// A model written in C++: what a GDExtension game keeps its UI data in. Methods and properties are bound with ClassDB, so the page
// reads `{{ gold }}` and calls `on:click="buy"` the way it does on a GDScript object.
class ProbeModel : public RefCounted {
	GDCLASS(ProbeModel, RefCounted)

	int gold = 120;
	int selected = -1;
	int note_count = 0;
	String last_event_type;
	Array items;

protected:
	static void _bind_methods();

public:
	ProbeModel();

	void set_gold(int p_gold) { gold = p_gold; }
	int get_gold() const { return gold; }
	void set_selected(int p_selected) { selected = p_selected; }
	int get_selected() const { return selected; }
	void set_items(const Array &p_items) { items = p_items; }
	Array get_items() const { return items; }
	int get_note_count() const { return note_count; }
	String get_last_event_type() const { return last_event_type; }

	void buy();
	void select(int p_id);
	void note(const Variant &p_event);
};

// The test: a Node so a script can add it to the tree and call run(). Every check prints "CHECK ok" or "CHECK FAIL" and run()
// returns how many failed.
class HtmlProbe : public Node {
	GDCLASS(HtmlProbe, Node)

	int failures = 0;
	void check(bool p_condition, const String &p_name, const String &p_detail = String());

protected:
	static void _bind_methods();

public:
	int run();
};
