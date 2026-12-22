/**************************************************************************/
/*  drop_zone_2d.h                                                        */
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

#ifndef PHYSICS_2D_DISABLED // For Shape2D.

#include "scene/2d/node_2d.h"
#include "scene/resources/2d/shape_2d.h"

class DropZone2DControl;

// A place in the 2D world that takes what Godot's drag and drop carries: from a Control, from a Node2D with _get_drag_data() and
// from an element of an HtmlView. An internal Control with the shape as its hit area takes part in the viewport's drag and
// drop, so the camera, touch and drags by keyboard or gamepad need nothing of their own here.
class DropZone2D : public Node2D {
	GDCLASS(DropZone2D, Node2D);

	friend class DropZone2DControl;

public:
	enum HighlightWhen {
		HIGHLIGHT_WHEN_DRAGGING,
		HIGHLIGHT_WHEN_OVER,
	};

private:
	Ref<Shape2D> shape;
	bool disabled = false;
	Callable accept_check;
	NodePath highlight;
	HighlightWhen highlight_when = HIGHLIGHT_WHEN_DRAGGING;

	DropZone2DControl *control = nullptr;

	bool dragging = false; // Something is being dragged, whether it fits here or not.
	bool possible = false; // ... and it could land here: drag_started was emitted.
	bool over = false; // ... and it is above this zone.
	Variant drag_data;
	ObjectID drag_source; // The HtmlView of a drag that is still inside its page, which the viewport knows nothing of.

	void _shape_changed();
	void _update_control();
	void _update_highlight();
	void _update_possible();
	void _end_drag();
	void _set_over(bool p_over);
	void _drop(const Point2 &p_point, const Variant &p_data);

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual LayoutContent _get_layout_content(Rect2 &r_rect) const override;

	GDVIRTUAL1RC(bool, _can_drop, Variant)

public:
#ifdef DEBUG_ENABLED
	virtual bool _edit_is_selected_on_click(const Point2 &p_point, double p_tolerance) const override;
#endif

	void set_shape(const Ref<Shape2D> &p_shape);
	Ref<Shape2D> get_shape() const { return shape; }
	void set_disabled(bool p_disabled);
	bool is_disabled() const { return disabled; }
	void set_accept_check(const Callable &p_check);
	Callable get_accept_check() const { return accept_check; }
	void set_highlight(const NodePath &p_path);
	NodePath get_highlight() const { return highlight; }
	void set_highlight_when(HighlightWhen p_when);
	HighlightWhen get_highlight_when() const { return highlight_when; }

	bool accepts(const Variant &p_data) const;
	bool is_drag_possible() const { return possible; }
	bool is_drag_over() const { return over; }

	// Drags the viewport does not know of, or not yet: inside a page (HtmlUI::DragDrop).
	static void page_drag_started(Node *p_source, const Variant &p_data);
	static void page_drag_ended(Node *p_source);
	// A keyboard or gamepad drag moved away from this Control, which no pointer tells it.
	static void drag_left_control(Control *p_control);

	PackedStringArray get_configuration_warnings() const override;

	~DropZone2D();
};

VARIANT_ENUM_CAST(DropZone2D::HighlightWhen);

#endif // PHYSICS_2D_DISABLED
