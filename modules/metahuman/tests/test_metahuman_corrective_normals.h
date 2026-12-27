/**************************************************************************/
/*  test_metahuman_corrective_normals.h                                   */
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

#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED

#include "../editor/metahuman_corrective_normals.h"

#include "scene/resources/mesh.h"

namespace TestMetaHumanCorrectiveNormals {

// A strip along X whose profile doubles back on itself, as the skin of an open eyelid does. The
// folded-in row hangs on bone 1; sliding that bone (the joint's translation, no rotation) flattens
// the strip into the XY plane, facing +Z. Normals are the folded shape's.
static Array folded_strip() {
	const Vector2 profile[] = { Vector2(0, 0), Vector2(0.6, 0), Vector2(0.4, -0.2), Vector2(1, 0) };
	PackedVector3Array positions;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	PackedInt32Array indices;
	for (int row = 0; row < 4; row++) {
		for (int column = 0; column < 2; column++) {
			positions.push_back(Vector3(column, profile[row].x, profile[row].y));
			for (int k = 0; k < 8; k++) {
				bones.push_back(k == 0 && row == 2 ? 1 : 0);
				weights.push_back(k == 0 ? 1.0f : 0.0f);
			}
		}
	}
	// Clockwise seen from the front.
	for (int row = 0; row < 3; row++) {
		const int a = row * 2;
		for (const int index : { a, a + 2, a + 1, a + 1, a + 2, a + 3 }) {
			indices.push_back(index);
		}
	}
	PackedVector3Array normals;
	normals.resize(positions.size());
	PackedFloat32Array tangents;
	for (int i = 0; i < indices.size(); i += 3) {
		const Vector3 a = positions[indices[i]];
		const Vector3 normal = (positions[indices[i + 2]] - a).cross(positions[indices[i + 1]] - a);
		for (int k = 0; k < 3; k++) {
			normals.write[indices[i + k]] += normal;
		}
	}
	for (int i = 0; i < positions.size(); i++) {
		normals.write[i].normalize();
		for (const float value : { 1.0f, 0.0f, 0.0f, 1.0f }) {
			tangents.push_back(value);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = positions;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TANGENT] = tangents;
	arrays[Mesh::ARRAY_BONES] = bones;
	arrays[Mesh::ARRAY_WEIGHTS] = weights;
	arrays[Mesh::ARRAY_INDEX] = indices;
	return arrays;
}

// The largest angle, in degrees, between a skinned normal and the flattened strip's front.
static real_t worst_angle(const PackedVector3Array &p_normals, const Basis &p_turn) {
	real_t worst = 0;
	const Vector3 front = p_turn.xform(Vector3(0, 0, 1));
	for (const Vector3 &normal : p_normals) {
		worst = MAX(worst, Math::rad_to_deg(front.angle_to(p_turn.xform(normal))));
	}
	return worst;
}

TEST_CASE("[MetaHuman] Corrective normals follow a fold that joint translation opens") {
	const Array arrays = folded_strip();
	// Without and with a turn of the whole head, which the skinning applies to the normals itself.
	for (const Basis &turn : { Basis(), Basis(Vector3(1, 0, 0), Math::PI / 3) }) {
		Vector<Transform3D> pose;
		pose.push_back(Transform3D(turn, Vector3()));
		pose.push_back(Transform3D(turn, turn.xform(Vector3(0, 0.4, 0.2))));

		CHECK_MESSAGE(worst_angle(arrays[Mesh::ARRAY_NORMAL], turn) > 45, "The skinned normals alone must be far off.");

		const Array shape = metahuman_corrective_normals(arrays, pose);
		REQUIRE(shape.size() == Mesh::ARRAY_MAX);
		CHECK(PackedVector3Array(shape[Mesh::ARRAY_VERTEX]) == PackedVector3Array(arrays[Mesh::ARRAY_VERTEX]));
		CHECK(worst_angle(shape[Mesh::ARRAY_NORMAL], turn) < 1);

		const PackedFloat32Array tangents = shape[Mesh::ARRAY_TANGENT];
		const PackedVector3Array normals = shape[Mesh::ARRAY_NORMAL];
		for (int i = 0; i < normals.size(); i++) {
			CHECK(Vector3(tangents[i * 4], tangents[i * 4 + 1], tangents[i * 4 + 2]).dot(normals[i]) == doctest::Approx(0).epsilon(0.02));
		}
	}
}

TEST_CASE("[MetaHuman] Corrective normals leave a rigidly moved surface alone") {
	const Array arrays = folded_strip();
	const Transform3D moved(Basis(Vector3(0, 1, 0), 1.2), Vector3(0.1, 0.2, 0.3));
	Vector<Transform3D> pose;
	pose.push_back(moved);
	pose.push_back(moved);
	const Array shape = metahuman_corrective_normals(arrays, pose);
	REQUIRE(shape.size() == Mesh::ARRAY_MAX);
	CHECK(PackedVector3Array(shape[Mesh::ARRAY_NORMAL]) == PackedVector3Array(arrays[Mesh::ARRAY_NORMAL]));
}

} // namespace TestMetaHumanCorrectiveNormals

#endif // TOOLS_ENABLED
