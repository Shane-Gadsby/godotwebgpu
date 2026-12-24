/**************************************************************************/
/*  html_ui_designer.h                                                    */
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

#include "designer_geometry.h"
#include "designer_patch.h"

#include "core/object/object.h"
#include "scene/gui/box_container.h"
#include "scene/gui/control.h"

// The visual page designer of the UI main screen (DESIGN.md, "The visual page designer"): select on the canvas (click, Shift-click,
// marquee), move, resize, pad, space and align what is selected, drop new elements from a palette and drag the ones there to reorder or
// reparent them. Every change is a text patch of the page and its sheets (editor/designer_patch.h) committed as one undo step; the
// designer itself only reads the preview, runs a gesture and draws. The arithmetic is editor/designer_geometry.h.

class Button;
class CheckBox;
class CheckButton;
class GridContainer;
class HFlowContainer;
class HtmlUIDesigner;
class HtmlUIEditor;
class Label;
class MenuButton;
class OptionButton;
class SpinBox;
class TabContainer;
class Tree;

// Over the preview. It draws the designer's state and hands the mouse, the keys and drags and drops to the designer; with the
// designer off it takes no mouse input at all.
class HtmlUIDesignOverlay : public Control {
	GDCLASS(HtmlUIDesignOverlay, Control);

	HtmlUIDesigner *designer = nullptr;

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;
	float get_zoom() const;

	HtmlUIDesignOverlay(HtmlUIDesigner *p_designer);
};

// The "Design" tab: where the next change is written, the align and distribute commands, the container's own alignment, and the palette.
class HtmlUIDesignPane : public VBoxContainer {
	GDCLASS(HtmlUIDesignPane, VBoxContainer);

public:
	struct PaletteItem {
		String group;
		String label;
		String html;
	};

private:
	Label *selection_label = nullptr;
	Label *destination_label = nullptr;
	Label *last_label = nullptr;
	Control *align_box = nullptr;
	Control *container_box = nullptr;
	OptionButton *display_option = nullptr;
	OptionButton *direction_option = nullptr;
	OptionButton *justify_option = nullptr;
	SpinBox *gap_spin = nullptr;
	GridContainer *cells = nullptr;
	Vector<Button *> cell_buttons;
	Tree *palette_tree = nullptr;
	Control *layout_box = nullptr;
	MenuButton *pin_menu = nullptr;
	MenuButton *container_menu = nullptr;
	bool updating = false;
	Vector<PaletteItem> palette_items;
	String palette_signature;

	void _align_pressed(int p_mode);
	void _distribute_pressed(int p_mode);
	void _cell_pressed(int p_index);
	void _display_selected(int p_index);
	void _direction_selected(int p_index);
	void _justify_selected(int p_index);
	void _gap_changed(double p_value);
	void _pin_chosen(int p_id);
	void _container_chosen(int p_id);
	void _palette_activated();
	Variant _palette_get_drag_data(const Point2 &p_point);
	int _palette_index_at(const Point2 &p_point) const;

protected:
	static void _bind_methods();

public:
	HtmlUIDesigner *designer = nullptr;

	void set_selection_text(const String &p_text);
	void set_destination(const String &p_text);
	void set_last(const String &p_text);
	// What the selection is: shows the align row only for a selection of elements, the container section for a flex or grid container.
	void set_container(bool p_visible, const String &p_display, const String &p_direction, const String &p_justify_content, const String &p_justify_items, const String &p_align_items, float p_gap);
	// The layout presets (task 649) are for any selection of elements.
	void set_layout_visible(bool p_visible);
	void set_palette(const Vector<PaletteItem> &p_items);
	const Vector<PaletteItem> &get_palette() const { return palette_items; }
	int get_palette_count() const { return palette_items.size(); }

	HtmlUIDesignPane(HtmlUIDesigner *p_designer);
};

class HtmlUIDesigner : public Object {
	GDCLASS(HtmlUIDesigner, Object);

	friend class HtmlUIDesignOverlay;
	friend class HtmlUIDesignPane;

public:
	enum Gesture {
		G_NONE,
		G_PENDING, // The button is down on an element or on nothing and has not moved far enough to mean anything.
		G_MARQUEE,
		G_RESIZE,
		G_BAND, // A padding or margin handle.
		G_GAP,
		G_MOVE, // An element placed by offsets moves.
		G_REORDER, // An element in the flow is dragged to another place in the page.
	};
	enum ZoneKind {
		Z_NONE,
		Z_RESIZE,
		Z_PADDING,
		Z_MARGIN,
		Z_GAP,
	};
	struct Zone {
		ZoneKind kind = Z_NONE;
		HtmlUI::VisualHandle handle = HtmlUI::VH_NONE;
		HtmlUI::DesignerSide side = HtmlUI::BAND_TOP;
		int gap_index = -1;
	};
	// The properties a gesture gives one element.
	struct NodeProps {
		int node = -1;
		Vector<HtmlUI::StyleProperty> properties;
	};
	struct Keys {
		bool shift = false;
		bool alt = false;
		bool ctrl = false; // Control, or Command on a Mac.
	};

private:
	HtmlUIEditor *editor = nullptr;
	Button *toggle = nullptr; // An icon tool of the bar (toggle mode), with its key in the tooltip.
	HtmlUIDesignOverlay *overlay = nullptr;
	HtmlUIDesignPane *pane = nullptr;
	bool active = false;
	bool updating_toggle = false;

	// What the page looks like, read when a gesture starts and after every reload.
	Vector<HtmlUI::DesignerItem> items;
	bool items_valid = false;
	// The selection as the overlay draws it.
	Vector<Rect2> selection_rects;
	bool has_target = false;
	HtmlUI::VisualTarget target; // The primary element of a single selection.
	bool has_group = false; // A selection of several elements that can be resized together.
	HtmlUI::VisualTarget group_target; // Its bounds, as one target the size handles act on.
	Vector<HtmlUI::DesignerGapBar> gap_bars;
	float column_gap = 0, row_gap = 0;
	String container_kind; // "flex", "grid" or "".
	int hover_node = -1;
	Zone hover_zone;
	Point2 pointer;
	bool pointer_inside = false;

	// A gesture.
	Gesture gesture = G_NONE;
	Point2 press;
	int press_node = -1;
	bool press_selected = false; // The element pressed was already selected.
	bool moved = false;
	Zone zone;
	HtmlUI::VisualTarget start_target;
	Vector<HtmlUI::DesignerAlignItem> start_items; // The selection as it was, for a move.
	Vector<int> start_nodes;
	HtmlUI::VisualSnap snap;
	Vector<Rect2> snap_boxes;
	Rect2 marquee_rect;
	Vector<HtmlUI::SnapGuide> guides;
	Rect2 live_rect; // Where the dragged element is now.
	bool copy_move = false; // An Alt-drag of elements placed by offsets: the copies go where the pointer is, the originals stay.
	Vector<Rect2> ghost_rects; // Where each copy would land.
	String gesture_text; // What the drag writes, and where, for the chip next to it.
	String gesture_where;
	HtmlUI::DesignerDrop reorder_drop;
	Vector<HtmlUI::DesignerItem> drag_items;
	float start_band[4] = {};
	float start_gap = 0;
	HashMap<int, Vector<String>> live_properties; // Per node: the inline properties a drag is previewing.
	Rect2 band_rect; // The band a drag of a padding or margin handle changes.
	Vector<NodeProps> last_edits; // What the drag writes if it ends now.
	Vector<Rect2> marquee_hits;
	// A palette drag over the canvas.
	HtmlUI::DesignerDrop palette_drop;
	bool palette_dragging = false;
	bool file_drag_woke_overlay = false; // A file drag from the FileSystem dock made the overlay a drop target while the designer is off.
	String last_destination;

	float _zoom() const;
	float _px() const { return 1.0f / _zoom(); }
	void _read_items();
	void _refresh_cache();
	bool _read_rect(int p_node, Rect2 &r_rect) const;
	Vector<Rect2> _snap_targets(const Vector<int> &p_exclude);
	Zone _zone_at(const Point2 &p_point) const;
	Rect2 _handle_rect(HtmlUI::VisualHandle p_handle) const;
	bool _pill_available(ZoneKind p_kind, HtmlUI::DesignerSide p_side) const;
	Rect2 _pill_rect(ZoneKind p_kind, HtmlUI::DesignerSide p_side) const;
	Rect2 _band_rect(ZoneKind p_kind, HtmlUI::DesignerSide p_side) const;
	int _node_at(const Point2 &p_point) const;
	bool _is_root_element(int p_node) const;
	String _label_of(int p_node) const;
	bool _selection_out_of_flow() const;
	void _begin_gesture(const Point2 &p_point, const Keys &p_keys);
	void _begin_drag(const Point2 &p_point, const Keys &p_keys);
	void _update_gesture(const Point2 &p_point, const Keys &p_keys);
	void _end_gesture(const Point2 &p_point, const Keys &p_keys, bool p_commit);
	void _live(const Vector<NodeProps> &p_edits);
	void _clear_live();
	bool _commit_properties(const Vector<NodeProps> &p_edits, const String &p_action, bool p_name_unnamed = false);
	bool _pills_visible() const;
	void _status(const String &p_text, bool p_error = false);
	HtmlUI::DesignerElement _element_for(int p_node) const;
	HtmlUI::DesignerPage _page() const;
	void _update_pane();
	void _refresh_palette();
	void _toggled(bool p_on);
	void _align(int p_mode);
	void _distribute(int p_mode);
	void _container_property(const String &p_name, const String &p_value);
	void _container_cell(int p_x, int p_y);
	void _insert_at(const HtmlUI::DesignerDrop &p_drop, const String &p_html, const String &p_label);
	void _duplicate_or_move(const HtmlUI::DesignerDrop &p_drop, bool p_copy);
	bool editor_path_empty() const;
	HtmlUI::DesignerDrop _target_near_selection(const Vector<String> &p_pasting = Vector<String>()) const;
	Vector<HtmlUI::DesignerFileDrop> _file_drops(const Variant &p_data) const;
	void _drop_files(const HtmlUI::DesignerDrop &p_drop, const Vector<HtmlUI::DesignerFileDrop> &p_drops);
	bool _nudge(const Vector2 &p_delta, bool p_far = false);
	bool _reorder_by_key(const Vector2 &p_delta, bool p_far);
	void _show_selection_in_source(const String &p_status);
	bool _commit_move_copy(const Vector<NodeProps> &p_edits);
	Vector<HtmlUI::DesignerAlignItem> _selection_items() const;
	String _destination_for(int p_node) const;
	Vector<HtmlUI::DesignerAlignItem> _align_items() const;

public:
	// The toolbar, the overlay and the tab, which the screen puts in place.
	void build_toolbar(Container *p_bar);
	void build_overlay(Control *p_stage);
	void build_tabs(TabContainer *p_tabs);

	// The screen tells it what changed.
	void selection_changed();
	void document_reloaded();

	void set_active(bool p_active);
	bool is_active() const { return active; }
	Control *get_toggle() const;

	// The overlay's events.
	void press_event(const Point2 &p_point, const Keys &p_keys);
	void motion_event(const Point2 &p_point, const Keys &p_keys, bool p_pressed);
	void release_event(const Point2 &p_point, const Keys &p_keys);
	// A key pressed over the canvas: the command list's keys of the canvas (html_ui_commands.h). True when one ran.
	bool key_event(const Ref<InputEvent> &p_event);
	// What those keys do (the command list calls them).
	bool nudge_selection(const Vector2 &p_delta, bool p_far) { return _nudge(p_delta, p_far); }
	void align_selection(int p_mode) { _align(p_mode); }
	void distribute_selection(int p_mode) { _distribute(p_mode); }
	// Layout presets (task 649): p_preset 0 to LP_COUNT - 1 pins the selection like Control's anchor presets (HtmlUI::DesignerGeometry::layout_preset);
	// the container presets turn the selected element into a row, a column, a centred box or a grid of p_columns. One undo step each.
	void layout_preset(int p_preset);
	void container_preset(int p_kind, int p_columns);
	bool is_gesture_running() const { return gesture != G_NONE; }
	// Escape: ends the drag that is running, else clears the selection. False when there was neither.
	bool escape();
	// A right click on the canvas at p_point: the page's right-click menu (html_ui_commands.h).
	void open_context_menu(const Point2 &p_point);
	void cancel_gesture();
	void draw(Control *p_overlay);
	Control::CursorShape get_cursor() const;
	bool can_drop(const Point2 &p_point, const Variant &p_data);
	void drop_payload(const Point2 &p_point, const Variant &p_data);
	void drag_ended();

	// Tests and the windowed harness: the same events a mouse makes (stage coordinates), and what the designer holds.
	void test_press(const Point2 &p_point, bool p_shift = false, bool p_alt = false) { press_event(p_point, Keys{ p_shift, p_alt, false }); }
	void test_motion(const Point2 &p_point, bool p_shift = false, bool p_alt = false, bool p_ctrl = false) { motion_event(p_point, Keys{ p_shift, p_alt, p_ctrl }, true); }
	void test_release(const Point2 &p_point, bool p_shift = false, bool p_alt = false) { release_event(p_point, Keys{ p_shift, p_alt, false }); }
	Gesture get_gesture() const { return gesture; }
	// The designer as one Dictionary (selection, handle and gap rectangles in window coordinates, gesture): the windowed test reads it.
	Dictionary get_state() const;
	bool is_dragging() const { return gesture != G_NONE && gesture != G_PENDING; }
	Zone test_zone_at(const Point2 &p_point) const { return _zone_at(p_point); }
	Rect2 test_handle_rect(HtmlUI::VisualHandle p_handle) const { return _handle_rect(p_handle); }
	Rect2 test_pill_rect(ZoneKind p_kind, HtmlUI::DesignerSide p_side) const { return _pill_rect(p_kind, p_side); }
	Rect2 test_gap_rect(int p_index) const { return p_index >= 0 && p_index < gap_bars.size() ? gap_bars[p_index].rect : Rect2(); }
	int test_gap_count() const { return gap_bars.size(); }
	int test_node_at(const Point2 &p_point) const { return _node_at(p_point); }
	const HtmlUI::DesignerDrop &get_drop() const { return gesture == G_REORDER ? reorder_drop : palette_drop; }
	Vector<Rect2> get_selection_rects() const { return selection_rects; }
	const String &get_gesture_text() const { return gesture_text; }
	const String &get_gesture_where() const { return gesture_where; }
	const String &get_last_destination() const { return last_destination; }
	const Vector<HtmlUI::SnapGuide> &get_guides() const { return guides; }
	HtmlUIDesignPane *get_pane() const { return pane; }
	HtmlUIDesignOverlay *get_overlay() const { return overlay; }
	// Inserts markup in the page near the selection: inside it when it can hold it, else after it.
	void insert_near_selection(const String &p_html, const String &p_label);
	// Pastes p_markups (what Copy put on the clipboard) the same way, each as an element of its own, and selects them.
	void paste_near_selection(const Vector<String> &p_markups, const String &p_label);
	// Files dragged from the FileSystem dock: the overlay takes them as a drop target while it is off, and the drop turns the designer on.
	void drag_begun(const Variant &p_data);
	// Files dragged from the FileSystem dock onto a row of the element tree: whether the page can use any, and putting them in p_parent before p_before.
	bool has_file_drops(const Variant &p_data) const { return !editor_path_empty() && !_file_drops(p_data).is_empty(); }
	void drop_files_at(int p_parent, int p_before, const Variant &p_data);
	// Drops onto the page at the point (the same path a mouse drop takes), for the tests.
	bool test_can_drop(const Point2 &p_point, const Variant &p_data) { return can_drop(p_point, p_data); }
	void test_drop(const Point2 &p_point, const Variant &p_data) { drop_payload(p_point, p_data); }
	void test_align(int p_mode) { _align(p_mode); }
	void test_distribute(int p_mode) { _distribute(p_mode); }
	void test_container_property(const String &p_name, const String &p_value) { _container_property(p_name, p_value); }
	void test_container_cell(int p_x, int p_y) { _container_cell(p_x, p_y); }
	void test_insert_at(const Point2 &p_point, const String &p_html, const String &p_label);
	Rect2 test_selection_bounds() const;

	HtmlUIDesigner(HtmlUIEditor *p_editor);
	~HtmlUIDesigner();
};
