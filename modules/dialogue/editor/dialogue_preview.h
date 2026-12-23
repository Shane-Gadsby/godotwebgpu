/**************************************************************************/
/*  dialogue_preview.h                                                    */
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

#include "../dialogue_resource.h"
#include "../dialogue_runner.h"

#include "scene/gui/box_container.h"

class Button;
class ItemList;
class Label;
class RichTextLabel;
class Tree;

// Anything a conversation reads that the game would give it (`Quest.met_keeper`, `Player.coins`): a bag that answers every name with
// what was put there, or nothing. The preview hands one for each such name, so a conversation plays with no game around it.
class DialoguePreviewBag : public RefCounted {
	GDCLASS(DialoguePreviewBag, RefCounted);

public:
	Dictionary values;

protected:
	static void _bind_methods() {}
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
};

// "Play from here" (task 758): a DialogueRunner on the open file, with the box (speaker, text, choices, locked reasons), the variables a
// conversation reads and sets (editable, with every name the file uses listed), what was visited, and the path taken. It plays on its
// own scratch state: nothing it does reaches a saved game, and the file is never changed.
class DialoguePreview : public VBoxContainer {
	GDCLASS(DialoguePreview, VBoxContainer);

	DialogueRunner *runner = nullptr;
	Ref<DialogueResource> res;
	Dictionary mocks; // name -> DialoguePreviewBag
	Dictionary context;
	String started_at;

	Label *status = nullptr;
	Label *speaker_label = nullptr;
	RichTextLabel *text_label = nullptr;
	VBoxContainer *choice_box = nullptr;
	Button *next_button = nullptr;
	Button *restart_button = nullptr;
	Tree *variables = nullptr;
	ItemList *visits = nullptr;
	ItemList *log = nullptr;
	bool rebuilding = false;

	void _runner_changed();
	void _line_started(const Dictionary &p_line);
	void _cue(const String &p_name, const Array &p_args);
	void _finished(const String &p_reason);
	void _error(const String &p_message, const String &p_file, int p_line);
	void _next_pressed();
	void _choice_pressed(int p_index);
	void _restart_pressed();
	void _pseudo_selected(int p_index);
	void _reset_pressed();
	void _variable_edited();
	void _rebuild_variables();
	void _log_add(const String &p_text);
	static Variant _parse_value(const String &p_text);
	static String _show_value(const Variant &p_value);

protected:
	static void _bind_methods();

public:
	// The names a file reads as `Name.member`, with the members: what the preview needs a bag for.
	static void collect_names(const DialogueTalk::Tree &p_tree, HashMap<String, Vector<String>> &r_names);

	void set_resource(const Ref<DialogueResource> &p_resource);
	// Plays from a node (a name, or an entry key such as `keeper#2`); an empty name is `start`.
	Error play(const String &p_node);
	void stop(const String &p_why = String());
	bool is_playing() const { return runner && runner->is_active(); }
	DialogueRunner *get_runner() const { return runner; }
	// Sets what a `Name.member` reads as, before or during play.
	void set_value(const String &p_name, const String &p_member, const Variant &p_value);

	DialoguePreview();
};
