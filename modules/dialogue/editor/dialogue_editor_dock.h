/**************************************************************************/
/*  dialogue_editor_dock.h                                                */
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

#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class CodeEdit;
class DialogueGraphView;
class DialoguePreview;
class EditorFileDialog;
class AcceptDialog;
class TextEdit;
class HSplitContainer;
class Label;
class LineEdit;
class SpinBox;
class MenuButton;
class TabContainer;
class Timer;
class Tree;
class VBoxContainer;
class VSplitContainer;

// The "Dialogue" main screen (task 758): the text of a `.talk` file on the left, its node graph on the right, and below them the
// problems, the preview and a search over every conversation. The text and the graph are one file: an edit in either shows in the
// other, one undo history (the editor's) covers both, and the text is changed by patching only what differs so the cursor stays put.
class DialogueEditorDock : public EditorDock {
	GDCLASS(DialogueEditorDock, EditorDock);

	Ref<DialogueResource> res;
	String path;
	String saved_text; // what is on disk
	String last_text; // what the undo history stands at
	int last_caret_line = -1;
	String last_key;
	bool text_pending = false;

	VBoxContainer *start_page = nullptr;
	VBoxContainer *main_box = nullptr;
	Label *file_label = nullptr;
	Button *save_button = nullptr;
	Button *text_toggle = nullptr;
	Button *graph_toggle = nullptr;
	Button *bottom_toggle = nullptr;
	Button *problems_button = nullptr;
	MenuButton *node_menu = nullptr;
	MenuButton *loc_menu = nullptr;
	EditorFileDialog *since_dialog = nullptr;
	MenuButton *review_menu = nullptr;
	EditorFileDialog *compare_dialog = nullptr;
	Tree *coverage_tree = nullptr;
	Label *coverage_status = nullptr;
	SpinBox *fuzz_runs_box = nullptr;
	Tree *diff_tree = nullptr;
	Label *diff_status = nullptr;
	Button *diff_html_button = nullptr;
	Dictionary last_diff;
	LineEdit *find_edit = nullptr;
	VSplitContainer *vsplit = nullptr;
	HSplitContainer *hsplit = nullptr;
	CodeEdit *code = nullptr;
	DialogueGraphView *graph = nullptr;
	TabContainer *bottom = nullptr;
	DialoguePreview *preview = nullptr;
	Tree *problem_tree = nullptr;
	Button *fix_button = nullptr;
	Label *toast = nullptr;
	Tree *find_tree = nullptr;
	Label *find_status = nullptr;
	Timer *sync_timer = nullptr;
	Timer *undo_timer = nullptr;
	Timer *problems_timer = nullptr;
	Timer *caret_timer = nullptr;
	Timer *toast_timer = nullptr;
	EditorFileDialog *new_dialog = nullptr;
	EditorFileDialog *import_dialog = nullptr; // task 766
	AcceptDialog *import_report = nullptr;
	TextEdit *import_text = nullptr;
	Array problems;

	static HashSet<String> unsaved_paths;

	void _build_ui();
	void _show_page();
	void _update_title();
	int _history_id() const;
	// Text <-> tree.
	void _text_changed();
	void _sync_text();
	void _commit_undo();
	void _flush();
	void _patch_text(const String &p_text);
	void _graph_before_edit();
	void _graph_edited(const String &p_label, const String &p_before, const String &p_after, int p_kind);
	void _push_undo(const String &p_label, const String &p_before, const String &p_after);
	void _undo();
	void _redo();
	void _code_input(const Ref<InputEvent> &p_event);
	// Following each other.
	void _caret_changed();
	void _caret_timeout();
	void _entry_picked(const String &p_key, int p_line);
	void _goto_line(int p_line);
	// Problems.
	void _update_problems();
	void _problem_selected();
	void _problem_activated();
	void _fix_pressed();
	String _fix_label(const Dictionary &p_problem, String *r_name = nullptr) const;
	void _show_toast(const String &p_message);
	// Commands.
	void _save();
	void _node_menu_pressed(int p_id);
	void _toggle_text(bool p_on);
	void _toggle_graph(bool p_on);
	void _toggle_bottom(bool p_on);
	void _play_from_cursor();
	void _play_requested(const String &p_key);
	void _extract_selection();
	void _new_conversation_pressed();
	void _new_conversation_chosen(const String &p_path);
	void _open_in_script_editor();
	void _open_file_requested(const String &p_target);
	// Importing other tools' files (task 766).
	void _import_pressed();
	void _import_chosen(const PackedStringArray &p_files);
	// Translations, recording scripts and line IDs for the whole project (task 759).
	void _loc_menu_pressed(int p_id);
	void _pickup_chosen(const String &p_snapshot);
	bool _write_project_file(const String &p_path, const String &p_text);
	void _scan_after_export();
	// Coverage from the fuzzer, and the story diff (tasks 762 and 767).
	void _review_menu_pressed(int p_id);
	void _fuzz_pressed();
	void _clear_coverage(const String &p_status = String());
	void _coverage_activated();
	void _compare_git();
	void _compare_file_chosen(const String &p_path);
	void _show_diff(const Dictionary &p_diff);
	void _diff_activated();
	void _save_diff_html();
	// Find.
	void _find_submitted(const String &p_text);
	void _find_activated();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	void open_resource(const Ref<DialogueResource> &p_resource);
	void open_path(const String &p_path, int p_line = 0);
	Ref<DialogueResource> get_resource() const { return res; }
	bool has_unsaved() const;
	String get_path() const { return path; }
	// UndoRedo calls this by name: the whole text, as it was or will be.
	void _apply_text(const String &p_text);
	void save_now();
	DialogueGraphView *get_graph() const { return graph; }
	CodeEdit *get_code() const { return code; }
	DialoguePreview *get_preview() const { return preview; }
	void run_command(const String &p_command);

	DialogueEditorDock();
};

class DialogueEditorPlugin : public EditorPlugin {
	GDCLASS(DialogueEditorPlugin, EditorPlugin);

	DialogueEditorDock *dock = nullptr;

public:
	virtual String get_plugin_name() const override { return "Dialogue"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual void set_current() override;
	virtual void clear() override;
	virtual String get_unsaved_status(const String &p_for_scene = "") const override;
	virtual void save_external_data() override;
	virtual void apply_changes() override;

	DialogueEditorDock *get_dock() const { return dock; }
	DialogueEditorPlugin();
};
