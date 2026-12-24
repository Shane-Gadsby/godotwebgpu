/**************************************************************************/
/*  html_ui_recorder.h                                                    */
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

#include "html_view.h"

#include "core/input/input_event.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"

class HtmlScreenStack;

// Records what a player does to an HtmlView or an HtmlScreenStack and writes it out as a script for HtmlUITester (task 664): clicks,
// double clicks, drags and wheel turns by element, typed text, keys, and the actions of a pad or a key map. An element is named the way
// a test would name it, by what stays true when the page is edited: its id, a data-test attribute, its role and accessible name, then a
// tag and class, and only last its place in the page (the script says which lines do that). A line that waits comes before a step whose
// element was not on screen when the step before it was made (a popup, a screen that came in, a list that filled), and before a step that
// follows another screen coming to the top of a stack.
//
//     var rec := HtmlUIRecorder.create(view)
//     rec.start()
//     # ... play ...
//     var script: String = rec.stop()
//     rec.save("res://tests/shop_flow.gd")
//
// The script is a GDScript with `static func run(t: HtmlUITester) -> bool`: `load(path).run(HtmlUITester.create(view))` plays it back on a
// virtual clock and answers false when a step could not be done (the failures are in the tester). The editor's HTML UI debugger tab starts
// and stops a recording in the running game.
class HtmlUIRecorder : public RefCounted {
	GDCLASS(HtmlUIRecorder, RefCounted);

	ObjectID target_id; // the HtmlView or HtmlScreenStack being recorded
	bool recording = false;
	Vector<Dictionary> steps;
	Vector<String> warnings;
	String source; // the page's path: for the comment at the top of the script
	String screen; // the screen the script is at (a stack): a change comes out as a wait_for_screen step

	// What the view held when the step before began: an element not in it needs a wait.
	HashSet<uint64_t> seen_visible;
	HashSet<uint64_t> seen_disabled;
	bool have_seen = false;

	// What the view held when a step began, and whether it began on a new screen.
	struct Begin {
		HashSet<uint64_t> visible, disabled;
		bool new_screen = false;
	};
	// An element a step is aimed at: its selector (a String, or a {"role", "name"} Dictionary), whether that is only its place in the
	// page, and its key (what the snapshots hold).
	struct Target {
		Variant selector;
		bool fragile = false;
		uint64_t key = 0;
		bool valid() const { return selector.get_type() != Variant::NIL; }
	};
	// A step that is not finished: a press waiting for its release, text being typed.
	struct Press {
		bool active = false;
		ObjectID view;
		int button = 0;
		bool double_click = false;
		Vector2 position;
		HtmlUI::NodeId node = HtmlUI::INVALID_NODE;
		Target target;
		Begin begin;
	} press;
	struct Typing {
		bool active = false;
		String text;
		Target target;
		Begin begin;
	} typing;
	HashSet<StringName> held_actions;
	ObjectID last_event;
	ObjectID last_source;
	uint64_t last_scroll_msec = 0;

	HtmlView *_view_of(::Node *p_source) const;
	bool _wants(::Node *p_source) const;
	HtmlScreenStack *_stack() const;
	HtmlView *_current_view() const;
	String _screen_name() const;

	void _note(::Node *p_source, const Ref<InputEvent> &p_event);
	void _mouse_button(HtmlView *p_view, const Ref<InputEventMouseButton> &p_event);
	void _key(HtmlView *p_view, const Ref<InputEventKey> &p_event);
	void _action(HtmlView *p_view, const Ref<InputEvent> &p_event);

	void _flush_typing();
	Begin _begin(HtmlView *p_view);
	Target _target_of(HtmlView *p_view, HtmlUI::NodeId p_node);
	// Adds the step, with a wait before it when the element it is aimed at was not there when the step before began.
	void _add_step(Dictionary p_step, const Target &p_target, const Begin &p_begin);
	bool _check_screen();
	static void _snapshot(HtmlView *p_view, HashSet<uint64_t> &r_visible, HashSet<uint64_t> &r_disabled);
	static uint64_t _key_of(HtmlView *p_view, HtmlUI::NodeId p_node);
	static bool _is_text_field(HtmlView *p_view, HtmlUI::NodeId p_node);

	static void _tap(::Node *p_source, const Ref<InputEvent> &p_event);
	static Vector<HtmlUIRecorder *> &_active();
	void _emit(const Dictionary &p_step);

protected:
	static void _bind_methods();

public:
	// The selector for one element of a view, the way a recorded script names it: a String (a CSS selector) or a {"role", "name"}
	// Dictionary. r_fragile is true when all that was left was the element's place in the page.
	static Variant selector_for(HtmlView *p_view, HtmlUI::NodeId p_node, bool &r_fragile);
	// The element a click would be recorded against: the nearest of the element under the pointer and its parents that a test would name.
	static HtmlUI::NodeId target_node(HtmlView *p_view, HtmlUI::NodeId p_node);
	static String to_script(const Array &p_steps, const String &p_source = String());
	static String script_literal(const Variant &p_value);

	static Ref<HtmlUIRecorder> create(::Node *p_target);
	bool start();
	String stop();
	bool is_recording() const { return recording; }
	ObjectID get_target_id() const { return target_id; }
	Array get_steps() const;
	PackedStringArray get_warnings() const;
	String get_gdscript() const;
	Error save(const String &p_path) const;
	void clear();

	~HtmlUIRecorder();
};
