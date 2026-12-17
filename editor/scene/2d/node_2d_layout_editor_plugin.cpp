/**************************************************************************/
/*  node_2d_layout_editor_plugin.cpp                                      */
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

#include "node_2d_layout_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_data.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "scene/debugger/canvas_item_manipulator.h"
#include "scene/gui/container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"

void Node2DAlignPicker::_preset_button_pressed(const int p_preset) {
	emit_signal(SNAME("alignment_selected"), p_preset / 4, p_preset % 4);
}

HBoxContainer *Node2DAlignPicker::_add_row(VBoxContainer *p_box) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_layout_direction(LayoutDirection::LAYOUT_DIRECTION_LTR);
	row->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	row->add_theme_constant_override("separation", grid_separation);
	p_box->add_child(row);
	return row;
}

void Node2DAlignPicker::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopLeft")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterTop")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopRight")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterLeft")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenter")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterRight")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomLeft")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterBottom")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomRight")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignLeftWide")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignVCenterWide")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignRightWide")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopWide")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignHCenterWide")));
			preset_buttons[make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomWide")));
		} break;
	}
}

void Node2DAlignPicker::_bind_methods() {
	ADD_SIGNAL(MethodInfo("alignment_selected", PropertyInfo(Variant::INT, "horizontal"), PropertyInfo(Variant::INT, "vertical")));
}

Node2DAlignPicker::Node2DAlignPicker() {
	VBoxContainer *main_vb = memnew(VBoxContainer);
	main_vb->add_theme_constant_override("separation", grid_separation);
	add_child(main_vb);

	HBoxContainer *row_0 = _add_row(main_vb);
	_add_row_button(row_0, make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_BEGIN), TTRC("Top Left"));
	_add_row_button(row_0, make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_BEGIN), TTRC("Center Top"));
	_add_row_button(row_0, make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_BEGIN), TTRC("Top Right"));

	HBoxContainer *row_1 = _add_row(main_vb);
	_add_row_button(row_1, make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_CENTER), TTRC("Center Left"));
	_add_row_button(row_1, make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_CENTER), TTRC("Center"));
	_add_row_button(row_1, make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_CENTER), TTRC("Center Right"));

	HBoxContainer *row_2 = _add_row(main_vb);
	_add_row_button(row_2, make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_END), TTRC("Bottom Left"));
	_add_row_button(row_2, make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_END), TTRC("Center Bottom"));
	_add_row_button(row_2, make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_END), TTRC("Bottom Right"));

	_add_separator(main_vb, memnew(HSeparator));

	HBoxContainer *axis_row_0 = _add_row(main_vb);
	_add_row_button(axis_row_0, make_preset(CanvasItem::LAYOUT_ALIGN_BEGIN, CanvasItem::LAYOUT_ALIGN_KEEP), TTRC("Left Edge (Horizontal Only)"));
	_add_row_button(axis_row_0, make_preset(CanvasItem::LAYOUT_ALIGN_CENTER, CanvasItem::LAYOUT_ALIGN_KEEP), TTRC("Horizontal Center (Horizontal Only)"));
	_add_row_button(axis_row_0, make_preset(CanvasItem::LAYOUT_ALIGN_END, CanvasItem::LAYOUT_ALIGN_KEEP), TTRC("Right Edge (Horizontal Only)"));

	HBoxContainer *axis_row_1 = _add_row(main_vb);
	_add_row_button(axis_row_1, make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_BEGIN), TTRC("Top Edge (Vertical Only)"));
	_add_row_button(axis_row_1, make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_CENTER), TTRC("Vertical Center (Vertical Only)"));
	_add_row_button(axis_row_1, make_preset(CanvasItem::LAYOUT_ALIGN_KEEP, CanvasItem::LAYOUT_ALIGN_END), TTRC("Bottom Edge (Vertical Only)"));
}

void Node2DLayoutToolbar::_align_selected(int p_horizontal, int p_vertical) {
	const CanvasItem::LayoutAlign horizontal_align = (CanvasItem::LayoutAlign)p_horizontal;
	const CanvasItem::LayoutAlign vertical_align = (CanvasItem::LayoutAlign)p_vertical;
	const Vector2 margin = Vector2(margin_spin_box->get_value(), margin_spin_box->get_value());

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Align Nodes"));
	for (Node *E : editor_selection->get_top_selected_node_list()) {
		if (!Object::cast_to<CanvasItem>(E) || !E->is_inside_tree() || CanvasItemManipulator::is_node_locked(E)) {
			continue;
		}
		if (Node2D *node_2d = Object::cast_to<Node2D>(E)) {
			undo_redo->add_do_property(node_2d, "position", node_2d->get_aligned_position(horizontal_align, vertical_align, margin));
			undo_redo->add_undo_property(node_2d, "position", node_2d->get_position());
		} else if (Control *control = Object::cast_to<Control>(E); control && _is_alignable_control(control)) {
			// Moving keeps the anchors, so the offsets are what changes.
			const Point2 new_position = control->get_aligned_position(horizontal_align, vertical_align, margin);
			undo_redo->add_do_method(control, "set_position", new_position, false);
			for (int i = 0; i < 4; i++) {
				undo_redo->add_undo_method(control, "set_offset", i, control->get_offset((Side)i));
			}
		}
	}
	undo_redo->commit_action();
}

bool Node2DLayoutToolbar::_is_alignable_control(const Control *p_control) {
	// A Container places its children itself.
	return !Object::cast_to<Container>(p_control->get_parent());
}

void Node2DLayoutToolbar::_anchors_preset_selected(int p_preset) {
	const real_t margin = anchors_margin_spin_box->get_value();

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Change Node2D Anchors and Offsets"));
	for (Node *E : editor_selection->get_top_selected_node_list()) {
		Node2D *node_2d = Object::cast_to<Node2D>(E);
		if (!node_2d || !node_2d->is_inside_tree() || CanvasItemManipulator::is_node_locked(node_2d)) {
			continue;
		}
		undo_redo->add_do_method(node_2d, "set_layout_anchors_and_offsets_preset", p_preset, margin);
		undo_redo->add_undo_method(node_2d, "_edit_set_state", node_2d->_edit_get_state());
	}
	undo_redo->commit_action();

	_selection_changed();
}

void Node2DLayoutToolbar::_aspect_selected(int p_aspect) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Change Node2D Aspect"));
	for (Node *E : editor_selection->get_top_selected_node_list()) {
		Node2D *node_2d = Object::cast_to<Node2D>(E);
		if (!node_2d || !node_2d->is_inside_tree() || CanvasItemManipulator::is_node_locked(node_2d)) {
			continue;
		}
		// Keeping a ratio needs anchors; switching to them keeps the node where it is, so its own rectangle is the area.
		undo_redo->add_do_property(node_2d, "layout_mode", Node2D::LAYOUT_MODE_ANCHORS);
		undo_redo->add_do_property(node_2d, "layout_aspect", p_aspect);
		undo_redo->add_undo_method(node_2d, "_edit_set_state", node_2d->_edit_get_state());
		undo_redo->add_undo_property(node_2d, "layout_aspect", node_2d->get_layout_aspect());
	}
	undo_redo->commit_action();

	_selection_changed();
}

void Node2DLayoutToolbar::_selection_changed() {
	bool has_alignable = false;
	bool has_node_2d = false;
	bool same_preset = true;
	int preset = -1;
	for (const KeyValue<ObjectID, Object *> &E : editor_selection->get_selection()) {
		Object *object = ObjectDB::get_instance(E.key);
		const Control *control = Object::cast_to<Control>(object);
		if (const Node2D *node_2d = Object::cast_to<Node2D>(object)) {
			const int node_preset = node_2d->get("layout_anchors_preset");
			if (!has_node_2d) {
				preset = node_preset;
			} else if (node_preset != preset) {
				same_preset = false;
			}
			has_node_2d = true;
			has_alignable = true;
		} else if (control && _is_alignable_control(control)) {
			has_alignable = true;
		}
	}
	anchors_button->set_visible(has_node_2d);
	anchors_picker->set_selected_preset(same_preset ? preset : -1);
	if (has_node_2d) {
		List<Node *> nodes_2d;
		for (Node *E : editor_selection->get_top_selected_node_list()) {
			if (Object::cast_to<Node2D>(E)) {
				nodes_2d.push_back(E);
			}
		}
		aspect_option->select(ControlEditorToolbar::get_shared_layout_aspect(nodes_2d));
	}
	set_visible(has_alignable);
}

SpinBox *Node2DLayoutToolbar::_add_margin_spin_box(VBoxContainer *p_box, const String &p_tooltip) {
	HBoxContainer *margin_hb = memnew(HBoxContainer);
	p_box->add_child(margin_hb);

	Label *margin_label = memnew(Label);
	margin_label->set_text(TTRC("Margin"));
	margin_label->set_h_size_flags(SIZE_EXPAND_FILL);
	margin_hb->add_child(margin_label);

	SpinBox *spin_box = memnew(SpinBox);
	spin_box->set_max(9999);
	spin_box->set_allow_greater(true);
	spin_box->set_allow_lesser(true);
	spin_box->set_suffix("px");
	spin_box->set_tooltip_text(p_tooltip);
	spin_box->set_accessibility_name(TTRC("Margin"));
	margin_hb->add_child(spin_box);
	return spin_box;
}

void Node2DLayoutToolbar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			anchors_button->set_button_icon(get_editor_theme_icon(SNAME("Anchor")));
			align_button->set_button_icon(get_editor_theme_icon(SNAME("ControlLayout")));
		} break;
	}
}

Node2DLayoutToolbar::Node2DLayoutToolbar() {
	anchors_button = memnew(ControlEditorPopupButton);
	anchors_button->set_tooltip_text(TTRC("Anchor the selected Node2D nodes, as a Control is anchored: they keep their place and size in their closest parent that has a size, or in the viewport, when it is resized."));
	anchors_button->set_accessibility_name(TTRC("Node2D Anchors"));
	add_child(anchors_button);

	Label *anchors_label = memnew(Label);
	anchors_label->set_text(TTRC("Anchor preset"));
	anchors_button->get_popup_hbox()->add_child(anchors_label);

	anchors_picker = memnew(AnchorPresetPicker);
	anchors_picker->set_h_size_flags(SIZE_SHRINK_CENTER);
	anchors_button->get_popup_hbox()->add_child(anchors_picker);
	anchors_picker->connect("anchors_preset_selected", callable_mp(this, &Node2DLayoutToolbar::_anchors_preset_selected));

	anchors_button->get_popup_hbox()->add_child(memnew(HSeparator));
	anchors_margin_spin_box = _add_margin_spin_box(anchors_button->get_popup_hbox(), TTRC("Distance to keep from the edges. Not used when centering."));
	aspect_option = ControlEditorToolbar::add_layout_aspect_option(anchors_button->get_popup_hbox(), TTRC("Keep an aspect ratio inside the area the anchors give: Fit shows all of the node, Cover fills the area. The ratio is the content's (a sprite's texture) or the box's unless one is set in the inspector."));
	aspect_option->connect(SceneStringName(item_selected), callable_mp(this, &Node2DLayoutToolbar::_aspect_selected));

	align_button = memnew(ControlEditorPopupButton);
	align_button->set_tooltip_text(TTRC("Align the selected Node2D and Control nodes inside their closest parent that has a size, or inside the viewport."));
	align_button->set_accessibility_name(TTRC("Align Nodes"));
	add_child(align_button);

	Label *align_label = memnew(Label);
	align_label->set_text(TTRC("Align in parent"));
	align_button->get_popup_hbox()->add_child(align_label);

	align_picker = memnew(Node2DAlignPicker);
	align_picker->set_h_size_flags(SIZE_SHRINK_CENTER);
	align_button->get_popup_hbox()->add_child(align_picker);
	align_picker->connect("alignment_selected", callable_mp(this, &Node2DLayoutToolbar::_align_selected));

	align_button->get_popup_hbox()->add_child(memnew(HSeparator));
	margin_spin_box = _add_margin_spin_box(align_button->get_popup_hbox(), TTRC("Distance to keep from the edge. Not used when centering."));

	editor_selection = EditorNode::get_singleton()->get_editor_selection();
	editor_selection->connect("selection_changed", callable_mp(this, &Node2DLayoutToolbar::_selection_changed));
}

Node2DLayoutEditorPlugin::Node2DLayoutEditorPlugin() {
	Node2DLayoutToolbar *toolbar = memnew(Node2DLayoutToolbar);
	toolbar->hide();
	add_control_to_container(CONTAINER_CANVAS_EDITOR_MENU, toolbar);
}
