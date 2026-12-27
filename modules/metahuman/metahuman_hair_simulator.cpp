/**************************************************************************/
/*  metahuman_hair_simulator.cpp                                          */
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

#include "metahuman_hair_simulator.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/templates/hashfuncs.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/material.h"

// The solver ---------------------------------------------------------------------------------------

namespace {

// Where the closest point of the segment a-b to p is.
_FORCE_INLINE_ Vector3 _closest_on_segment(const Vector3 &p_point, const Vector3 &p_a, const Vector3 &p_b) {
	const Vector3 axis = p_b - p_a;
	const float length_squared = axis.length_squared();
	if (length_squared < 1e-10f) {
		return p_a;
	}
	return p_a + axis * CLAMP((float)(p_point - p_a).dot(axis) / length_squared, 0.0f, 1.0f);
}

void _step(const MetaHumanHairSolverSettings &p_settings, const Vector3 &p_wind, int p_point_count,
		const LocalVector<Vector3> &p_targets, const LocalVector<float> &p_segment_lengths, const Vector3 *p_rest, float p_scale,
		const LocalVector<MetaHumanHairCapsule> &p_colliders, float p_margin, LocalVector<Vector3> &r_positions, LocalVector<Vector3> &r_previous) {
	const float step = p_settings.get_step();
	const int total = r_positions.size();
	const int guide_count = total / p_point_count;
	const Vector3 acceleration = (p_settings.gravity + p_wind) * step * step;
	const float keep = 1.0f - CLAMP(p_settings.damping, 0.0f, 1.0f);
	for (int i = 0; i < total; i++) {
		if (i % p_point_count == 0) {
			r_positions[i] = p_targets[i];
			r_previous[i] = p_targets[i];
			continue;
		}
		const Vector3 velocity = (r_positions[i] - r_previous[i]) * keep;
		r_previous[i] = r_positions[i];
		r_positions[i] += velocity + acceleration;
	}
	for (int it = 0; it < p_settings.iterations; it++) {
		for (int g = 0; g < guide_count; g++) {
			const int base = g * p_point_count;
			for (int p = 1; p < p_point_count; p++) {
				Vector3 &a = r_positions[base + p - 1];
				Vector3 &b = r_positions[base + p];
				// Keep the segment's rest length; the root end stays put.
				const Vector3 d = b - a;
				const float length = d.length();
				if (length > 1e-7f) {
					const Vector3 correction = d * ((length - p_segment_lengths[base + p] * p_scale) / length);
					if (p == 1) {
						b -= correction;
					} else {
						a += correction * 0.5f;
						b -= correction * 0.5f;
					}
				}
				// Pull toward the groomed shape: stiff near the root, loose at the tip.
				const float t = float(p) / (p_point_count - 1);
				const float stiffness = Math::lerp(p_settings.root_stiffness, p_settings.tip_stiffness, Math::sqrt(t));
				b += (p_targets[base + p] - b) * (stiffness / p_settings.iterations);
				// The root part lies on the scalp, inside the skull's sphere; colliding it would fight
				// the shape constraint every iteration and never settle.
				if (t < 0.2f) {
					continue;
				}
				for (const MetaHumanHairCapsule &collider : p_colliders) {
					const Vector3 center = _closest_on_segment(b, collider.a, collider.b);
					const Vector3 offset = b - center;
					const float distance_squared = offset.length_squared();
					float radius = (collider.radius + p_margin) * p_scale;
					if (distance_squared >= radius * radius || distance_squared <= 1e-12f) {
						continue;
					}
					// Never push a point farther out than it was groomed: a collider fitted a little
					// large (or one that covers hair lying under a collar) leaves the style alone.
					const Vector3 rest = p_rest[base + p];
					radius = MIN(radius, (float)rest.distance_to(_closest_on_segment(rest, collider.rest_a, collider.rest_b)) * p_scale);
					if (distance_squared < radius * radius) {
						b = center + offset * (radius / Math::sqrt(distance_squared));
					}
				}
			}
		}
	}
}

// Steps the hair in its rest pose, placed in the world by p_frame, until it stops sagging, and
// returns how far each point ends up from its rest position (skeleton space).
PackedVector3Array _settle(const MetaHumanHairSolverSettings &p_settings, int p_point_count, const PackedVector3Array &p_rest,
		const LocalVector<float> &p_segment_lengths, const Transform3D &p_frame, const LocalVector<MetaHumanHairCapsule> &p_colliders, float p_margin) {
	const int total = p_rest.size();
	const Vector3 *rest = p_rest.ptr();
	LocalVector<Vector3> targets;
	targets.resize(total);
	for (int i = 0; i < total; i++) {
		targets[i] = p_frame.xform(rest[i]);
	}
	LocalVector<MetaHumanHairCapsule> colliders;
	for (MetaHumanHairCapsule collider : p_colliders) {
		collider.a = p_frame.xform(collider.rest_a);
		collider.b = p_frame.xform(collider.rest_b);
		colliders.push_back(collider);
	}
	LocalVector<Vector3> positions;
	LocalVector<Vector3> previous;
	positions.resize(total);
	previous.resize(total);
	for (int i = 0; i < total; i++) {
		positions[i] = targets[i];
		previous[i] = targets[i];
	}
	const float scale = Math::pow(Math::abs((float)p_frame.basis.determinant()), 1.0f / 3.0f);
	for (int i = 0; i < 400; i++) {
		_step(p_settings, Vector3(), p_point_count, targets, p_segment_lengths, rest, scale, colliders, p_margin, positions, previous);
	}
	PackedVector3Array result;
	result.resize(total);
	Vector3 *out = result.ptrw();
	const Basis inverse = p_frame.basis.inverse();
	for (int i = 0; i < total; i++) {
		out[i] = inverse.xform(positions[i] - targets[i]);
	}
	return result;
}

void _segment_lengths(const PackedVector3Array &p_rest, int p_point_count, LocalVector<float> &r_lengths) {
	r_lengths.resize(p_rest.size());
	for (int i = 0; i < p_rest.size(); i++) {
		r_lengths[i] = (i % p_point_count) == 0 ? 0.0f : p_rest[i].distance_to(p_rest[i - 1]);
	}
}

// Rows padded to 32 texels (256 bytes of RGBA16F): WebGPU copies need 256-byte row pitches, and
// narrower rows are uploaded in many pieces.
int _texture_width(int p_point_count) {
	return ((MAX(p_point_count, 1) + 31) / 32) * 32;
}

// The colliders in the rest pose.
LocalVector<MetaHumanHairCapsule> _rest_colliders(const MetaHumanHairSimulation &p_simulation, const Vector<Transform3D> &p_bone_rests) {
	const PackedInt32Array bones = p_simulation.get_collider_bones();
	const PackedVector3Array offsets = p_simulation.get_collider_offsets();
	const PackedVector3Array tails = p_simulation.get_collider_tails();
	const PackedFloat32Array radii = p_simulation.get_collider_radii();
	LocalVector<MetaHumanHairCapsule> colliders;
	for (int c = 0; c < bones.size() && c < offsets.size() && c < radii.size(); c++) {
		if (bones[c] < 0 || bones[c] >= p_bone_rests.size()) {
			continue;
		}
		MetaHumanHairCapsule capsule;
		capsule.rest_a = p_bone_rests[bones[c]].xform(offsets[c]);
		capsule.rest_b = p_bone_rests[bones[c]].xform(c < tails.size() ? tails[c] : offsets[c]);
		capsule.a = capsule.rest_a;
		capsule.b = capsule.rest_b;
		capsule.radius = radii[c];
		colliders.push_back(capsule);
	}
	return colliders;
}

} // namespace

// Simulation data ----------------------------------------------------------------------------------

void MetaHumanHairSimulation::set_point_count(int p_count) {
	point_count = MAX(p_count, 2);
	emit_changed();
}

int MetaHumanHairSimulation::get_point_count() const {
	return point_count;
}

int MetaHumanHairSimulation::get_guide_count() const {
	return rest_points.size() / point_count;
}

void MetaHumanHairSimulation::set_rest_points(const PackedVector3Array &p_points) {
	rest_points = p_points;
	emit_changed();
}

PackedVector3Array MetaHumanHairSimulation::get_rest_points() const {
	return rest_points;
}

void MetaHumanHairSimulation::set_root_bones(const PackedInt32Array &p_bones) {
	root_bones = p_bones;
}

PackedInt32Array MetaHumanHairSimulation::get_root_bones() const {
	return root_bones;
}

void MetaHumanHairSimulation::set_root_weights(const PackedFloat32Array &p_weights) {
	root_weights = p_weights;
}

PackedFloat32Array MetaHumanHairSimulation::get_root_weights() const {
	return root_weights;
}

void MetaHumanHairSimulation::set_collider_bones(const PackedInt32Array &p_bones) {
	collider_bones = p_bones;
}

PackedInt32Array MetaHumanHairSimulation::get_collider_bones() const {
	return collider_bones;
}

void MetaHumanHairSimulation::set_collider_offsets(const PackedVector3Array &p_offsets) {
	collider_offsets = p_offsets;
}

PackedVector3Array MetaHumanHairSimulation::get_collider_offsets() const {
	return collider_offsets;
}

void MetaHumanHairSimulation::set_collider_radii(const PackedFloat32Array &p_radii) {
	collider_radii = p_radii;
}

PackedFloat32Array MetaHumanHairSimulation::get_collider_radii() const {
	return collider_radii;
}

void MetaHumanHairSimulation::set_collider_tails(const PackedVector3Array &p_tails) {
	collider_tails = p_tails;
}

PackedVector3Array MetaHumanHairSimulation::get_collider_tails() const {
	return collider_tails;
}

void MetaHumanHairSimulation::set_collision_margin(float p_margin) {
	collision_margin = MAX(p_margin, 0.0f);
}

float MetaHumanHairSimulation::get_collision_margin() const {
	return collision_margin;
}

void MetaHumanHairSimulation::set_equilibrium(const PackedVector3Array &p_equilibrium) {
	equilibrium = p_equilibrium;
}

PackedVector3Array MetaHumanHairSimulation::get_equilibrium() const {
	return equilibrium;
}

void MetaHumanHairSimulation::set_equilibrium_key(int64_t p_key) {
	equilibrium_key = p_key;
}

int64_t MetaHumanHairSimulation::get_equilibrium_key() const {
	return equilibrium_key;
}

int64_t MetaHumanHairSimulation::compute_equilibrium_key(const MetaHumanHairSolverSettings &p_settings) const {
	const float values[] = {
		(float)p_settings.gravity.x, (float)p_settings.gravity.y, (float)p_settings.gravity.z, p_settings.damping,
		p_settings.root_stiffness, p_settings.tip_stiffness, (float)p_settings.substeps, (float)p_settings.iterations,
		(float)point_count, collision_margin
	};
	uint32_t hash = hash_murmur3_buffer(values, sizeof(values));
	hash = hash_murmur3_buffer(rest_points.ptr(), rest_points.size() * sizeof(Vector3), hash);
	hash = hash_murmur3_buffer(collider_bones.ptr(), collider_bones.size() * sizeof(int32_t), hash);
	hash = hash_murmur3_buffer(collider_offsets.ptr(), collider_offsets.size() * sizeof(Vector3), hash);
	hash = hash_murmur3_buffer(collider_tails.ptr(), collider_tails.size() * sizeof(Vector3), hash);
	hash = hash_murmur3_buffer(collider_radii.ptr(), collider_radii.size() * sizeof(float), hash);
	return int64_t(hash) + 1; // Never 0, which is "none stored".
}

PackedVector3Array MetaHumanHairSimulation::find_equilibrium(int64_t p_key) const {
	if (p_key == equilibrium_key && equilibrium.size() == rest_points.size()) {
		return equilibrium;
	}
	const PackedVector3Array *cached = equilibrium_cache.getptr(p_key);
	return cached ? *cached : PackedVector3Array();
}

void MetaHumanHairSimulation::cache_equilibrium(int64_t p_key, const PackedVector3Array &p_equilibrium) {
	equilibrium_cache.insert(p_key, p_equilibrium);
}

void MetaHumanHairSimulation::bake_equilibrium(const Vector<Transform3D> &p_bone_rests) {
	const MetaHumanHairSolverSettings settings;
	LocalVector<float> lengths;
	_segment_lengths(rest_points, point_count, lengths);
	equilibrium = _settle(settings, point_count, rest_points, lengths, Transform3D(), _rest_colliders(*this, p_bone_rests), collision_margin);
	equilibrium_key = compute_equilibrium_key(settings);
}

void MetaHumanHairSimulation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_point_count", "count"), &MetaHumanHairSimulation::set_point_count);
	ClassDB::bind_method(D_METHOD("get_point_count"), &MetaHumanHairSimulation::get_point_count);
	ClassDB::bind_method(D_METHOD("get_guide_count"), &MetaHumanHairSimulation::get_guide_count);
	ClassDB::bind_method(D_METHOD("set_rest_points", "points"), &MetaHumanHairSimulation::set_rest_points);
	ClassDB::bind_method(D_METHOD("get_rest_points"), &MetaHumanHairSimulation::get_rest_points);
	ClassDB::bind_method(D_METHOD("set_root_bones", "bones"), &MetaHumanHairSimulation::set_root_bones);
	ClassDB::bind_method(D_METHOD("get_root_bones"), &MetaHumanHairSimulation::get_root_bones);
	ClassDB::bind_method(D_METHOD("set_root_weights", "weights"), &MetaHumanHairSimulation::set_root_weights);
	ClassDB::bind_method(D_METHOD("get_root_weights"), &MetaHumanHairSimulation::get_root_weights);
	ClassDB::bind_method(D_METHOD("set_collider_bones", "bones"), &MetaHumanHairSimulation::set_collider_bones);
	ClassDB::bind_method(D_METHOD("get_collider_bones"), &MetaHumanHairSimulation::get_collider_bones);
	ClassDB::bind_method(D_METHOD("set_collider_offsets", "offsets"), &MetaHumanHairSimulation::set_collider_offsets);
	ClassDB::bind_method(D_METHOD("get_collider_offsets"), &MetaHumanHairSimulation::get_collider_offsets);
	ClassDB::bind_method(D_METHOD("set_collider_tails", "tails"), &MetaHumanHairSimulation::set_collider_tails);
	ClassDB::bind_method(D_METHOD("get_collider_tails"), &MetaHumanHairSimulation::get_collider_tails);
	ClassDB::bind_method(D_METHOD("set_collision_margin", "margin"), &MetaHumanHairSimulation::set_collision_margin);
	ClassDB::bind_method(D_METHOD("get_collision_margin"), &MetaHumanHairSimulation::get_collision_margin);
	ClassDB::bind_method(D_METHOD("set_equilibrium", "equilibrium"), &MetaHumanHairSimulation::set_equilibrium);
	ClassDB::bind_method(D_METHOD("get_equilibrium"), &MetaHumanHairSimulation::get_equilibrium);
	ClassDB::bind_method(D_METHOD("set_equilibrium_key", "key"), &MetaHumanHairSimulation::set_equilibrium_key);
	ClassDB::bind_method(D_METHOD("get_equilibrium_key"), &MetaHumanHairSimulation::get_equilibrium_key);
	ClassDB::bind_method(D_METHOD("set_collider_radii", "radii"), &MetaHumanHairSimulation::set_collider_radii);
	ClassDB::bind_method(D_METHOD("get_collider_radii"), &MetaHumanHairSimulation::get_collider_radii);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "point_count", PROPERTY_HINT_RANGE, "2,64,1"), "set_point_count", "get_point_count");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "rest_points", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_rest_points", "get_rest_points");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "root_bones", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_bones", "get_root_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "root_weights", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_weights", "get_root_weights");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "collider_bones"), "set_collider_bones", "get_collider_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "collider_offsets"), "set_collider_offsets", "get_collider_offsets");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "collider_tails"), "set_collider_tails", "get_collider_tails");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "collider_radii", PROPERTY_HINT_NONE, "suffix:m"), "set_collider_radii", "get_collider_radii");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "collision_margin", PROPERTY_HINT_RANGE, "0,0.1,0.001,suffix:m"), "set_collision_margin", "get_collision_margin");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "equilibrium", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_equilibrium", "get_equilibrium");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "equilibrium_key", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_equilibrium_key", "get_equilibrium_key");
}

// Simulator ------------------------------------------------------------------------------------------

void MetaHumanHairSimulator::_run_job(void *p_job) {
	Job &j = *static_cast<Job *>(p_job);
	const int point_count = j.point_count;
	const int total = point_count * j.guide_count;
	const Vector3 *rest = j.rest.ptr();

	// Where skinning alone puts each guide: its root binding's blend of bone transforms.
	j.guide_transforms.resize(j.guide_count);
	j.targets.resize(total);
	for (int g = 0; g < j.guide_count; g++) {
		Transform3D blend;
		blend.basis = Basis(Vector3(), Vector3(), Vector3());
		float total_weight = 0.0;
		for (int k = 0; k < 4; k++) {
			const float w = j.root_weights[g * 4 + k];
			if (w <= 0.0f) {
				continue;
			}
			const Transform3D &m = j.skin[j.root_bones[g * 4 + k]];
			blend.basis.rows[0] += m.basis.rows[0] * w;
			blend.basis.rows[1] += m.basis.rows[1] * w;
			blend.basis.rows[2] += m.basis.rows[2] * w;
			blend.origin += m.origin * w;
			total_weight += w;
		}
		if (total_weight <= 0.0f) {
			blend = Transform3D();
		}
		j.guide_transforms[g] = j.skeleton_global * blend;
		for (int p = 0; p < point_count; p++) {
			j.targets[g * point_count + p] = j.guide_transforms[g].xform(rest[g * point_count + p]);
		}
	}

	if (j.settle) {
		j.equilibrium = _settle(j.settings, point_count, j.rest, j.segment_lengths, j.skeleton_global, j.colliders, j.margin);
	}
	const Vector3 *equilibrium = j.equilibrium.ptr();
	const auto settled = [&](int p_index) {
		return j.targets[p_index] + j.guide_transforms[p_index / point_count].basis.xform(equilibrium[p_index]);
	};

	if (j.restore || j.positions.size() != (uint32_t)total) {
		j.positions.resize(total);
		j.previous.resize(total);
		for (int i = 0; i < total; i++) {
			j.positions[i] = settled(i);
			j.previous[i] = j.positions[i];
		}
	} else if (j.carry) {
		for (int i = 0; i < total; i++) {
			j.positions[i] = j.carry_transform.xform(j.positions[i]);
			j.previous[i] = j.carry_transform.xform(j.previous[i]);
		}
	}

	float movement_squared = 0.0;
	if (j.simulating) {
		const float scale = Math::pow(Math::abs((float)j.skeleton_global.basis.determinant()), 1.0f / 3.0f);
		for (int s = 0; s < j.steps; s++) {
			_step(j.settings, j.wind, point_count, j.targets, j.segment_lengths, rest, scale, j.colliders, j.margin, j.positions, j.previous);
		}
		for (int i = 0; i < total; i++) {
			movement_squared = MAX(movement_squared, (float)j.positions[i].distance_squared_to(j.previous[i]));
		}
	} else {
		for (int i = 0; i < total; i++) {
			j.positions[i] = settled(i);
			j.previous[i] = j.positions[i];
		}
	}
	// 10 micrometres a step: a millimetre a second.
	j.still = movement_squared < 1e-10f;

	const int width = _texture_width(point_count);
	PackedByteArray bytes;
	bytes.resize_initialized(width * j.guide_count * 8);
	uint16_t *texels = reinterpret_cast<uint16_t *>(bytes.ptrw());
	const Basis to_skeleton = j.skeleton_global.basis.inverse();
	float max_offset = 0.0;
	float sum = 0.0;
	for (int i = 0; i < total; i++) {
		const int texel = (i / point_count) * width + i % point_count;
		// The offset in skeleton space: that is the space the meshes' VERTEX is in.
		const Vector3 offset = to_skeleton.xform(j.positions[i] - settled(i));
		const float length = offset.length();
		max_offset = MAX(max_offset, length);
		sum += length;
		// Below a tenth of a millimetre is rounding, and would upload the texture for nothing.
		if (length < 1e-4f) {
			continue;
		}
		texels[texel * 4] = Math::make_half_float(offset.x);
		texels[texel * 4 + 1] = Math::make_half_float(offset.y);
		texels[texel * 4 + 2] = Math::make_half_float(offset.z);
	}
	j.max_offset = max_offset;
	j.mean_offset = total > 0 ? sum / total : 0.0f;
	j.offsets_changed = j.offsets != bytes;
	j.offsets = bytes;
}

void MetaHumanHairSimulator::_initialize(Skeleton3D *p_skeleton) {
	const int point_count = simulation->get_point_count();
	const int guide_count = simulation->get_guide_count();
	const PackedVector3Array rest = simulation->get_rest_points();
	const PackedInt32Array bones = simulation->get_root_bones();
	const PackedFloat32Array weights = simulation->get_root_weights();
	const int bone_count = p_skeleton->get_bone_count();

	job = Job();
	job.point_count = point_count;
	job.guide_count = guide_count;
	job.rest = rest;
	job.rest.resize(point_count * guide_count);
	_segment_lengths(job.rest, point_count, job.segment_lengths);
	job.root_bones.resize(guide_count * 4);
	job.root_weights.resize(guide_count * 4);

	used_bones.clear();
	used_rest_inverse.clear();
	HashMap<int, int> compact;
	LocalVector<float> bone_weight;
	for (int i = 0; i < guide_count * 4; i++) {
		const int bone = i < bones.size() ? bones[i] : -1;
		const float w = i < weights.size() ? weights[i] : 0.0f;
		job.root_bones[i] = 0;
		job.root_weights[i] = 0.0f;
		if (bone < 0 || bone >= bone_count || w <= 0.0f) {
			continue;
		}
		if (!compact.has(bone)) {
			compact.insert(bone, used_bones.size());
			used_bones.push_back(bone);
			used_rest_inverse.push_back(p_skeleton->get_bone_global_rest(bone).affine_inverse());
			bone_weight.push_back(0.0f);
		}
		const int index = compact[bone];
		job.root_bones[i] = index;
		job.root_weights[i] = w;
		bone_weight[index] += w;
	}
	center_bone = -1;
	for (uint32_t i = 0; i < used_bones.size(); i++) {
		if (center_bone < 0 || bone_weight[i] > bone_weight[center_bone]) {
			center_bone = i;
		}
	}

	AABB bounds;
	for (int i = 0; i < job.rest.size(); i++) {
		if (i == 0) {
			bounds.position = job.rest[0];
		} else {
			bounds.expand_to(job.rest[i]);
		}
	}
	rest_center = bounds.get_center();
	// Room for the hair to swing.
	rest_radius = bounds.size.length() * 0.5f + 0.1f;

	// Rows of zeros: the groomed shape.
	job.offsets.resize_initialized(_texture_width(point_count) * guide_count * 8);
	if (uploaded != job.offsets) {
		_upload(job.offsets);
	}
	accumulated = 0.0;
	still_runs = 0;
	restore_pending = true;
	teleport_pending = false;
	initialized = true;
}

void MetaHumanHairSimulator::_finish_task() {
	if (task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = WorkerThreadPool::INVALID_TASK_ID;
		steps_run += job.simulating ? job.steps : 0;
		// A run with no steps (a frame shorter than one) says nothing about whether the hair rests.
		if (!job.still || job.offsets_changed) {
			still_runs = 0;
		} else if (job.steps > 0 || !job.simulating) {
			still_runs++;
		}
	}
}

// Takes the finished run's result: the texture, and an equilibrium if it had to find one.
void MetaHumanHairSimulator::_collect() {
	_finish_task();
	if (simulation.is_valid() && job.settle) {
		simulation->cache_equilibrium(equilibrium_key, job.equilibrium);
		job.settle = false;
	}
	if (job.offsets.ptr() != uploaded.ptr() && job.offsets != uploaded) {
		_upload(job.offsets);
	}
}

void MetaHumanHairSimulator::_upload(const PackedByteArray &p_texels) {
	uploaded = p_texels;
	if (offset_image.is_null() || p_texels.size() != offset_image->get_width() * offset_image->get_height() * 8) {
		return;
	}
	offset_image->set_data(offset_image->get_width(), offset_image->get_height(), false, Image::FORMAT_RGBAH, p_texels);
	offset_texture->update(offset_image);
	uploads++;
}

bool MetaHumanHairSimulator::_is_seen(const Vector3 &p_center, float p_radius) const {
	if (hair_meshes.size() > 0) {
		bool visible = false;
		for (int i = 0; i < hair_meshes.size() && !visible; i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null(hair_meshes[i]));
			visible = mesh && mesh->is_visible_in_tree();
		}
		if (!visible) {
			return false;
		}
	}
	// The editor looks through its own cameras, not the scene's.
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return true;
	}
	const Camera3D *camera = get_viewport()->get_camera_3d();
	if (!camera) {
		return true;
	}
	// A margin once seen, so that standing at the limit does not flicker between the two.
	const float margin = unseen ? 0.0f : 0.25f;
	if (simulation_distance > 0.0f && camera->get_global_transform().origin.distance_to(p_center) > simulation_distance + margin) {
		return false;
	}
	if (cull_off_screen) {
		for (const Plane &plane : camera->get_frustum()) {
			if (plane.distance_to(p_center) > p_radius + margin) {
				return false;
			}
		}
	}
	return true;
}

void MetaHumanHairSimulator::_bind_slot(MeshInstance3D *p_mesh, int p_surface) {
	Binding *binding = nullptr;
	for (Binding &b : bindings) {
		if (b.mesh == p_mesh->get_instance_id() && b.surface == p_surface) {
			binding = &b;
			break;
		}
	}
	const Ref<Material> current = p_surface < 0 ? p_mesh->get_material_override() : p_mesh->get_surface_override_material(p_surface);
	if (binding && current.is_valid() && current == binding->copy) {
		return;
	}
	const Ref<Material> source = p_surface < 0 ? current : p_mesh->get_active_material(p_surface);
	const Ref<ShaderMaterial> shader_material = source;
	// Not a shader material: nothing can read the offsets (and nothing to redo next frame).
	if (shader_material.is_null()) {
		return;
	}
	// Each mesh gets its own copies of its materials, so two characters sharing the imported
	// scene do not share one offset texture.
	Ref<ShaderMaterial> own = shader_material->duplicate();
	own->set_shader_parameter("guide_offsets", offset_texture);
	own->set_shader_parameter("guide_point_count", simulation->get_point_count());
	if (!binding) {
		bindings.push_back(Binding());
		binding = &bindings[bindings.size() - 1];
		binding->mesh = p_mesh->get_instance_id();
		binding->surface = p_surface;
	}
	binding->replaced = current;
	binding->copy = own;
	if (p_surface < 0) {
		p_mesh->set_material_override(own);
	} else {
		p_mesh->set_surface_override_material(p_surface, own);
	}
}

// Every frame: a material the game has put on a hair mesh since last time is copied in turn.
void MetaHumanHairSimulator::_update_materials() {
	if (!materials_bound) {
		materials_bound = true;
		const int width = _texture_width(simulation->get_point_count());
		const int height = MAX(simulation->get_guide_count(), 1);
		offset_image = Image::create_empty(width, height, false, Image::FORMAT_RGBAH);
		offset_texture = ImageTexture::create_from_image(offset_image);
		uploaded.resize_initialized(width * height * 8);
		uploaded.fill(0);
	}
	for (int i = 0; i < hair_meshes.size(); i++) {
		MeshInstance3D *mesh_instance = Object::cast_to<MeshInstance3D>(get_node_or_null(hair_meshes[i]));
		if (!mesh_instance || mesh_instance->get_mesh().is_null()) {
			continue;
		}
		if (mesh_instance->get_material_override().is_valid()) {
			_bind_slot(mesh_instance, -1);
			continue;
		}
		const int surfaces = mesh_instance->get_mesh()->get_surface_count();
		for (int s = 0; s < surfaces; s++) {
			_bind_slot(mesh_instance, s);
		}
	}
}

void MetaHumanHairSimulator::_unbind_materials() {
	for (const Binding &binding : bindings) {
		MeshInstance3D *mesh = ObjectDB::get_instance<MeshInstance3D>(binding.mesh);
		if (!mesh) {
			continue;
		}
		if (binding.surface < 0) {
			if (mesh->get_material_override() == binding.copy) {
				mesh->set_material_override(binding.replaced);
			}
		} else if (binding.surface < mesh->get_surface_override_material_count() && mesh->get_surface_override_material(binding.surface) == binding.copy) {
			mesh->set_surface_override_material(binding.surface, binding.replaced);
		}
	}
	bindings.clear();
}

void MetaHumanHairSimulator::rebind_materials() {
	_unbind_materials();
	if (materials_bound && simulation.is_valid()) {
		_update_materials();
	}
}

void MetaHumanHairSimulator::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton || simulation.is_null() || simulation->get_guide_count() == 0) {
		return;
	}
	_update_materials();
	// A run still going is left alone: the frame never waits for the hair.
	const bool busy = task != WorkerThreadPool::INVALID_TASK_ID && !WorkerThreadPool::get_singleton()->is_task_completed(task);
	const float fixed_step = settings.get_step();
	if (simulating) {
		// A fixed step: the solver's rest sag depends on the step size (gravity enters as step²), so a
		// varying one would drift from the equilibrium and behave differently per frame rate. At most
		// one sixtieth of a second is caught up a frame: what a slow frame or a hitch owes beyond that
		// is dropped, so that the hair never makes the next frame slower.
		accumulated = MIN(accumulated + (float)p_delta, fixed_step * settings.substeps);
	} else {
		accumulated = 0.0;
	}
	if (busy) {
		return;
	}
	_collect();
	if (!initialized) {
		_initialize(skeleton);
		dirty = true;
	}

	const Transform3D skeleton_global = skeleton->get_global_transform();
	const int bone_count = skeleton->get_bone_count();
	LocalVector<Transform3D> skin;
	skin.resize(used_bones.size());
	for (uint32_t i = 0; i < used_bones.size(); i++) {
		skin[i] = used_bones[i] < bone_count ? skeleton->get_bone_global_pose(used_bones[i]) * used_rest_inverse[i] : Transform3D();
	}
	Transform3D center = skeleton_global * (center_bone >= 0 ? skin[center_bone] : Transform3D()) * Transform3D(Basis(), rest_center);
	const float scale = Math::pow(Math::abs((float)skeleton_global.basis.determinant()), 1.0f / 3.0f);

	if (!_is_seen(center.origin, rest_radius * scale)) {
		if (!unseen) {
			// Shown again, it starts from the groomed shape.
			unseen = true;
			job.offsets.fill(0);
			job.max_offset = 0.0;
			job.mean_offset = 0.0;
			_upload(job.offsets);
		}
		restore_pending = true;
		accumulated = 0.0;
		return;
	}
	unseen = false;

	// A jump no movement makes in one frame: carry the hair instead of dragging it across.
	bool carry = false;
	if (!restore_pending) {
		const bool jumped = teleport_distance > 0.0f && center.origin.distance_to(submitted_center.origin) > teleport_distance;
		const bool turned = teleport_angle > 0.0f && center.basis.get_rotation_quaternion().angle_to(submitted_center.basis.get_rotation_quaternion()) > teleport_angle;
		carry = teleport_pending || jumped || turned;
	}

	const PackedInt32Array collider_bones = simulation->get_collider_bones();
	LocalVector<MetaHumanHairCapsule> colliders;
	{
		Vector<Transform3D> rests;
		rests.resize(bone_count);
		for (int c = 0; c < collider_bones.size(); c++) {
			if (collider_bones[c] >= 0 && collider_bones[c] < bone_count) {
				rests.write[collider_bones[c]] = skeleton->get_bone_global_rest(collider_bones[c]);
			}
		}
		colliders = _rest_colliders(**simulation, rests);
		const PackedVector3Array offsets = simulation->get_collider_offsets();
		const PackedVector3Array tails = simulation->get_collider_tails();
		uint32_t n = 0;
		for (int c = 0; c < collider_bones.size() && c < offsets.size() && c < simulation->get_collider_radii().size(); c++) {
			if (collider_bones[c] < 0 || collider_bones[c] >= bone_count) {
				continue;
			}
			const Transform3D pose = skeleton_global * skeleton->get_bone_global_pose(collider_bones[c]);
			colliders[n].a = pose.xform(offsets[c]);
			colliders[n].b = pose.xform(c < tails.size() ? tails[c] : offsets[c]);
			n++;
		}
	}

	bool moved = dirty || restore_pending || carry || !skeleton_global.is_equal_approx(submitted_skeleton) ||
			skin.size() != submitted_skin.size() || colliders.size() != submitted_colliders.size();
	for (uint32_t i = 0; i < skin.size() && !moved; i++) {
		moved = !skin[i].is_equal_approx(submitted_skin[i]);
	}
	for (uint32_t i = 0; i < colliders.size() && !moved; i++) {
		moved = !colliders[i].a.is_equal_approx(submitted_colliders[i].a) || !colliders[i].b.is_equal_approx(submitted_colliders[i].b) || colliders[i].radius != submitted_colliders[i].radius;
	}
	const int steps = simulating ? int(accumulated / fixed_step + 1e-4f) : 0;
	// Nothing moved and the hair has come to rest: there is nothing to work out.
	if (!moved && (still_runs >= 5 || (steps == 0 && !simulating))) {
		accumulated = 0.0;
		return;
	}
	if (moved) {
		still_runs = 0;
	}
	accumulated = MAX(accumulated - steps * fixed_step, 0.0f);

	job.settings = settings;
	job.wind = wind;
	job.skeleton_global = skeleton_global;
	job.margin = simulation->get_collision_margin();
	job.steps = steps;
	job.simulating = simulating;
	job.restore = restore_pending;
	job.carry = carry;
	if (carry) {
		job.carry_transform = center * submitted_center.affine_inverse();
	}
	if (job.equilibrium.size() != job.rest.size() || restore_pending) {
		equilibrium_key = simulation->compute_equilibrium_key(settings);
		job.equilibrium = simulation->find_equilibrium(equilibrium_key);
		job.settle = job.equilibrium.size() != job.rest.size();
	}

	submitted_center = center;
	submitted_skeleton = skeleton_global;
	submitted_skin = skin;
	submitted_colliders = colliders;
	job.skin = skin;
	job.colliders = colliders;
	restore_pending = false;
	teleport_pending = false;
	dirty = false;
	task = WorkerThreadPool::get_singleton()->add_native_task(&MetaHumanHairSimulator::_run_job, &job, true, "MetaHuman hair");
}

void MetaHumanHairSimulator::_reset_state() {
	_finish_task();
	initialized = false;
	unseen = false;
	dirty = true;
}

void MetaHumanHairSimulator::reset() {
	_finish_task();
	if (simulation.is_valid() && job.settle) {
		simulation->cache_equilibrium(equilibrium_key, job.equilibrium);
		job.settle = false;
	}
	restore_pending = true;
	accumulated = 0.0;
	// The groomed shape now, not after the next run.
	job.offsets.fill(0);
	job.max_offset = 0.0;
	job.mean_offset = 0.0;
	if (uploaded != job.offsets) {
		_upload(job.offsets);
	}
}

void MetaHumanHairSimulator::teleport() {
	teleport_pending = true;
}

float MetaHumanHairSimulator::get_max_offset() const {
	const_cast<MetaHumanHairSimulator *>(this)->_finish_task();
	return job.max_offset;
}

float MetaHumanHairSimulator::get_mean_offset() const {
	const_cast<MetaHumanHairSimulator *>(this)->_finish_task();
	return job.mean_offset;
}

void MetaHumanHairSimulator::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		_reset_state();
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		_finish_task();
	}
}

MetaHumanHairSimulator::~MetaHumanHairSimulator() {
	_finish_task();
}

void MetaHumanHairSimulator::set_simulation(const Ref<MetaHumanHairSimulation> &p_simulation) {
	_reset_state();
	_unbind_materials();
	materials_bound = false;
	simulation = p_simulation;
}

Ref<MetaHumanHairSimulation> MetaHumanHairSimulator::get_simulation() const {
	return simulation;
}

void MetaHumanHairSimulator::set_hair_meshes(const TypedArray<NodePath> &p_meshes) {
	_unbind_materials();
	hair_meshes = p_meshes;
	dirty = true;
}

TypedArray<NodePath> MetaHumanHairSimulator::get_hair_meshes() const {
	return hair_meshes;
}

void MetaHumanHairSimulator::set_simulating(bool p_simulating) {
	simulating = p_simulating;
	dirty = true;
}

bool MetaHumanHairSimulator::is_simulating() const {
	return simulating;
}

void MetaHumanHairSimulator::set_gravity(const Vector3 &p_gravity) {
	settings.gravity = p_gravity;
	dirty = true;
}

Vector3 MetaHumanHairSimulator::get_gravity() const {
	return settings.gravity;
}

void MetaHumanHairSimulator::set_wind(const Vector3 &p_wind) {
	wind = p_wind;
	dirty = true;
}

Vector3 MetaHumanHairSimulator::get_wind() const {
	return wind;
}

void MetaHumanHairSimulator::set_damping(float p_damping) {
	settings.damping = p_damping;
	dirty = true;
}

float MetaHumanHairSimulator::get_damping() const {
	return settings.damping;
}

void MetaHumanHairSimulator::set_root_stiffness(float p_stiffness) {
	settings.root_stiffness = p_stiffness;
	dirty = true;
}

float MetaHumanHairSimulator::get_root_stiffness() const {
	return settings.root_stiffness;
}

void MetaHumanHairSimulator::set_tip_stiffness(float p_stiffness) {
	settings.tip_stiffness = p_stiffness;
	dirty = true;
}

float MetaHumanHairSimulator::get_tip_stiffness() const {
	return settings.tip_stiffness;
}

void MetaHumanHairSimulator::set_substeps(int p_substeps) {
	settings.substeps = CLAMP(p_substeps, 1, 16);
	dirty = true;
}

int MetaHumanHairSimulator::get_substeps() const {
	return settings.substeps;
}

void MetaHumanHairSimulator::set_iterations(int p_iterations) {
	settings.iterations = CLAMP(p_iterations, 1, 16);
	dirty = true;
}

int MetaHumanHairSimulator::get_iterations() const {
	return settings.iterations;
}

void MetaHumanHairSimulator::set_simulation_distance(float p_distance) {
	simulation_distance = MAX(p_distance, 0.0f);
}

float MetaHumanHairSimulator::get_simulation_distance() const {
	return simulation_distance;
}

void MetaHumanHairSimulator::set_cull_off_screen(bool p_cull) {
	cull_off_screen = p_cull;
}

bool MetaHumanHairSimulator::is_culling_off_screen() const {
	return cull_off_screen;
}

void MetaHumanHairSimulator::set_teleport_distance(float p_distance) {
	teleport_distance = MAX(p_distance, 0.0f);
}

float MetaHumanHairSimulator::get_teleport_distance() const {
	return teleport_distance;
}

void MetaHumanHairSimulator::set_teleport_angle(float p_angle) {
	teleport_angle = MAX(p_angle, 0.0f);
}

float MetaHumanHairSimulator::get_teleport_angle() const {
	return teleport_angle;
}

void MetaHumanHairSimulator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_simulation", "simulation"), &MetaHumanHairSimulator::set_simulation);
	ClassDB::bind_method(D_METHOD("get_simulation"), &MetaHumanHairSimulator::get_simulation);
	ClassDB::bind_method(D_METHOD("set_hair_meshes", "meshes"), &MetaHumanHairSimulator::set_hair_meshes);
	ClassDB::bind_method(D_METHOD("get_hair_meshes"), &MetaHumanHairSimulator::get_hair_meshes);
	ClassDB::bind_method(D_METHOD("set_simulating", "simulating"), &MetaHumanHairSimulator::set_simulating);
	ClassDB::bind_method(D_METHOD("is_simulating"), &MetaHumanHairSimulator::is_simulating);
	ClassDB::bind_method(D_METHOD("set_gravity", "gravity"), &MetaHumanHairSimulator::set_gravity);
	ClassDB::bind_method(D_METHOD("get_gravity"), &MetaHumanHairSimulator::get_gravity);
	ClassDB::bind_method(D_METHOD("set_wind", "wind"), &MetaHumanHairSimulator::set_wind);
	ClassDB::bind_method(D_METHOD("get_wind"), &MetaHumanHairSimulator::get_wind);
	ClassDB::bind_method(D_METHOD("set_damping", "damping"), &MetaHumanHairSimulator::set_damping);
	ClassDB::bind_method(D_METHOD("get_damping"), &MetaHumanHairSimulator::get_damping);
	ClassDB::bind_method(D_METHOD("set_root_stiffness", "stiffness"), &MetaHumanHairSimulator::set_root_stiffness);
	ClassDB::bind_method(D_METHOD("get_root_stiffness"), &MetaHumanHairSimulator::get_root_stiffness);
	ClassDB::bind_method(D_METHOD("set_tip_stiffness", "stiffness"), &MetaHumanHairSimulator::set_tip_stiffness);
	ClassDB::bind_method(D_METHOD("get_tip_stiffness"), &MetaHumanHairSimulator::get_tip_stiffness);
	ClassDB::bind_method(D_METHOD("set_substeps", "substeps"), &MetaHumanHairSimulator::set_substeps);
	ClassDB::bind_method(D_METHOD("get_substeps"), &MetaHumanHairSimulator::get_substeps);
	ClassDB::bind_method(D_METHOD("set_iterations", "iterations"), &MetaHumanHairSimulator::set_iterations);
	ClassDB::bind_method(D_METHOD("get_iterations"), &MetaHumanHairSimulator::get_iterations);
	ClassDB::bind_method(D_METHOD("set_simulation_distance", "distance"), &MetaHumanHairSimulator::set_simulation_distance);
	ClassDB::bind_method(D_METHOD("get_simulation_distance"), &MetaHumanHairSimulator::get_simulation_distance);
	ClassDB::bind_method(D_METHOD("set_cull_off_screen", "cull"), &MetaHumanHairSimulator::set_cull_off_screen);
	ClassDB::bind_method(D_METHOD("is_culling_off_screen"), &MetaHumanHairSimulator::is_culling_off_screen);
	ClassDB::bind_method(D_METHOD("set_teleport_distance", "distance"), &MetaHumanHairSimulator::set_teleport_distance);
	ClassDB::bind_method(D_METHOD("get_teleport_distance"), &MetaHumanHairSimulator::get_teleport_distance);
	ClassDB::bind_method(D_METHOD("set_teleport_angle", "angle"), &MetaHumanHairSimulator::set_teleport_angle);
	ClassDB::bind_method(D_METHOD("get_teleport_angle"), &MetaHumanHairSimulator::get_teleport_angle);
	ClassDB::bind_method(D_METHOD("teleport"), &MetaHumanHairSimulator::teleport);
	ClassDB::bind_method(D_METHOD("rebind_materials"), &MetaHumanHairSimulator::rebind_materials);
	ClassDB::bind_method(D_METHOD("get_steps_run"), &MetaHumanHairSimulator::get_steps_run);
	ClassDB::bind_method(D_METHOD("get_uploads"), &MetaHumanHairSimulator::get_uploads);
	ClassDB::bind_method(D_METHOD("reset"), &MetaHumanHairSimulator::reset);
	ClassDB::bind_method(D_METHOD("get_max_offset"), &MetaHumanHairSimulator::get_max_offset);
	ClassDB::bind_method(D_METHOD("get_mean_offset"), &MetaHumanHairSimulator::get_mean_offset);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "simulation", PROPERTY_HINT_RESOURCE_TYPE, MetaHumanHairSimulation::get_class_static()), "set_simulation", "get_simulation");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "hair_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_hair_meshes", "get_hair_meshes");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "simulating"), "set_simulating", "is_simulating");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "gravity", PROPERTY_HINT_NONE, "suffix:m/s²"), "set_gravity", "get_gravity");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "wind", PROPERTY_HINT_NONE, "suffix:m/s²"), "set_wind", "get_wind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_damping", "get_damping");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "root_stiffness", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_root_stiffness", "get_root_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tip_stiffness", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_tip_stiffness", "get_tip_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "substeps", PROPERTY_HINT_RANGE, "1,16,1"), "set_substeps", "get_substeps");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "iterations", PROPERTY_HINT_RANGE, "1,16,1"), "set_iterations", "get_iterations");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "simulation_distance", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater,suffix:m"), "set_simulation_distance", "get_simulation_distance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cull_off_screen"), "set_cull_off_screen", "is_culling_off_screen");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "teleport_distance", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_teleport_distance", "get_teleport_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "teleport_angle", PROPERTY_HINT_RANGE, "0,180,0.1,radians_as_degrees"), "set_teleport_angle", "get_teleport_angle");
}
