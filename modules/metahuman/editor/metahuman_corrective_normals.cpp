/**************************************************************************/
/*  metahuman_corrective_normals.cpp                                      */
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

#include "metahuman_corrective_normals.h"

#include "core/math/basis.h"
#include "core/math/quaternion.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/mesh.h"

// The area weighted normal of the triangles around each position. Vertices split along UV seams
// share a position, so they get the same one.
static LocalVector<Vector3> _surface_normals(const PackedVector3Array &p_positions, const PackedInt32Array &p_indices, const LocalVector<int> &p_welded) {
	LocalVector<Vector3> sums;
	sums.resize(p_positions.size());
	for (Vector3 &sum : sums) {
		sum = Vector3();
	}
	for (int i = 0; i + 2 < p_indices.size(); i += 3) {
		const Vector3 a = p_positions[p_indices[i]];
		const Vector3 normal = (p_positions[p_indices[i + 2]] - a).cross(p_positions[p_indices[i + 1]] - a);
		for (int k = 0; k < 3; k++) {
			sums[p_welded[p_indices[i + k]]] += normal;
		}
	}
	LocalVector<Vector3> normals;
	normals.resize(p_positions.size());
	for (int i = 0; i < p_positions.size(); i++) {
		// Not normalized(): it gives up on the tiny cross products of millimeter triangles.
		const Vector3 sum = sums[p_welded[i]];
		const real_t length = sum.length();
		normals[i] = length > 0 ? sum / length : Vector3();
	}
	return normals;
}

Array metahuman_corrective_normals(const Array &p_arrays, const Vector<Transform3D> &p_pose) {
	ERR_FAIL_COND_V(p_arrays.size() != Mesh::ARRAY_MAX, Array());
	const PackedVector3Array positions = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = p_arrays[Mesh::ARRAY_NORMAL];
	const PackedFloat32Array tangents = p_arrays[Mesh::ARRAY_TANGENT];
	const PackedInt32Array bones = p_arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = p_arrays[Mesh::ARRAY_WEIGHTS];
	const PackedInt32Array indices = p_arrays[Mesh::ARRAY_INDEX];
	const int count = positions.size();
	ERR_FAIL_COND_V(count == 0 || normals.size() != count || indices.is_empty(), Array());
	ERR_FAIL_COND_V(bones.size() != weights.size() || bones.size() % count != 0 || bones.is_empty(), Array());
	const int influences = bones.size() / count;

	LocalVector<int> welded;
	welded.resize(count);
	HashMap<Vector3, int> first_at;
	for (int i = 0; i < count; i++) {
		const HashMap<Vector3, int>::ConstIterator E = first_at.find(positions[i]);
		welded[i] = E ? E->value : i;
		if (!E) {
			first_at.insert(positions[i], i);
		}
	}

	// Skin the pose as the skeleton shader does: one blended matrix per vertex.
	PackedVector3Array posed;
	posed.resize(count);
	LocalVector<Basis> blended;
	blended.resize(count);
	for (int i = 0; i < count; i++) {
		Vector3 position;
		Basis basis{ Vector3(), Vector3(), Vector3() };
		for (int k = 0; k < influences; k++) {
			const float weight = weights[i * influences + k];
			if (weight == 0.0f) {
				continue;
			}
			const int bone = bones[i * influences + k];
			ERR_FAIL_INDEX_V(bone, p_pose.size(), Array());
			const Transform3D &pose = p_pose[bone];
			position += pose.xform(positions[i]) * weight;
			for (int row = 0; row < 3; row++) {
				basis.rows[row] += pose.basis.rows[row] * weight;
			}
		}
		posed.write[i] = position;
		blended[i] = basis;
	}

	const LocalVector<Vector3> rest_surface = _surface_normals(positions, indices, welded);
	const LocalVector<Vector3> posed_surface = _surface_normals(posed, indices, welded);

	PackedVector3Array out_normals = normals;
	PackedFloat32Array out_tangents = tangents;
	// Below this the skinned normal is right, and stays exactly as it was.
	const real_t tolerance = Math::cos(Math::deg_to_rad((real_t)2.0));
	for (int i = 0; i < count; i++) {
		const Vector3 expected = blended[i].xform(rest_surface[i]).normalized();
		const Vector3 actual = posed_surface[i];
		if (expected.is_zero_approx() || actual.is_zero_approx() || expected.dot(actual) > tolerance || Math::abs(blended[i].determinant()) < 0.01) {
			continue;
		}
		// Turn the skinned normal by as much as the surface turned beyond what the bones did, then
		// take it back through them.
		const Quaternion turn(expected, actual);
		const Basis unskin = blended[i].inverse();
		out_normals.write[i] = unskin.xform(turn.xform(blended[i].xform(normals[i]).normalized())).normalized();
		if (tangents.size() == count * 4) {
			const Vector3 tangent(tangents[i * 4], tangents[i * 4 + 1], tangents[i * 4 + 2]);
			const Vector3 turned = unskin.xform(turn.xform(blended[i].xform(tangent).normalized())).normalized();
			for (int k = 0; k < 3; k++) {
				out_tangents.write[i * 4 + k] = turned[k];
			}
		}
	}

	Array shape;
	shape.resize(Mesh::ARRAY_MAX);
	shape[Mesh::ARRAY_VERTEX] = positions;
	shape[Mesh::ARRAY_NORMAL] = out_normals;
	if (tangents.size() == count * 4) {
		shape[Mesh::ARRAY_TANGENT] = out_tangents;
	}
	return shape;
}
