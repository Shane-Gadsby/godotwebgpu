/**************************************************************************/
/*  html_pointer_3d.cpp                                                   */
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

#ifndef _3D_DISABLED // a world panel is a 3D node: a build without 3D has none

#include "html_pointer_3d.h"

#include "core/object/class_db.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#ifndef XR_DISABLED
#include "scene/3d/xr/xr_nodes.h"
#endif

HtmlPointer3D::HtmlPointer3D() {
	set_process_internal(true);
}

XRController3D *HtmlPointer3D::_get_controller() const {
#ifndef XR_DISABLED
	if (!controller_path.is_empty()) {
		return Object::cast_to<XRController3D>(get_node_or_null(controller_path));
	}
	return Object::cast_to<XRController3D>(get_parent());
#else
	return nullptr;
#endif
}

HtmlView3D *HtmlPointer3D::get_target() const {
	return Object::cast_to<HtmlView3D>(ObjectDB::get_instance(target_id));
}

void HtmlPointer3D::set_pointer_id(int p_id) {
	if (p_id == pointer_id) {
		return;
	}
	if (HtmlView3D *t = get_target()) {
		t->pointer_exit(pointer_id);
	}
	pointer_id = p_id;
}

void HtmlPointer3D::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	if (!enabled) {
		if (HtmlView3D *t = get_target()) {
			t->pointer_exit(pointer_id);
		}
		target_id = ObjectID();
		has_hit = false;
		last_pressed = false;
		_update_visual();
	}
}

void HtmlPointer3D::set_show_ray(bool p_show) {
	show_ray = p_show;
	_update_visual();
}

void HtmlPointer3D::set_ray_color(const Color &p_color) {
	ray_color = p_color;
	if (ray_node) {
		_build_visual();
	}
}

void HtmlPointer3D::set_ray_width(float p_width) {
	ray_width = MAX(0.0005f, p_width);
	if (ray_node) {
		_build_visual();
	}
}

void HtmlPointer3D::_build_visual() {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_albedo(ray_color);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_FOG, true);
	if (!ray_node) {
		shown_length = -1.0f;
		shown_dot = Vector3(Math::INF, Math::INF, Math::INF);
		ray_node = memnew(MeshInstance3D);
		ray_node->set_name("Beam");
		ray_node->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(ray_node, false, INTERNAL_MODE_FRONT);
		dot_node = memnew(MeshInstance3D);
		dot_node->set_name("Dot");
		dot_node->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		dot_node->set_as_top_level(true);
		add_child(dot_node, false, INTERNAL_MODE_FRONT);
	}
	Ref<BoxMesh> beam;
	beam.instantiate();
	beam->set_size(Vector3(ray_width, ray_width, 1.0f));
	ray_node->set_mesh(beam);
	ray_node->set_material_override(mat);
	Ref<SphereMesh> dot;
	dot.instantiate();
	dot->set_radius(ray_width * 3.0f);
	dot->set_height(ray_width * 6.0f);
	dot->set_radial_segments(12);
	dot->set_rings(6);
	dot_node->set_mesh(dot);
	dot_node->set_material_override(mat);
}

void HtmlPointer3D::_update_visual() {
	if (!show_ray || !enabled) {
		if (ray_node) {
			ray_node->hide();
			dot_node->hide();
		}
		return;
	}
	if (!ray_node) {
		_build_visual();
	}
	const float length = has_hit ? hit_distance : max_distance;
	ray_node->show();
	if (length != shown_length) {
		ray_node->set_transform(Transform3D(Basis().scaled(Vector3(1, 1, length)), Vector3(0, 0, -length * 0.5f)));
		shown_length = length;
	}
	if (has_hit) {
		dot_node->show();
		if (hit_point != shown_dot) {
			dot_node->set_global_position(hit_point);
			shown_dot = hit_point;
		}
	} else {
		dot_node->hide();
	}
}

void HtmlPointer3D::_tick(double p_delta) {
	if (!enabled || !is_inside_tree()) {
		return;
	}
	const Transform3D gt = get_global_transform();
	const Vector3 origin = gt.origin;
	const Vector3 direction = -gt.basis.get_column(2).normalized();

	bool pressed = manual_pressed;
	Vector2 stick = manual_scroll;
#ifndef XR_DISABLED
	if (XRController3D *controller = _get_controller()) {
		if (!button_action.is_empty() && controller->is_button_pressed(button_action)) {
			pressed = true;
		}
		if (!scroll_action.is_empty() && stick == Vector2()) {
			stick = controller->get_vector2(scroll_action);
		}
	}
#endif

	// A held button keeps the panel it went down on, so a drag carries on past its edge; otherwise the nearest hit wins.
	HtmlView3D *target = get_target();
	const bool holding = last_pressed && target && target->is_pointer_inside(pointer_id);
	if (!holding) {
		target = nullptr;
		float best = Math::INF;
		for (HtmlView3D *v : HtmlView3D::get_instances()) {
			if (!v->is_inside_tree() || !v->is_visible_in_tree() || !v->has_mouse_input()) {
				continue;
			}
			const HtmlView3D::Hit h = v->raycast_hit(origin, direction, max_distance);
			if (h.hit && h.t < best) {
				best = h.t;
				target = v;
			}
		}
	}
	for (HtmlView3D *v : HtmlView3D::get_instances()) {
		if (v != target && v->is_pointer_inside(pointer_id)) {
			v->pointer_exit(pointer_id);
		}
	}
	target_id = target ? target->get_instance_id() : ObjectID();
	has_hit = false;
	if (target) {
		target->pointer_move(pointer_id, origin, direction);
		const HtmlView3D::Hit h = target->raycast_hit(origin, direction, max_distance);
		if (h.hit) {
			has_hit = true;
			hit_distance = h.t;
			hit_point = origin + direction * h.t;
		}
		if (pressed != last_pressed) {
			target->pointer_button(pointer_id, MouseButton::LEFT, pressed);
		}
		const float len = stick.length();
		if (len > scroll_deadzone && target->is_pointer_inside(pointer_id)) {
			const float strength = (len - scroll_deadzone) / (1.0f - scroll_deadzone);
			const Vector2 dir = stick / len;
			target->pointer_scroll(pointer_id, Vector2(dir.x, -dir.y) * (strength * scroll_speed * (float)p_delta));
		}
	}
	last_pressed = pressed && target != nullptr;
	_update_visual();
}

void HtmlPointer3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			_tick(get_process_delta_time());
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (HtmlView3D *t = get_target()) {
				t->pointer_exit(pointer_id);
			}
			target_id = ObjectID();
			has_hit = false;
			last_pressed = false;
		} break;
	}
}

void HtmlPointer3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_pointer_id", "id"), &HtmlPointer3D::set_pointer_id);
	ClassDB::bind_method(D_METHOD("get_pointer_id"), &HtmlPointer3D::get_pointer_id);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &HtmlPointer3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &HtmlPointer3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_max_distance", "distance"), &HtmlPointer3D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &HtmlPointer3D::get_max_distance);
	ClassDB::bind_method(D_METHOD("set_button_action", "name"), &HtmlPointer3D::set_button_action);
	ClassDB::bind_method(D_METHOD("get_button_action"), &HtmlPointer3D::get_button_action);
	ClassDB::bind_method(D_METHOD("set_scroll_action", "name"), &HtmlPointer3D::set_scroll_action);
	ClassDB::bind_method(D_METHOD("get_scroll_action"), &HtmlPointer3D::get_scroll_action);
	ClassDB::bind_method(D_METHOD("set_scroll_speed", "speed"), &HtmlPointer3D::set_scroll_speed);
	ClassDB::bind_method(D_METHOD("get_scroll_speed"), &HtmlPointer3D::get_scroll_speed);
	ClassDB::bind_method(D_METHOD("set_scroll_deadzone", "deadzone"), &HtmlPointer3D::set_scroll_deadzone);
	ClassDB::bind_method(D_METHOD("get_scroll_deadzone"), &HtmlPointer3D::get_scroll_deadzone);
	ClassDB::bind_method(D_METHOD("set_show_ray", "show"), &HtmlPointer3D::set_show_ray);
	ClassDB::bind_method(D_METHOD("get_show_ray"), &HtmlPointer3D::get_show_ray);
	ClassDB::bind_method(D_METHOD("set_ray_color", "color"), &HtmlPointer3D::set_ray_color);
	ClassDB::bind_method(D_METHOD("get_ray_color"), &HtmlPointer3D::get_ray_color);
	ClassDB::bind_method(D_METHOD("set_ray_width", "width"), &HtmlPointer3D::set_ray_width);
	ClassDB::bind_method(D_METHOD("get_ray_width"), &HtmlPointer3D::get_ray_width);
	ClassDB::bind_method(D_METHOD("set_controller_path", "path"), &HtmlPointer3D::set_controller_path);
	ClassDB::bind_method(D_METHOD("get_controller_path"), &HtmlPointer3D::get_controller_path);
	ClassDB::bind_method(D_METHOD("set_pressed", "pressed"), &HtmlPointer3D::set_pressed);
	ClassDB::bind_method(D_METHOD("is_pressed"), &HtmlPointer3D::is_pressed);
	ClassDB::bind_method(D_METHOD("set_scroll_input", "stick"), &HtmlPointer3D::set_scroll_input);
	ClassDB::bind_method(D_METHOD("get_target"), &HtmlPointer3D::get_target);
	ClassDB::bind_method(D_METHOD("has_target_hit"), &HtmlPointer3D::has_target_hit);
	ClassDB::bind_method(D_METHOD("get_hit_distance"), &HtmlPointer3D::get_hit_distance);
	ClassDB::bind_method(D_METHOD("get_hit_point"), &HtmlPointer3D::get_hit_point);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pointer_id", PROPERTY_HINT_RANGE, "1,64,1,or_greater"), "set_pointer_id", "get_pointer_id");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0.1,100,0.1,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "controller_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "XRController3D"), "set_controller_path", "get_controller_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "button_action"), "set_button_action", "get_button_action");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "scroll_action"), "set_scroll_action", "get_scroll_action");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scroll_speed", PROPERTY_HINT_RANGE, "0,60,0.1,suffix:notches/s"), "set_scroll_speed", "get_scroll_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scroll_deadzone", PROPERTY_HINT_RANGE, "0,0.95,0.01"), "set_scroll_deadzone", "get_scroll_deadzone");
	ADD_GROUP("Beam", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_ray"), "set_show_ray", "get_show_ray");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "ray_color"), "set_ray_color", "get_ray_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ray_width", PROPERTY_HINT_RANGE, "0.0005,0.05,0.0005,suffix:m"), "set_ray_width", "get_ray_width");
}

#endif // _3D_DISABLED
