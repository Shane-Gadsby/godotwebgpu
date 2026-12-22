/**************************************************************************/
/*  drop_zone_2d.cpp                                                      */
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

#include "drop_zone_2d.h"

#ifndef PHYSICS_2D_DISABLED

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

static const char *DROP_ZONES_GROUP = "_drop_zones_2d";

// The part of a zone that the viewport's drag and drop sees. It only has an area while something is dragged that the zone takes,
// so it never stands in the way of clicks, hovering or a drag that is for something behind it.
class DropZone2DControl : public Control {
	GDSOFTCLASS(DropZone2DControl, Control);

	friend class DropZone2D;

	DropZone2D *zone = nullptr;

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_MOUSE_EXIT) {
			zone->_set_over(false);
		}
	}

public:
	virtual bool has_point(const Point2 &p_point) const override {
		return zone->dragging && zone->shape.is_valid() && zone->shape->_edit_is_selected_on_click(p_point + get_position(), 0.0) && zone->accepts(zone->drag_data);
	}

	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override {
		const bool ok = zone->accepts(p_data);
		if (ok) {
			zone->_update_possible(); // A check that changed its mind since the last frame.
		}
		zone->_set_over(ok);
		return ok;
	}

	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override {
		zone->_drop(p_point + get_position(), p_data);
	}
};

void DropZone2D::_shape_changed() {
	_layout_content_changed();
	_update_control();
}

void DropZone2D::_update_control() {
	if (!control) {
		return;
	}
	const Rect2 rect = shape.is_valid() ? shape->get_rect() : Rect2();
	control->set_position(rect.position);
	control->set_size(rect.size);
}

void DropZone2D::_update_highlight() {
	if (!is_inside_tree() || is_part_of_edited_scene() || highlight.is_empty()) {
		return;
	}
	CanvasItem *item = Object::cast_to<CanvasItem>(get_node_or_null(highlight));
	if (item) {
		item->set_visible(highlight_when == HIGHLIGHT_WHEN_OVER ? over : possible);
	}
}

void DropZone2D::_update_possible() {
	const bool now = dragging && accepts(drag_data);
	if (now == possible) {
		return;
	}
	if (!now) {
		_set_over(false);
	}
	possible = now;
	_update_highlight();
	if (now) {
		emit_signal(SNAME("drag_started"), drag_data);
	} else {
		emit_signal(SNAME("drag_ended"));
	}
}

void DropZone2D::_end_drag() {
	if (!dragging) {
		return;
	}
	dragging = false;
	drag_source = ObjectID();
	set_process_internal(false);
	_update_possible();
	drag_data = Variant();
}

void DropZone2D::_set_over(bool p_over) {
	if (over == p_over) {
		return;
	}
	over = p_over;
	_update_highlight();
	if (over) {
		emit_signal(SNAME("drag_entered"), drag_data);
	} else {
		emit_signal(SNAME("drag_exited"));
	}
}

void DropZone2D::_drop(const Point2 &p_point, const Variant &p_data) {
	_set_over(false);
	emit_signal(SNAME("dropped"), p_data, p_point);
}

bool DropZone2D::accepts(const Variant &p_data) const {
	if (disabled || shape.is_null() || !is_inside_tree() || !is_visible_in_tree()) {
		return false;
	}
	bool ok = false;
	if (GDVIRTUAL_CALL(_can_drop, p_data, ok)) {
		return ok;
	}
	if (!accept_check.is_null()) {
		ERR_FAIL_COND_V_MSG(!accept_check.is_valid(), false, vformat("The accept_check of %s is not valid any more: nothing can be dropped here.", String(get_path())));
		const Variant *args[1] = { &p_data };
		Variant result;
		Callable::CallError err;
		accept_check.callp(args, 1, result, err);
		ERR_FAIL_COND_V_MSG(err.error != Callable::CallError::CALL_OK, false, vformat("Error calling the accept_check of %s: %s.", String(get_path()), Variant::get_callable_error_text(accept_check, args, 1, err)));
		return result.booleanize();
	}
	return true;
}

void DropZone2D::page_drag_started(Node *p_source, const Variant &p_data) {
	if (!p_source->is_inside_tree()) {
		return;
	}
	Vector<Node *> zones = p_source->get_tree()->get_nodes_in_group(DROP_ZONES_GROUP);
	for (Node *node : zones) {
		DropZone2D *zone = Object::cast_to<DropZone2D>(node);
		if (zone && zone->get_viewport() == p_source->get_viewport()) {
			zone->dragging = true;
			zone->drag_data = p_data;
			zone->drag_source = p_source->get_instance_id();
			zone->set_process_internal(true);
			zone->_update_possible();
		}
	}
}

void DropZone2D::page_drag_ended(Node *p_source) {
	if (!p_source->is_inside_tree()) {
		return; // The zones notice by themselves.
	}
	Vector<Node *> zones = p_source->get_tree()->get_nodes_in_group(DROP_ZONES_GROUP);
	for (Node *node : zones) {
		DropZone2D *zone = Object::cast_to<DropZone2D>(node);
		if (zone && zone->drag_source == p_source->get_instance_id()) {
			zone->_end_drag();
		}
	}
}

void DropZone2D::drag_left_control(Control *p_control) {
	DropZone2DControl *c = Object::cast_to<DropZone2DControl>(p_control);
	if (c) {
		c->zone->_set_over(false);
	}
}

void DropZone2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (is_part_of_edited_scene()) {
				break;
			}
			add_to_group(DROP_ZONES_GROUP);
			if (!control) {
				control = memnew(DropZone2DControl);
				control->zone = this;
				add_child(control, false, INTERNAL_MODE_BACK);
			}
			_update_control();
		} break;

		case NOTIFICATION_READY: {
			_update_highlight();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_end_drag();
			if (is_in_group(DROP_ZONES_GROUP)) {
				remove_from_group(DROP_ZONES_GROUP);
			}
		} break;

		case NOTIFICATION_DRAG_BEGIN: {
			if (is_part_of_edited_scene()) {
				break;
			}
			dragging = true;
			drag_data = get_viewport()->gui_get_drag_data();
			set_process_internal(true);
			_update_possible();
		} break;

		case NOTIFICATION_DRAG_END: {
			_end_drag();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			if (drag_source.is_valid() && !ObjectDB::get_instance(drag_source) && !get_viewport()->gui_is_dragging()) {
				_end_drag(); // The page went away in the middle of its drag.
				break;
			}
			_update_possible();
		} break;

		case NOTIFICATION_DRAW: {
			if (shape.is_valid() && Engine::get_singleton()->is_editor_hint()) {
				Color color(0.55, 0.85, 0.45, 0.35);
				if (disabled) {
					const float v = color.get_v();
					color = Color(v, v, v, color.a * 0.5);
				}
				shape->draw(get_canvas_item(), color);
			}
		} break;
	}
}

#ifdef DEBUG_ENABLED
bool DropZone2D::_edit_is_selected_on_click(const Point2 &p_point, double p_tolerance) const {
	return shape.is_valid() && shape->_edit_is_selected_on_click(p_point, p_tolerance);
}
#endif

Node2D::LayoutContent DropZone2D::_get_layout_content(Rect2 &r_rect) const {
	if (shape.is_valid()) {
		r_rect = shape->get_rect();
	}
	return LAYOUT_CONTENT_FIXED;
}

void DropZone2D::set_shape(const Ref<Shape2D> &p_shape) {
	if (shape == p_shape) {
		return;
	}
	if (shape.is_valid()) {
		shape->disconnect_changed(callable_mp(this, &DropZone2D::_shape_changed));
	}
	shape = p_shape;
	if (shape.is_valid()) {
		shape->connect_changed(callable_mp(this, &DropZone2D::_shape_changed));
	}
	_shape_changed();
	update_configuration_warnings();
}

void DropZone2D::set_disabled(bool p_disabled) {
	if (disabled == p_disabled) {
		return;
	}
	disabled = p_disabled;
	queue_redraw();
	if (dragging) {
		_update_possible();
	}
}

void DropZone2D::set_accept_check(const Callable &p_check) {
	accept_check = p_check;
	if (dragging) {
		_update_possible();
	}
}

void DropZone2D::set_highlight(const NodePath &p_path) {
	highlight = p_path;
	if (is_ready()) {
		_update_highlight();
	}
}

void DropZone2D::set_highlight_when(HighlightWhen p_when) {
	highlight_when = p_when;
	if (is_ready()) {
		_update_highlight();
	}
}

PackedStringArray DropZone2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();
	if (shape.is_null()) {
		warnings.push_back(RTR("Nothing can be dropped here without a shape. Create one in the Shape property."));
	}
	return warnings;
}

void DropZone2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &DropZone2D::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &DropZone2D::get_shape);
	ClassDB::bind_method(D_METHOD("set_disabled", "disabled"), &DropZone2D::set_disabled);
	ClassDB::bind_method(D_METHOD("is_disabled"), &DropZone2D::is_disabled);
	ClassDB::bind_method(D_METHOD("set_accept_check", "check"), &DropZone2D::set_accept_check);
	ClassDB::bind_method(D_METHOD("get_accept_check"), &DropZone2D::get_accept_check);
	ClassDB::bind_method(D_METHOD("set_highlight", "path"), &DropZone2D::set_highlight);
	ClassDB::bind_method(D_METHOD("get_highlight"), &DropZone2D::get_highlight);
	ClassDB::bind_method(D_METHOD("set_highlight_when", "when"), &DropZone2D::set_highlight_when);
	ClassDB::bind_method(D_METHOD("get_highlight_when"), &DropZone2D::get_highlight_when);
	ClassDB::bind_method(D_METHOD("accepts", "data"), &DropZone2D::accepts);
	ClassDB::bind_method(D_METHOD("is_drag_possible"), &DropZone2D::is_drag_possible);
	ClassDB::bind_method(D_METHOD("is_drag_over"), &DropZone2D::is_drag_over);

	GDVIRTUAL_BIND(_can_drop, "data");

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shape", PROPERTY_HINT_RESOURCE_TYPE, Shape2D::get_class_static()), "set_shape", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "disabled"), "set_disabled", "is_disabled");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "accept_check", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_accept_check", "get_accept_check");
	ADD_PROPERTY_DEFAULT("accept_check", Callable()); // Not stored or shown, so not in the property list the class reference reads defaults from.
	ADD_GROUP("Highlight", "highlight");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "highlight", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "CanvasItem"), "set_highlight", "get_highlight");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "highlight_when", PROPERTY_HINT_ENUM, "Dragging,Over"), "set_highlight_when", "get_highlight_when");

	ADD_SIGNAL(MethodInfo("drag_started", PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("drag_ended"));
	ADD_SIGNAL(MethodInfo("drag_entered", PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("drag_exited"));
	ADD_SIGNAL(MethodInfo("dropped", PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT), PropertyInfo(Variant::VECTOR2, "position")));

	BIND_ENUM_CONSTANT(HIGHLIGHT_WHEN_DRAGGING);
	BIND_ENUM_CONSTANT(HIGHLIGHT_WHEN_OVER);
}

DropZone2D::~DropZone2D() {
	if (shape.is_valid()) {
		shape->disconnect_changed(callable_mp(this, &DropZone2D::_shape_changed));
	}
}

#endif // PHYSICS_2D_DISABLED
