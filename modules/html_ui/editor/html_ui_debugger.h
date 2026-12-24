/**************************************************************************/
/*  html_ui_debugger.h                                                    */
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

#include "html_ui_editor_plugin.h"

#include "core/templates/hash_map.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

// The editor half of the live inspector: the "HTML UI" tab of the debugger panel. It talks to the running game through the
// "html_ui" capture (view/html_inspector.h lists the messages): a view picker, the DOM tree of the picked view, the styles of the
// selected element with where each rule is, its computed style, box model, classes, attributes and text, a "pick element" mode that
// selects what is under the mouse in the game, the profiler (per frame style, layout and paint time, counters) and the CSS lint of
// the page. Every edit goes to the running game as it is made.

class Button;
class CheckBox;
class CheckButton;
class Label;
class LineEdit;
class OptionButton;
class TabContainer;
class Timer;
class Tree;
class TreeItem;
class HtmlUIStylesPane;
class HtmlUIComputedPane;

// Stacked bars or lines over the last samples, for the profiler tab.
class HtmlUIProfilerGraph : public Control {
	GDCLASS(HtmlUIProfilerGraph, Control);

public:
	struct Series {
		String name;
		Color color;
	};

private:
	Vector<Series> series;
	Vector<Vector<float>> samples; // [sample][series]
	bool stacked = true;
	String unit;
	int capacity = 240;
	float fixed_max = 0.0f;

protected:
	void _notification(int p_what);

public:
	void set_series(const Vector<Series> &p_series, bool p_stacked, const String &p_unit);
	void set_fixed_max(float p_max) { fixed_max = p_max; }
	void add_sample(const Vector<float> &p_values);
	void clear_samples();
	int get_sample_count() const { return samples.size(); }
	// The largest value drawn: the sum of the series for stacked bars, the largest series otherwise.
	float get_peak() const;
	Vector<float> get_last_sample() const { return samples.is_empty() ? Vector<float>() : samples[samples.size() - 1]; }
	virtual Size2 get_minimum_size() const override;
	HtmlUIProfilerGraph();
};

class HtmlUIDebuggerTab : public VBoxContainer {
	GDCLASS(HtmlUIDebuggerTab, VBoxContainer);

	Ref<EditorDebuggerSession> session;

	// Toolbar.
	OptionButton *view_option = nullptr;
	Button *refresh_button = nullptr;
	Button *pick_button = nullptr;
	Button *record_button = nullptr;
	OptionButton *draw_option = nullptr;
	Label *status_label = nullptr;

	// DOM.
	Tree *dom_tree = nullptr;
	HashMap<int64_t, TreeItem *> dom_items;
	int64_t pending_select = -1; // After the next tree arrives (a pick in another view).

	// Panes.
	TabContainer *panes = nullptr;
	HtmlUIStylesPane *styles_pane = nullptr;
	HtmlUIComputedPane *computed_pane = nullptr;
	Array style_sections; // What the Styles pane was last given (StyleModel::build_sections()): the Computed pane's declarations come from it.
	HtmlUIBoxModel *box_model = nullptr;
	Label *box_details = nullptr;
	Tree *classes_tree = nullptr;
	LineEdit *new_class = nullptr;
	Tree *attributes_tree = nullptr;
	LineEdit *new_attribute_name = nullptr;
	LineEdit *new_attribute_value = nullptr;
	LineEdit *element_text = nullptr;
	Label *element_source = nullptr;
	HtmlUIProfilerGraph *time_graph = nullptr;
	HtmlUIProfilerGraph *count_graph = nullptr;
	Tree *counters_tree = nullptr;
	CheckButton *profile_toggle = nullptr;
	Tree *warnings_tree = nullptr;
	Label *warnings_label = nullptr;

	// State.
	int64_t view_id = 0;
	int64_t selected_node = -1;
	Dictionary element;
	Vector<String> removed_classes; // Classes the user switched off on this element: kept in the list to switch back on.
	bool updating_ui = false;
	bool pick_active = false;
	bool profiling = false;
	int64_t last_serial = -1;
	int64_t tree_version = -1;
	uint64_t last_counters_msec = 0;
	Dictionary last_stats;
	Timer *refresh_timer = nullptr;

	void _build_ui();
	void _send(const String &p_message, const Array &p_args = Array());
	bool _ready_to_send() const;
	void _request_views();
	void _request_tree();
	void _request_element();
	void _request_warnings();

	void _views(const Array &p_views);
	void _tree(const Array &p_args);
	void _element(const Array &p_args);
	void _picked(const Array &p_args, bool p_final);
	void _stats(const Array &p_all);
	void _edit_result(const Array &p_args);
	void _warnings(const Array &p_args);

	void _show_element();
	void _show_styles();
	void _show_computed();
	void _computed_rule_requested(const String &p_rule_key, const String &p_file, int p_line);
	void _show_box();
	void _show_classes();
	void _show_attributes();
	void _set_status(const String &p_text, bool p_error = false);

	void _view_selected(int p_index);
	void _tree_item_selected();
	void _pick_toggled(bool p_on);
	void _record_toggled(bool p_on);
	void _recorded(const Array &p_args);
	void _draw_selected(int p_index);
	void _profile_toggled(bool p_on);
	void _pane_changed(int p_tab);
	void _auto_refresh();

	void _send_edit(const Dictionary &p_edit);
	void _style_op(const Dictionary &p_edit);
	Dictionary _style_context() const;
	Variant _game_sheet_text(int p_sheet_index) const;
	Variant _game_style_attribute(int64_t p_owner) const;
	String _ancestor_tag(int64_t p_owner) const;
	void _source_requested(const String &p_file, int p_line);
	// The Styles pane's :hov menu: the game holds :hover, :active or :focus on the selected element (the `force_state` message).
	void _forced_state_changed(bool p_hover, bool p_active, bool p_focus);
	// The box model diagram's pointer is on a layer: the game shows that layer of the selected element (the `highlight_layer` message).
	void _box_layer_hovered(int p_layer);
	int last_layer = -1;
	void _send_forced_state(int64_t p_node, bool p_hover, bool p_active, bool p_focus);
	int64_t forced_node = -1; // The element the game was last asked to hold a state on, -1 when none.
	Dictionary last_forced; // The last `force_state` request: node, hover, active, focus (the tests read it).
	void _dom_tree_gui_input(const Ref<InputEvent> &p_event);
	void _dom_tree_exited();
	void _show_selection_source();
	String last_style_file; // The file the last Styles edit went to and its lines, for the file view.
	int last_style_from = 0;
	int last_style_to = 0;
	Dictionary last_live_edit;
	Dictionary last_live_undo;
	bool show_source_next = false; // After a pick: show where the element is in its file when it arrives.
	void _classes_item_edited();
	void _class_add();
	void _attributes_item_edited();
	void _attribute_add();
	void _attribute_removed(Object *p_item, int p_column, int p_id, int p_mouse_button);
	void _text_submitted(const String &p_text);

protected:
	static void _bind_methods();

public:
	// Bound for undo and redo: the file takes the text, and the running page the same edit.
	void apply_style_text(const String &p_file, const String &p_text, const Dictionary &p_live);
	void set_session(const Ref<EditorDebuggerSession> &p_session);
	void started();
	void stopped();
	// A message of the "html_ui" capture, without the prefix.
	void handle_message(const String &p_message, const Array &p_data);
	// Where a recording of a view named p_view_name is written (res://tests/recordings/<name>_<date>_<time>.gd).
	static String recording_path(const String &p_view_name);

	// Tests: the tab as if the game had sent this element (HtmlUI::Inspector::serialize_element()), and the last edit it handed the game.
	void test_set_element(const Dictionary &p_element);
	// The :hov menu as a user sets it, and what the game was last asked to hold.
	void test_set_forced_state(bool p_hover, bool p_active, bool p_focus);
	const Dictionary &get_last_forced() const { return last_forced; }
	// The box model diagram's pointer as a user moves it, and the layer the game was last told to show.
	void test_hover_box_layer(const Point2 &p_point) { box_model->test_hover_layer(p_point); }
	int get_last_layer() const { return last_layer; }
	HtmlUIBoxModel *get_box_model() const { return box_model; }
	const Dictionary &get_last_live_edit() const { return last_live_edit; }
	// What undoing that edit hands the game: the sheet or attribute as the game had it before, the game's own copy when it had drifted.
	const Dictionary &get_last_live_undo() const { return last_live_undo; }

	// Tests and the debugger plugin read these.
	int64_t get_selected_node() const { return selected_node; }
	int64_t get_view_id() const { return view_id; }
	HtmlUIProfilerGraph *get_time_graph() const { return time_graph; }
	HtmlUIProfilerGraph *get_count_graph() const { return count_graph; }
	Tree *get_dom_tree() const { return dom_tree; }
	HtmlUIStylesPane *get_styles_pane() const { return styles_pane; }
	Tree *get_warnings_tree() const { return warnings_tree; }
	HtmlUIComputedPane *get_computed_pane() const { return computed_pane; }

	HtmlUIDebuggerTab();
};

class HtmlUIEditorDebugger : public EditorDebuggerPlugin {
	GDCLASS(HtmlUIEditorDebugger, EditorDebuggerPlugin);

	HashMap<int, ObjectID> tabs;
	void _stopped(int p_session);

public:
	virtual bool has_capture(const String &p_capture) const override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual void setup_session(int p_session) override;
	// A message to the game of a session ("html_ui:" is put before it), when one runs.
	void send(int p_session, const String &p_message, const Array &p_args);
};

// Adds the debugger plugin to the editor (an EditorPlugin is what can).
class HtmlUIDebuggerEditorPlugin : public EditorPlugin {
	GDCLASS(HtmlUIDebuggerEditorPlugin, EditorPlugin);

	Ref<HtmlUIEditorDebugger> debugger;

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "HTML UI Debugger"; }
	HtmlUIDebuggerEditorPlugin();
};
