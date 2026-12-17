/**************************************************************************/
/*  node_2d_layout_editor_plugin.h                                        */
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

#include "editor/plugins/editor_plugin.h"
#include "editor/scene/gui/control_editor_plugin.h"
#include "scene/2d/node_2d.h"

class EditorSelection;
class OptionButton;
class SpinBox;

class Node2DAlignPicker : public ControlEditorPresetPicker {
	GDCLASS(Node2DAlignPicker, ControlEditorPresetPicker);

	virtual void _preset_button_pressed(const int p_preset) override;

	HBoxContainer *_add_row(VBoxContainer *p_box);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static constexpr int make_preset(CanvasItem::LayoutAlign p_horizontal, CanvasItem::LayoutAlign p_vertical) { return p_horizontal * 4 + p_vertical; }

	Node2DAlignPicker();
};

class Node2DLayoutToolbar : public HBoxContainer {
	GDCLASS(Node2DLayoutToolbar, HBoxContainer);

	EditorSelection *editor_selection = nullptr;

	ControlEditorPopupButton *anchors_button = nullptr;
	AnchorPresetPicker *anchors_picker = nullptr;
	SpinBox *anchors_margin_spin_box = nullptr;
	OptionButton *aspect_option = nullptr;

	ControlEditorPopupButton *align_button = nullptr;
	Node2DAlignPicker *align_picker = nullptr;
	SpinBox *margin_spin_box = nullptr;

	static bool _is_alignable_control(const Control *p_control);
	void _align_selected(int p_horizontal, int p_vertical);
	void _anchors_preset_selected(int p_preset);
	void _aspect_selected(int p_aspect);
	static SpinBox *_add_margin_spin_box(VBoxContainer *p_box, const String &p_tooltip);
	void _selection_changed();

protected:
	void _notification(int p_what);

public:
	Node2DLayoutToolbar();
};

class Node2DLayoutEditorPlugin : public EditorPlugin {
	GDCLASS(Node2DLayoutEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "Node2DLayout"; }

	Node2DLayoutEditorPlugin();
};
