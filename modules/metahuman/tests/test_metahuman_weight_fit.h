/**************************************************************************/
/*  test_metahuman_weight_fit.h                                           */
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

#include "../editor/metahuman_weight_fit.h"

namespace TestMetaHumanWeightFit {

// A vertex on 10 bones: the two weakest move as the first two do, the others each their own way.
static Vector<Vector<Transform3D>> poses() {
	Vector<Vector<Transform3D>> out;
	for (int k = 0; k < 8; k++) {
		Vector<Transform3D> pose;
		pose.resize(10);
		// Centimetres, as face joints move.
		pose.write[k] = Transform3D(Basis(), Vector3(0.01 * (k + 1), 0.02, 0));
		pose.write[8] = pose[0];
		pose.write[9] = pose[1];
		out.push_back(pose);
	}
	return out;
}

static float worst_error(const Vector<Vector<Transform3D>> &p_poses, const Vector3 &p_position, const int *p_bones, const float *p_weights, const int *p_full_bones, const float *p_full_weights) {
	float worst = 0.0f;
	for (const Vector<Transform3D> &pose : p_poses) {
		Vector3 got;
		Vector3 want;
		for (int i = 0; i < 8; i++) {
			got += pose[p_bones[i]].xform(p_position) * p_weights[i];
		}
		for (int i = 0; i < 10; i++) {
			want += pose[p_full_bones[i]].xform(p_position) * p_full_weights[i];
		}
		worst = MAX(worst, (float)got.distance_to(want));
	}
	return worst;
}

TEST_CASE("[MetaHuman] Eight weights fitted over the rig's poses follow all the influences") {
	const Vector3 position(0.01, 1.6, 0.09);
	const int full_bones[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
	const float full_weights[10] = { 0.2, 0.15, 0.12, 0.11, 0.1, 0.09, 0.08, 0.07, 0.05, 0.03 };
	int bones[8] = {};
	float weights[8] = {};

	// Without poses: the strongest eight, scaled up.
	metahuman_fit_weights(position, full_bones, full_weights, 10, Vector<Vector<Transform3D>>(), bones, weights);
	const float cut = worst_error(poses(), position, bones, weights, full_bones, full_weights);
	CHECK(weights[0] == doctest::Approx(0.2 / 0.92));

	metahuman_fit_weights(position, full_bones, full_weights, 10, poses(), bones, weights);
	const float fitted = worst_error(poses(), position, bones, weights, full_bones, full_weights);
	CHECK(cut > 0.0002);
	CHECK(fitted < 0.00001);
	float sum = 0.0f;
	for (int i = 0; i < 8; i++) {
		CHECK(weights[i] >= 0.0f);
		sum += weights[i];
	}
	CHECK(sum == doctest::Approx(1.0));
}

TEST_CASE("[MetaHuman] Eight influences or fewer are kept as they are") {
	const int full_bones[3] = { 4, 2, 7 };
	const float full_weights[3] = { 0.5, 0.3, 0.2 };
	int bones[8] = {};
	float weights[8] = {};
	metahuman_fit_weights(Vector3(), full_bones, full_weights, 3, poses(), bones, weights);
	for (int i = 0; i < 3; i++) {
		CHECK(bones[i] == full_bones[i]);
		CHECK(weights[i] == doctest::Approx(full_weights[i]));
	}
	CHECK(weights[3] == 0.0f);
}

TEST_CASE("[MetaHuman] Weights store as 16-bit fractions that sum to one") {
	float weights[8] = { 0.3f, 0.2f, 0.15f, 0.12f, 0.1f, 0.07f, 0.06f, 0.0f };
	metahuman_quantize_weights(weights);
	int sum = 0;
	for (int i = 0; i < 8; i++) {
		// As the rendering server stores them.
		sum += (uint16_t)CLAMP(weights[i] * 65535, 0, 65535);
	}
	CHECK(sum == 65535);
	CHECK(weights[7] == 0.0f);
}

} // namespace TestMetaHumanWeightFit

#endif // TOOLS_ENABLED
