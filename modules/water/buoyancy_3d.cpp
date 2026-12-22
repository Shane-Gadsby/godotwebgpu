/**************************************************************************/
/*  buoyancy_3d.cpp                                                       */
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

#include "buoyancy_3d.h"

#ifndef PHYSICS_3D_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/face3.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "servers/physics_3d/physics_server_3d.h"

#include "modules/water/buoyancy_common.h"
#include "modules/water/water_surface_3d.h"

// Clips the triangle (p, d) to where the depth d (how far the vertex is below the water) is at least zero. The depth
// is linear over the triangle, so each edge that crosses the waterline is cut where it is zero. Writes up to four
// points, and returns how many.
static int _clip_wet(const Vector3 *p_p, const float *p_d, Vector3 *r_points, float *r_depths) {
	int n = 0;
	for (int i = 0; i < 3; i++) {
		const int j = (i + 1) % 3;
		const bool in_i = p_d[i] > 0.0f;
		const bool in_j = p_d[j] > 0.0f;
		if (in_i) {
			r_points[n] = p_p[i];
			r_depths[n] = p_d[i];
			n++;
		}
		if (in_i != in_j) {
			const float t = p_d[i] / (p_d[i] - p_d[j]);
			r_points[n] = p_p[i].lerp(p_p[j], t);
			r_depths[n] = 0.0f;
			n++;
		}
	}
	return n;
}

Buoyancy3D::Buoyancy3D() {
}

RigidBody3D *Buoyancy3D::_get_body() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!body_path.is_empty()) {
		return Object::cast_to<RigidBody3D>(get_node_or_null(body_path));
	}
	return Object::cast_to<RigidBody3D>(get_parent());
}

WaterSurface3D *Buoyancy3D::_get_water() {
	return BuoyancyCommon::find_water(this, water_path, water_cache, water_search_msec);
}

float Buoyancy3D::_get_gravity_magnitude() const {
	if (gravity > 0.0f) {
		return gravity;
	}
	return (float)GLOBAL_GET("physics/3d/default_gravity");
}

// The height of the water under each of p_points (world space). Asking the waves costs about 20 us a point, so over a
// hull or a grid of cells with more points than a grid of height_sample_spacing would have, the waves are asked on that
// grid over the points' footprint and interpolated: the ripples between its points are shorter than anything the hull can
// feel. Flat water, or a spacing of 0, asks for every point.
void Buoyancy3D::_sample_heights(WaterSurface3D *p_water, const Vector<Vector3> &p_points, Vector<float> &r_heights) {
	const int n = p_points.size();
	r_heights.resize(n);
	if (!p_water) {
		r_heights.fill(fallback_water_level);
		return;
	}
	Vector2 lo(1e30f, 1e30f);
	Vector2 hi(-1e30f, -1e30f);
	for (int i = 0; i < n; i++) {
		lo.x = MIN(lo.x, p_points[i].x);
		lo.y = MIN(lo.y, p_points[i].z);
		hi.x = MAX(hi.x, p_points[i].x);
		hi.y = MAX(hi.y, p_points[i].z);
	}
	float spacing = height_sample_spacing;
	int nx = 1;
	int nz = 1;
	if (spacing > 0.0f && n > 8) {
		// A big hull would need more samples than it can afford: widen the spacing until it fits.
		for (int attempt = 0; attempt < 32; attempt++) {
			nx = hi.x - lo.x > 1e-4f ? (int)Math::ceil((hi.x - lo.x) / spacing) + 1 : 1;
			nz = hi.y - lo.y > 1e-4f ? (int)Math::ceil((hi.y - lo.y) / spacing) + 1 : 1;
			if (nx * nz <= max_height_samples) {
				break;
			}
			spacing *= 1.25f;
		}
		nx = MIN(nx, 64);
		nz = MIN(nz, 64);
	}
	if (spacing <= 0.0f || n <= 8 || nx * nz >= n) {
		for (int i = 0; i < n; i++) {
			r_heights.write[i] = p_water->get_height_at(p_points[i]);
		}
		return;
	}
	const float sx = nx > 1 ? (hi.x - lo.x) / (float)(nx - 1) : 1.0f;
	const float sz = nz > 1 ? (hi.y - lo.y) / (float)(nz - 1) : 1.0f;
	grid_heights.resize(nx * nz);
	for (int j = 0; j < nz; j++) {
		for (int i = 0; i < nx; i++) {
			grid_heights.write[j * nx + i] = p_water->get_height_at(Vector3(lo.x + sx * (float)i, 0.0f, lo.y + sz * (float)j));
		}
	}
	for (int k = 0; k < n; k++) {
		const float fx = nx > 1 ? CLAMP((p_points[k].x - lo.x) / sx, 0.0f, (float)(nx - 1)) : 0.0f;
		const float fz = nz > 1 ? CLAMP((p_points[k].z - lo.y) / sz, 0.0f, (float)(nz - 1)) : 0.0f;
		const int i0 = MIN((int)fx, nx - 1);
		const int j0 = MIN((int)fz, nz - 1);
		const int i1 = MIN(i0 + 1, nx - 1);
		const int j1 = MIN(j0 + 1, nz - 1);
		const float tx = fx - (float)i0;
		const float tz = fz - (float)j0;
		const float h0 = Math::lerp(grid_heights[j0 * nx + i0], grid_heights[j0 * nx + i1], tx);
		const float h1 = Math::lerp(grid_heights[j1 * nx + i0], grid_heights[j1 * nx + i1], tx);
		r_heights.write[k] = Math::lerp(h0, h1, tz);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The hull and the volume cells.

void Buoyancy3D::_build_hull() {
	hull_dirty = false;
	hull = Hull();
	if (hull_mesh.is_null()) {
		return;
	}
	const Vector<Face3> faces = hull_mesh->get_faces();
	HashMap<Vector3i, int> weld;
	AABB box;
	bool first = true;
	for (int f = 0; f < faces.size(); f++) {
		int idx[3] = {};
		for (int k = 0; k < 3; k++) {
			const Vector3 &v = faces[f].vertex[k];
			const Vector3i key(Math::round(v.x * 1e4f), Math::round(v.y * 1e4f), Math::round(v.z * 1e4f));
			HashMap<Vector3i, int>::Iterator it = weld.find(key);
			if (it) {
				idx[k] = it->value;
			} else {
				idx[k] = hull.vertices.size();
				weld.insert(key, idx[k]);
				hull.vertices.push_back(v);
				if (first) {
					box = AABB(v, Vector3());
					first = false;
				} else {
					box.expand_to(v);
				}
			}
		}
		if (idx[0] == idx[1] || idx[1] == idx[2] || idx[0] == idx[2]) {
			continue;
		}
		const Vector3 &a = hull.vertices[idx[0]];
		const Vector3 &b = hull.vertices[idx[1]];
		const Vector3 &c = hull.vertices[idx[2]];
		if ((b - a).cross(c - a).length_squared() < 1e-14f) {
			continue;
		}
		hull.indices.push_back(idx[0]);
		hull.indices.push_back(idx[1]);
		hull.indices.push_back(idx[2]);
	}
	if (hull.indices.is_empty()) {
		return;
	}
	// Godot winds front faces clockwise, so a plain mesh arrives inside out for the cross product used here. The sign of
	// the enclosed volume says which way round this one is.
	float volume = 0.0f;
	for (int t = 0; t < hull.indices.size(); t += 3) {
		const Vector3 &a = hull.vertices[hull.indices[t]];
		const Vector3 &b = hull.vertices[hull.indices[t + 1]];
		const Vector3 &c = hull.vertices[hull.indices[t + 2]];
		volume += a.dot(b.cross(c)) / 6.0f;
	}
	if (volume < 0.0f) {
		for (int t = 0; t < hull.indices.size(); t += 3) {
			SWAP(hull.indices.write[t + 1], hull.indices.write[t + 2]);
		}
		volume = -volume;
	}
	float area = 0.0f;
	for (int t = 0; t < hull.indices.size(); t += 3) {
		const Vector3 &a = hull.vertices[hull.indices[t]];
		area += 0.5f * (hull.vertices[hull.indices[t + 1]] - a).cross(hull.vertices[hull.indices[t + 2]] - a).length();
	}
	hull.volume = volume;
	hull.surface_area = area;
	hull.length = MAX(box.size.x, MAX(box.size.y, box.size.z));
	hull.previous_area.resize(hull.indices.size() / 3);
	hull.previous_area.fill(0.0f);
	hull.valid = true;
}

void Buoyancy3D::_build_cells() {
	cells_dirty = false;
	cell_points.clear();
	if (!sample_points.is_empty()) {
		for (int i = 0; i < sample_points.size(); i++) {
			cell_points.push_back(sample_points[i]);
		}
		cell_volume = MAX(sample_volume, 0.0f) / (float)cell_points.size();
		const float side = Math::pow(MAX(cell_volume, 1e-9f), 1.0f / 3.0f);
		cell_size = Vector3(side, sample_height > 0.0f ? sample_height : side, side);
		return;
	}
	const Vector3i res = volume_resolution;
	cell_size = Vector3(volume_size.x / res.x, volume_size.y / res.y, volume_size.z / res.z);
	cell_volume = cell_size.x * cell_size.y * cell_size.z;
	for (int x = 0; x < res.x; x++) {
		for (int y = 0; y < res.y; y++) {
			for (int z = 0; z < res.z; z++) {
				cell_points.push_back(Vector3((x + 0.5f) * cell_size.x - volume_size.x * 0.5f, (y + 0.5f) * cell_size.y - volume_size.y * 0.5f, (z + 0.5f) * cell_size.z - volume_size.z * 0.5f));
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The tick.

void Buoyancy3D::_tick(double p_delta) {
	RigidBody3D *body = _get_body();
	if (!enabled || !body || p_delta <= 0.0) {
		submerged_volume = 0.0f;
		submerged_fraction = 0.0f;
		in_water = false;
		return;
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	WaterSurface3D *water = _get_water();
	if (mode == MODE_HULL) {
		_tick_hull(body, water, p_delta);
	} else {
		_tick_volume(body, water, p_delta);
	}
	in_water = submerged_volume > 0.0f;
	if (in_water && keep_awake && body->is_sleeping()) {
		body->set_sleeping(false);
	}
	last_update_usec = OS::get_singleton()->get_ticks_usec() - start;
	avg_update_usec = avg_update_usec == 0.0 ? (double)last_update_usec : avg_update_usec * 0.95 + (double)last_update_usec * 0.05;
}

void Buoyancy3D::_tick_hull(RigidBody3D *p_body, WaterSurface3D *p_water, double p_delta) {
	if (hull_dirty) {
		_build_hull();
	}
	submerged_volume = 0.0f;
	submerged_fraction = 0.0f;
	last_buoyancy_force = Vector3();
	last_drag_force = Vector3();
	if (!hull.valid) {
		return;
	}
	const float dt = (float)p_delta;
	const Transform3D gt = get_global_transform();
	const int nv = hull.vertices.size();
	world_vertices.resize(nv);
	vertex_depths.resize(nv);
	bool any_wet = false;
	for (int i = 0; i < nv; i++) {
		world_vertices.write[i] = gt.xform(hull.vertices[i]);
	}
	_sample_heights(p_water, world_vertices, vertex_depths);
	for (int i = 0; i < nv; i++) {
		const float d = vertex_depths[i] - world_vertices[i].y;
		vertex_depths.write[i] = d;
		any_wet = any_wet || d > 0.0f;
	}
	if (!any_wet) {
		hull.previous_area.fill(0.0f);
		return;
	}

	const float g = _get_gravity_magnitude();
	const float rho_g = fluid_density * g * buoyancy_scale;
	const Vector3 com = BuoyancyCommon::get_center_of_mass_world(p_body);
	const Vector3 v_com = p_body->get_linear_velocity();
	const Vector3 omega = p_body->get_angular_velocity();
	const float mass = p_body->get_mass();
	const Vector3 gscale = gt.basis.get_scale().abs();
	const float length = reference_length > 0.0f ? reference_length : hull.length * MAX(gscale.x, MAX(gscale.y, gscale.z));
	const float area_scale = Math::pow((float)Math::abs(gt.basis.determinant()), 2.0f / 3.0f);
	const float hull_area = MAX(hull.surface_area * area_scale, 1e-6f);
	const float q_ref = 0.5f * fluid_density * reference_speed * reference_speed;
	const float inv_ref = 1.0f / MAX(reference_speed, 1e-3f);

	Vector3 f_hs, t_hs, f_dr, t_dr;
	float v_sub = 0.0f;
	const int tri_count = hull.indices.size() / 3;
	for (int t = 0; t < tri_count; t++) {
		const int ia = hull.indices[t * 3];
		const int ib = hull.indices[t * 3 + 1];
		const int ic = hull.indices[t * 3 + 2];
		const float d[3] = { vertex_depths[ia], vertex_depths[ib], vertex_depths[ic] };
		if (d[0] <= 0.0f && d[1] <= 0.0f && d[2] <= 0.0f) {
			hull.previous_area.write[t] = 0.0f;
			continue;
		}
		const Vector3 p[3] = { world_vertices[ia], world_vertices[ib], world_vertices[ic] };
		Vector3 nrm = (p[1] - p[0]).cross(p[2] - p[0]);
		const float full_area2 = nrm.length();
		if (full_area2 < 1e-9f) {
			continue;
		}
		nrm /= full_area2;
		const float full_area = 0.5f * full_area2;

		Vector3 pts[4];
		float ds[4] = {};
		const int n = _clip_wet(p, d, pts, ds);
		float wet_area = 0.0f;
		Vector3 wet_centre;
		for (int k = 1; k + 1 < n; k++) {
			const float a = 0.5f * (pts[k] - pts[0]).cross(pts[k + 1] - pts[0]).length();
			if (a < 1e-9f) {
				continue;
			}
			const float s = ds[0] + ds[k] + ds[k + 1];
			// Pressure grows linearly with depth over the sub-triangle, so its force acts at the pressure centre, each
			// corner weighted by (S + d) / 4S, not at the centroid.
			Vector3 centre = (pts[0] + pts[k] + pts[k + 1]) / 3.0f;
			Vector3 at = centre;
			if (s > 1e-6f) {
				at = (pts[0] * (s + ds[0]) + pts[k] * (s + ds[k]) + pts[k + 1] * (s + ds[k + 1])) / (4.0f * s);
			}
			const float mean_depth = s / 3.0f;
			const Vector3 f = -nrm * (rho_g * mean_depth * a);
			f_hs += f;
			t_hs += (at - com).cross(f);
			v_sub += a * -nrm.y * mean_depth;
			wet_area += a;
			wet_centre += centre * a;

			// Drag on the wet part: velocity of the point against the water.
			const Vector3 vp = v_com + omega.cross(centre - com) - water_velocity;
			const float speed = vp.length();
			if (speed > 1e-4f) {
				Vector3 fd;
				const Vector3 vt = vp - nrm * nrm.dot(vp);
				const float vts = vt.length();
				if (vts > 1e-4f && viscous_drag > 0.0f) {
					// ITTC 1957 friction line on the hull's length.
					const float re = MAX(vts * length / 1.14e-6f, 1e4f);
					const float lg = Math::log(re) / Math::log(10.0f) - 2.0f;
					const float cf = 0.075f / (lg * lg);
					fd += -vt * (0.5f * fluid_density * cf * a * vts * viscous_drag);
				}
				const float cos_t = nrm.dot(vp) / speed;
				const float sp = speed * inv_ref;
				if (cos_t > 0.0f) {
					fd += -nrm * (q_ref * (pressure_drag_linear * sp + pressure_drag_quadratic * sp * sp) * a * Math::pow(cos_t, pressure_falloff));
				} else if (cos_t < 0.0f) {
					fd += nrm * (q_ref * (suction_drag_linear * sp + suction_drag_quadratic * sp * sp) * a * Math::pow(-cos_t, suction_falloff));
				}
				f_dr += fd;
				t_dr += (centre - com).cross(fd);
			}
		}

		// Slamming: a face that was dry last tick and is wet now, moving into the water, takes a share of the body's
		// momentum along its normal, never more than it has.
		if (slam_strength > 0.0f && mass > 0.0f && wet_area > 0.0f) {
			const float grown = wet_area - hull.previous_area[t];
			if (grown > 0.0f) {
				const float gamma = CLAMP(grown / full_area * slam_time / dt, 0.0f, 1.0f);
				const Vector3 centre = wet_centre / wet_area;
				const Vector3 vp = v_com + omega.cross(centre - com) - water_velocity;
				const float vn = nrm.dot(vp);
				if (vn > 0.0f) {
					const Vector3 fs = -nrm * (slam_strength * gamma * mass * (full_area / hull_area) * vn / dt);
					f_dr += fs;
					t_dr += (centre - com).cross(fs);
				}
			}
		}
		hull.previous_area.write[t] = wet_area;
	}

	// Drag may take a body's motion away but never turn it round in one tick.
	PhysicsDirectBodyState3D *state = PhysicsServer3D::get_singleton()->body_get_direct_state(p_body->get_rid());
	if (mass > 0.0f) {
		const Vector3 vr = v_com - water_velocity;
		const Vector3 dv = f_dr / mass * dt;
		const float dvd = dv.dot(vr);
		const float vv = vr.length_squared();
		if (dvd < -vv && vv > 0.0f) {
			const float s = vv / -dvd;
			f_dr *= s;
		}
	}
	if (state) {
		const Vector3 dw = state->get_inverse_inertia_tensor().xform(t_dr) * dt;
		const float dwd = dw.dot(omega);
		const float ww = omega.length_squared();
		if (dwd < -ww && ww > 0.0f) {
			t_dr *= ww / -dwd;
		}
	}

	last_buoyancy_force = f_hs;
	last_drag_force = f_dr;
	submerged_volume = v_sub;
	submerged_fraction = CLAMP(v_sub / MAX(hull.volume * Math::abs(gt.basis.determinant()), 1e-9f), 0.0f, 1.0f);
	p_body->apply_central_force(f_hs + f_dr);
	p_body->apply_torque(t_hs + t_dr);
}

void Buoyancy3D::_tick_volume(RigidBody3D *p_body, WaterSurface3D *p_water, double p_delta) {
	if (cells_dirty) {
		_build_cells();
	}
	submerged_volume = 0.0f;
	submerged_fraction = 0.0f;
	last_buoyancy_force = Vector3();
	last_drag_force = Vector3();
	if (cell_points.is_empty()) {
		return;
	}
	const float dt = (float)p_delta;
	const Transform3D gt = get_global_transform();
	const Basis &b = gt.basis;
	// The vertical extent of one cell, whatever way it is turned: each of its three edges, projected on up.
	const float cell_height = MAX(Math::abs(b.get_column(0).y) * cell_size.x + Math::abs(b.get_column(1).y) * cell_size.y + Math::abs(b.get_column(2).y) * cell_size.z, 1e-6f);
	const float world_cell_volume = cell_volume * Math::abs(b.determinant());
	const float g = _get_gravity_magnitude();
	const float rho_g = fluid_density * g * buoyancy_scale;
	const Vector3 com = BuoyancyCommon::get_center_of_mass_world(p_body);
	const Vector3 v_com = p_body->get_linear_velocity();
	const Vector3 omega = p_body->get_angular_velocity();
	const float mass = p_body->get_mass();
	const int count = cell_points.size();
	const float cell_mass = mass / (float)count;

	Vector3 f_b, t_b, f_dr, t_dr;
	float v_sub = 0.0f;
	world_vertices.resize(count);
	for (int i = 0; i < count; i++) {
		world_vertices.write[i] = gt.xform(cell_points[i]);
	}
	_sample_heights(p_water, world_vertices, vertex_depths);
	for (int i = 0; i < count; i++) {
		const Vector3 pt = world_vertices[i];
		const float h = vertex_depths[i];
		const float f = CLAMP(0.5f + (h - pt.y) / cell_height, 0.0f, 1.0f);
		if (f <= 0.0f) {
			continue;
		}
		v_sub += f * world_cell_volume;
		const Vector3 fb = Vector3(0, rho_g * world_cell_volume * f, 0);
		f_b += fb;
		t_b += (pt - com).cross(fb);
		const Vector3 vp = v_com + omega.cross(pt - com) - water_velocity;
		const Vector3 fd = -vp * (cell_mass * f * (linear_drag + quadratic_drag * vp.length()));
		f_dr += fd;
		t_dr += (pt - com).cross(fd);
	}
	if (mass > 0.0f) {
		const Vector3 vr = v_com - water_velocity;
		const Vector3 dv = f_dr / mass * dt;
		const float dvd = dv.dot(vr);
		const float vv = vr.length_squared();
		if (dvd < -vv && vv > 0.0f) {
			const float s = vv / -dvd;
			f_dr *= s;
		}
	}
	PhysicsDirectBodyState3D *state = PhysicsServer3D::get_singleton()->body_get_direct_state(p_body->get_rid());
	if (state) {
		const Vector3 dw = state->get_inverse_inertia_tensor().xform(t_dr) * dt;
		const float dwd = dw.dot(omega);
		const float ww = omega.length_squared();
		if (dwd < -ww && ww > 0.0f) {
			t_dr *= ww / -dwd;
		}
	}
	last_buoyancy_force = f_b;
	last_drag_force = f_dr;
	submerged_volume = v_sub;
	submerged_fraction = CLAMP(v_sub / MAX(world_cell_volume * count, 1e-9f), 0.0f, 1.0f);
	if (v_sub > 0.0f) {
		p_body->apply_central_force(f_b + f_dr);
		p_body->apply_torque(t_b + t_dr);
	}
}

void Buoyancy3D::_notification(int p_what) {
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

// ---------------------------------------------------------------------------------------------------------------------
// Properties and queries.

#define BUOYANCY_SETTER_GETTER(m_type, m_name, m_member, m_extra) \
	void Buoyancy3D::set_##m_name(m_type p_value) { \
		m_member = p_value; \
		m_extra \
	} \
	m_type Buoyancy3D::get_##m_name() const { \
		return m_member; \
	}

BUOYANCY_SETTER_GETTER(float, fallback_water_level, fallback_water_level, )
BUOYANCY_SETTER_GETTER(float, fluid_density, fluid_density, fluid_density = MAX(fluid_density, 0.0f);)
BUOYANCY_SETTER_GETTER(float, gravity, gravity, )
BUOYANCY_SETTER_GETTER(float, buoyancy_scale, buoyancy_scale, )
BUOYANCY_SETTER_GETTER(float, viscous_drag, viscous_drag, )
BUOYANCY_SETTER_GETTER(float, pressure_drag_linear, pressure_drag_linear, )
BUOYANCY_SETTER_GETTER(float, pressure_drag_quadratic, pressure_drag_quadratic, )
BUOYANCY_SETTER_GETTER(float, suction_drag_linear, suction_drag_linear, )
BUOYANCY_SETTER_GETTER(float, suction_drag_quadratic, suction_drag_quadratic, )
BUOYANCY_SETTER_GETTER(float, pressure_falloff, pressure_falloff, )
BUOYANCY_SETTER_GETTER(float, suction_falloff, suction_falloff, )
BUOYANCY_SETTER_GETTER(float, reference_speed, reference_speed, reference_speed = MAX(reference_speed, 0.01f);)
BUOYANCY_SETTER_GETTER(float, reference_length, reference_length, )
BUOYANCY_SETTER_GETTER(float, slam_strength, slam_strength, )
BUOYANCY_SETTER_GETTER(float, slam_time, slam_time, slam_time = MAX(slam_time, 0.001f);)
BUOYANCY_SETTER_GETTER(float, linear_drag, linear_drag, )
BUOYANCY_SETTER_GETTER(float, quadratic_drag, quadratic_drag, )
BUOYANCY_SETTER_GETTER(float, sample_volume, sample_volume, cells_dirty = true;)
BUOYANCY_SETTER_GETTER(float, sample_height, sample_height, cells_dirty = true;)
BUOYANCY_SETTER_GETTER(bool, keep_awake, keep_awake, )
BUOYANCY_SETTER_GETTER(float, height_sample_spacing, height_sample_spacing, height_sample_spacing = MAX(height_sample_spacing, 0.0f);)

void Buoyancy3D::set_water_velocity(const Vector3 &p_velocity) {
	water_velocity = p_velocity;
}

Vector3 Buoyancy3D::get_water_velocity() const {
	return water_velocity;
}

void Buoyancy3D::set_max_height_samples(int p_count) {
	max_height_samples = MAX(p_count, 4);
}

int Buoyancy3D::get_max_height_samples() const {
	return max_height_samples;
}

void Buoyancy3D::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	if (!enabled) {
		submerged_volume = 0.0f;
		submerged_fraction = 0.0f;
		in_water = false;
	}
}

bool Buoyancy3D::is_enabled() const {
	return enabled;
}

void Buoyancy3D::set_mode(Mode p_mode) {
	mode = p_mode;
	notify_property_list_changed();
	update_configuration_warnings();
}

Buoyancy3D::Mode Buoyancy3D::get_mode() const {
	return mode;
}

void Buoyancy3D::set_body_path(const NodePath &p_path) {
	body_path = p_path;
	update_configuration_warnings();
}

NodePath Buoyancy3D::get_body_path() const {
	return body_path;
}

void Buoyancy3D::set_water_path(const NodePath &p_path) {
	water_path = p_path;
	water_cache = ObjectID();
}

NodePath Buoyancy3D::get_water_path() const {
	return water_path;
}

void Buoyancy3D::set_hull_mesh(const Ref<Mesh> &p_mesh) {
	hull_mesh = p_mesh;
	hull_dirty = true;
	update_configuration_warnings();
}

Ref<Mesh> Buoyancy3D::get_hull_mesh() const {
	return hull_mesh;
}

void Buoyancy3D::set_volume_size(const Vector3 &p_size) {
	volume_size = p_size.max(Vector3(0.001f, 0.001f, 0.001f));
	cells_dirty = true;
}

Vector3 Buoyancy3D::get_volume_size() const {
	return volume_size;
}

void Buoyancy3D::set_volume_resolution(const Vector3i &p_resolution) {
	volume_resolution = Vector3i(CLAMP(p_resolution.x, 1, 32), CLAMP(p_resolution.y, 1, 32), CLAMP(p_resolution.z, 1, 32));
	cells_dirty = true;
}

Vector3i Buoyancy3D::get_volume_resolution() const {
	return volume_resolution;
}

void Buoyancy3D::set_sample_points(const PackedVector3Array &p_points) {
	sample_points = p_points;
	cells_dirty = true;
}

PackedVector3Array Buoyancy3D::get_sample_points() const {
	return sample_points;
}

bool Buoyancy3D::is_supported() const {
	return true;
}

float Buoyancy3D::get_water_height_at(const Vector3 &p_world_position) {
	return BuoyancyCommon::water_height_at(_get_water(), p_world_position, fallback_water_level);
}

bool Buoyancy3D::is_in_water() const {
	return in_water;
}

float Buoyancy3D::get_submerged_volume() const {
	return submerged_volume;
}

float Buoyancy3D::get_submerged_fraction() const {
	return submerged_fraction;
}

float Buoyancy3D::get_total_volume() const {
	const float det = Math::abs((is_inside_tree() ? get_global_transform().basis : get_transform().basis).determinant());
	if (mode == MODE_HULL) {
		Buoyancy3D *self = const_cast<Buoyancy3D *>(this);
		if (hull_dirty) {
			self->_build_hull();
		}
		return hull.volume * det;
	}
	if (!sample_points.is_empty()) {
		return sample_volume * det;
	}
	return volume_size.x * volume_size.y * volume_size.z * det;
}

Vector3 Buoyancy3D::get_buoyancy_force() const {
	return last_buoyancy_force;
}

Vector3 Buoyancy3D::get_drag_force() const {
	return last_drag_force;
}

int Buoyancy3D::get_hull_triangle_count() const {
	if (hull_dirty) {
		const_cast<Buoyancy3D *>(this)->_build_hull();
	}
	return hull.indices.size() / 3;
}

float Buoyancy3D::get_update_time_usec() const {
	return (float)last_update_usec;
}

float Buoyancy3D::get_average_update_time_usec() const {
	return (float)avg_update_usec;
}

void Buoyancy3D::rebuild() {
	hull_dirty = true;
	cells_dirty = true;
}

PackedStringArray Buoyancy3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	if (is_inside_tree() && !_get_body()) {
		warnings.push_back(RTR("Buoyancy3D needs a RigidBody3D as its parent (or a body_path to one): it pushes on that body."));
	}
	if (mode == MODE_HULL && hull_mesh.is_null()) {
		warnings.push_back(RTR("Hull mode needs a hull_mesh: a closed, low polygon mesh of the part of the body that sits in the water."));
	}
	return warnings;
}

void Buoyancy3D::_validate_property(PropertyInfo &p_property) const {
	const String name = p_property.name;
	static const char *hull_only[] = { "hull_mesh", "viscous_drag", "pressure_drag_linear", "pressure_drag_quadratic", "suction_drag_linear", "suction_drag_quadratic", "pressure_falloff", "suction_falloff", "reference_speed", "reference_length", "slam_strength", "slam_time", nullptr };
	static const char *volume_only[] = { "volume_size", "volume_resolution", "sample_points", "sample_volume", "sample_height", "linear_drag", "quadratic_drag", nullptr };
	const char **hide = mode == MODE_HULL ? volume_only : hull_only;
	for (int i = 0; hide[i]; i++) {
		if (name == hide[i]) {
			p_property.usage = PROPERTY_USAGE_NONE;
			return;
		}
	}
}

void Buoyancy3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &Buoyancy3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Buoyancy3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &Buoyancy3D::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &Buoyancy3D::get_mode);
	ClassDB::bind_method(D_METHOD("set_body_path", "path"), &Buoyancy3D::set_body_path);
	ClassDB::bind_method(D_METHOD("get_body_path"), &Buoyancy3D::get_body_path);
	ClassDB::bind_method(D_METHOD("set_water_path", "path"), &Buoyancy3D::set_water_path);
	ClassDB::bind_method(D_METHOD("get_water_path"), &Buoyancy3D::get_water_path);
	ClassDB::bind_method(D_METHOD("set_fallback_water_level", "level"), &Buoyancy3D::set_fallback_water_level);
	ClassDB::bind_method(D_METHOD("get_fallback_water_level"), &Buoyancy3D::get_fallback_water_level);
	ClassDB::bind_method(D_METHOD("set_fluid_density", "density"), &Buoyancy3D::set_fluid_density);
	ClassDB::bind_method(D_METHOD("get_fluid_density"), &Buoyancy3D::get_fluid_density);
	ClassDB::bind_method(D_METHOD("set_gravity", "gravity"), &Buoyancy3D::set_gravity);
	ClassDB::bind_method(D_METHOD("get_gravity"), &Buoyancy3D::get_gravity);
	ClassDB::bind_method(D_METHOD("set_buoyancy_scale", "scale"), &Buoyancy3D::set_buoyancy_scale);
	ClassDB::bind_method(D_METHOD("get_buoyancy_scale"), &Buoyancy3D::get_buoyancy_scale);
	ClassDB::bind_method(D_METHOD("set_water_velocity", "velocity"), &Buoyancy3D::set_water_velocity);
	ClassDB::bind_method(D_METHOD("get_water_velocity"), &Buoyancy3D::get_water_velocity);
	ClassDB::bind_method(D_METHOD("set_keep_awake", "keep_awake"), &Buoyancy3D::set_keep_awake);
	ClassDB::bind_method(D_METHOD("get_keep_awake"), &Buoyancy3D::get_keep_awake);
	ClassDB::bind_method(D_METHOD("set_height_sample_spacing", "meters"), &Buoyancy3D::set_height_sample_spacing);
	ClassDB::bind_method(D_METHOD("get_height_sample_spacing"), &Buoyancy3D::get_height_sample_spacing);
	ClassDB::bind_method(D_METHOD("set_max_height_samples", "count"), &Buoyancy3D::set_max_height_samples);
	ClassDB::bind_method(D_METHOD("get_max_height_samples"), &Buoyancy3D::get_max_height_samples);

	ClassDB::bind_method(D_METHOD("set_hull_mesh", "mesh"), &Buoyancy3D::set_hull_mesh);
	ClassDB::bind_method(D_METHOD("get_hull_mesh"), &Buoyancy3D::get_hull_mesh);
	ClassDB::bind_method(D_METHOD("set_viscous_drag", "scale"), &Buoyancy3D::set_viscous_drag);
	ClassDB::bind_method(D_METHOD("get_viscous_drag"), &Buoyancy3D::get_viscous_drag);
	ClassDB::bind_method(D_METHOD("set_pressure_drag_linear", "value"), &Buoyancy3D::set_pressure_drag_linear);
	ClassDB::bind_method(D_METHOD("get_pressure_drag_linear"), &Buoyancy3D::get_pressure_drag_linear);
	ClassDB::bind_method(D_METHOD("set_pressure_drag_quadratic", "value"), &Buoyancy3D::set_pressure_drag_quadratic);
	ClassDB::bind_method(D_METHOD("get_pressure_drag_quadratic"), &Buoyancy3D::get_pressure_drag_quadratic);
	ClassDB::bind_method(D_METHOD("set_suction_drag_linear", "value"), &Buoyancy3D::set_suction_drag_linear);
	ClassDB::bind_method(D_METHOD("get_suction_drag_linear"), &Buoyancy3D::get_suction_drag_linear);
	ClassDB::bind_method(D_METHOD("set_suction_drag_quadratic", "value"), &Buoyancy3D::set_suction_drag_quadratic);
	ClassDB::bind_method(D_METHOD("get_suction_drag_quadratic"), &Buoyancy3D::get_suction_drag_quadratic);
	ClassDB::bind_method(D_METHOD("set_pressure_falloff", "value"), &Buoyancy3D::set_pressure_falloff);
	ClassDB::bind_method(D_METHOD("get_pressure_falloff"), &Buoyancy3D::get_pressure_falloff);
	ClassDB::bind_method(D_METHOD("set_suction_falloff", "value"), &Buoyancy3D::set_suction_falloff);
	ClassDB::bind_method(D_METHOD("get_suction_falloff"), &Buoyancy3D::get_suction_falloff);
	ClassDB::bind_method(D_METHOD("set_reference_speed", "speed"), &Buoyancy3D::set_reference_speed);
	ClassDB::bind_method(D_METHOD("get_reference_speed"), &Buoyancy3D::get_reference_speed);
	ClassDB::bind_method(D_METHOD("set_reference_length", "length"), &Buoyancy3D::set_reference_length);
	ClassDB::bind_method(D_METHOD("get_reference_length"), &Buoyancy3D::get_reference_length);
	ClassDB::bind_method(D_METHOD("set_slam_strength", "strength"), &Buoyancy3D::set_slam_strength);
	ClassDB::bind_method(D_METHOD("get_slam_strength"), &Buoyancy3D::get_slam_strength);
	ClassDB::bind_method(D_METHOD("set_slam_time", "seconds"), &Buoyancy3D::set_slam_time);
	ClassDB::bind_method(D_METHOD("get_slam_time"), &Buoyancy3D::get_slam_time);

	ClassDB::bind_method(D_METHOD("set_volume_size", "size"), &Buoyancy3D::set_volume_size);
	ClassDB::bind_method(D_METHOD("get_volume_size"), &Buoyancy3D::get_volume_size);
	ClassDB::bind_method(D_METHOD("set_volume_resolution", "resolution"), &Buoyancy3D::set_volume_resolution);
	ClassDB::bind_method(D_METHOD("get_volume_resolution"), &Buoyancy3D::get_volume_resolution);
	ClassDB::bind_method(D_METHOD("set_sample_points", "points"), &Buoyancy3D::set_sample_points);
	ClassDB::bind_method(D_METHOD("get_sample_points"), &Buoyancy3D::get_sample_points);
	ClassDB::bind_method(D_METHOD("set_sample_volume", "volume"), &Buoyancy3D::set_sample_volume);
	ClassDB::bind_method(D_METHOD("get_sample_volume"), &Buoyancy3D::get_sample_volume);
	ClassDB::bind_method(D_METHOD("set_sample_height", "height"), &Buoyancy3D::set_sample_height);
	ClassDB::bind_method(D_METHOD("get_sample_height"), &Buoyancy3D::get_sample_height);
	ClassDB::bind_method(D_METHOD("set_linear_drag", "drag"), &Buoyancy3D::set_linear_drag);
	ClassDB::bind_method(D_METHOD("get_linear_drag"), &Buoyancy3D::get_linear_drag);
	ClassDB::bind_method(D_METHOD("set_quadratic_drag", "drag"), &Buoyancy3D::set_quadratic_drag);
	ClassDB::bind_method(D_METHOD("get_quadratic_drag"), &Buoyancy3D::get_quadratic_drag);

	ClassDB::bind_method(D_METHOD("is_supported"), &Buoyancy3D::is_supported);
	ClassDB::bind_method(D_METHOD("get_water_height_at", "world_position"), &Buoyancy3D::get_water_height_at);
	ClassDB::bind_method(D_METHOD("is_in_water"), &Buoyancy3D::is_in_water);
	ClassDB::bind_method(D_METHOD("get_submerged_volume"), &Buoyancy3D::get_submerged_volume);
	ClassDB::bind_method(D_METHOD("get_submerged_fraction"), &Buoyancy3D::get_submerged_fraction);
	ClassDB::bind_method(D_METHOD("get_total_volume"), &Buoyancy3D::get_total_volume);
	ClassDB::bind_method(D_METHOD("get_buoyancy_force"), &Buoyancy3D::get_buoyancy_force);
	ClassDB::bind_method(D_METHOD("get_drag_force"), &Buoyancy3D::get_drag_force);
	ClassDB::bind_method(D_METHOD("get_hull_triangle_count"), &Buoyancy3D::get_hull_triangle_count);
	ClassDB::bind_method(D_METHOD("get_update_time_usec"), &Buoyancy3D::get_update_time_usec);
	ClassDB::bind_method(D_METHOD("get_average_update_time_usec"), &Buoyancy3D::get_average_update_time_usec);
	ClassDB::bind_method(D_METHOD("rebuild"), &Buoyancy3D::rebuild);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Hull,Volume"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "body_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "RigidBody3D"), "set_body_path", "get_body_path");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "water_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WaterSurface3D"), "set_water_path", "get_water_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fallback_water_level", PROPERTY_HINT_NONE, "suffix:m"), "set_fallback_water_level", "get_fallback_water_level");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fluid_density", PROPERTY_HINT_RANGE, "1,2000,0.1,or_greater,suffix:kg/m³"), "set_fluid_density", "get_fluid_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gravity", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater,suffix:m/s²"), "set_gravity", "get_gravity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "buoyancy_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_buoyancy_scale", "get_buoyancy_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "water_velocity", PROPERTY_HINT_NONE, "suffix:m/s"), "set_water_velocity", "get_water_velocity");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "keep_awake"), "set_keep_awake", "get_keep_awake");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_sample_spacing", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:m"), "set_height_sample_spacing", "get_height_sample_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_height_samples", PROPERTY_HINT_RANGE, "4,256,1,or_greater"), "set_max_height_samples", "get_max_height_samples");

	ADD_GROUP("Hull", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hull_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_hull_mesh", "get_hull_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "viscous_drag", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_viscous_drag", "get_viscous_drag");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pressure_drag_linear", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_pressure_drag_linear", "get_pressure_drag_linear");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pressure_drag_quadratic", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_pressure_drag_quadratic", "get_pressure_drag_quadratic");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suction_drag_linear", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_suction_drag_linear", "get_suction_drag_linear");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suction_drag_quadratic", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_suction_drag_quadratic", "get_suction_drag_quadratic");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pressure_falloff", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_pressure_falloff", "get_pressure_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suction_falloff", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_suction_falloff", "get_suction_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reference_speed", PROPERTY_HINT_RANGE, "0.1,100,0.1,or_greater,suffix:m/s"), "set_reference_speed", "get_reference_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reference_length", PROPERTY_HINT_RANGE, "0,500,0.01,or_greater,suffix:m"), "set_reference_length", "get_reference_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "slam_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_slam_strength", "get_slam_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "slam_time", PROPERTY_HINT_RANGE, "0.005,2,0.005,or_greater,suffix:s"), "set_slam_time", "get_slam_time");

	// Hidden in the default (Volume) mode by _validate_property(), so the class reference cannot read these from an instance.
	ADD_PROPERTY_DEFAULT("viscous_drag", 1.0f);
	ADD_PROPERTY_DEFAULT("pressure_drag_linear", 0.1f);
	ADD_PROPERTY_DEFAULT("pressure_drag_quadratic", 0.6f);
	ADD_PROPERTY_DEFAULT("suction_drag_linear", 0.05f);
	ADD_PROPERTY_DEFAULT("suction_drag_quadratic", 0.15f);
	ADD_PROPERTY_DEFAULT("pressure_falloff", 0.5f);
	ADD_PROPERTY_DEFAULT("suction_falloff", 0.5f);
	ADD_PROPERTY_DEFAULT("reference_speed", 5.0f);
	ADD_PROPERTY_DEFAULT("reference_length", 0.0f);
	ADD_PROPERTY_DEFAULT("slam_strength", 0.5f);
	ADD_PROPERTY_DEFAULT("slam_time", 0.1f);

	ADD_GROUP("Volume", "");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "volume_size", PROPERTY_HINT_NONE, "suffix:m"), "set_volume_size", "get_volume_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "volume_resolution"), "set_volume_resolution", "get_volume_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "sample_points"), "set_sample_points", "get_sample_points");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sample_volume", PROPERTY_HINT_RANGE, "0,1000,0.001,or_greater,suffix:m³"), "set_sample_volume", "get_sample_volume");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sample_height", PROPERTY_HINT_RANGE, "0,100,0.001,or_greater,suffix:m"), "set_sample_height", "get_sample_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "linear_drag", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater"), "set_linear_drag", "get_linear_drag");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "quadratic_drag", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater"), "set_quadratic_drag", "get_quadratic_drag");

	BIND_ENUM_CONSTANT(MODE_HULL);
	BIND_ENUM_CONSTANT(MODE_VOLUME);
}

#endif // PHYSICS_3D_DISABLED
