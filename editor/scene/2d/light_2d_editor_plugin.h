/**************************************************************************/
/*  light_2d_editor_plugin.h                                              */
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
#include "scene/2d/light_2d.h"

class CanvasItemEditor;

// Handles for a shaped PointLight2D in the 2D editor (board task 540): the radius, the cone's angles, a rectangle's size and fade,
// a line's length and width. Each drag is one undo action.
class PointLight2DEditor : public Control {
	GDCLASS(PointLight2DEditor, Control);

	enum HandleKind {
		HANDLE_RADIUS,
		HANDLE_INNER_RADIUS,
		HANDLE_CONE_ANGLE,
		HANDLE_CONE_INNER_ANGLE,
		HANDLE_RECT_WIDTH,
		HANDLE_RECT_HEIGHT,
		HANDLE_RECT_SIZE,
		HANDLE_FALLOFF_DISTANCE,
		HANDLE_LINE_LENGTH,
		HANDLE_LINE_WIDTH,
		HANDLE_POLYGON_POINT, // A point of the polygon: drag to move, right click to remove.
		HANDLE_POLYGON_EDGE, // The middle of an edge: drag to add a point there.
	};

	struct Handle {
		HandleKind kind;
		Vector2 position; // In the light's local space, where the light's texture offset is already applied.
		int index = 0; // Polygon handles: the point, or the edge's first point.
	};

	CanvasItemEditor *canvas_item_editor = nullptr;
	PointLight2D *node = nullptr;

	Vector<Handle> handles;
	int hover_handle = -1;
	int edit_handle = -1;
	HandleKind drag_kind = HANDLE_RADIUS; // What the drag changes: an edge handle turns into a point handle once it has added its point.
	int drag_index = 0;
	bool pressed = false;
	real_t grab_threshold = 8;
	Transform2D original_transform;
	Vector2 original_mouse_pos;
	Dictionary original; // Property name to value, for the properties the handle changes.
	Variant shown_state; // What the overlay last drew, to redraw when the inspector changes it.

	void _update_handles();
	Variant _get_state() const;
	void _set_handle(HandleKind p_kind, int p_index, const Vector2 &p_local);
	void _remove_polygon_point(int p_index);
	PackedStringArray _get_handle_properties(HandleKind p_kind) const;
	void _update_hover(const Vector2 &p_mouse_pos);
	void _begin_drag(const Vector2 &p_from_point);
	void _drag_handle(const Vector2 &p_to_point);
	void _end_drag(bool p_commit);
	void _cancel_drag();
	void _commit();
	bool _is_active() const;

protected:
	void _notification(int p_what);
	void _node_removed(Node *p_node);

public:
	bool forward_canvas_gui_input(const Ref<InputEvent> &p_event);
	void forward_canvas_draw_over_viewport(Control *p_overlay);
	void edit(Node *p_node);

	PointLight2DEditor();
};

class PointLight2DEditorPlugin : public EditorPlugin {
	GDCLASS(PointLight2DEditorPlugin, EditorPlugin);

	PointLight2DEditor *light_editor = nullptr;

public:
	virtual bool forward_canvas_gui_input(const Ref<InputEvent> &p_event) override { return light_editor->forward_canvas_gui_input(p_event); }
	virtual void forward_canvas_draw_over_viewport(Control *p_overlay) override { light_editor->forward_canvas_draw_over_viewport(p_overlay); }

	virtual String get_plugin_name() const override { return "PointLight2D"; }
	virtual void edit(Object *p_obj) override;
	virtual bool handles(Object *p_obj) const override;
	virtual void make_visible(bool p_visible) override;

	PointLight2DEditorPlugin();
};
