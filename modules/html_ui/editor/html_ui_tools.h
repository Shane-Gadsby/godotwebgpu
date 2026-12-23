/**************************************************************************/
/*  html_ui_tools.h                                                       */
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

#include "keyframes_source.h"
#include "visual_edit.h"

#include "core/object/object.h"
#include "scene/gui/box_container.h"
#include "scene/gui/control.h"

// What the tooling adds to the UI main screen (html_ui_editor_plugin.cpp keeps a pointer to one of these and calls it at a few
// places): visual editing in the preview (drag to move and resize, writing CSS), the Warnings panel with the CSS lint, and the
// Animations panel, a timeline editor for @keyframes. All of it is kept out of HtmlUIEditor itself, which these classes reach as a
// friend.

class Button;
class CheckBox;
class CheckButton;
class HSlider;
class HtmlUIEditor;
class ItemList;
class LineEdit;
class Label;
class OptionButton;
class SpinBox;
class TabContainer;
class Timer;
class Tree;
class HBoxContainer;
class Container;

// Over the preview: draws the handles of the selected element and turns drags into CSS. Mouse events are only taken while editing.
class HtmlUIVisualOverlay : public Control {
	GDCLASS(HtmlUIVisualOverlay, Control);

	bool has_target = false;
	HtmlUI::VisualTarget target;
	HtmlUI::VisualSnap snap;
	bool snap_enabled = true;
	bool editing = false;
	HtmlUI::VisualHandle hover_handle = HtmlUI::VH_NONE;
	HtmlUI::VisualHandle active_handle = HtmlUI::VH_NONE;
	Point2 press;
	HtmlUI::VisualEditResult last;
	bool dragged = false;

	float _zoom() const;
	HtmlUI::VisualHandle _handle_at(const Point2 &p_point) const;
	Rect2 _handle_rect(HtmlUI::VisualHandle p_handle) const;
	void _update_drag(const Point2 &p_point, bool p_shift, bool p_alt);
	void _end_drag(bool p_commit);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;

	void set_editing(bool p_editing);
	bool is_editing() const { return editing; }
	void set_snap_enabled(bool p_enabled) { snap_enabled = p_enabled; }
	void set_target(const HtmlUI::VisualTarget &p_target, const HtmlUI::VisualSnap &p_snap);
	void clear_target();
	bool is_dragging() const { return active_handle != HtmlUI::VH_NONE; }

	// Tests: the same events a mouse would make.
	void test_press(const Point2 &p_point);
	void test_motion(const Point2 &p_point, bool p_alt = false);
	void test_release(const Point2 &p_point);
	HtmlUI::VisualHandle test_handle_at(const Point2 &p_point) const { return _handle_at(p_point); }
};

// The track of a @keyframes rule: a marker per keyframe offset, a playhead.
class HtmlUIKeyframeTimeline : public Control {
	GDCLASS(HtmlUIKeyframeTimeline, Control);

	struct Marker {
		int block = 0;
		int offset_index = 0;
		float fraction = 0.0f;
	};
	Vector<Marker> markers;
	int selected_block = -1;
	float playhead = 0.0f;
	int dragging = -1; // index in markers
	float drag_fraction = 0.0f;
	bool scrubbing = false;

	Rect2 _track() const;
	float _fraction_at(float p_x, bool p_fine) const;
	int _marker_at(const Point2 &p_point) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;

	void set_blocks(const Vector<Vector<float>> &p_offsets, int p_selected);
	void set_playhead(float p_fraction);
	float get_playhead() const { return playhead; }
	int get_marker_count() const { return markers.size(); }
};

class HtmlUIEditorTools : public Object {
	GDCLASS(HtmlUIEditorTools, Object);

	friend class HtmlUIKeyframesPanel;

	HtmlUIEditor *editor = nullptr;

	// Visual editing.
	Button *edit_toggle = nullptr; // An icon tool of the bar (toggle mode).
	OptionButton *write_target = nullptr;
	Button *snap_check = nullptr; // An icon tool of the bar (toggle mode).
	HtmlUIVisualOverlay *visual = nullptr;
	Vector<String> live_properties; // inline properties the drag is previewing on the element

	// Warnings.
	Tree *warnings_tree = nullptr;
	Label *warnings_summary = nullptr;
	String printed_signature;
	Array warnings;

	// Animations.
	class HtmlUIKeyframesPanel *keyframes = nullptr;

	void _edit_toggled(bool p_on);
	void _snap_toggled(bool p_on);
	void _visual_click(const Point2 &p_point);
	void _visual_update(const PackedStringArray &p_names, const PackedStringArray &p_values);
	void _visual_commit(const PackedStringArray &p_names, const PackedStringArray &p_values, const String &p_description);
	void _visual_cancel();
	void _clear_live();
	void _warning_activated();
	void _refresh_warnings();

public:
	// Writes the properties on the selected element: to its style attribute, or to the rule that already styles it (the one that
	// sets most of them). One undo step. False, and the status line says why, when it could not.
	bool write_properties(const Vector<HtmlUI::StyleProperty> &p_properties, const String &p_action, bool p_to_rule);
	void build_toolbar(Container *p_bar);
	void build_overlay(Control *p_stage);
	void build_tabs(TabContainer *p_tabs);
	void document_reloaded();
	void selection_changed();

	// Tests and the keyframes panel.
	HtmlUIVisualOverlay *get_visual_overlay() const { return visual; }
	Tree *get_warnings_tree() const { return warnings_tree; }
	Array get_warnings() const { return warnings; }
	HtmlUIKeyframesPanel *get_keyframes_panel() const { return keyframes; }
	void set_write_to_rule(bool p_rule);
	bool is_writing_to_rule() const;
	bool is_snap_enabled() const;
	// Tests: what a click on the toolbar and in the DOM tree does.
	void set_visual_editing(bool p_on);
	void set_snap(bool p_on);
	Control *get_edit_toggle() const;
	Control *get_snap_check() const;
	bool is_visual_editing() const;
	bool is_snap() const;
	bool is_write_to_rule() const;
	bool select_element_by_id(const String &p_id);

	HtmlUIEditorTools(HtmlUIEditor *p_editor);
	~HtmlUIEditorTools();
};

// The Animations tab: the @keyframes of the document's stylesheets, a timeline with the keyframes on it, the values of the selected
// one, and a preview of the animation scrubbed on the selected element.
class HtmlUIKeyframesPanel : public VBoxContainer {
	GDCLASS(HtmlUIKeyframesPanel, VBoxContainer);

public:
	struct CssSource {
		String file;
		int style_node = -1; // the <style> element in the document's source tree; -1 for a file of its own
		int text_begin = 0; // where its text starts in the document
		String text;
	};

private:
	struct Entry {
		int source = 0;
		HtmlUI::KeyframesRule rule;
	};

	HtmlUIEditorTools *tools = nullptr;
	Vector<CssSource> sources;
	Vector<Entry> entries;
	ItemList *list = nullptr;
	HtmlUIKeyframeTimeline *timeline = nullptr;
	Tree *values = nullptr;
	LineEdit *new_property_name = nullptr;
	LineEdit *new_property_value = nullptr;
	SpinBox *duration = nullptr;
	HSlider *scrub = nullptr;
	CheckButton *play = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Label *info = nullptr;
	Timer *play_timer = nullptr;
	int current = -1;
	int selected_block = -1;
	bool updating = false;
	String current_name; // survives a reload
	bool previewing = false;

	void _list_selected(int p_index);
	void _block_selected(int p_block, int p_offset_index);
	void _offset_moved(int p_block, int p_offset_index, float p_fraction);
	void _scrubbed(float p_fraction);
	void _add_requested(float p_fraction);
	void _add_pressed();
	void _remove_pressed();
	void _value_edited();
	void _property_added();
	void _play_toggled(bool p_on);
	void _play_tick();
	void _scrub_changed(double p_value);
	void _show_blocks();
	void _show_values();
	void _preview(float p_fraction);
	bool _commit(const Vector<HtmlUI::SourceEdit> &p_edits, const String &p_error, const String &p_action);

protected:
	static void _bind_methods();

public:
	void set_sources(const Vector<CssSource> &p_sources);
	void stop_preview();
	int get_entry_count() const { return entries.size(); }
	String get_entry_name(int p_index) const { return entries[p_index].rule.name; }
	HtmlUIKeyframeTimeline *get_timeline() const { return timeline; }
	// Tests: select an animation and edit it the way the controls do.
	void select_entry(int p_index) { _list_selected(p_index); }
	void test_move_offset(int p_block, int p_offset_index, float p_fraction) { _offset_moved(p_block, p_offset_index, p_fraction); }
	void test_add_block(float p_fraction) { _add_requested(p_fraction); }
	void test_remove_block(int p_block) {
		selected_block = p_block;
		_remove_pressed();
	}
	void test_set_value(int p_block, const String &p_name, const String &p_value);

	HtmlUIKeyframesPanel(HtmlUIEditorTools *p_tools);
};
