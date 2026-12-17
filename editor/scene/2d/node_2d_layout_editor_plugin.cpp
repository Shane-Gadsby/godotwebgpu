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
#include "scene/gui/label.h"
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
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopLeft")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterTop")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopRight")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterLeft")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenter")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterRight")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomLeft")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignCenterBottom")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomRight")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignLeftWide")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignVCenterWide")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_KEEP)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignRightWide")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_BEGIN)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignTopWide")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_CENTER)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignHCenterWide")));
			preset_buttons[make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_END)]->set_button_icon(get_editor_theme_icon(SNAME("ControlAlignBottomWide")));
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
	_add_row_button(row_0, make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN), TTRC("Top Left"));
	_add_row_button(row_0, make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_BEGIN), TTRC("Center Top"));
	_add_row_button(row_0, make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_BEGIN), TTRC("Top Right"));

	HBoxContainer *row_1 = _add_row(main_vb);
	_add_row_button(row_1, make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_CENTER), TTRC("Center Left"));
	_add_row_button(row_1, make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_CENTER), TTRC("Center"));
	_add_row_button(row_1, make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_CENTER), TTRC("Center Right"));

	HBoxContainer *row_2 = _add_row(main_vb);
	_add_row_button(row_2, make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_END), TTRC("Bottom Left"));
	_add_row_button(row_2, make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_END), TTRC("Center Bottom"));
	_add_row_button(row_2, make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_END), TTRC("Bottom Right"));

	_add_separator(main_vb, memnew(HSeparator));

	HBoxContainer *axis_row_0 = _add_row(main_vb);
	_add_row_button(axis_row_0, make_preset(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_KEEP), TTRC("Left Edge (Horizontal Only)"));
	_add_row_button(axis_row_0, make_preset(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_KEEP), TTRC("Horizontal Center (Horizontal Only)"));
	_add_row_button(axis_row_0, make_preset(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_KEEP), TTRC("Right Edge (Horizontal Only)"));

	HBoxContainer *axis_row_1 = _add_row(main_vb);
	_add_row_button(axis_row_1, make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_BEGIN), TTRC("Top Edge (Vertical Only)"));
	_add_row_button(axis_row_1, make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_CENTER), TTRC("Vertical Center (Vertical Only)"));
	_add_row_button(axis_row_1, make_preset(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_END), TTRC("Bottom Edge (Vertical Only)"));
}

void Node2DLayoutToolbar::_align_selected(int p_horizontal, int p_vertical) {
	const Node2D::LayoutAlign horizontal_align = (Node2D::LayoutAlign)p_horizontal;
	const Node2D::LayoutAlign vertical_align = (Node2D::LayoutAlign)p_vertical;
	const Vector2 margin = Vector2(margin_spin_box->get_value(), margin_spin_box->get_value());

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Align Node2D"));
	for (Node *E : editor_selection->get_top_selected_node_list()) {
		Node2D *node = Object::cast_to<Node2D>(E);
		if (!node || !node->is_inside_tree() || CanvasItemManipulator::is_node_locked(node)) {
			continue;
		}
		undo_redo->add_do_property(node, "position", node->get_aligned_position(horizontal_align, vertical_align, margin));
		undo_redo->add_undo_property(node, "position", node->get_position());
	}
	undo_redo->commit_action();
}

void Node2DLayoutToolbar::_selection_changed() {
	bool has_node_2d = false;
	for (const KeyValue<ObjectID, Object *> &E : editor_selection->get_selection()) {
		if (ObjectDB::get_instance<Node2D>(E.key)) {
			has_node_2d = true;
			break;
		}
	}
	set_visible(has_node_2d);
}

void Node2DLayoutToolbar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			align_button->set_button_icon(get_editor_theme_icon(SNAME("ControlLayout")));
		} break;
	}
}

Node2DLayoutToolbar::Node2DLayoutToolbar() {
	align_button = memnew(ControlEditorPopupButton);
	align_button->set_tooltip_text(TTRC("Align the selected Node2D nodes inside their closest parent that has a size, or inside the viewport."));
	align_button->set_accessibility_name(TTRC("Align Node2D"));
	add_child(align_button);

	Label *align_label = memnew(Label);
	align_label->set_text(TTRC("Align in parent"));
	align_button->get_popup_hbox()->add_child(align_label);

	align_picker = memnew(Node2DAlignPicker);
	align_picker->set_h_size_flags(SIZE_SHRINK_CENTER);
	align_button->get_popup_hbox()->add_child(align_picker);
	align_picker->connect("alignment_selected", callable_mp(this, &Node2DLayoutToolbar::_align_selected));

	align_button->get_popup_hbox()->add_child(memnew(HSeparator));

	HBoxContainer *margin_hb = memnew(HBoxContainer);
	align_button->get_popup_hbox()->add_child(margin_hb);

	Label *margin_label = memnew(Label);
	margin_label->set_text(TTRC("Margin"));
	margin_label->set_h_size_flags(SIZE_EXPAND_FILL);
	margin_hb->add_child(margin_label);

	margin_spin_box = memnew(SpinBox);
	margin_spin_box->set_max(9999);
	margin_spin_box->set_allow_greater(true);
	margin_spin_box->set_allow_lesser(true);
	margin_spin_box->set_suffix("px");
	margin_spin_box->set_tooltip_text(TTRC("Distance to keep from the edge. Not used when centering."));
	margin_spin_box->set_accessibility_name(TTRC("Margin"));
	margin_hb->add_child(margin_spin_box);

	editor_selection = EditorNode::get_singleton()->get_editor_selection();
	editor_selection->connect("selection_changed", callable_mp(this, &Node2DLayoutToolbar::_selection_changed));
}

Node2DLayoutEditorPlugin::Node2DLayoutEditorPlugin() {
	Node2DLayoutToolbar *toolbar = memnew(Node2DLayoutToolbar);
	toolbar->hide();
	add_control_to_container(CONTAINER_CANVAS_EDITOR_MENU, toolbar);
}
