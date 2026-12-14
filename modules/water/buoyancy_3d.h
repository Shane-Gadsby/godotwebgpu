/**************************************************************************/
/*  buoyancy_3d.h                                                         */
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

#include "core/templates/hash_map.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/mesh.h"

class RigidBody3D;
class WaterSurface3D;

// Floats a RigidBody3D on a WaterSurface3D (or on a flat plane when the scene has none) by pushing on it through the
// generic physics API (apply_central_force / apply_torque), so Box3D, Jolt and GodotPhysics3D all behave the same.
//
// Hull mode clips the triangles of a low polygon simulation hull against the waves each physics tick and integrates
// hydrostatic pressure, skin friction, pressure and suction drag and slamming over what is wet (Kerner's boat model
// for Just Cause 3). Volume mode spreads the body's volume over a grid of sample points and floats each by how deep it
// sits: cheap, for debris and anything without a hull. See webgpu_notes/TASKS.md section 2.85.
class Buoyancy3D : public Node3D {
	GDCLASS(Buoyancy3D, Node3D);

public:
	enum Mode {
		MODE_HULL,
		MODE_VOLUME,
	};

private:
	bool enabled = true;
	Mode mode = MODE_VOLUME;
	NodePath body_path;
	NodePath water_path;
	float fallback_water_level = 0.0f;
	float fluid_density = 1025.0f;
	float gravity = 0.0f; // 0 = the project's default gravity.
	float buoyancy_scale = 1.0f;
	Vector3 water_velocity;
	bool keep_awake = true;
	float height_sample_spacing = 1.5f;
	int max_height_samples = 36;

	// Hull mode.
	Ref<Mesh> hull_mesh;
	float viscous_drag = 1.0f;
	float pressure_drag_linear = 0.1f;
	float pressure_drag_quadratic = 0.6f;
	float suction_drag_linear = 0.05f;
	float suction_drag_quadratic = 0.15f;
	float pressure_falloff = 0.5f;
	float suction_falloff = 0.5f;
	float reference_speed = 5.0f;
	float reference_length = 0.0f; // 0 = the hull's longest side.
	float slam_strength = 0.5f;
	float slam_time = 0.1f;

	// Volume mode.
	Vector3 volume_size = Vector3(1, 1, 1);
	Vector3i volume_resolution = Vector3i(3, 3, 3);
	PackedVector3Array sample_points;
	float sample_volume = 1.0f;
	float sample_height = 0.0f; // 0 = from the volume.
	float linear_drag = 3.0f;
	float quadratic_drag = 0.0f;

	// The hull, welded: shared vertices, triangles wound so the normals point out.
	struct Hull {
		Vector<Vector3> vertices;
		Vector<int> indices;
		Vector<float> previous_area; // per triangle, the wet area of the last tick (slamming)
		float volume = 0.0f; // local, unscaled
		float length = 1.0f;
		float surface_area = 0.0f;
		bool valid = false;
	} hull;
	bool hull_dirty = true;

	// Scratch for the ticks.
	Vector<Vector3> world_vertices;
	Vector<float> vertex_depths;
	Vector<float> grid_heights;

	// Volume mode's points, local to this node, and the size of the cell each stands for.
	Vector<Vector3> cell_points;
	Vector3 cell_size = Vector3(1, 1, 1);
	float cell_volume = 1.0f;
	bool cells_dirty = true;

	// State from the last tick.
	ObjectID water_cache;
	uint64_t water_search_msec = 0;
	float submerged_volume = 0.0f;
	float submerged_fraction = 0.0f;
	Vector3 last_buoyancy_force;
	Vector3 last_drag_force;
	uint64_t last_update_usec = 0;
	double avg_update_usec = 0.0;
	bool in_water = false;

	RigidBody3D *_get_body() const;
	WaterSurface3D *_get_water();
	void _build_hull();
	void _build_cells();
	void _tick(double p_delta);
	void _tick_hull(RigidBody3D *p_body, WaterSurface3D *p_water, double p_delta);
	void _tick_volume(RigidBody3D *p_body, WaterSurface3D *p_water, double p_delta);
	float _get_gravity_magnitude() const;
	void _sample_heights(WaterSurface3D *p_water, const Vector<Vector3> &p_points, Vector<float> &r_heights);

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	void set_enabled(bool p_enabled);
	bool is_enabled() const;
	void set_mode(Mode p_mode);
	Mode get_mode() const;
	void set_body_path(const NodePath &p_path);
	NodePath get_body_path() const;
	void set_water_path(const NodePath &p_path);
	NodePath get_water_path() const;
	void set_fallback_water_level(float p_level);
	float get_fallback_water_level() const;
	void set_fluid_density(float p_density);
	float get_fluid_density() const;
	void set_gravity(float p_gravity);
	float get_gravity() const;
	void set_buoyancy_scale(float p_scale);
	float get_buoyancy_scale() const;
	void set_water_velocity(const Vector3 &p_velocity);
	Vector3 get_water_velocity() const;
	void set_keep_awake(bool p_keep);
	bool get_keep_awake() const;
	void set_height_sample_spacing(float p_meters);
	float get_height_sample_spacing() const;
	void set_max_height_samples(int p_count);
	int get_max_height_samples() const;

	void set_hull_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_hull_mesh() const;
	void set_viscous_drag(float p_scale);
	float get_viscous_drag() const;
	void set_pressure_drag_linear(float p_value);
	float get_pressure_drag_linear() const;
	void set_pressure_drag_quadratic(float p_value);
	float get_pressure_drag_quadratic() const;
	void set_suction_drag_linear(float p_value);
	float get_suction_drag_linear() const;
	void set_suction_drag_quadratic(float p_value);
	float get_suction_drag_quadratic() const;
	void set_pressure_falloff(float p_value);
	float get_pressure_falloff() const;
	void set_suction_falloff(float p_value);
	float get_suction_falloff() const;
	void set_reference_speed(float p_speed);
	float get_reference_speed() const;
	void set_reference_length(float p_length);
	float get_reference_length() const;
	void set_slam_strength(float p_strength);
	float get_slam_strength() const;
	void set_slam_time(float p_seconds);
	float get_slam_time() const;

	void set_volume_size(const Vector3 &p_size);
	Vector3 get_volume_size() const;
	void set_volume_resolution(const Vector3i &p_resolution);
	Vector3i get_volume_resolution() const;
	void set_sample_points(const PackedVector3Array &p_points);
	PackedVector3Array get_sample_points() const;
	void set_sample_volume(float p_volume);
	float get_sample_volume() const;
	void set_sample_height(float p_height);
	float get_sample_height() const;
	void set_linear_drag(float p_drag);
	float get_linear_drag() const;
	void set_quadratic_drag(float p_drag);
	float get_quadratic_drag() const;

	// Queries.
	bool is_supported() const;
	float get_water_height_at(const Vector3 &p_world_position);
	bool is_in_water() const;
	float get_submerged_volume() const;
	float get_submerged_fraction() const;
	float get_total_volume() const;
	Vector3 get_buoyancy_force() const;
	Vector3 get_drag_force() const;
	int get_hull_triangle_count() const;
	float get_update_time_usec() const;
	float get_average_update_time_usec() const;
	void rebuild();

	PackedStringArray get_configuration_warnings() const override;

	Buoyancy3D();
};

VARIANT_ENUM_CAST(Buoyancy3D::Mode);

#endif // PHYSICS_3D_DISABLED
