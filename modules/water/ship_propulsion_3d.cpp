/**************************************************************************/
/*  ship_propulsion_3d.cpp                                                */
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

#include "ship_propulsion_3d.h"

#ifndef PHYSICS_3D_DISABLED

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/3d/physics/rigid_body_3d.h"

#include "modules/water/buoyancy_common.h"
#include "modules/water/water_surface_3d.h"

ShipPropulsion3D::ShipPropulsion3D() {
}

RigidBody3D *ShipPropulsion3D::_get_body() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!body_path.is_empty()) {
		return Object::cast_to<RigidBody3D>(get_node_or_null(body_path));
	}
	return Object::cast_to<RigidBody3D>(get_parent());
}

WaterSurface3D *ShipPropulsion3D::_get_water() {
	return BuoyancyCommon::find_water(this, water_path, water_cache, water_search_msec);
}

void ShipPropulsion3D::_tick(double p_delta) {
	RigidBody3D *body = _get_body();
	const float dt = (float)p_delta;
	if (!body || dt <= 0.0f) {
		last_thrust = 0.0f;
		return;
	}
	WaterSurface3D *water = _get_water();
	const Transform3D gt = get_global_transform();
	const Vector3 origin = gt.origin;
	const Vector3 fwd = -gt.basis.get_column(2).normalized();
	const Vector3 right = gt.basis.get_column(0).normalized();
	const Vector3 aft = -fwd;
	const Vector3 body_origin = body->get_global_position();
	const Vector3 com = BuoyancyCommon::get_center_of_mass_world(body);
	const Vector3 v_com = body->get_linear_velocity();
	const Vector3 omega = body->get_angular_velocity();

	// The engine follows the throttle with a lag.
	engine_state += (throttle - engine_state) * (1.0f - Math::exp(-dt / MAX(engine_response, 0.001f)));

	// Thrust: a propeller turning at the engine's speed, with the advance ratio's loss as the ship picks up speed, zero
	// at the free speed, and as much of it as is under the water.
	const float h = BuoyancyCommon::water_height_at(water, origin, fallback_water_level);
	propeller_submersion = CLAMP(0.5f + (h - origin.y) / MAX(propeller_diameter, 0.01f), 0.0f, 1.0f);
	const Vector3 v_prop = v_com + omega.cross(origin - com);
	const float v_axial = v_prop.dot(fwd);
	const float sgn = engine_state >= 0.0f ? 1.0f : -1.0f;
	const float at = Math::abs(engine_state);
	float thrust = max_thrust * MAX(at * at - at * sgn * v_axial / MAX(free_speed, 0.01f), 0.0f);
	thrust *= sgn * (sgn < 0.0f ? reverse_ratio : 1.0f) * propeller_submersion;
	last_thrust = thrust;
	if (thrust != 0.0f) {
		body->apply_force(fwd * thrust, origin - body_origin);
	}

	// The rudder swings toward the wheel at a fixed rate.
	const float target = rudder * Math::deg_to_rad(rudder_max_angle);
	const float step = Math::deg_to_rad(rudder_rate) * dt;
	rudder_state += CLAMP(target - rudder_state, -step, step);

	last_rudder_force = Vector3();
	const Vector3 rp = gt.xform(rudder_offset);
	const float h_r = BuoyancyCommon::water_height_at(water, rp, fallback_water_level);
	if (rp.y < h_r) {
		const Vector3 v_r = v_com + omega.cross(rp - com);
		// The propeller's wash speeds up the water that reaches the rudder: momentum theory, u = sqrt(T / 2 rho A).
		const float disc = Math::PI * 0.25f * propeller_diameter * propeller_diameter;
		const float wash = Math::sqrt(Math::abs(thrust) / MAX(2.0f * fluid_density * disc, 1e-3f)) * prop_wash * (thrust >= 0.0f ? 1.0f : -1.0f);
		const Vector3 flow = -v_r - fwd * wash;
		const float fx = flow.dot(right);
		const float fz = flow.dot(aft);
		const float speed = Math::sqrt(fx * fx + fz * fz);
		if (speed > 0.05f) {
			const float phi = Math::atan2(fx, fz);
			// The flat plate's lift is symmetric and repeats every half turn; the force follows the flow's direction.
			float alpha = phi - rudder_state;
			alpha = Math::fposmod(alpha + (float)(Math::PI * 0.5), (float)Math::PI) - (float)(Math::PI * 0.5);
			const float slope = 2.0f * Math::PI * rudder_aspect / (rudder_aspect + 2.0f);
			const float stall = Math::deg_to_rad(MAX(rudder_stall_angle, 1.0f));
			const float a_abs = Math::abs(alpha);
			const float sgn_a = alpha >= 0.0f ? 1.0f : -1.0f;
			const float stalled = CLAMP((a_abs - stall) / 0.4f, 0.0f, 1.0f);
			const float cl = sgn_a * (a_abs < stall ? slope * a_abs : slope * stall * (1.0f - 0.5f * stalled));
			const float cd = 0.02f + cl * cl / (Math::PI * rudder_aspect * 0.8f) + 1.2f * Math::sin(a_abs) * Math::sin(a_abs) * stalled;
			const float q = 0.5f * fluid_density * speed * speed * rudder_area;
			const Vector3 flow_dir = (right * fx + aft * fz) / speed;
			const Vector3 lift_dir = right * (fz / speed) - aft * (fx / speed);
			const Vector3 f = (lift_dir * cl + flow_dir * cd) * q;
			last_rudder_force = f;
			body->apply_force(f, rp - body_origin);
		}
	}
}

void ShipPropulsion3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_physics_process_internal(true);
			update_configuration_warnings();
		} break;
		case NOTIFICATION_PARENTED: {
			update_configuration_warnings();
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				_tick(get_physics_process_delta_time());
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			water_cache = ObjectID();
		} break;
	}
}

#define SHIP_SETTER_GETTER(m_name, m_member, m_extra) \
	void ShipPropulsion3D::set_##m_name(float p_value) { \
		m_member = p_value; \
		m_extra \
	} \
	float ShipPropulsion3D::get_##m_name() const { \
		return m_member; \
	}

SHIP_SETTER_GETTER(fallback_water_level, fallback_water_level, )
SHIP_SETTER_GETTER(fluid_density, fluid_density, fluid_density = MAX(fluid_density, 1.0f);)
SHIP_SETTER_GETTER(throttle, throttle, throttle = CLAMP(throttle, -1.0f, 1.0f);)
SHIP_SETTER_GETTER(rudder, rudder, rudder = CLAMP(rudder, -1.0f, 1.0f);)
SHIP_SETTER_GETTER(max_thrust, max_thrust, max_thrust = MAX(max_thrust, 0.0f);)
SHIP_SETTER_GETTER(reverse_ratio, reverse_ratio, )
SHIP_SETTER_GETTER(free_speed, free_speed, free_speed = MAX(free_speed, 0.01f);)
SHIP_SETTER_GETTER(engine_response, engine_response, )
SHIP_SETTER_GETTER(propeller_diameter, propeller_diameter, propeller_diameter = MAX(propeller_diameter, 0.01f);)
SHIP_SETTER_GETTER(rudder_area, rudder_area, )
SHIP_SETTER_GETTER(rudder_max_angle, rudder_max_angle, )
SHIP_SETTER_GETTER(rudder_rate, rudder_rate, )
SHIP_SETTER_GETTER(rudder_aspect, rudder_aspect, rudder_aspect = MAX(rudder_aspect, 0.1f);)
SHIP_SETTER_GETTER(rudder_stall_angle, rudder_stall_angle, )
SHIP_SETTER_GETTER(prop_wash, prop_wash, )

void ShipPropulsion3D::set_body_path(const NodePath &p_path) {
	body_path = p_path;
	update_configuration_warnings();
}

NodePath ShipPropulsion3D::get_body_path() const {
	return body_path;
}

void ShipPropulsion3D::set_water_path(const NodePath &p_path) {
	water_path = p_path;
	water_cache = ObjectID();
}

NodePath ShipPropulsion3D::get_water_path() const {
	return water_path;
}

void ShipPropulsion3D::set_rudder_offset(const Vector3 &p_offset) {
	rudder_offset = p_offset;
}

Vector3 ShipPropulsion3D::get_rudder_offset() const {
	return rudder_offset;
}

float ShipPropulsion3D::get_speed() const {
	RigidBody3D *body = _get_body();
	return body ? body->get_linear_velocity().length() : 0.0f;
}

float ShipPropulsion3D::get_forward_speed() const {
	RigidBody3D *body = _get_body();
	return body ? body->get_linear_velocity().dot(-get_global_transform().basis.get_column(2).normalized()) : 0.0f;
}

float ShipPropulsion3D::get_yaw_rate() const {
	RigidBody3D *body = _get_body();
	return body ? body->get_angular_velocity().y : 0.0f;
}

float ShipPropulsion3D::get_thrust() const {
	return last_thrust;
}

float ShipPropulsion3D::get_engine_state() const {
	return engine_state;
}

float ShipPropulsion3D::get_rudder_angle() const {
	return Math::rad_to_deg(rudder_state);
}

float ShipPropulsion3D::get_propeller_submersion() const {
	return propeller_submersion;
}

PackedStringArray ShipPropulsion3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	if (is_inside_tree() && !_get_body()) {
		warnings.push_back(RTR("ShipPropulsion3D needs a RigidBody3D as its parent (or a body_path to one): it pushes on that body."));
	}
	return warnings;
}

void ShipPropulsion3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_body_path", "path"), &ShipPropulsion3D::set_body_path);
	ClassDB::bind_method(D_METHOD("get_body_path"), &ShipPropulsion3D::get_body_path);
	ClassDB::bind_method(D_METHOD("set_water_path", "path"), &ShipPropulsion3D::set_water_path);
	ClassDB::bind_method(D_METHOD("get_water_path"), &ShipPropulsion3D::get_water_path);
	ClassDB::bind_method(D_METHOD("set_fallback_water_level", "level"), &ShipPropulsion3D::set_fallback_water_level);
	ClassDB::bind_method(D_METHOD("get_fallback_water_level"), &ShipPropulsion3D::get_fallback_water_level);
	ClassDB::bind_method(D_METHOD("set_fluid_density", "density"), &ShipPropulsion3D::set_fluid_density);
	ClassDB::bind_method(D_METHOD("get_fluid_density"), &ShipPropulsion3D::get_fluid_density);
	ClassDB::bind_method(D_METHOD("set_throttle", "throttle"), &ShipPropulsion3D::set_throttle);
	ClassDB::bind_method(D_METHOD("get_throttle"), &ShipPropulsion3D::get_throttle);
	ClassDB::bind_method(D_METHOD("set_rudder", "rudder"), &ShipPropulsion3D::set_rudder);
	ClassDB::bind_method(D_METHOD("get_rudder"), &ShipPropulsion3D::get_rudder);
	ClassDB::bind_method(D_METHOD("set_max_thrust", "newtons"), &ShipPropulsion3D::set_max_thrust);
	ClassDB::bind_method(D_METHOD("get_max_thrust"), &ShipPropulsion3D::get_max_thrust);
	ClassDB::bind_method(D_METHOD("set_reverse_ratio", "ratio"), &ShipPropulsion3D::set_reverse_ratio);
	ClassDB::bind_method(D_METHOD("get_reverse_ratio"), &ShipPropulsion3D::get_reverse_ratio);
	ClassDB::bind_method(D_METHOD("set_free_speed", "speed"), &ShipPropulsion3D::set_free_speed);
	ClassDB::bind_method(D_METHOD("get_free_speed"), &ShipPropulsion3D::get_free_speed);
	ClassDB::bind_method(D_METHOD("set_engine_response", "seconds"), &ShipPropulsion3D::set_engine_response);
	ClassDB::bind_method(D_METHOD("get_engine_response"), &ShipPropulsion3D::get_engine_response);
	ClassDB::bind_method(D_METHOD("set_propeller_diameter", "diameter"), &ShipPropulsion3D::set_propeller_diameter);
	ClassDB::bind_method(D_METHOD("get_propeller_diameter"), &ShipPropulsion3D::get_propeller_diameter);
	ClassDB::bind_method(D_METHOD("set_rudder_offset", "offset"), &ShipPropulsion3D::set_rudder_offset);
	ClassDB::bind_method(D_METHOD("get_rudder_offset"), &ShipPropulsion3D::get_rudder_offset);
	ClassDB::bind_method(D_METHOD("set_rudder_area", "area"), &ShipPropulsion3D::set_rudder_area);
	ClassDB::bind_method(D_METHOD("get_rudder_area"), &ShipPropulsion3D::get_rudder_area);
	ClassDB::bind_method(D_METHOD("set_rudder_max_angle", "degrees"), &ShipPropulsion3D::set_rudder_max_angle);
	ClassDB::bind_method(D_METHOD("get_rudder_max_angle"), &ShipPropulsion3D::get_rudder_max_angle);
	ClassDB::bind_method(D_METHOD("set_rudder_rate", "degrees_per_second"), &ShipPropulsion3D::set_rudder_rate);
	ClassDB::bind_method(D_METHOD("get_rudder_rate"), &ShipPropulsion3D::get_rudder_rate);
	ClassDB::bind_method(D_METHOD("set_rudder_aspect", "aspect"), &ShipPropulsion3D::set_rudder_aspect);
	ClassDB::bind_method(D_METHOD("get_rudder_aspect"), &ShipPropulsion3D::get_rudder_aspect);
	ClassDB::bind_method(D_METHOD("set_rudder_stall_angle", "degrees"), &ShipPropulsion3D::set_rudder_stall_angle);
	ClassDB::bind_method(D_METHOD("get_rudder_stall_angle"), &ShipPropulsion3D::get_rudder_stall_angle);
	ClassDB::bind_method(D_METHOD("set_prop_wash", "amount"), &ShipPropulsion3D::set_prop_wash);
	ClassDB::bind_method(D_METHOD("get_prop_wash"), &ShipPropulsion3D::get_prop_wash);

	ClassDB::bind_method(D_METHOD("get_speed"), &ShipPropulsion3D::get_speed);
	ClassDB::bind_method(D_METHOD("get_forward_speed"), &ShipPropulsion3D::get_forward_speed);
	ClassDB::bind_method(D_METHOD("get_yaw_rate"), &ShipPropulsion3D::get_yaw_rate);
	ClassDB::bind_method(D_METHOD("get_thrust"), &ShipPropulsion3D::get_thrust);
	ClassDB::bind_method(D_METHOD("get_engine_state"), &ShipPropulsion3D::get_engine_state);
	ClassDB::bind_method(D_METHOD("get_rudder_angle"), &ShipPropulsion3D::get_rudder_angle);
	ClassDB::bind_method(D_METHOD("get_propeller_submersion"), &ShipPropulsion3D::get_propeller_submersion);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "body_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "RigidBody3D"), "set_body_path", "get_body_path");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "water_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WaterSurface3D"), "set_water_path", "get_water_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fallback_water_level", PROPERTY_HINT_NONE, "suffix:m"), "set_fallback_water_level", "get_fallback_water_level");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fluid_density", PROPERTY_HINT_RANGE, "1,2000,0.1,or_greater,suffix:kg/m³"), "set_fluid_density", "get_fluid_density");

	ADD_GROUP("Input", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "throttle", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_throttle", "get_throttle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_rudder", "get_rudder");

	ADD_GROUP("Engine", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_thrust", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater,suffix:N"), "set_max_thrust", "get_max_thrust");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reverse_ratio", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_reverse_ratio", "get_reverse_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "free_speed", PROPERTY_HINT_RANGE, "0.1,100,0.1,or_greater,suffix:m/s"), "set_free_speed", "get_free_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "engine_response", PROPERTY_HINT_RANGE, "0.001,10,0.01,or_greater,suffix:s"), "set_engine_response", "get_engine_response");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "propeller_diameter", PROPERTY_HINT_RANGE, "0.05,10,0.01,or_greater,suffix:m"), "set_propeller_diameter", "get_propeller_diameter");

	ADD_GROUP("Rudder", "rudder_");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "rudder_offset", PROPERTY_HINT_NONE, "suffix:m"), "set_rudder_offset", "get_rudder_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder_area", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater,suffix:m²"), "set_rudder_area", "get_rudder_area");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder_max_angle", PROPERTY_HINT_RANGE, "1,80,0.1,suffix:°"), "set_rudder_max_angle", "get_rudder_max_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder_rate", PROPERTY_HINT_RANGE, "1,360,0.1,or_greater,suffix:°/s"), "set_rudder_rate", "get_rudder_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder_aspect", PROPERTY_HINT_RANGE, "0.1,10,0.01,or_greater"), "set_rudder_aspect", "get_rudder_aspect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rudder_stall_angle", PROPERTY_HINT_RANGE, "1,60,0.1,suffix:°"), "set_rudder_stall_angle", "get_rudder_stall_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "prop_wash", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_prop_wash", "get_prop_wash");
}

#endif // PHYSICS_3D_DISABLED
