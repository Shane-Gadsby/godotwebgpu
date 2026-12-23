/**************************************************************************/
/*  swimmer_3d.cpp                                                        */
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

#ifndef _3D_DISABLED // a swimmer is a 3D node and reads a WaterSurface3D: a build without 3D has neither

#include "swimmer_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

#include "modules/water/buoyancy_common.h"
#include "modules/water/water_surface_3d.h"

Swimmer3D::Swimmer3D() {
}

WaterSurface3D *Swimmer3D::_get_water() {
	return BuoyancyCommon::find_water(this, water_path, water_cache, water_search_msec);
}

Swimmer3D::State Swimmer3D::_compute_state(float p_surface, float p_feet_y) {
	const float depth = p_surface - p_feet_y;
	if (depth <= wade_depth) {
		return STATE_DRY;
	}
	const float eye_depth = p_surface - (p_feet_y + eye_height);
	if (eye_depth > 0.05f) {
		return STATE_SUBMERGED;
	}
	if (depth >= swim_depth) {
		return STATE_SWIMMING;
	}
	return STATE_WADING;
}

void Swimmer3D::update_state() {
	if (!is_inside_tree()) {
		return;
	}
	const Vector3 feet = get_global_position();
	const float surface = BuoyancyCommon::water_height_at(_get_water(), feet, fallback_water_level);
	const State next = _compute_state(surface, feet.y);
	if (next != state) {
		const State old = state;
		state = next;
		emit_signal(SNAME("state_changed"), (int)old, (int)next);
	}
}

void Swimmer3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_physics_process_internal(true);
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				update_state();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			water_cache = ObjectID();
		} break;
	}
}

float Swimmer3D::get_surface_height() {
	return BuoyancyCommon::water_height_at(_get_water(), get_global_position(), fallback_water_level);
}

Vector3 Swimmer3D::get_surface_normal() {
	WaterSurface3D *water = _get_water();
	return water ? water->get_normal_at(get_global_position()) : Vector3(0, 1, 0);
}

float Swimmer3D::get_submerged_depth() {
	return CLAMP(get_surface_height() - get_global_position().y, 0.0f, body_height);
}

float Swimmer3D::get_submersion_ratio() {
	return get_submerged_depth() / MAX(body_height, 0.01f);
}

float Swimmer3D::get_eye_depth() {
	return get_surface_height() - (get_global_position().y + eye_height);
}

Swimmer3D::State Swimmer3D::get_state() const {
	return state;
}

bool Swimmer3D::is_in_water() const {
	return state != STATE_DRY;
}

bool Swimmer3D::is_head_underwater() const {
	return state == STATE_SUBMERGED;
}

float Swimmer3D::get_wade_speed_scale() {
	if (state != STATE_WADING) {
		return 1.0f;
	}
	return 1.0f - 0.5f * CLAMP(get_submerged_depth() / MAX(swim_depth, 0.01f), 0.0f, 1.0f);
}

// One step of swimming for a CharacterBody3D: p_velocity in, the velocity to hand to move_and_slide() out. p_wish_direction
// is the input in world space, a length of one or less; its Y component dives or climbs. At the surface the character
// floats with the waterline float_height above its feet (a critically damped spring on the height), under it moves in
// all three axes and drifts up on its own.
Vector3 Swimmer3D::compute_swim_velocity(const Vector3 &p_velocity, const Vector3 &p_wish_direction, float p_delta) {
	update_state();
	if (state == STATE_DRY || state == STATE_WADING) {
		return p_velocity;
	}
	Vector3 wish = p_wish_direction;
	if (wish.length_squared() > 1.0f) {
		wish = wish.normalized();
	}
	Vector3 v = p_velocity;
	const float surface = get_surface_height();
	const float feet_y = get_global_position().y;
	if (state == STATE_SWIMMING) {
		const Vector3 target_h = Vector3(wish.x, 0, wish.z) * swim_speed;
		Vector3 horizontal = Vector3(v.x, 0, v.z).move_toward(target_h, acceleration * p_delta);
		horizontal *= MAX(1.0f - water_drag * 0.25f * p_delta, 0.0f);
		float vy = v.y;
		if (wish.y < -0.1f) {
			// Diving: the input sets the sinking speed, the spring lets go.
			vy = Math::move_toward(vy, (float)(wish.y * dive_speed), (float)(acceleration * p_delta));
		} else {
			const float target_y = surface - float_height;
			const float k = surface_stiffness;
			const float c = 2.0f * Math::sqrt(k);
			vy += (k * (target_y - feet_y) - c * vy) * p_delta;
		}
		return Vector3(horizontal.x, vy, horizontal.z);
	}
	// Submerged.
	if (wish.length_squared() > 0.01f) {
		v = v.move_toward(wish * dive_speed, acceleration * p_delta);
	} else {
		// No input: the water carries the swimmer up, against its own drag.
		v.y = MIN(v.y + buoyancy_acceleration * p_delta, max_rise_speed);
	}
	v *= MAX(1.0f - water_drag * p_delta, 0.0f);
	return v;
}

#define SWIM_SETTER_GETTER(m_name, m_member) \
	void Swimmer3D::set_##m_name(float p_value) { \
		m_member = p_value; \
	} \
	float Swimmer3D::get_##m_name() const { \
		return m_member; \
	}

SWIM_SETTER_GETTER(fallback_water_level, fallback_water_level)
SWIM_SETTER_GETTER(body_height, body_height)
SWIM_SETTER_GETTER(eye_height, eye_height)
SWIM_SETTER_GETTER(wade_depth, wade_depth)
SWIM_SETTER_GETTER(swim_depth, swim_depth)
SWIM_SETTER_GETTER(float_height, float_height)
SWIM_SETTER_GETTER(swim_speed, swim_speed)
SWIM_SETTER_GETTER(dive_speed, dive_speed)
SWIM_SETTER_GETTER(acceleration, acceleration)
SWIM_SETTER_GETTER(water_drag, water_drag)
SWIM_SETTER_GETTER(buoyancy_acceleration, buoyancy_acceleration)
SWIM_SETTER_GETTER(max_rise_speed, max_rise_speed)
SWIM_SETTER_GETTER(surface_stiffness, surface_stiffness)

void Swimmer3D::set_water_path(const NodePath &p_path) {
	water_path = p_path;
	water_cache = ObjectID();
}

NodePath Swimmer3D::get_water_path() const {
	return water_path;
}

void Swimmer3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_water_path", "path"), &Swimmer3D::set_water_path);
	ClassDB::bind_method(D_METHOD("get_water_path"), &Swimmer3D::get_water_path);
	ClassDB::bind_method(D_METHOD("set_fallback_water_level", "level"), &Swimmer3D::set_fallback_water_level);
	ClassDB::bind_method(D_METHOD("get_fallback_water_level"), &Swimmer3D::get_fallback_water_level);
	ClassDB::bind_method(D_METHOD("set_body_height", "height"), &Swimmer3D::set_body_height);
	ClassDB::bind_method(D_METHOD("get_body_height"), &Swimmer3D::get_body_height);
	ClassDB::bind_method(D_METHOD("set_eye_height", "height"), &Swimmer3D::set_eye_height);
	ClassDB::bind_method(D_METHOD("get_eye_height"), &Swimmer3D::get_eye_height);
	ClassDB::bind_method(D_METHOD("set_wade_depth", "depth"), &Swimmer3D::set_wade_depth);
	ClassDB::bind_method(D_METHOD("get_wade_depth"), &Swimmer3D::get_wade_depth);
	ClassDB::bind_method(D_METHOD("set_swim_depth", "depth"), &Swimmer3D::set_swim_depth);
	ClassDB::bind_method(D_METHOD("get_swim_depth"), &Swimmer3D::get_swim_depth);
	ClassDB::bind_method(D_METHOD("set_float_height", "height"), &Swimmer3D::set_float_height);
	ClassDB::bind_method(D_METHOD("get_float_height"), &Swimmer3D::get_float_height);
	ClassDB::bind_method(D_METHOD("set_swim_speed", "speed"), &Swimmer3D::set_swim_speed);
	ClassDB::bind_method(D_METHOD("get_swim_speed"), &Swimmer3D::get_swim_speed);
	ClassDB::bind_method(D_METHOD("set_dive_speed", "speed"), &Swimmer3D::set_dive_speed);
	ClassDB::bind_method(D_METHOD("get_dive_speed"), &Swimmer3D::get_dive_speed);
	ClassDB::bind_method(D_METHOD("set_acceleration", "acceleration"), &Swimmer3D::set_acceleration);
	ClassDB::bind_method(D_METHOD("get_acceleration"), &Swimmer3D::get_acceleration);
	ClassDB::bind_method(D_METHOD("set_water_drag", "drag"), &Swimmer3D::set_water_drag);
	ClassDB::bind_method(D_METHOD("get_water_drag"), &Swimmer3D::get_water_drag);
	ClassDB::bind_method(D_METHOD("set_buoyancy_acceleration", "acceleration"), &Swimmer3D::set_buoyancy_acceleration);
	ClassDB::bind_method(D_METHOD("get_buoyancy_acceleration"), &Swimmer3D::get_buoyancy_acceleration);
	ClassDB::bind_method(D_METHOD("set_max_rise_speed", "speed"), &Swimmer3D::set_max_rise_speed);
	ClassDB::bind_method(D_METHOD("get_max_rise_speed"), &Swimmer3D::get_max_rise_speed);
	ClassDB::bind_method(D_METHOD("set_surface_stiffness", "stiffness"), &Swimmer3D::set_surface_stiffness);
	ClassDB::bind_method(D_METHOD("get_surface_stiffness"), &Swimmer3D::get_surface_stiffness);

	ClassDB::bind_method(D_METHOD("get_state"), &Swimmer3D::get_state);
	ClassDB::bind_method(D_METHOD("is_in_water"), &Swimmer3D::is_in_water);
	ClassDB::bind_method(D_METHOD("is_head_underwater"), &Swimmer3D::is_head_underwater);
	ClassDB::bind_method(D_METHOD("get_surface_height"), &Swimmer3D::get_surface_height);
	ClassDB::bind_method(D_METHOD("get_surface_normal"), &Swimmer3D::get_surface_normal);
	ClassDB::bind_method(D_METHOD("get_submerged_depth"), &Swimmer3D::get_submerged_depth);
	ClassDB::bind_method(D_METHOD("get_submersion_ratio"), &Swimmer3D::get_submersion_ratio);
	ClassDB::bind_method(D_METHOD("get_eye_depth"), &Swimmer3D::get_eye_depth);
	ClassDB::bind_method(D_METHOD("get_wade_speed_scale"), &Swimmer3D::get_wade_speed_scale);
	ClassDB::bind_method(D_METHOD("compute_swim_velocity", "velocity", "wish_direction", "delta"), &Swimmer3D::compute_swim_velocity);
	ClassDB::bind_method(D_METHOD("update_state"), &Swimmer3D::update_state);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "water_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WaterSurface3D"), "set_water_path", "get_water_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fallback_water_level", PROPERTY_HINT_NONE, "suffix:m"), "set_fallback_water_level", "get_fallback_water_level");
	ADD_GROUP("Body", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "body_height", PROPERTY_HINT_RANGE, "0.1,10,0.01,or_greater,suffix:m"), "set_body_height", "get_body_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "eye_height", PROPERTY_HINT_RANGE, "0.1,10,0.01,or_greater,suffix:m"), "set_eye_height", "get_eye_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wade_depth", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:m"), "set_wade_depth", "get_wade_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swim_depth", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_swim_depth", "get_swim_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "float_height", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_float_height", "get_float_height");
	ADD_GROUP("Movement", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swim_speed", PROPERTY_HINT_RANGE, "0,50,0.01,or_greater,suffix:m/s"), "set_swim_speed", "get_swim_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dive_speed", PROPERTY_HINT_RANGE, "0,50,0.01,or_greater,suffix:m/s"), "set_dive_speed", "get_dive_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "acceleration", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m/s²"), "set_acceleration", "get_acceleration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "water_drag", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater"), "set_water_drag", "get_water_drag");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "buoyancy_acceleration", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater,suffix:m/s²"), "set_buoyancy_acceleration", "get_buoyancy_acceleration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_rise_speed", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater,suffix:m/s"), "set_max_rise_speed", "get_max_rise_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "surface_stiffness", PROPERTY_HINT_RANGE, "1,200,0.1,or_greater"), "set_surface_stiffness", "get_surface_stiffness");

	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "old_state"), PropertyInfo(Variant::INT, "new_state")));

	BIND_ENUM_CONSTANT(STATE_DRY);
	BIND_ENUM_CONSTANT(STATE_WADING);
	BIND_ENUM_CONSTANT(STATE_SWIMMING);
	BIND_ENUM_CONSTANT(STATE_SUBMERGED);
}

#endif // _3D_DISABLED
