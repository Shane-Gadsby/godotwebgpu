/**************************************************************************/
/*  dialogue_graph_view.h                                                 */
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

#include "scene/gui/graph_edit.h"
#include "scene/gui/graph_node.h"

class AcceptDialog;
class Button;
class CheckBox;
class ConfirmationDialog;
class Label;
class LineEdit;
class OptionButton;
class PopupMenu;
class SpinBox;
class TextEdit;

// The node graph of a `.talk` file (task 758): a GraphNode for each `node` and `pool`, a row in it for each statement, a wire for each
// jump and call, one node for the cast (`use cast` and `speaker` lines). Everything it does goes through the DialogueResource edit
// methods (the `op_*` functions below, which the widgets call and tests call the same way), so a conversation built here is the file a
// writer would have typed. After an operation the text is written, read back to prove the two are one tree, and `edited` says what the
// text was before and after: the editor around the graph patches its text pane and keeps the undo history from that.
class DialogueGraphView : public GraphEdit {
	GDCLASS(DialogueGraphView, GraphEdit);

public:
	// What an edit does to what is drawn. The graph is rebuilt for a node whose text changed, except a node the typing happened in.
	enum EditKind {
		EDIT_STRUCTURE, // widgets of the changed nodes are made again
		EDIT_FIELD, // one field was typed in: keep the widgets (and the focus) of that node
		EDIT_LAYOUT, // a position only: nothing is made again
	};

private:
	struct RowInfo {
		Control *row = nullptr;
		int stmt_id = 0;
	};

	struct EntryView {
		GraphNode *node = nullptr;
		String signature;
		Vector<int> out_rows; // statement numbers of the jump and call rows, in port order
		Vector<RowInfo> rows;
	};

	Ref<DialogueResource> res;
	HashMap<String, EntryView> views; // by key: the node name, `name#2` for a later node of the same name
	GraphNode *cast_node = nullptr;
	String cast_signature;
	Vector<int> cast_ids;
	String speakers_signature;
	HashMap<String, Vector2> auto_positions; // where nodes with no `//@layout` entry were put (not saved until the node is moved)
	Array problems;
	Dictionary coverage; // the fuzzer's coverage of this file (task 762), by line: tints the rows it saw and the ones it did not
	int name_counter = 0;
	int batch_depth = 0;
	bool refreshing = false;
	String keep_key; // the node the next refresh leaves alone (the one a field was typed in)
	Vector<int> pending_focus_path; // a new statement to put the cursor in after the next refresh
	String pending_select_key;
	Vector<String> known_speakers; // ids, local and from cast files, in order
	HashMap<String, String> speaker_names;

	// Shared popups.
	PopupMenu *menu = nullptr;
	int menu_sid = 0;
	bool menu_else = false;
	String menu_key;
	ConfirmationDialog *name_dialog = nullptr;
	LineEdit *name_edit = nullptr;
	String name_mode;
	int name_sid = 0;
	Label *name_hint = nullptr;
	AcceptDialog *details_dialog = nullptr;
	LineEdit *d_cond = nullptr;
	CheckBox *d_once = nullptr;
	CheckBox *d_fallback = nullptr;
	CheckBox *d_locked = nullptr;
	LineEdit *d_reason = nullptr;
	SpinBox *d_cooldown = nullptr;
	SpinBox *d_actor_cooldown = nullptr;
	CheckBox *d_priority_on = nullptr;
	SpinBox *d_priority = nullptr;
	SpinBox *d_weight = nullptr;
	CheckBox *d_interrupt = nullptr;
	CheckBox *d_hold = nullptr;
	TextEdit *d_notes = nullptr;
	LineEdit *d_tags = nullptr;
	int details_sid = 0;
	ConfirmationDialog *speaker_dialog = nullptr;
	LineEdit *s_id = nullptr;
	LineEdit *s_display = nullptr;
	int speaker_for_sid = 0;
	Vector2 release_position;
	int extract_count = -1;
	int release_from_sid = 0;

	// Building.
	void _clear_all();
	void _prepare_speakers();
	void _build_entry(const String &p_key, DialogueTalk::Stmt *p_entry, EntryView &r_view);
	void _fill_entry(const String &p_key, DialogueTalk::Stmt *p_entry, EntryView &r_view);
	void _renumber_rows(DialogueTalk::Stmt *p_entry, EntryView &r_view);
	void _refresh_cast();
	void _fill_cast();
	void _connect_wires();
	void _place_nodes(const Vector<String> &p_keys);
	void _apply_problems();
	void _apply_coverage();
	String _key_of_node(const Node *p_node) const;

	// Widgets.
	Control *_make_row(const DialogueTalk::Stmt *p_s, int p_depth, bool p_else, bool &r_port, bool &r_call);
	void _ensure_dialogs();
	void _build_menu(int p_sid, bool p_else, const String &p_entry_key);
	String _key_for_entry_id(int p_entry_id) const;
	DialogueTalk::Stmt *_entry_for_key(const String &p_key) const;
	void _remove_top_pressed(int p_sid);
	void _ask_speaker(int p_for_sid);
	void _add_cast_pressed();
	void _clone_block(const DialogueTalk::Stmt::Block &p_block, int p_dst_parent, int p_dst_block);
	LineEdit *_field(Control *p_into, const String &p_text, const String &p_placeholder, const String &p_field, int p_min_width, bool p_expand, const String &p_tooltip = String());
	Label *_tag(Control *p_into, const String &p_text, const Color &p_color, const String &p_tooltip = String());
	Button *_button(Control *p_into, const String &p_text, const String &p_tooltip, const Callable &p_pressed);
	void _id_tag(Control *p_into, const DialogueTalk::Stmt *p_s);
	Control *_row_of(Control *p_inner) const;
	void _field_commit(const String &p_text, int64_t p_edit, const String &p_field);
	void _field_blur(int64_t p_edit, const String &p_field);
	void _field_apply(LineEdit *p_edit, const String &p_text, const String &p_field);
	void _speaker_selected(int p_index, int64_t p_option);
	void _op_selected(int p_index, int64_t p_option);
	void _row_menu_pressed(int64_t p_row, int64_t p_button);
	void _entry_menu_pressed(const String &p_key, int64_t p_button);
	void _add_pressed(const String &p_key, const String &p_kind);
	void _menu_id_pressed(int p_id);
	void _open_menu_at(Control *p_button);
	void _rename_confirmed();
	void _details_confirmed();
	void _speaker_confirmed();
	void _open_details(int p_sid);
	void _ask_name(const String &p_mode, int p_sid, const String &p_title, const String &p_start, const String &p_hint);
	void _toast(const String &p_message);

	// Graph signals.
	void _on_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _on_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _on_connection_to_empty(const StringName &p_from, int p_from_port, const Vector2 &p_position);
	void _on_delete_request(const TypedArray<StringName> &p_nodes);
	void _on_end_node_move();
	void _on_node_selected(Node *p_node);
	void _on_popup_request(const Vector2 &p_position);

	// Editing.
	template <typename F>
	bool _edit(const String &p_label, F p_fn, EditKind p_kind = EDIT_STRUCTURE);
	int _create(const String &p_kind, int p_parent, int p_block, int p_index, const String &p_hint = String());
	Vector<int> _path_of(const DialogueTalk::Stmt *p_stmt) const;
	DialogueTalk::Stmt *_stmt_at(const Vector<int> &p_path) const;
	int _entry_id_of(const DialogueTalk::Stmt *p_stmt) const;
	String _unique_node_name(const String &p_base) const;
	String _default_speaker(int p_parent, int p_block, int p_index);
	int _index_in_block(const DialogueTalk::Stmt *p_stmt) const;
	bool _slot_for(int p_sid, bool p_else_row, int p_where, const String &p_kind, int &r_parent, int &r_block, int &r_index) const;
	void _focus_pending();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Showing.
	void set_resource(const Ref<DialogueResource> &p_resource);
	Ref<DialogueResource> get_resource() const { return res; }
	// Reads the text again (the file was edited as text), keeping the nodes whose text did not change.
	void set_text(const String &p_text);
	void refresh();
	void set_problems(const Array &p_problems);
	// What the fuzzer saw of this file (one file's entry of DialogueFuzzer.get_coverage()): rows it never reached are tinted red, choices
	// shown and never taken amber, and each node's title says how much of it was said. An empty Dictionary clears it.
	void set_coverage(const Dictionary &p_coverage);
	bool has_coverage() const { return !coverage.is_empty(); }
	// Node names (keys), the statement number of a node, and what the graph holds, for tests and the measure.
	Vector<String> get_entry_keys() const;
	GraphNode *get_graph_node(const String &p_key) const;
	GraphNode *get_cast_node() const { return cast_node; }
	int get_control_count() const;
	// The details dialog (a line's, a choice's or a pool's rules) opened and applied as its buttons do, for tests.
	void open_details(int p_sid) { _open_details(p_sid); }
	void confirm_details() { _details_confirmed(); }
	Control *get_detail_field(const String &p_name) const;
	int get_connection_total() const;
	void select_entry(const String &p_key, bool p_scroll = true);
	String entry_key_at_line(int p_line) const;
	int stmt_at_line(int p_line) const; // the deepest statement written on that line, or 0
	Vector<String> get_known_speakers() const { return known_speakers; }
	// Questions the editor around the graph asks for (the same dialogs the graph's own menus use).
	void ask_rename(const String &p_key);
	void ask_extract(int p_sid, int p_count);
	void ask_new_node(const Vector2 &p_position);
	Vector2 get_view_center() const;
	int count_siblings_in_lines(int p_sid, int p_to_line) const;
	// Takes the next refresh's selection and cursor: set before the edit.
	void set_pending_focus(const Vector<int> &p_path) { pending_focus_path = p_path; }

	// The operations. Each is one undo step; they return the new statement's number (or an Error / count where said).
	// Nodes.
	int op_add_node(const String &p_name = String(), const Vector2 &p_position = Vector2(NAN, NAN), bool p_pool = false, bool p_with_line = true);
	bool op_rename_node(const String &p_old, const String &p_new);
	bool op_delete_node(int p_entry_id);
	bool op_set_guard(int p_entry_id, const String &p_when);
	int op_duplicate_node(int p_entry_id);
	// Statements. p_kind: line, choice, if, set, do, cue, jump, call, comment. index -1 is the end of the block.
	int op_add(const String &p_kind, int p_parent, int p_block = 0, int p_index = -1);
	bool op_update(int p_sid, const Dictionary &p_spec, EditKind p_kind = EDIT_STRUCTURE);
	bool op_remove(int p_sid);
	bool op_move(int p_sid, int p_parent, int p_block, int p_index);
	bool op_move_by(int p_sid, int p_delta);
	int op_add_else(int p_if_id);
	bool op_remove_else(int p_if_id);
	// Wires: a jump or call goes to a node (a name in this file, `file:node`, or END).
	bool op_set_target(int p_jump_id, const String &p_target);
	int op_add_wired_node(int p_jump_id, const String &p_name, const Vector2 &p_position);
	// The statement p_count after (and including) p_sid in its block (-1: all that follow) become a node, and a jump to it takes their place.
	int op_extract(int p_sid, int p_count, const String &p_new_name);
	// Speakers and cast files.
	int op_add_speaker(const String &p_id, const String &p_display = String(), const Dictionary &p_props = Dictionary());
	bool op_remove_top(int p_sid); // a speaker or a `use cast`
	int op_add_cast(const String &p_path);
	// Layout.
	void op_set_position(const String &p_key, const Vector2 &p_position);
	void op_arrange();
	int op_add_line_ids();

	DialogueGraphView();
};
