/**************************************************************************/
/*  ship_propulsion_3d.h                                                  */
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

#ifndef PHYSICS_3D_DISABLED

#include "scene/3d/node_3d.h"

class RigidBody3D;
class WaterSurface3D;

// Thrust and a rudder for a RigidBody3D that floats (a Buoyancy3D on the same body). The node sits where the propeller
// is: thrust pushes along its -Z (forward, as everywhere in Godot) and only as hard as the propeller is under water; the
// rudder sits rudder_offset behind it and turns the ship by the lift of a flat foil in the water that passes it, the
// propeller's wash included. Forces go through the generic physics API, so they act the same on Box3D, Jolt and
// GodotPhysics3D. See webgpu_notes/TASKS.md section 2.85.
class ShipPropulsion3D : public Node3D {
	GDCLASS(ShipPropulsion3D, Node3D);

private:
	NodePath body_path;
	NodePath water_path;
	float fallback_water_level = 0.0f;
	float fluid_density = 1025.0f;

	// Input.
	float throttle = 0.0f; // -1..1
	float rudder = 0.0f; // -1..1, positive turns to starboard (right)

	// Engine and propeller.
	float max_thrust = 20000.0f;
	float reverse_ratio = 0.5f;
	float free_speed = 10.0f;
	float engine_response = 0.6f;
	float propeller_diameter = 0.6f;

	// Rudder.
	Vector3 rudder_offset = Vector3(0, 0, 1.5f);
	float rudder_area = 0.3f;
	float rudder_max_angle = 35.0f;
	float rudder_rate = 60.0f; // degrees a second
	float rudder_aspect = 1.5f;
	float rudder_stall_angle = 20.0f;
	float prop_wash = 0.7f;

	// State.
	float engine_state = 0.0f;
	float rudder_state = 0.0f; // radians
	float last_thrust = 0.0f;
	float propeller_submersion = 0.0f;
	Vector3 last_rudder_force;
	ObjectID water_cache;
	uint64_t water_search_msec = 0;

	RigidBody3D *_get_body() const;
	WaterSurface3D *_get_water();
	void _tick(double p_delta);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_body_path(const NodePath &p_path);
	NodePath get_body_path() const;
	void set_water_path(const NodePath &p_path);
	NodePath get_water_path() const;
	void set_fallback_water_level(float p_level);
	float get_fallback_water_level() const;
	void set_fluid_density(float p_density);
	float get_fluid_density() const;

	void set_throttle(float p_throttle);
	float get_throttle() const;
	void set_rudder(float p_rudder);
	float get_rudder() const;

	void set_max_thrust(float p_newtons);
	float get_max_thrust() const;
	void set_reverse_ratio(float p_ratio);
	float get_reverse_ratio() const;
	void set_free_speed(float p_speed);
	float get_free_speed() const;
	void set_engine_response(float p_seconds);
	float get_engine_response() const;
	void set_propeller_diameter(float p_diameter);
	float get_propeller_diameter() const;

	void set_rudder_offset(const Vector3 &p_offset);
	Vector3 get_rudder_offset() const;
	void set_rudder_area(float p_area);
	float get_rudder_area() const;
	void set_rudder_max_angle(float p_degrees);
	float get_rudder_max_angle() const;
	void set_rudder_rate(float p_degrees_per_second);
	float get_rudder_rate() const;
	void set_rudder_aspect(float p_aspect);
	float get_rudder_aspect() const;
	void set_rudder_stall_angle(float p_degrees);
	float get_rudder_stall_angle() const;
	void set_prop_wash(float p_amount);
	float get_prop_wash() const;

	// Queries.
	float get_speed() const;
	float get_forward_speed() const;
	float get_yaw_rate() const;
	float get_thrust() const;
	float get_engine_state() const;
	float get_rudder_angle() const;
	float get_propeller_submersion() const;

	PackedStringArray get_configuration_warnings() const override;

	ShipPropulsion3D();
};

#endif // PHYSICS_3D_DISABLED
