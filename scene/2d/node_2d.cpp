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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/viewport.h"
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

	return state;
}

void Node2D::_edit_set_state(const Dictionary &p_state) {
	position = p_state["position"];
	rotation = p_state["rotation"];
	scale = p_state["scale"];
	skew = p_state["skew"];

	_update_transform();

	set_layout_box_size(p_state.get("layout_box_size", layout_box_size));
	set_layout_origin(p_state.get("layout_origin", layout_origin));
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

void Node2D::_update_transform() {
	transform.set_rotation_scale_and_skew(rotation, scale, skew);
	transform.columns[2] = position;

	RenderingServer::get_singleton()->canvas_item_set_transform(get_canvas_item(), transform);

	_notify_transform();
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

void Node2D::set_transform(const Transform2D &p_transform) {
	ERR_THREAD_GUARD;
	transform = p_transform;
	_set_xform_dirty(true);

	if (!_is_using_identity_transform()) {
		RenderingServer::get_singleton()->canvas_item_set_transform(get_canvas_item(), transform);
	}

	_notify_transform();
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
		} break;
		case NOTIFICATION_EXIT_TREE: {
			ERR_MAIN_THREAD_GUARD;

			if (get_viewport()) {
				get_parent()->disconnect(SNAME("child_order_changed"), callable_mp(get_viewport(), &Viewport::gui_set_root_order_dirty));
			}
		} break;
	}
}

bool Node2D::_is_layout_box_used() const {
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
	// Classes with content decide for themselves whether Control children anchor to it.
	return _is_layout_box_used() ? _get_layout_box() : Rect2();
}

Point2 Node2D::get_aligned_position(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin) const {
	ERR_READ_THREAD_GUARD_V(Point2());
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), get_position(), "The node must be inside the scene tree to be aligned.");

	// Align to the closest ancestor that has a size, or else to the viewport.
	Rect2 target;
	Transform2D parent_to_target;
	const CanvasItem *item = get_parent_item();
	while (item) {
		const Node2D *node_2d = Object::cast_to<Node2D>(item);
		target = node_2d ? node_2d->get_layout_rect() : item->get_anchorable_rect();
		if (target.has_area()) {
			break;
		}
		parent_to_target = item->get_transform() * parent_to_target;
		item = item->get_parent_item();
	}
	if (!item) {
		target = _get_viewport_anchorable_rect();
	}
	ERR_FAIL_COND_V_MSG(Math::is_zero_approx(parent_to_target.determinant()), get_position(), "Can't align a node whose parent has a scale of zero.");

	// The bounds of the node as the target sees it, so rotated and flipped nodes align by their visible edges.
	const Rect2 bounds = (parent_to_target * get_transform()).xform(get_layout_rect());

	const LayoutAlign align[2] = { p_horizontal, p_vertical };
	Vector2 offset;
	for (int i = 0; i < 2; i++) {
		switch (align[i]) {
			case LAYOUT_ALIGN_KEEP: {
			} break;
			case LAYOUT_ALIGN_BEGIN: {
				offset[i] = target.position[i] + p_margin[i] - bounds.position[i];
			} break;
			case LAYOUT_ALIGN_CENTER: {
				offset[i] = target.get_center()[i] - bounds.get_center()[i];
			} break;
			case LAYOUT_ALIGN_END: {
				offset[i] = target.get_end()[i] - p_margin[i] - bounds.get_end()[i];
			} break;
		}
	}

	return get_position() + parent_to_target.affine_inverse().basis_xform(offset);
}

void Node2D::align_in_parent(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin) {
	ERR_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!is_inside_tree(), "The node must be inside the scene tree to be aligned.");
	set_position(get_aligned_position(p_horizontal, p_vertical, p_margin));
}

void Node2D::_validate_property(PropertyInfo &p_property) const {
	if (!p_property.name.begins_with("layout_")) {
		return;
	}
	Rect2 content;
	const LayoutContent content_type = _get_layout_content(content);
	if (content_type == LAYOUT_CONTENT_NONE) {
		return;
	}
	if (p_property.name == "layout_box_size" || p_property.name == "layout_origin") {
		p_property.usage = PROPERTY_USAGE_NONE;
	} else if (content_type == LAYOUT_CONTENT_FIXED && (p_property.name == "layout_width" || p_property.name == "layout_height")) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY;
	}
}

bool Node2D::_property_can_revert(const StringName &p_name) const {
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
	ClassDB::bind_method(D_METHOD("set_layout_origin", "origin"), &Node2D::set_layout_origin);
	ClassDB::bind_method(D_METHOD("get_layout_origin"), &Node2D::get_layout_origin);
	ClassDB::bind_method(D_METHOD("get_layout_rect"), &Node2D::get_layout_rect);
	ClassDB::bind_method(D_METHOD("get_aligned_position", "horizontal", "vertical", "margin"), &Node2D::get_aligned_position, DEFVAL(Vector2()));
	ClassDB::bind_method(D_METHOD("align_in_parent", "horizontal", "vertical", "margin"), &Node2D::align_in_parent, DEFVAL(Vector2()));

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
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_origin", PROPERTY_HINT_RANGE, "0,1,0.01,or_less,or_greater"), "set_layout_origin", "get_layout_origin");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_size", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NONE), "set_layout_size", "get_layout_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "layout_box_size", PROPERTY_HINT_NONE, "suffix:px", PROPERTY_USAGE_NO_EDITOR), "set_layout_box_size", "get_layout_box_size");

	BIND_ENUM_CONSTANT(LAYOUT_ALIGN_KEEP);
	BIND_ENUM_CONSTANT(LAYOUT_ALIGN_BEGIN);
	BIND_ENUM_CONSTANT(LAYOUT_ALIGN_CENTER);
	BIND_ENUM_CONSTANT(LAYOUT_ALIGN_END);
}

Node2D::Node2D() {
	_define_ancestry(AncestralClass::NODE_2D);
}
