/**************************************************************************/
/*  node_2d.cpp                                                           */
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

#include "node_2d.h"

#include "core/input/input_event.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/walk_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/bit_map.h"
#include "servers/display/accessibility_server.h"
#include "servers/rendering/rendering_server.h"

#ifdef DEBUG_ENABLED
Dictionary Node2D::_edit_get_state() const {
	Dictionary state;
	state["position"] = get_position();
	state["rotation"] = get_rotation();
	state["scale"] = get_scale();
	state["skew"] = get_skew();
	state["layout_box_size"] = layout_box_size;
	state["layout_origin"] = layout_origin;
	state["layout_mode"] = layout_mode;
	state["layout_anchors"] = Vector4(layout_anchor[0], layout_anchor[1], layout_anchor[2], layout_anchor[3]);
	state["layout_offsets"] = Vector4(layout_offset[0], layout_offset[1], layout_offset[2], layout_offset[3]);

	return state;
}

void Node2D::_edit_set_state(const Dictionary &p_state) {
	position = p_state["position"];
	rotation = p_state["rotation"];
	scale = p_state["scale"];
	skew = p_state["skew"];

	// Restores the state exactly as it was saved: nothing is applied or recalculated on the way.
	const bool was_applying = layout_anchors_applying;
	layout_anchors_applying = true;

	_update_transform();

	set_layout_box_size(p_state.get("layout_box_size", layout_box_size));
	set_layout_origin(p_state.get("layout_origin", layout_origin));

	if (p_state.has("layout_mode")) {
		set_layout_mode((LayoutMode)(int)p_state["layout_mode"]);
		const Vector4 anchors = p_state.get("layout_anchors", Vector4());
		const Vector4 offsets = p_state.get("layout_offsets", Vector4());
		for (int i = 0; i < 4; i++) {
			layout_anchor[i] = anchors[i];
			layout_offset[i] = offsets[i];
		}
	}

	layout_anchors_applying = was_applying;
}

void Node2D::_edit_set_position(const Point2 &p_position) {
	set_position(p_position);
}

Point2 Node2D::_edit_get_position() const {
	return position;
}

void Node2D::_edit_set_scale(const Size2 &p_scale) {
	set_scale(p_scale);
}

Size2 Node2D::_edit_get_scale() const {
	return scale;
}

void Node2D::_edit_set_rotation(real_t p_rotation) {
	rotation = p_rotation;
	_update_transform();
}

real_t Node2D::_edit_get_rotation() const {
	return rotation;
}

bool Node2D::_edit_use_rotation() const {
	return true;
}

void Node2D::_edit_set_rect(const Rect2 &p_edit_rect) {
	ERR_FAIL_COND(!_edit_use_rect());

	Rect2 r = _edit_get_rect();

	if (layout_fit_children && _is_layout_box_used()) {
		return; // The children decide the size.
	}
	if (_is_layout_box_used() && r == _get_layout_box()) {
		// Resize the box itself, so that children keep their scale.
		const Rect2 box = p_edit_rect.abs();
		Transform2D box_xform;
		box_xform.set_rotation_scale_and_skew(rotation, scale, skew);
		position += box_xform.xform(box.position + box.size * layout_origin);
		_update_transform();
		set_layout_box_size(box.size);
		return;
	}

	Vector2 zero_offset;
	Size2 new_scale(1, 1);

	if (r.size.x != 0) {
		zero_offset.x = -r.position.x / r.size.x;
		new_scale.x = p_edit_rect.size.x / r.size.x;
	}

	if (r.size.y != 0) {
		zero_offset.y = -r.position.y / r.size.y;
		new_scale.y = p_edit_rect.size.y / r.size.y;
	}

	Point2 new_pos = p_edit_rect.position + p_edit_rect.size * zero_offset;

	Transform2D postxf;
	postxf.set_rotation_scale_and_skew(rotation, scale, skew);
	new_pos = postxf.xform(new_pos);

	position += new_pos;
	scale *= new_scale;

	_update_transform();
}

Rect2 Node2D::_edit_get_rect() const {
	return _is_layout_box_used() ? _get_layout_box() : Rect2();
}

bool Node2D::_edit_use_rect() const {
	return _is_layout_box_used();
}
#endif // DEBUG_ENABLED

void Node2D::_set_xform_dirty(bool p_dirty) const {
	if (is_group_processing()) {
		if (p_dirty) {
			xform_dirty.mt.set();
		} else {
			xform_dirty.mt.clear();
		}
	} else {
		xform_dirty.st = p_dirty;
	}
}

void Node2D::_update_xform_values() const {
	rotation = transform.get_rotation();
	skew = transform.get_skew();
	position = transform.columns[2];
	scale = transform.get_scale();
	_set_xform_dirty(false);
}

void Node2D::_update_drawn_transform() {
	if (!_is_using_identity_transform()) {
		RenderingServer::get_singleton()->canvas_item_set_transform(get_canvas_item(), _with_visual_effects(transform));
	}
}

void Node2D::_update_transform() {
	transform.set_rotation_scale_and_skew(rotation, scale, skew);
	transform.columns[2] = position;

	RenderingServer::get_singleton()->canvas_item_set_transform(get_canvas_item(), _with_visual_effects(transform));

	_notify_transform();

	// Moving or scaling an anchored node keeps its anchors and changes its offsets, as with a Control.
	_layout_anchors_store_offsets();
	_notify_layout_parent();
}

void Node2D::reparent(RequiredParam<Node> p_parent, bool p_keep_global_transform) {
	ERR_THREAD_GUARD;
	if (p_keep_global_transform) {
		Transform2D temp = get_global_transform();
		Node::reparent(p_parent);
		set_global_transform(temp);
	} else {
		Node::reparent(p_parent);
	}
}

void Node2D::set_position(const Point2 &p_pos) {
	ERR_THREAD_GUARD;
	if (_is_xform_dirty()) {
		_update_xform_values();
	}
	position = p_pos;
	_update_transform();
}

void Node2D::set_rotation(real_t p_radians) {
	ERR_THREAD_GUARD;
	if (_is_xform_dirty()) {
		_update_xform_values();
	}
	rotation = p_radians;
	_update_transform();
}

void Node2D::set_rotation_degrees(real_t p_degrees) {
	ERR_THREAD_GUARD;
	set_rotation(Math::deg_to_rad(p_degrees));
}

void Node2D::set_skew(real_t p_radians) {
	ERR_THREAD_GUARD;
	if (_is_xform_dirty()) {
		_update_xform_values();
	}
	skew = p_radians;
	_update_transform();
}

void Node2D::set_scale(const Size2 &p_scale) {
	ERR_THREAD_GUARD;
	if (_is_xform_dirty()) {
		_update_xform_values();
	}
	scale = p_scale;
	// Avoid having 0 scale values, can lead to errors in physics and rendering.
	if (Math::is_zero_approx(scale.x)) {
		scale.x = CMP_EPSILON;
	}
	if (Math::is_zero_approx(scale.y)) {
		scale.y = CMP_EPSILON;
	}
	_update_transform();
}

Point2 Node2D::get_position() const {
	ERR_READ_THREAD_GUARD_V(Point2());
	if (_is_xform_dirty()) {
		_update_xform_values();
	}

	return position;
}

real_t Node2D::get_rotation() const {
	ERR_READ_THREAD_GUARD_V(0);
	if (_is_xform_dirty()) {
		_update_xform_values();
	}

	return rotation;
}

real_t Node2D::get_rotation_degrees() const {
	ERR_READ_THREAD_GUARD_V(0);
	return Math::rad_to_deg(get_rotation());
}

real_t Node2D::get_skew() const {
	ERR_READ_THREAD_GUARD_V(0);
	if (_is_xform_dirty()) {
		_update_xform_values();
	}

	return skew;
}

Size2 Node2D::get_scale() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	if (_is_xform_dirty()) {
		_update_xform_values();
	}

	return scale;
}

Transform2D Node2D::get_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return transform;
}

void Node2D::rotate(real_t p_radians) {
	ERR_THREAD_GUARD;
	set_rotation(get_rotation() + p_radians);
}

void Node2D::translate(const Vector2 &p_amount) {
	ERR_THREAD_GUARD;
	set_position(get_position() + p_amount);
}

void Node2D::global_translate(const Vector2 &p_amount) {
	ERR_THREAD_GUARD;
	set_global_position(get_global_position() + p_amount);
}

void Node2D::apply_scale(const Size2 &p_amount) {
	ERR_THREAD_GUARD;
	set_scale(get_scale() * p_amount);
}

void Node2D::move_x(real_t p_delta, bool p_scaled) {
	ERR_THREAD_GUARD;
	Transform2D t = get_transform();
	Vector2 m = t[0];
	if (!p_scaled) {
		m.normalize();
	}
	set_position(t[2] + m * p_delta);
}

void Node2D::move_y(real_t p_delta, bool p_scaled) {
	ERR_THREAD_GUARD;
	Transform2D t = get_transform();
	Vector2 m = t[1];
	if (!p_scaled) {
		m.normalize();
	}
	set_position(t[2] + m * p_delta);
}

Point2 Node2D::get_global_position() const {
	ERR_READ_THREAD_GUARD_V(Point2());
	return get_global_transform().get_origin();
}

void Node2D::set_global_position(const Point2 &p_pos) {
	ERR_THREAD_GUARD;
	CanvasItem *parent = get_parent_item();
	if (parent) {
		Transform2D inv = parent->get_global_transform().affine_inverse();
		set_position(inv.xform(p_pos));
	} else {
		set_position(p_pos);
	}
}

real_t Node2D::get_global_rotation() const {
	ERR_READ_THREAD_GUARD_V(0);
	return get_global_transform().get_rotation();
}

real_t Node2D::get_global_rotation_degrees() const {
	ERR_READ_THREAD_GUARD_V(0);
	return Math::rad_to_deg(get_global_rotation());
}

real_t Node2D::get_global_skew() const {
	ERR_READ_THREAD_GUARD_V(0);
	return get_global_transform().get_skew();
}

void Node2D::set_global_rotation(const real_t p_radians) {
	ERR_THREAD_GUARD;
	CanvasItem *parent = get_parent_item();
	if (parent) {
		Transform2D parent_global_transform = parent->get_global_transform();
		Transform2D new_transform = parent_global_transform * get_transform();
		new_transform.set_rotation(p_radians);
		new_transform = parent_global_transform.affine_inverse() * new_transform;
		set_rotation(new_transform.get_rotation());
	} else {
		set_rotation(p_radians);
	}
}

void Node2D::set_global_rotation_degrees(const real_t p_degrees) {
	ERR_THREAD_GUARD;
	set_global_rotation(Math::deg_to_rad(p_degrees));
}

void Node2D::set_global_skew(const real_t p_radians) {
	ERR_THREAD_GUARD;
	CanvasItem *parent = get_parent_item();
	if (parent) {
		Transform2D parent_global_transform = parent->get_global_transform();
		Transform2D new_transform = parent_global_transform * get_transform();
		new_transform.set_skew(p_radians);
		new_transform = parent_global_transform.affine_inverse() * new_transform;
		set_skew(new_transform.get_skew());
	} else {
		set_skew(p_radians);
	}
}

Size2 Node2D::get_global_scale() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	return get_global_transform().get_scale();
}

void Node2D::set_global_scale(const Size2 &p_scale) {
	ERR_THREAD_GUARD;
	CanvasItem *parent = get_parent_item();
	if (parent) {
		Transform2D parent_global_transform = parent->get_global_transform();
		Transform2D new_transform = parent_global_transform * get_transform();
		new_transform.set_scale(p_scale);
		new_transform = parent_global_transform.affine_inverse() * new_transform;
		set_scale(new_transform.get_scale());
	} else {
		set_scale(p_scale);
	}
}

Ref<Walk2D> Node2D::walk_to(const Variant &p_target, const Dictionary &p_options) {
	ERR_MAIN_THREAD_GUARD_V(Ref<Walk2D>());
	return Walk2D::start(this, p_target, p_options);
}

Ref<Walk2D> Node2D::get_walk() const {
	return Walk2D::get_walk_of(this);
}

void Node2D::set_transform(const Transform2D &p_transform) {
	ERR_THREAD_GUARD;
	transform = p_transform;
	_set_xform_dirty(true);

	if (!_is_using_identity_transform()) {
		RenderingServer::get_singleton()->canvas_item_set_transform(get_canvas_item(), _with_visual_effects(transform));
	}

	_notify_transform();

	_layout_anchors_store_offsets();
}

void Node2D::set_global_transform(const Transform2D &p_transform) {
	ERR_THREAD_GUARD;
	CanvasItem *parent = get_parent_item();
	if (parent) {
		set_transform(parent->get_global_transform().affine_inverse() * p_transform);
	} else {
		set_transform(p_transform);
	}
}

Transform2D Node2D::get_relative_transform_to_parent(RequiredParam<const Node> p_parent) const {
	EXTRACT_PARAM_OR_FAIL_V(parent, p_parent, Transform2D());
	ERR_READ_THREAD_GUARD_V(Transform2D());
	if (parent == this) {
		return Transform2D();
	}

	Node2D *parent_2d = Object::cast_to<Node2D>(get_parent());

	ERR_FAIL_NULL_V(parent_2d, Transform2D());
	if (parent == parent_2d) {
		return get_transform();
	} else {
		return parent_2d->get_relative_transform_to_parent(parent) * get_transform();
	}
}

void Node2D::look_at(const Vector2 &p_pos) {
	ERR_THREAD_GUARD;
	rotate(get_angle_to(p_pos));
}

real_t Node2D::get_angle_to(const Vector2 &p_pos) const {
	ERR_READ_THREAD_GUARD_V(0);
	return (to_local(p_pos) * get_scale()).angle();
}

Point2 Node2D::to_local(const Point2 &p_global) const {
	ERR_READ_THREAD_GUARD_V(Point2());
	return get_global_transform().affine_inverse().xform(p_global);
}

Point2 Node2D::to_global(const Point2 &p_local) const {
	ERR_READ_THREAD_GUARD_V(Point2());
	return get_global_transform().xform(p_local);
}

void Node2D::_notification(int p_notification) {
	switch (p_notification) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_role(ae, AccessibilityServerEnums::AccessibilityRole::ROLE_CONTAINER);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			ERR_MAIN_THREAD_GUARD;

			if (get_viewport()) {
				get_parent()->connect(SNAME("child_order_changed"), callable_mp(get_viewport(), &Viewport::gui_set_root_order_dirty), CONNECT_REFERENCE_COUNTED);
			}
			_pointer_register();
			_input_focus_register();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			ERR_MAIN_THREAD_GUARD;

			if (get_viewport()) {
				get_parent()->disconnect(SNAME("child_order_changed"), callable_mp(get_viewport(), &Viewport::gui_set_root_order_dirty));
			}
			_pointer_unregister();
			_input_focus_unregister();
		} break;

		case NOTIFICATION_ENTER_CANVAS: {
			_pointer_bounds_changed(); // Another canvas: another coordinate space for the spatial index.
			if (layout_fit_children) {
				_layout_child_changed(); // Measured outside the tree, if at all, where it cannot wait for a texture's pixels.
			}
			if (layout_mode == LAYOUT_MODE_ANCHORS) {
				_layout_anchors_connect();
				_layout_anchors_apply();
			}
		} break;
		case NOTIFICATION_EXIT_CANVAS: {
			_layout_anchors_disconnect();
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			// An ancestor between this node and the rectangle it is anchored to may have moved.
			_layout_anchors_apply();
		} break;

		case NOTIFICATION_CHILD_ORDER_CHANGED: {
			_layout_child_changed(); // A child was added, removed or moved.
		} break;
	}
}

void Node2D::_pointer_register() {
	if (pointer_viewport || pointer_filter == Control::MOUSE_FILTER_IGNORE || !is_inside_tree()) {
		return;
	}
	if (is_part_of_edited_scene()) {
		return; // The editor's own input goes to the canvas editor, never to the edited scene.
	}
	pointer_viewport = get_viewport();
	if (pointer_viewport) {
		pointer_viewport->_pointer2d_add_target(this);
		pointer_bounds_notify = true;
		// A script attached later may bring its own hit shape.
		connect(CoreStringName(script_changed), callable_mp(this, &Node2D::_pointer_bounds_changed));
	}
}

bool Node2D::_pointer_hits_within_layout_rect() const {
	return !GDVIRTUAL_IS_OVERRIDDEN(_pointer_has_point);
}

void Node2D::_pointer_bounds_changed() {
	if (pointer_viewport) {
		pointer_viewport->_pointer2d_target_changed(pointer_target_slot);
	}
}

void Node2D::_pointer_unregister() {
	if (!pointer_viewport) {
		return;
	}
	Viewport *vp = pointer_viewport;
	pointer_bounds_notify = false;
	disconnect(CoreStringName(script_changed), callable_mp(this, &Node2D::_pointer_bounds_changed));
	vp->_pointer2d_remove_target(this);
	pointer_viewport = nullptr;
}

void Node2D::set_pointer_filter(Control::MouseFilter p_filter) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_filter, 3);
	if (pointer_filter == p_filter) {
		return;
	}
	pointer_filter = p_filter;
	if (pointer_filter == Control::MOUSE_FILTER_IGNORE) {
		_pointer_unregister();
	} else {
		_pointer_register();
	}
}

Control::MouseFilter Node2D::get_pointer_filter() const {
	return pointer_filter;
}

void Node2D::set_pointer_cursor_shape(Control::CursorShape p_shape) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(int(p_shape), Control::CURSOR_MAX);
	pointer_cursor_shape = p_shape;
}

Control::CursorShape Node2D::get_pointer_cursor_shape() const {
	return pointer_cursor_shape;
}

void Node2D::set_pointer_tooltip_text(const String &p_text) {
	ERR_MAIN_THREAD_GUARD;
	pointer_tooltip_text = p_text;
}

String Node2D::get_pointer_tooltip_text() const {
	return pointer_tooltip_text;
}

String Node2D::get_pointer_tooltip(const Point2 &p_point) const {
	ERR_READ_THREAD_GUARD_V(String());
	String ret;
	if (GDVIRTUAL_CALL(_get_pointer_tooltip, p_point, ret)) {
		return ret;
	}
	return pointer_tooltip_text;
}

void Node2D::_input_focus_register() {
	if (focus_viewport || input_focus_mode == Control::FOCUS_NONE || !is_inside_tree() || is_part_of_edited_scene()) {
		return;
	}
	focus_viewport = get_viewport();
	if (focus_viewport) {
		focus_viewport->_pointer2d_add_focusable(this);
	}
}

void Node2D::_input_focus_unregister() {
	if (!focus_viewport) {
		return;
	}
	Viewport *vp = focus_viewport;
	focus_viewport = nullptr;
	vp->_pointer2d_remove_focusable(this);
}

void Node2D::set_input_focus_mode(Control::FocusMode p_mode) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(int(p_mode), int(Control::FOCUS_ACCESSIBILITY));
	if (input_focus_mode == p_mode) {
		return;
	}
	input_focus_mode = p_mode;
	if (input_focus_mode == Control::FOCUS_NONE) {
		_input_focus_unregister();
	} else {
		_input_focus_register();
	}
}

Control::FocusMode Node2D::get_input_focus_mode() const {
	return input_focus_mode;
}

void Node2D::set_input_focus_neighbor(Side p_side, const NodePath &p_neighbor) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_side, 4);
	input_focus_neighbor[p_side] = p_neighbor;
}

NodePath Node2D::get_input_focus_neighbor(Side p_side) const {
	ERR_FAIL_INDEX_V((int)p_side, 4, NodePath());
	return input_focus_neighbor[p_side];
}

void Node2D::set_input_focus_next(const NodePath &p_next) {
	ERR_MAIN_THREAD_GUARD;
	input_focus_next = p_next;
}

NodePath Node2D::get_input_focus_next() const {
	return input_focus_next;
}

void Node2D::set_input_focus_previous(const NodePath &p_previous) {
	ERR_MAIN_THREAD_GUARD;
	input_focus_previous = p_previous;
}

NodePath Node2D::get_input_focus_previous() const {
	return input_focus_previous;
}

void Node2D::grab_input_focus() {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!focus_viewport, "The node must be inside the tree, with an input_focus_mode other than None, to grab the focus.");
	focus_viewport->_pointer2d_grab_focus(this);
}

void Node2D::release_input_focus() {
	ERR_MAIN_THREAD_GUARD;
	if (has_input_focus()) {
		focus_viewport->_pointer2d_release_focus();
	}
}

bool Node2D::has_input_focus() const {
	ERR_READ_THREAD_GUARD_V(false);
	return focus_viewport && focus_viewport->pointer2d.focus_node == get_instance_id();
}

void Node2D::_call_focused_input(const Ref<InputEvent> &p_event) {
	emit_signal(SNAME("focused_input"), p_event);
	if (!is_inside_tree() || get_viewport()->is_input_handled()) {
		return;
	}
	GDVIRTUAL_CALL(_focused_input, p_event);
}

Variant Node2D::get_drag_data(const Point2 &p_point) {
	ERR_READ_THREAD_GUARD_V(Variant());
	Variant ret;
	GDVIRTUAL_CALL(_get_drag_data, p_point, ret);
	return ret;
}

bool Node2D::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	ERR_READ_THREAD_GUARD_V(false);
	bool ret = false;
	GDVIRTUAL_CALL(_can_drop_data, p_point, p_data, ret);
	return ret;
}

void Node2D::drop_data(const Point2 &p_point, const Variant &p_data) {
	ERR_MAIN_THREAD_GUARD;
	GDVIRTUAL_CALL(_drop_data, p_point, p_data);
}

void Node2D::set_drag_preview(Control *p_control) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND(!is_inside_tree());
	ERR_FAIL_COND(!get_viewport()->gui_is_dragging());
	get_viewport()->_pointer2d_set_drag_preview(this, p_control);
}

bool Node2D::_pointer_has_point_default(const Point2 &p_point) const {
	return get_layout_rect().has_point(p_point);
}

bool Node2D::pointer_has_point(const Point2 &p_point) const {
	ERR_READ_THREAD_GUARD_V(false);
	bool ret;
	if (GDVIRTUAL_CALL(_pointer_has_point, p_point, ret)) {
		return ret;
	}
	return _pointer_has_point_default(p_point);
}

bool Node2D::is_pointer_hovered() const {
	ERR_READ_THREAD_GUARD_V(false);
	return pointer_viewport && pointer_viewport->pointer2d.hover_hierarchy.has(get_instance_id());
}

void Node2D::_call_pointer_input(const Ref<InputEvent> &p_event) {
	emit_signal(SNAME("pointer_input"), p_event); // First, so a connection can accept the event before the script sees it.
	if (!is_inside_tree() || get_viewport()->is_input_handled()) {
		return;
	}
	GDVIRTUAL_CALL(_pointer_input, p_event);
	if (!is_inside_tree() || get_viewport()->is_input_handled()) {
		return;
	}
	pointer_input(p_event);
}

Rect2 Node2D::_get_layout_box() const {
	if (layout_fit_children) {
		if (layout_fit_dirty) {
			layout_fit_rect = _compute_layout_fit_rect();
			layout_fit_dirty = false;
		}
		return layout_fit_rect;
	}
	return Rect2(-layout_box_size * layout_origin, layout_box_size);
}

Rect2 Node2D::_compute_layout_fit_rect() const {
	// The bounds, in this node's coordinates, of the visible children that have a size and are placed by their position.
	// Anchored children are left out: they fill the result instead, so measuring them would feed back.
	Rect2 extent;
	bool found = false;
	if (layout_fit_children && layout_fit_pixel_perfect) {
		layout_fit_waiting = false;
		_add_layout_visible_bounds(Transform2D(), extent, found, layout_fit_waiting);
		return extent;
	}
	for (int i = 0; i < get_child_count(false); i++) {
		CanvasItem *item = Object::cast_to<CanvasItem>(get_child(i, false));
		if (!item || !item->is_visible() || item->is_set_as_top_level()) {
			continue;
		}
		Rect2 bounds;
		if (const Node2D *node = Object::cast_to<Node2D>(item)) {
			if (node->layout_mode == LAYOUT_MODE_ANCHORS) {
				continue;
			}
			const Rect2 rect = node->_get_layout_extent();
			if (rect.size == Size2()) {
				continue;
			}
			bounds = node->get_transform().xform(rect);
		} else if (const Control *control = Object::cast_to<Control>(item)) {
			if (control->get_anchor(SIDE_LEFT) != 0 || control->get_anchor(SIDE_TOP) != 0 || control->get_anchor(SIDE_RIGHT) != 0 || control->get_anchor(SIDE_BOTTOM) != 0) {
				continue;
			}
			if (control->get_size() == Size2()) {
				continue;
			}
			bounds = control->get_transform().xform(Rect2(Point2(), control->get_size()));
		} else {
			continue;
		}
		extent = found ? extent.merge(bounds) : bounds;
		found = true;
	}
	return extent;
}

SafeNumeric<uint32_t> Node2D::layout_fitting_nodes;

// What this node takes of a parent that fits its children: its own size and what is inside it, in its own coordinates.
Rect2 Node2D::_get_layout_extent() const {
	Rect2 content;
	if (_get_layout_content(content) == LAYOUT_CONTENT_NONE && _is_layout_box_used()) {
		return _get_layout_box(); // A size of its own, or the extent of the children it fits.
	}
	const Rect2 inside = _compute_layout_fit_rect();
	if (content.size == Size2()) {
		return inside;
	}
	return inside.size == Size2() ? content : content.merge(inside);
}

static void _expand_layout_extent(const Transform2D &p_xform, const Point2 *p_points, int p_count, Rect2 &r_extent, bool &r_found) {
	for (int i = 0; i < p_count; i++) {
		const Point2 point = p_xform.xform(p_points[i]);
		if (r_found) {
			r_extent.expand_to(point);
		} else {
			r_extent = Rect2(point, Size2());
			r_found = true;
		}
	}
}

static void _expand_layout_extent(const Transform2D &p_xform, const Rect2 &p_rect, Rect2 &r_extent, bool &r_found) {
	if (p_rect.size == Size2()) {
		return;
	}
	const Point2 corners[4] = { p_rect.position, p_rect.position + Size2(p_rect.size.x, 0), p_rect.get_end(), p_rect.position + Size2(0, p_rect.size.y) };
	_expand_layout_extent(p_xform, corners, 4, r_extent, r_found);
}

// Adds what can be seen of everything inside this node. The points themselves are transformed, not rectangles around them, so
// the result is tight around rotated children too.
void Node2D::_add_layout_visible_bounds(const Transform2D &p_xform, Rect2 &r_extent, bool &r_found, bool &r_waiting) const {
	for (int i = 0; i < get_child_count(false); i++) {
		const CanvasItem *item = Object::cast_to<CanvasItem>(get_child(i, false));
		if (!item || !item->is_visible() || item->is_set_as_top_level()) {
			continue;
		}
		const Transform2D xform = p_xform * item->get_transform();
		if (const Node2D *node = Object::cast_to<Node2D>(item)) {
			if (node->layout_mode == LAYOUT_MODE_ANCHORS) {
				continue;
			}
			Rect2 content;
			const LayoutContent type = node->_get_layout_content(content);
			if (type == LAYOUT_CONTENT_NONE && !node->layout_fit_children && node->_is_layout_box_used()) {
				_expand_layout_extent(xform, node->_get_layout_box(), r_extent, r_found);
				continue; // It was given a size.
			}
			if (type == LAYOUT_CONTENT_SCALED) { // (What has a fixed size draws nothing: a collision shape, a notifier.)
				Vector<Point2> outline;
				if (node->_get_layout_outline(outline, r_waiting)) {
					_expand_layout_extent(xform, outline.ptr(), outline.size(), r_extent, r_found);
				} else {
					_expand_layout_extent(xform, content, r_extent, r_found);
				}
			}
			node->_add_layout_visible_bounds(xform, r_extent, r_found, r_waiting);
		} else if (const Control *control = Object::cast_to<Control>(item)) {
			if (control->get_anchor(SIDE_LEFT) == 0 && control->get_anchor(SIDE_TOP) == 0 && control->get_anchor(SIDE_RIGHT) == 0 && control->get_anchor(SIDE_BOTTOM) == 0) {
				_expand_layout_extent(xform, Rect2(Point2(), control->get_size()), r_extent, r_found);
			}
		}
	}
}

// The textures measured so far, shared by every node that shows them. An outline goes around the pixels that can be seen in one
// part of a texture, in its pixels; a convex one is all that bounds need, under any transform.
struct TextureOutlines {
	struct Key {
		ObjectID texture;
		Rect2 part;
		bool operator==(const Key &p_other) const { return texture == p_other.texture && part == p_other.part; }
		static uint32_t hash(const Key &p_key) {
			uint32_t h = hash_murmur3_one_64(p_key.texture);
			h = hash_murmur3_one_real(p_key.part.position.x, h);
			h = hash_murmur3_one_real(p_key.part.position.y, h);
			h = hash_murmur3_one_real(p_key.part.size.x, h);
			return hash_fmix32(hash_murmur3_one_real(p_key.part.size.y, h));
		}
	};
	static constexpr uint32_t MAX_OUTLINES = 1024;
	static constexpr uint32_t MAX_OPAQUE = 8;
	Mutex mutex;
	HashMap<Key, Vector<Point2>, Key> outlines;
	// One bit a pixel. Kept for the last few, so that the frames of a sheet read its image back once.
	HashMap<ObjectID, Ref<BitMap>> opaque;

	Ref<BitMap> get_opaque(const Ref<Texture2D> &p_texture, bool &r_waiting) {
		const ObjectID id = p_texture->get_instance_id();
		const Ref<BitMap> *found = opaque.getptr(id);
		if (found) {
			return *found;
		}
		Ref<Image> image = p_texture->get_image();
		if (image.is_null() || image->is_empty()) {
			r_waiting = true;
			return Ref<BitMap>();
		}
		if (image->is_compressed()) {
			image = image->duplicate();
			if (image->decompress() != OK) {
				return Ref<BitMap>();
			}
		}
		Ref<BitMap> bits;
		bits.instantiate();
		bits->create_from_image_alpha(image); // The same test as Sprite2D.is_pixel_opaque().
		if (opaque.size() >= MAX_OPAQUE) {
			opaque.remove(opaque.begin()); // The oldest.
		}
		opaque.insert(id, bits);
		return bits;
	}
};

static TextureOutlines &_texture_outlines() {
	static TextureOutlines outlines;
	return outlines;
}

bool Node2D::_get_texture_outline(const Ref<Texture2D> &p_texture, const Rect2 &p_source, const Rect2 &p_rect, bool p_flip_h, bool p_flip_v, Vector<Point2> &r_points, bool &r_waiting) {
	if (!p_source.has_area() || !Rect2(Point2(), p_texture->get_size()).encloses(p_source)) {
		return false; // (A region larger than the texture repeats it.)
	}
	// An atlas is a part of another texture, with a margin around it where nothing is drawn.
	Ref<Texture2D> texture = p_texture;
	Rect2 source = p_source;
	Rect2 part = p_source;
	for (Ref<AtlasTexture> atlas = texture; atlas.is_valid(); atlas = texture) {
		texture = atlas->get_atlas();
		if (texture.is_null()) {
			return false;
		}
		Rect2 region(atlas->get_region().position, atlas->get_region().size.floor());
		region.size.x = region.size.x == 0 ? texture->get_width() : region.size.x;
		region.size.y = region.size.y == 0 ? texture->get_height() : region.size.y;
		const Vector2 shift = region.position - atlas->get_margin().position;
		source.position += shift;
		part.position += shift;
		part = part.intersection(region);
	}
	const Size2 texture_size = texture->get_size();
	part = part.intersection(Rect2(Point2(), texture_size));
	r_points.clear();
	if (!part.has_area()) {
		return true; // Nothing of it can be seen.
	}

	TextureOutlines &cache = _texture_outlines();
	MutexLock lock(cache.mutex);
	const TextureOutlines::Key key = { texture->get_instance_id(), part };
	const Vector<Point2> *outline = cache.outlines.getptr(key);
	if (!outline) {
		const Ref<BitMap> opaque = cache.get_opaque(texture, r_waiting);
		if (opaque.is_null()) {
			return false;
		}
		const Size2i size = opaque->get_size();
		const Vector2 pixels = Vector2(size) / texture_size; // A texture can have another size than its image.
		const Point2 begin = part.position * pixels;
		const Point2 end = part.get_end() * pixels;
		const int left = MAX(0, (int)Math::floor(begin.x + 0.001));
		const int right = MIN(size.x, (int)Math::ceil(end.x - 0.001));
		const int top = MAX(0, (int)Math::floor(begin.y + 0.001));
		const int bottom = MIN(size.y, (int)Math::ceil(end.y - 0.001));
		Vector<Point2> corners;
		for (int y = top; y < bottom; y++) {
			int first = left;
			while (first < right && !opaque->get_bit(first, y)) {
				first++;
			}
			if (first == right) {
				continue;
			}
			int last = right - 1;
			while (!opaque->get_bit(last, y)) {
				last--;
			}
			for (const Point2 &corner : { Point2(first, y), Point2(last + 1, y), Point2(first, y + 1), Point2(last + 1, y + 1) }) {
				corners.push_back((corner / pixels).clamp(part.position, part.get_end()));
			}
		}
		if (cache.outlines.size() >= TextureOutlines::MAX_OUTLINES) {
			cache.outlines.clear();
		}
		outline = &cache.outlines.insert(key, corners.is_empty() ? corners : Geometry2D::convex_hull(corners))->value;
	}
	r_points.resize(outline->size());
	Point2 *w = r_points.ptrw();
	for (int i = 0; i < outline->size(); i++) {
		Point2 p = ((*outline)[i] - source.position) / source.size;
		if (p_flip_h) {
			p.x = 1 - p.x;
		}
		if (p_flip_v) {
			p.y = 1 - p.y;
		}
		w[i] = p_rect.position + p_rect.size * p;
	}
	return true;
}

void Node2D::_forget_texture_outline(const Ref<Texture2D> &p_texture) {
	Ref<Texture2D> texture = p_texture;
	for (Ref<AtlasTexture> atlas = texture; atlas.is_valid(); atlas = texture) {
		texture = atlas->get_atlas();
	}
	if (texture.is_null()) {
		return;
	}
	TextureOutlines &cache = _texture_outlines();
	MutexLock lock(cache.mutex);
	const ObjectID id = texture->get_instance_id();
	cache.opaque.erase(id);
	Vector<TextureOutlines::Key> gone;
	for (const KeyValue<TextureOutlines::Key, Vector<Point2>> &kv : cache.outlines) {
		if (kv.key.texture == id) {
			gone.push_back(kv.key);
		}
	}
	for (const TextureOutlines::Key &key : gone) {
		cache.outlines.erase(key);
	}
}

// Frees what was measured, before the engine's classes go away.
void Node2D::clear_texture_outlines() {
	TextureOutlines &cache = _texture_outlines();
	MutexLock lock(cache.mutex);
	cache.outlines = HashMap<TextureOutlines::Key, Vector<Point2>, TextureOutlines::Key>();
	cache.opaque = HashMap<ObjectID, Ref<BitMap>>();
}

void Node2D::_layout_fit_retry() {
	if (layout_fit_waiting) {
		_layout_child_changed();
	}
}

void Node2D::set_layout_fit_pixel_perfect(bool p_enabled) {
	ERR_THREAD_GUARD;
	if (layout_fit_pixel_perfect == p_enabled) {
		return;
	}
	layout_fit_pixel_perfect = p_enabled;
	layout_fit_waiting = false;
	layout_fit_retries = 0;
	_layout_child_changed();
}

bool Node2D::is_layout_fit_pixel_perfect() const {
	return layout_fit_pixel_perfect;
}

void Node2D::_layout_child_changed() {
	if (layout_fitting_nodes.get() == 0) {
		return;
	}
	if (!layout_fit_children) {
		_notify_layout_parent(); // A parent further up may measure what is inside this node.
		return;
	}
	layout_fit_dirty = true;
	// A fitting parent measures this node, so its size is stale now too (it is measured again when asked for).
	_notify_layout_parent();
	if (!layout_fit_update_queued && is_inside_tree()) {
		layout_fit_update_queued = true;
		// Deferred, so that a frame's many changes measure once, and anchored children never move while being measured.
		callable_mp(this, &Node2D::_layout_fit_update).call_deferred();
	}
}

void Node2D::_layout_fit_update() {
	layout_fit_update_queued = false;
	if (!layout_fit_children) {
		return;
	}
	const Rect2 rect = _get_layout_box();
	if (!layout_fit_waiting) {
		layout_fit_retries = 0;
	} else if (is_inside_tree() && layout_fit_retries < 120) {
		layout_fit_retries++;
		const Callable retry = callable_mp(this, &Node2D::_layout_fit_retry);
		if (!get_tree()->is_connected(SNAME("process_frame"), retry)) {
			get_tree()->connect(SNAME("process_frame"), retry, CONNECT_ONE_SHOT);
		}
	}
	if (rect == layout_fit_notified_rect) {
		return;
	}
	layout_fit_notified_rect = rect;
	_layout_content_changed();
}

void Node2D::set_layout_fit_children(bool p_enabled) {
	ERR_THREAD_GUARD;
	if (layout_fit_children == p_enabled) {
		return;
	}
	layout_fit_children = p_enabled;
	if (p_enabled) {
		layout_fitting_nodes.increment();
	} else {
		layout_fitting_nodes.decrement();
	}
	layout_fit_dirty = true;
	layout_fit_notified_rect = _get_layout_box();
	// Also makes top-left Control children switch between placing from the box's corner and from the origin.
	_layout_content_changed();
	notify_property_list_changed();
}

bool Node2D::is_layout_fit_children() const {
	return layout_fit_children;
}

bool Node2D::is_layout_fitting_children() const {
	if (!layout_fit_children) {
		return false;
	}
	Rect2 content;
	return _get_layout_content(content) == LAYOUT_CONTENT_NONE;
}

bool Node2D::_is_layout_box_used() const {
	if (layout_fit_children) {
		Rect2 content;
		return _get_layout_content(content) == LAYOUT_CONTENT_NONE && _get_layout_box().size != Size2();
	}
	if (layout_box_size == Size2()) {
		return false;
	}
	Rect2 content;
	return _get_layout_content(content) == LAYOUT_CONTENT_NONE;
}

void Node2D::_set_layout_length(Vector2::Axis p_axis, real_t p_length) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_length) || p_length < 0, "The layout size must be a positive number or zero.");

	Rect2 content;
	switch (_get_layout_content(content)) {
		case LAYOUT_CONTENT_NONE: {
			ERR_FAIL_COND_MSG(layout_fit_children, vformat("The layout size of %s comes from its children (layout_fit_children). Turn that off to set it.", get_description()));
			const real_t axis_scale = Math::abs(get_scale()[p_axis]);
			Size2 box_size = layout_box_size;
			box_size[p_axis] = axis_scale > (real_t)CMP_EPSILON ? p_length / axis_scale : p_length;
			set_layout_box_size(box_size);
		} break;
		case LAYOUT_CONTENT_SCALED: {
			ERR_FAIL_COND_MSG(content.size[p_axis] <= 0, vformat("Can't set the layout size of %s: it has no content to scale yet.", get_description()));
			Size2 new_scale = get_scale();
			new_scale[p_axis] = (new_scale[p_axis] < 0 ? -1 : 1) * p_length / content.size[p_axis];
			set_scale(new_scale);
		} break;
		case LAYOUT_CONTENT_FIXED: {
			ERR_FAIL_MSG(vformat("The layout size of %s is read-only. Change the properties or the resource that define its size instead.", get_description()));
		} break;
	}
}

void Node2D::set_layout_width(real_t p_width) {
	ERR_THREAD_GUARD;
	_set_layout_length(Vector2::AXIS_X, p_width);
}

real_t Node2D::get_layout_width() const {
	return get_layout_size().x;
}

void Node2D::set_layout_height(real_t p_height) {
	ERR_THREAD_GUARD;
	_set_layout_length(Vector2::AXIS_Y, p_height);
}

real_t Node2D::get_layout_height() const {
	return get_layout_size().y;
}

void Node2D::set_layout_size(const Size2 &p_size) {
	ERR_THREAD_GUARD;
	_set_layout_length(Vector2::AXIS_X, p_size.x);
	_set_layout_length(Vector2::AXIS_Y, p_size.y);
}

Size2 Node2D::get_layout_size() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	return get_layout_rect().size * get_scale().abs();
}

void Node2D::set_layout_box_size(const Size2 &p_size) {
	ERR_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!p_size.is_finite(), "The layout box size must be finite.");
	const Size2 new_size = p_size.maxf(0);
	if (layout_box_size == new_size) {
		return;
	}
	layout_box_size = new_size;
	item_rect_changed();
	_layout_anchors_store_offsets();
}

Size2 Node2D::get_layout_box_size() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	return layout_box_size;
}

void Node2D::set_layout_origin(const Vector2 &p_origin) {
	ERR_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!p_origin.is_finite(), "The layout origin must be finite.");
	if (layout_origin == p_origin) {
		return;
	}
	layout_origin = p_origin;
	item_rect_changed(false);
	// The rectangle stays where the anchors put it; the position moves.
	_layout_anchors_apply();
}

Vector2 Node2D::get_layout_origin() const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	return layout_origin;
}

Rect2 Node2D::get_layout_rect() const {
	ERR_READ_THREAD_GUARD_V(Rect2());
	Rect2 content;
	if (_get_layout_content(content) == LAYOUT_CONTENT_NONE) {
		return _get_layout_box();
	}
	return content;
}

Rect2 Node2D::get_anchorable_rect() const {
	// Control children anchor to the node's box, or to its content (a polygon, a line, a mesh, a shape): the same rectangle
	// they are aligned inside of, so a Node2D is used the way a Control parent is.
	return get_layout_rect();
}

void Node2D::_layout_content_changed() {
	queue_redraw();
	if (is_inside_tree()) {
		item_rect_changed();
		// Anchored content is rescaled to keep filling its rectangle.
		_layout_anchors_apply();
	}
}

Point2 Node2D::get_aligned_position(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin) const {
	ERR_READ_THREAD_GUARD_V(Point2());
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), get_position(), "The node must be inside the scene tree to be aligned.");
	Vector2 offset;
	if (!_get_layout_align_offset(get_layout_rect(), p_horizontal, p_vertical, p_margin, offset)) {
		return get_position();
	}
	return get_position() + offset;
}

void Node2D::align_in_parent(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin) {
	ERR_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!is_inside_tree(), "The node must be inside the scene tree to be aligned.");
	set_position(get_aligned_position(p_horizontal, p_vertical, p_margin));
}

bool Node2D::_get_layout_anchor_target(Rect2 &r_target) const {
	if (!is_inside_tree()) {
		return false;
	}
	Rect2 target;
	Transform2D parent_to_target;
	_get_layout_target_rect(target, parent_to_target);
	if (Math::is_zero_approx(parent_to_target.determinant())) {
		return false;
	}
	// In the parent's coordinates. Ancestors without a size that are rotated give the bounds of the rotated rectangle.
	r_target = parent_to_target.affine_inverse().xform(target);
	return true;
}

Rect2 Node2D::_get_layout_placed_rect() const {
	// The layout rectangle in the parent's coordinates, scaled and flipped but not rotated or skewed, as a Control's rectangle
	// is placed before its rotation.
	const Rect2 rect = get_layout_rect();
	const Vector2 node_scale = get_scale();
	const Point2 node_position = get_position();
	const Point2 a = node_position + rect.position * node_scale;
	const Point2 b = node_position + rect.get_end() * node_scale;
	return Rect2(a.min(b), (b - a).abs());
}

void Node2D::_layout_anchors_connect() {
	if (layout_anchors_connected || !is_inside_tree()) {
		return;
	}
	layout_anchors_connected = true;

	// Every ancestor, not only the one followed now: one without a size can get a box and become the rectangle followed.
	const Callable callback = callable_mp(this, &Node2D::_layout_anchors_apply);
	for (CanvasItem *item = get_parent_item(); item; item = item->get_parent_item()) {
		item->connect(SceneStringName(item_rect_changed), callback);
		layout_anchors_watched.push_back(item->get_instance_id());
	}
	get_viewport()->connect(SNAME("size_changed"), callback);

	// Ancestors that move or scale change where the followed rectangle is in the parent's coordinates.
	if (!is_transform_notification_enabled()) {
		set_notify_transform(true);
		layout_anchors_enabled_notify_transform = true;
	}
}

void Node2D::_layout_anchors_disconnect() {
	if (!layout_anchors_connected) {
		return;
	}
	layout_anchors_connected = false;

	const Callable callback = callable_mp(this, &Node2D::_layout_anchors_apply);
	for (const ObjectID &id : layout_anchors_watched) {
		Object *item = ObjectDB::get_instance(id);
		if (item && item->is_connected(SceneStringName(item_rect_changed), callback)) {
			item->disconnect(SceneStringName(item_rect_changed), callback);
		}
	}
	layout_anchors_watched.clear();
	Viewport *viewport = get_viewport();
	if (viewport && viewport->is_connected(SNAME("size_changed"), callback)) {
		viewport->disconnect(SNAME("size_changed"), callback);
	}

	if (layout_anchors_enabled_notify_transform) {
		set_notify_transform(false);
		layout_anchors_enabled_notify_transform = false;
	}
}

void Node2D::_layout_anchors_apply() {
	if (layout_mode != LAYOUT_MODE_ANCHORS || layout_anchors_applying) {
		return;
	}
	Rect2 target;
	if (!_get_layout_anchor_target(target)) {
		return;
	}

	Point2 begin;
	Point2 end;
	for (int axis = 0; axis < 2; axis++) {
		begin[axis] = target.position[axis] + layout_anchor[axis] * target.size[axis] + layout_offset[axis];
		end[axis] = target.position[axis] + layout_anchor[axis + 2] * target.size[axis] + layout_offset[axis + 2];
	}
	Size2 wanted_size = (end - begin).maxf(0);

	Rect2 content;
	const LayoutContent content_type = _get_layout_content(content);

	if (layout_aspect != LAYOUT_ASPECT_STRETCH && content_type != LAYOUT_CONTENT_FIXED) {
		// The ratio to keep: the one set, or else the content's (so a sprite gets a uniform scale), or the box's as placed.
		real_t ratio = layout_aspect_ratio;
		if (ratio <= 0) {
			const Size2 natural = content_type == LAYOUT_CONTENT_SCALED ? content.size : _get_layout_placed_rect().size;
			ratio = natural.y > 0 ? natural.x / natural.y : 0;
		}
		const Rect2 fitted = _fit_layout_aspect(Rect2(begin, wanted_size), ratio, layout_aspect, layout_aspect_alignment);
		begin = fitted.position;
		wanted_size = fitted.size;
	}

	layout_anchors_applying = true;

	switch (content_type) {
		case LAYOUT_CONTENT_NONE: {
			const Vector2 node_scale = get_scale().abs();
			Size2 box_size = layout_box_size;
			for (int axis = 0; axis < 2; axis++) {
				if (node_scale[axis] > (real_t)CMP_EPSILON) {
					box_size[axis] = wanted_size[axis] / node_scale[axis];
				}
			}
			if (!box_size.is_equal_approx(layout_box_size)) {
				set_layout_box_size(box_size);
			}
		} break;
		case LAYOUT_CONTENT_SCALED: {
			Size2 new_scale = get_scale();
			for (int axis = 0; axis < 2; axis++) {
				if (content.size[axis] > 0) {
					new_scale[axis] = (new_scale[axis] < 0 ? -1 : 1) * wanted_size[axis] / content.size[axis];
				}
			}
			if (!new_scale.is_equal_approx(get_scale())) {
				set_scale(new_scale);
			}
		} break;
		case LAYOUT_CONTENT_FIXED: {
			// Keeps its size, at the top left of the rectangle, where a Control that cannot shrink stays by default.
		} break;
	}

	const Point2 new_position = get_position() + begin - _get_layout_placed_rect().position;
	if (!new_position.is_equal_approx(get_position())) {
		set_position(new_position);
	}

	layout_anchors_applying = false;
}

void Node2D::_layout_anchors_store_offsets() {
	if (layout_mode != LAYOUT_MODE_ANCHORS || layout_anchors_applying) {
		return;
	}
	Rect2 target;
	if (!_get_layout_anchor_target(target)) {
		return;
	}
	const Rect2 placed = _get_layout_placed_rect();
	for (int axis = 0; axis < 2; axis++) {
		layout_offset[axis] = placed.position[axis] - (target.position[axis] + layout_anchor[axis] * target.size[axis]);
		layout_offset[axis + 2] = placed.get_end()[axis] - (target.position[axis] + layout_anchor[axis + 2] * target.size[axis]);
	}
}

void Node2D::set_layout_mode(LayoutMode p_mode) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_mode, 2);
	if (layout_mode == p_mode) {
		return;
	}
	layout_mode = p_mode;
	if (layout_mode == LAYOUT_MODE_ANCHORS) {
		_layout_anchors_connect();
		// Switching keeps the node where it is.
		_layout_anchors_store_offsets();
	} else {
		_layout_anchors_disconnect();
	}
	_notify_layout_parent(); // Anchored nodes are not measured by a parent that fits its children.
	notify_property_list_changed();
}

void Node2D::set_layout_aspect(LayoutAspect p_aspect) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_aspect, LAYOUT_ASPECT_HEIGHT_CONTROLS_WIDTH + 1);
	if (layout_aspect == p_aspect) {
		return;
	}
	layout_aspect = p_aspect;
	_layout_anchors_apply();
	notify_property_list_changed();
}

CanvasItem::LayoutAspect Node2D::get_layout_aspect() const {
	ERR_READ_THREAD_GUARD_V(LAYOUT_ASPECT_STRETCH);
	return layout_aspect;
}

void Node2D::set_layout_aspect_ratio(real_t p_ratio) {
	ERR_THREAD_GUARD;
	p_ratio = MAX((real_t)0.0, p_ratio);
	if (layout_aspect_ratio == p_ratio) {
		return;
	}
	layout_aspect_ratio = p_ratio;
	_layout_anchors_apply();
}

real_t Node2D::get_layout_aspect_ratio() const {
	ERR_READ_THREAD_GUARD_V(0);
	return layout_aspect_ratio;
}

void Node2D::set_layout_aspect_alignment(const Vector2 &p_alignment) {
	ERR_THREAD_GUARD;
	if (layout_aspect_alignment == p_alignment) {
		return;
	}
	layout_aspect_alignment = p_alignment;
	_layout_anchors_apply();
}

Vector2 Node2D::get_layout_aspect_alignment() const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	return layout_aspect_alignment;
}

Node2D::LayoutMode Node2D::get_layout_mode() const {
	ERR_READ_THREAD_GUARD_V(LAYOUT_MODE_POSITION);
	return layout_mode;
}

void Node2D::set_layout_anchor(Side p_side, real_t p_anchor, bool p_keep_offset) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_side, 4);
	ERR_FAIL_COND_MSG(!Math::is_finite(p_anchor), "The anchor must be finite.");
	if (layout_anchor[p_side] == p_anchor) {
		return;
	}
	layout_anchor[p_side] = p_anchor;
	if (p_keep_offset) {
		_layout_anchors_apply();
	} else {
		_layout_anchors_store_offsets();
	}
}

real_t Node2D::get_layout_anchor(Side p_side) const {
	ERR_READ_THREAD_GUARD_V(0);
	ERR_FAIL_INDEX_V((int)p_side, 4, 0);
	return layout_anchor[p_side];
}

void Node2D::set_layout_offset(Side p_side, real_t p_offset) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_side, 4);
	ERR_FAIL_COND_MSG(!Math::is_finite(p_offset), "The offset must be finite.");
	if (layout_offset[p_side] == p_offset) {
		return;
	}
	layout_offset[p_side] = p_offset;
	_layout_anchors_apply();
}

real_t Node2D::get_layout_offset(Side p_side) const {
	ERR_READ_THREAD_GUARD_V(0);
	ERR_FAIL_INDEX_V((int)p_side, 4, 0);
	return layout_offset[p_side];
}

void Node2D::_get_layout_preset_anchors(Control::LayoutPreset p_preset, real_t r_anchors[4]) {
	// Left, top, right, bottom, as Control::set_anchors_preset() sets them.
	static constexpr real_t preset_anchors[16][4] = {
		{ 0.0, 0.0, 0.0, 0.0 }, // PRESET_TOP_LEFT
		{ 1.0, 0.0, 1.0, 0.0 }, // PRESET_TOP_RIGHT
		{ 0.0, 1.0, 0.0, 1.0 }, // PRESET_BOTTOM_LEFT
		{ 1.0, 1.0, 1.0, 1.0 }, // PRESET_BOTTOM_RIGHT
		{ 0.0, 0.5, 0.0, 0.5 }, // PRESET_CENTER_LEFT
		{ 0.5, 0.0, 0.5, 0.0 }, // PRESET_CENTER_TOP
		{ 1.0, 0.5, 1.0, 0.5 }, // PRESET_CENTER_RIGHT
		{ 0.5, 1.0, 0.5, 1.0 }, // PRESET_CENTER_BOTTOM
		{ 0.5, 0.5, 0.5, 0.5 }, // PRESET_CENTER
		{ 0.0, 0.0, 0.0, 1.0 }, // PRESET_LEFT_WIDE
		{ 0.0, 0.0, 1.0, 0.0 }, // PRESET_TOP_WIDE
		{ 1.0, 0.0, 1.0, 1.0 }, // PRESET_RIGHT_WIDE
		{ 0.0, 1.0, 1.0, 1.0 }, // PRESET_BOTTOM_WIDE
		{ 0.5, 0.0, 0.5, 1.0 }, // PRESET_VCENTER_WIDE
		{ 0.0, 0.5, 1.0, 0.5 }, // PRESET_HCENTER_WIDE
		{ 0.0, 0.0, 1.0, 1.0 }, // PRESET_FULL_RECT
	};
	for (int i = 0; i < 4; i++) {
		r_anchors[i] = preset_anchors[p_preset][i];
	}
}

void Node2D::set_layout_anchors_preset(Control::LayoutPreset p_preset, bool p_keep_offsets) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_preset, 16);
	set_layout_mode(LAYOUT_MODE_ANCHORS);
	_get_layout_preset_anchors(p_preset, layout_anchor);
	if (p_keep_offsets) {
		_layout_anchors_apply();
	} else {
		_layout_anchors_store_offsets();
	}
}

void Node2D::_layout_set_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin, const Size2 &p_size) {
	// Outside the tree there is no rectangle to measure, but offsets from anchors that match the preset do not depend on it.
	Rect2 target;
	_get_layout_anchor_target(target);

	real_t anchors[4];
	_get_layout_preset_anchors(p_preset, anchors);
	for (int axis = 0; axis < 2; axis++) {
		const real_t from = anchors[axis];
		const real_t to = anchors[axis + 2];
		real_t begin;
		real_t end;
		if (from != to) {
			begin = target.position[axis] + from * target.size[axis] + p_margin;
			end = target.position[axis] + to * target.size[axis] - p_margin;
		} else if (from == 0.0) {
			begin = target.position[axis] + p_margin;
			end = begin + p_size[axis];
		} else if (from == 1.0) {
			end = target.get_end()[axis] - p_margin;
			begin = end - p_size[axis];
		} else {
			begin = target.get_center()[axis] - p_size[axis] * 0.5;
			end = begin + p_size[axis];
		}
		layout_offset[axis] = begin - (target.position[axis] + layout_anchor[axis] * target.size[axis]);
		layout_offset[axis + 2] = end - (target.position[axis] + layout_anchor[axis + 2] * target.size[axis]);
	}
	_layout_anchors_apply();
}

void Node2D::set_layout_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_preset, 16);
	ERR_FAIL_COND_MSG(!Math::is_finite(p_margin), "The margin must be finite.");
	set_layout_mode(LAYOUT_MODE_ANCHORS);
	_layout_set_offsets_preset(p_preset, p_margin, _get_layout_placed_rect().size);
}

void Node2D::set_layout_anchors_and_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin) {
	ERR_THREAD_GUARD;
	ERR_FAIL_INDEX((int)p_preset, 16);
	ERR_FAIL_COND_MSG(!Math::is_finite(p_margin), "The margin must be finite.");
	// The size is measured first: nothing is applied in between.
	const Size2 size = _get_layout_placed_rect().size;
	const bool was_applying = layout_anchors_applying;
	layout_anchors_applying = true;
	set_layout_mode(LAYOUT_MODE_ANCHORS);
	_get_layout_preset_anchors(p_preset, layout_anchor);
	layout_anchors_applying = was_applying;
	_layout_set_offsets_preset(p_preset, p_margin, size);
}

void Node2D::_set_layout_anchor_property(Side p_side, real_t p_anchor) {
	set_layout_anchor(p_side, p_anchor);
}

void Node2D::update_layout_anchors() {
	ERR_THREAD_GUARD;
	_layout_anchors_apply();
}

void Node2D::_set_layout_anchors_preset_property(int p_preset) {
	if (p_preset < 0) {
		return; // "Custom" keeps the anchors as they are.
	}
	set_layout_anchors_and_offsets_preset((Control::LayoutPreset)p_preset);
}

int Node2D::_get_layout_anchors_preset_property() const {
	if (layout_mode != LAYOUT_MODE_ANCHORS) {
		return -1;
	}
	for (int preset = 0; preset < 16; preset++) {
		real_t anchors[4];
		_get_layout_preset_anchors((Control::LayoutPreset)preset, anchors);
		if (anchors[0] == layout_anchor[0] && anchors[1] == layout_anchor[1] && anchors[2] == layout_anchor[2] && anchors[3] == layout_anchor[3]) {
			return preset;
		}
	}
	return -1;
}

void Node2D::_validate_property(PropertyInfo &p_property) const {
	if (!p_property.name.begins_with("layout_")) {
		return;
	}
	if (layout_mode != LAYOUT_MODE_ANCHORS && (p_property.name.begins_with("layout_anchor_") || p_property.name.begins_with("layout_offset_") || p_property.name.begins_with("layout_aspect"))) {
		p_property.usage = PROPERTY_USAGE_NONE;
		return;
	}
	if (layout_aspect == LAYOUT_ASPECT_STRETCH && (p_property.name == "layout_aspect_ratio" || p_property.name == "layout_aspect_alignment")) {
		p_property.usage = PROPERTY_USAGE_NONE;
		return;
	}
	Rect2 content;
	const LayoutContent content_type = _get_layout_content(content);
	if (content_type == LAYOUT_CONTENT_NONE) {
		if (p_property.name == "layout_fit_pixel_perfect" && !layout_fit_children) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
		if (layout_fit_children) {
			if (p_property.name == "layout_box_size" || p_property.name == "layout_origin") {
				p_property.usage = PROPERTY_USAGE_NONE;
			} else if (p_property.name == "layout_width" || p_property.name == "layout_height") {
				p_property.usage |= PROPERTY_USAGE_READ_ONLY;
			}
		}
		return;
	}
	if (p_property.name == "layout_fit_children" || p_property.name == "layout_fit_pixel_perfect") {
		p_property.usage = PROPERTY_USAGE_NONE; // Only a box can fit its children: content has a size of its own.
	} else if (p_property.name == "layout_box_size" || p_property.name == "layout_origin") {
		p_property.usage = PROPERTY_USAGE_NONE;
	} else if (content_type == LAYOUT_CONTENT_FIXED && (p_property.name == "layout_width" || p_property.name == "layout_height")) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY;
	}
}

bool Node2D::_property_can_revert(const StringName &p_name) const {
	if (layout_fit_children) {
		return false;
	}
	return p_name == SNAME("layout_width") || p_name == SNAME("layout_height");
}

bool Node2D::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	const bool is_width = p_name == SNAME("layout_width");
	if (!is_width && p_name != SNAME("layout_height")) {
		return false;
	}
	// Content goes back to its own size (a scale of 1), a box to no size.
	Rect2 content;
	_get_layout_content(content);
	r_property = is_width ? content.size.x : content.size.y;
	return true;
}

void Node2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_position", "position"), &Node2D::set_position);
	ClassDB::bind_method(D_METHOD("set_rotation", "radians"), &Node2D::set_rotation);
	ClassDB::bind_method(D_METHOD("set_rotation_degrees", "degrees"), &Node2D::set_rotation_degrees);
	ClassDB::bind_method(D_METHOD("set_skew", "radians"), &Node2D::set_skew);
	ClassDB::bind_method(D_METHOD("set_scale", "scale"), &Node2D::set_scale);

	ClassDB::bind_method(D_METHOD("get_position"), &Node2D::get_position);
	ClassDB::bind_method(D_METHOD("get_rotation"), &Node2D::get_rotation);
	ClassDB::bind_method(D_METHOD("get_rotation_degrees"), &Node2D::get_rotation_degrees);
	ClassDB::bind_method(D_METHOD("get_skew"), &Node2D::get_skew);
	ClassDB::bind_method(D_METHOD("get_scale"), &Node2D::get_scale);

	ClassDB::bind_method(D_METHOD("rotate", "radians"), &Node2D::rotate);
	ClassDB::bind_method(D_METHOD("move_local_x", "delta", "scaled"), &Node2D::move_x, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("move_local_y", "delta", "scaled"), &Node2D::move_y, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("translate", "offset"), &Node2D::translate);
	ClassDB::bind_method(D_METHOD("global_translate", "offset"), &Node2D::global_translate);
	ClassDB::bind_method(D_METHOD("apply_scale", "ratio"), &Node2D::apply_scale);

	ClassDB::bind_method(D_METHOD("set_global_position", "position"), &Node2D::set_global_position);
	ClassDB::bind_method(D_METHOD("get_global_position"), &Node2D::get_global_position);
	ClassDB::bind_method(D_METHOD("set_global_rotation", "radians"), &Node2D::set_global_rotation);
	ClassDB::bind_method(D_METHOD("set_global_rotation_degrees", "degrees"), &Node2D::set_global_rotation_degrees);
	ClassDB::bind_method(D_METHOD("get_global_rotation"), &Node2D::get_global_rotation);
	ClassDB::bind_method(D_METHOD("get_global_rotation_degrees"), &Node2D::get_global_rotation_degrees);
	ClassDB::bind_method(D_METHOD("set_global_skew", "radians"), &Node2D::set_global_skew);
	ClassDB::bind_method(D_METHOD("get_global_skew"), &Node2D::get_global_skew);
	ClassDB::bind_method(D_METHOD("set_global_scale", "scale"), &Node2D::set_global_scale);
	ClassDB::bind_method(D_METHOD("get_global_scale"), &Node2D::get_global_scale);

	ClassDB::bind_method(D_METHOD("walk_to", "target", "options"), &Node2D::walk_to, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("get_walk"), &Node2D::get_walk);
	ClassDB::bind_method(D_METHOD("set_transform", "xform"), &Node2D::set_transform);
	ClassDB::bind_method(D_METHOD("set_global_transform", "xform"), &Node2D::set_global_transform);

	ClassDB::bind_method(D_METHOD("look_at", "point"), &Node2D::look_at);
	ClassDB::bind_method(D_METHOD("get_angle_to", "point"), &Node2D::get_angle_to);

	ClassDB::bind_method(D_METHOD("to_local", "global_point"), &Node2D::to_local);
	ClassDB::bind_method(D_METHOD("to_global", "local_point"), &Node2D::to_global);

	ClassDB::bind_method(D_METHOD("get_relative_transform_to_parent", "parent"), &Node2D::get_relative_transform_to_parent);

	ClassDB::bind_method(D_METHOD("set_layout_width", "width"), &Node2D::set_layout_width);
	ClassDB::bind_method(D_METHOD("get_layout_width"), &Node2D::get_layout_width);
	ClassDB::bind_method(D_METHOD("set_layout_height", "height"), &Node2D::set_layout_height);
	ClassDB::bind_method(D_METHOD("get_layout_height"), &Node2D::get_layout_height);
	ClassDB::bind_method(D_METHOD("set_layout_size", "size"), &Node2D::set_layout_size);
	ClassDB::bind_method(D_METHOD("get_layout_size"), &Node2D::get_layout_size);
	ClassDB::bind_method(D_METHOD("set_layout_box_size", "size"), &Node2D::set_layout_box_size);
	ClassDB::bind_method(D_METHOD("get_layout_box_size"), &Node2D::get_layout_box_size);
	ClassDB::bind_method(D_METHOD("set_layout_fit_children", "enabled"), &Node2D::set_layout_fit_children);
	ClassDB::bind_method(D_METHOD("is_layout_fit_children"), &Node2D::is_layout_fit_children);
	ClassDB::bind_method(D_METHOD("set_layout_fit_pixel_perfect", "enabled"), &Node2D::set_layout_fit_pixel_perfect);
	ClassDB::bind_method(D_METHOD("is_layout_fit_pixel_perfect"), &Node2D::is_layout_fit_pixel_perfect);
	ClassDB::bind_method(D_METHOD("set_layout_origin", "origin"), &Node2D::set_layout_origin);
	ClassDB::bind_method(D_METHOD("get_layout_origin"), &Node2D::get_layout_origin);
	ClassDB::bind_method(D_METHOD("get_layout_rect"), &Node2D::get_layout_rect);
	ClassDB::bind_method(D_METHOD("get_aligned_position", "horizontal", "vertical", "margin"), &Node2D::get_aligned_position, DEFVAL(Vector2()));
	ClassDB::bind_method(D_METHOD("align_in_parent", "horizontal", "vertical", "margin"), &Node2D::align_in_parent, DEFVAL(Vector2()));

	ClassDB::bind_method(D_METHOD("set_layout_mode", "mode"), &Node2D::set_layout_mode);
	ClassDB::bind_method(D_METHOD("get_layout_mode"), &Node2D::get_layout_mode);
	ClassDB::bind_method(D_METHOD("set_layout_anchor", "side", "anchor", "keep_offset"), &Node2D::set_layout_anchor, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_layout_anchor", "side"), &Node2D::get_layout_anchor);
	ClassDB::bind_method(D_METHOD("set_layout_offset", "side", "offset"), &Node2D::set_layout_offset);
	ClassDB::bind_method(D_METHOD("get_layout_offset", "side"), &Node2D::get_layout_offset);
	ClassDB::bind_method(D_METHOD("set_layout_anchors_preset", "preset", "keep_offsets"), &Node2D::set_layout_anchors_preset, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("set_layout_offsets_preset", "preset", "margin"), &Node2D::set_layout_offsets_preset, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("set_layout_anchors_and_offsets_preset", "preset", "margin"), &Node2D::set_layout_anchors_and_offsets_preset, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("update_layout_anchors"), &Node2D::update_layout_anchors);
	ClassDB::bind_method(D_METHOD("set_layout_aspect", "aspect"), &Node2D::set_layout_aspect);
	ClassDB::bind_method(D_METHOD("get_layout_aspect"), &Node2D::get_layout_aspect);
	ClassDB::bind_method(D_METHOD("set_layout_aspect_ratio", "ratio"), &Node2D::set_layout_aspect_ratio);
	ClassDB::bind_method(D_METHOD("get_layout_aspect_ratio"), &Node2D::get_layout_aspect_ratio);
	ClassDB::bind_method(D_METHOD("set_layout_aspect_alignment", "alignment"), &Node2D::set_layout_aspect_alignment);
	ClassDB::bind_method(D_METHOD("get_layout_aspect_alignment"), &Node2D::get_layout_aspect_alignment);
	ClassDB::bind_method(D_METHOD("_set_layout_anchor", "side", "anchor"), &Node2D::_set_layout_anchor_property);
	ClassDB::bind_method(D_METHOD("_set_layout_anchors_preset", "preset"), &Node2D::_set_layout_anchors_preset_property);
	ClassDB::bind_method(D_METHOD("_get_layout_anchors_preset"), &Node2D::_get_layout_anchors_preset_property);

	ClassDB::bind_method(D_METHOD("set_pointer_filter", "filter"), &Node2D::set_pointer_filter);
	ClassDB::bind_method(D_METHOD("get_pointer_filter"), &Node2D::get_pointer_filter);
	ClassDB::bind_method(D_METHOD("set_pointer_cursor_shape", "shape"), &Node2D::set_pointer_cursor_shape);
	ClassDB::bind_method(D_METHOD("get_pointer_cursor_shape"), &Node2D::get_pointer_cursor_shape);
	ClassDB::bind_method(D_METHOD("pointer_has_point", "point"), &Node2D::pointer_has_point);
	ClassDB::bind_method(D_METHOD("is_pointer_hovered"), &Node2D::is_pointer_hovered);
	ClassDB::bind_method(D_METHOD("set_pointer_tooltip_text", "text"), &Node2D::set_pointer_tooltip_text);
	ClassDB::bind_method(D_METHOD("get_pointer_tooltip_text"), &Node2D::get_pointer_tooltip_text);
	ClassDB::bind_method(D_METHOD("get_pointer_tooltip", "at_position"), &Node2D::get_pointer_tooltip);

	GDVIRTUAL_BIND(_pointer_input, "event");
	GDVIRTUAL_BIND(_pointer_has_point, "point");
	GDVIRTUAL_BIND(_get_pointer_tooltip, "at_position");
	GDVIRTUAL_BIND(_get_drag_data, "at_position");
	GDVIRTUAL_BIND(_can_drop_data, "at_position", "data");
	GDVIRTUAL_BIND(_drop_data, "at_position", "data");
	ClassDB::bind_method(D_METHOD("set_drag_preview", "control"), &Node2D::set_drag_preview);
	ClassDB::bind_method(D_METHOD("set_input_focus_mode", "mode"), &Node2D::set_input_focus_mode);
	ClassDB::bind_method(D_METHOD("get_input_focus_mode"), &Node2D::get_input_focus_mode);
	ClassDB::bind_method(D_METHOD("set_input_focus_neighbor", "side", "neighbor"), &Node2D::set_input_focus_neighbor);
	ClassDB::bind_method(D_METHOD("get_input_focus_neighbor", "side"), &Node2D::get_input_focus_neighbor);
	ClassDB::bind_method(D_METHOD("set_input_focus_next", "next"), &Node2D::set_input_focus_next);
	ClassDB::bind_method(D_METHOD("get_input_focus_next"), &Node2D::get_input_focus_next);
	ClassDB::bind_method(D_METHOD("set_input_focus_previous", "previous"), &Node2D::set_input_focus_previous);
	ClassDB::bind_method(D_METHOD("get_input_focus_previous"), &Node2D::get_input_focus_previous);
	ClassDB::bind_method(D_METHOD("grab_input_focus"), &Node2D::grab_input_focus);
	ClassDB::bind_method(D_METHOD("release_input_focus"), &Node2D::release_input_focus);
	ClassDB::bind_method(D_METHOD("has_input_focus"), &Node2D::has_input_focus);
	GDVIRTUAL_BIND(_focused_input, "event");
	ADD_SIGNAL(MethodInfo("input_focus_entered"));
	ADD_SIGNAL(MethodInfo("input_focus_exited"));
	ADD_SIGNAL(MethodInfo("focused_input", PropertyInfo(Variant::OBJECT, "event", PROPERTY_HINT_RESOURCE_TYPE, InputEvent::get_class_static())));

	ADD_SIGNAL(MethodInfo("pointer_input", PropertyInfo(Variant::OBJECT, "event", PROPERTY_HINT_RESOURCE_TYPE, InputEvent::get_class_static())));
	ADD_SIGNAL(MethodInfo("pointer_entered"));
	ADD_SIGNAL(MethodInfo("pointer_exited"));

	ADD_GROUP("Transform", "");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position", PROPERTY_HINT_RANGE, "-99999,99999,or_less,or_greater,hide_control,suffix:px"), "set_position", "get_position");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation", PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,radians_as_degrees"), "set_rotation", "get_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation_degrees", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_rotation_degrees", "get_rotation_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "scale", PROPERTY_HINT_LINK), "set_scale", "get_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "skew", PROPERTY_HINT_RANGE, "-89.9,89.9,0.1,radians_as_degrees"), "set_skew", "get_skew");
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM2D, "transform", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NONE), "set_transform", "get_transform");

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "global_position", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NONE), "set_global_position", "get_global_position");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "global_rotation", PROPERTY_HINT_NONE, "radians_as_degrees", PROPERTY_USAGE_NONE), "set_global_rotation", "get_global_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "global_rotation_degrees", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_global_rotation_degrees", "get_global_rotation_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "global_scale", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_global_scale", "get_global_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "global_skew", PROPERTY_HINT_NONE, "radians_as_degrees", PROPERTY_USAGE_NONE), "set_global_skew", "get_global_skew");
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM2D, "global_transform", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NONE), "set_global_transform", "get_global_transform");

	// The prefix keeps these clear of the `size`, `width` and `height` that scripts and subclasses (Line2D, Light2D) declare.
	ADD_GROUP("Layout", "layout_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "layout_width", PROPERTY_HINT_RANGE, "0,99999,0.01,or_greater,hide_control,suffix:px", PROPERTY_USAGE_EDITOR), "set_layout_width", "get_layout_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "layout_height", PROPERTY_HINT_RANGE, "0,99999,0.01,or_greater,hide_control,suffix:px", PROPERTY_USAGE_EDITOR), "set_layout_height", "get_layout_height");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "layout_fit_children"), "set_layout_fit_children", "is_layout_fit_children");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "layout_fit_pixel_perfect"), "set_layout_fit_pixel_perfect", "is_layout_fit_pixel_perfect");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_origin", PROPERTY_HINT_RANGE, "0,1,0.01,or_less,or_greater"), "set_layout_origin", "get_layout_origin");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_size", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NONE), "set_layout_size", "get_layout_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_box_size", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NO_EDITOR), "set_layout_box_size", "get_layout_box_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layout_mode", PROPERTY_HINT_ENUM, "Position,Anchors"), "set_layout_mode", "get_layout_mode");

	constexpr struct {
		const char *name;
		Control::LayoutPreset value;
	} anchors_presets[] = {
		{ TTRC("Full Rect"), Control::PRESET_FULL_RECT },
		{ TTRC("Top Left"), Control::PRESET_TOP_LEFT },
		{ TTRC("Top Right"), Control::PRESET_TOP_RIGHT },
		{ TTRC("Bottom Right"), Control::PRESET_BOTTOM_RIGHT },
		{ TTRC("Bottom Left"), Control::PRESET_BOTTOM_LEFT },
		{ TTRC("Center Left"), Control::PRESET_CENTER_LEFT },
		{ TTRC("Center Top"), Control::PRESET_CENTER_TOP },
		{ TTRC("Center Right"), Control::PRESET_CENTER_RIGHT },
		{ TTRC("Center Bottom"), Control::PRESET_CENTER_BOTTOM },
		{ TTRC("Center"), Control::PRESET_CENTER },
		{ TTRC("Left Wide"), Control::PRESET_LEFT_WIDE },
		{ TTRC("Top Wide"), Control::PRESET_TOP_WIDE },
		{ TTRC("Right Wide"), Control::PRESET_RIGHT_WIDE },
		{ TTRC("Bottom Wide"), Control::PRESET_BOTTOM_WIDE },
		{ TTRC("VCenter Wide"), Control::PRESET_VCENTER_WIDE },
		{ TTRC("HCenter Wide"), Control::PRESET_HCENTER_WIDE },
	};
	String anchors_presets_options = TTRC("Custom") + String(":-1");
	for (size_t i = 0; i < std_size(anchors_presets); i++) {
		anchors_presets_options += vformat(",%s:%d", anchors_presets[i].name, anchors_presets[i].value);
	}
	// Editor only: choosing a preset sets the mode, the anchors and the offsets, which are what is saved.
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layout_anchors_preset", PROPERTY_HINT_ENUM, anchors_presets_options, PROPERTY_USAGE_EDITOR), "_set_layout_anchors_preset", "_get_layout_anchors_preset");

	ADD_PROPERTY(PropertyInfo(Variant::INT, "layout_aspect", PROPERTY_HINT_ENUM, "Stretch,Fit,Cover,Width Controls Height,Height Controls Width"), "set_layout_aspect", "get_layout_aspect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "layout_aspect_ratio", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_layout_aspect_ratio", "get_layout_aspect_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_aspect_alignment", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_layout_aspect_alignment", "get_layout_aspect_alignment");

	ADD_SUBGROUP_INDENT("Anchor Points", "layout_anchor_", 1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_anchor_left", PROPERTY_HINT_RANGE, "0,1,0.001,or_less,or_greater"), "_set_layout_anchor", "get_layout_anchor", SIDE_LEFT);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_anchor_top", PROPERTY_HINT_RANGE, "0,1,0.001,or_less,or_greater"), "_set_layout_anchor", "get_layout_anchor", SIDE_TOP);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_anchor_right", PROPERTY_HINT_RANGE, "0,1,0.001,or_less,or_greater"), "_set_layout_anchor", "get_layout_anchor", SIDE_RIGHT);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_anchor_bottom", PROPERTY_HINT_RANGE, "0,1,0.001,or_less,or_greater"), "_set_layout_anchor", "get_layout_anchor", SIDE_BOTTOM);

	ADD_SUBGROUP_INDENT("Anchor Offsets", "layout_offset_", 1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_offset_left", PROPERTY_HINT_RANGE, "-4096,4096,1,or_less,or_greater,suffix:px"), "set_layout_offset", "get_layout_offset", SIDE_LEFT);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_offset_top", PROPERTY_HINT_RANGE, "-4096,4096,1,or_less,or_greater,suffix:px"), "set_layout_offset", "get_layout_offset", SIDE_TOP);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_offset_right", PROPERTY_HINT_RANGE, "-4096,4096,1,or_less,or_greater,suffix:px"), "set_layout_offset", "get_layout_offset", SIDE_RIGHT);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "layout_offset_bottom", PROPERTY_HINT_RANGE, "-4096,4096,1,or_less,or_greater,suffix:px"), "set_layout_offset", "get_layout_offset", SIDE_BOTTOM);

	// Named pointer_* rather than mouse_*, which CollisionObject2D (a Node2D) already uses for physics picking.
	ADD_GROUP("Pointer", "pointer_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pointer_filter", PROPERTY_HINT_ENUM, "Stop,Pass,Ignore"), "set_pointer_filter", "get_pointer_filter");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pointer_cursor_shape", PROPERTY_HINT_ENUM, "Arrow,I-Beam,Pointing Hand,Cross,Wait,Busy,Drag,Can Drop,Forbidden,Vertical Resize,Horizontal Resize,Secondary Diagonal Resize,Main Diagonal Resize,Move,Vertical Split,Horizontal Split,Help"), "set_pointer_cursor_shape", "get_pointer_cursor_shape");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "pointer_tooltip_text", PROPERTY_HINT_MULTILINE_TEXT), "set_pointer_tooltip_text", "get_pointer_tooltip_text");

	ADD_GROUP("Input Focus", "input_focus_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "input_focus_mode", PROPERTY_HINT_ENUM, "None,Click,All"), "set_input_focus_mode", "get_input_focus_mode");
	ADD_PROPERTYI(PropertyInfo(Variant::NODE_PATH, "input_focus_neighbor_left", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_neighbor", "get_input_focus_neighbor", SIDE_LEFT);
	ADD_PROPERTYI(PropertyInfo(Variant::NODE_PATH, "input_focus_neighbor_top", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_neighbor", "get_input_focus_neighbor", SIDE_TOP);
	ADD_PROPERTYI(PropertyInfo(Variant::NODE_PATH, "input_focus_neighbor_right", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_neighbor", "get_input_focus_neighbor", SIDE_RIGHT);
	ADD_PROPERTYI(PropertyInfo(Variant::NODE_PATH, "input_focus_neighbor_bottom", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_neighbor", "get_input_focus_neighbor", SIDE_BOTTOM);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "input_focus_next", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_next", "get_input_focus_next");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "input_focus_previous", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node2D,Control"), "set_input_focus_previous", "get_input_focus_previous");

	BIND_ENUM_CONSTANT(LAYOUT_MODE_POSITION);
	BIND_ENUM_CONSTANT(LAYOUT_MODE_ANCHORS);
}

Node2D::Node2D() {
	_define_ancestry(AncestralClass::NODE_2D);
}

Node2D::~Node2D() {
	if (layout_fit_children) {
		layout_fitting_nodes.decrement();
	}
}
