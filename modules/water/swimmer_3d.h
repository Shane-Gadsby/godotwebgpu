/**************************************************************************/
/*  swimmer_3d.h                                                          */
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

#include "scene/3d/node_3d.h"

class WaterSurface3D;

// What a character standing in the sea needs to know, and a velocity step for swimming. Put it under a CharacterBody3D
// with its origin at the character's feet. It reads the water through WaterSurface3D's height queries, or a flat plane
// when the scene has none; it never touches the physics engine, so it behaves the same on all of them. See
// webgpu_notes/TASKS.md section 2.85.
class Swimmer3D : public Node3D {
	GDCLASS(Swimmer3D, Node3D);

public:
	enum State {
		STATE_DRY,
		STATE_WADING,
		STATE_SWIMMING,
		STATE_SUBMERGED,
	};

private:
	NodePath water_path;
	float fallback_water_level = 0.0f;
	float body_height = 1.8f;
	float eye_height = 1.6f;
	float wade_depth = 0.15f;
	float swim_depth = 1.1f;
	float float_height = 1.35f;
	float swim_speed = 3.0f;
	float dive_speed = 2.5f;
	float acceleration = 10.0f;
	float water_drag = 2.0f;
	float buoyancy_acceleration = 2.5f;
	float max_rise_speed = 1.5f;
	float surface_stiffness = 20.0f;

	State state = STATE_DRY;
	ObjectID water_cache;
	uint64_t water_search_msec = 0;

	WaterSurface3D *_get_water();
	State _compute_state(float p_surface, float p_feet_y);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_water_path(const NodePath &p_path);
	NodePath get_water_path() const;
	void set_fallback_water_level(float p_level);
	float get_fallback_water_level() const;
	void set_body_height(float p_height);
	float get_body_height() const;
	void set_eye_height(float p_height);
	float get_eye_height() const;
	void set_wade_depth(float p_depth);
	float get_wade_depth() const;
	void set_swim_depth(float p_depth);
	float get_swim_depth() const;
	void set_float_height(float p_height);
	float get_float_height() const;
	void set_swim_speed(float p_speed);
	float get_swim_speed() const;
	void set_dive_speed(float p_speed);
	float get_dive_speed() const;
	void set_acceleration(float p_acceleration);
	float get_acceleration() const;
	void set_water_drag(float p_drag);
	float get_water_drag() const;
	void set_buoyancy_acceleration(float p_acceleration);
	float get_buoyancy_acceleration() const;
	void set_max_rise_speed(float p_speed);
	float get_max_rise_speed() const;
	void set_surface_stiffness(float p_stiffness);
	float get_surface_stiffness() const;

	// Queries.
	State get_state() const;
	bool is_in_water() const;
	bool is_head_underwater() const;
	float get_surface_height();
	Vector3 get_surface_normal();
	float get_submerged_depth();
	float get_submersion_ratio();
	float get_eye_depth();
	float get_wade_speed_scale();
	Vector3 compute_swim_velocity(const Vector3 &p_velocity, const Vector3 &p_wish_direction, float p_delta);
	void update_state();

	Swimmer3D();
};

VARIANT_ENUM_CAST(Swimmer3D::State);
