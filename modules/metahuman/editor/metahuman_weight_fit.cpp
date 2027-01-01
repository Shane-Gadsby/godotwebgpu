/**************************************************************************/
/*  metahuman_weight_fit.cpp                                              */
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

#include "metahuman_weight_fit.h"

#include "core/math/math_funcs.h"
#include "core/templates/local_vector.h"

// Solves the square system in place by elimination with partial pivoting; p_matrix is size x (size + 1).
static bool _solve(double *p_matrix, int p_size) {
	const int width = p_size + 1;
	for (int column = 0; column < p_size; column++) {
		int pivot = column;
		for (int row = column + 1; row < p_size; row++) {
			if (Math::abs(p_matrix[row * width + column]) > Math::abs(p_matrix[pivot * width + column])) {
				pivot = row;
			}
		}
		if (p_matrix[pivot * width + column] == 0.0) {
			return false;
		}
		for (int k = 0; k < width; k++) {
			SWAP(p_matrix[pivot * width + k], p_matrix[column * width + k]);
		}
		for (int row = 0; row < p_size; row++) {
			if (row == column) {
				continue;
			}
			const double factor = p_matrix[row * width + column] / p_matrix[column * width + column];
			for (int k = column; k < width; k++) {
				p_matrix[row * width + k] -= factor * p_matrix[column * width + k];
			}
		}
	}
	for (int row = 0; row < p_size; row++) {
		p_matrix[row * width + p_size] /= p_matrix[row * width + row];
	}
	return true;
}

void metahuman_fit_weights(const Vector3 &p_position, const int *p_bones, const float *p_weights, int p_count, const Vector<Vector<Transform3D>> &p_poses, int *r_bones, float *r_weights) {
	// The strongest 8, renormalized: the answer when there is nothing to fit, and where the fit starts from.
	float total = 0.0f;
	for (int i = 0; i < MIN(p_count, 8); i++) {
		total += p_weights[i];
	}
	for (int i = 0; i < 8; i++) {
		const bool used = i < p_count && total > 0.0f;
		r_bones[i] = used ? p_bones[i] : 0;
		r_weights[i] = used ? p_weights[i] / total : 0.0f;
	}
	if (p_count <= 8 || p_poses.is_empty()) {
		return;
	}

	// How far each influence alone moves the vertex in each pose.
	const int rows = p_poses.size() * 3;
	LocalVector<double> moves;
	moves.resize(rows * p_count);
	LocalVector<double> target;
	target.resize(rows);
	for (double &value : target) {
		value = 0.0;
	}
	for (int k = 0; k < p_poses.size(); k++) {
		const Transform3D *pose = p_poses[k].ptr();
		for (int i = 0; i < p_count; i++) {
			const Vector3 move = pose[p_bones[i]].xform(p_position) - p_position;
			for (int axis = 0; axis < 3; axis++) {
				moves[(k * 3 + axis) * p_count + i] = move[axis];
				target[k * 3 + axis] += move[axis] * p_weights[i];
			}
		}
	}

	LocalVector<int> kept;
	for (int i = 0; i < 8; i++) {
		kept.push_back(i);
	}
	while (!kept.is_empty()) {
		// Least squares with the weights summing to one (a Lagrange multiplier), pulled slightly towards the starting
		// weights so that bones no pose tells apart keep theirs.
		const int n = kept.size();
		const int size = n + 1;
		double matrix[9 * 10] = {};
		double trace = 0.0;
		for (int a = 0; a < n; a++) {
			for (int b = 0; b < n; b++) {
				double sum = 0.0;
				for (int row = 0; row < rows; row++) {
					sum += moves[row * p_count + kept[a]] * moves[row * p_count + kept[b]];
				}
				matrix[a * (size + 1) + b] = sum;
			}
			double right = 0.0;
			for (int row = 0; row < rows; row++) {
				right += moves[row * p_count + kept[a]] * target[row];
			}
			matrix[a * (size + 1) + size] = right;
			trace += matrix[a * (size + 1) + a];
		}
		const double pull = trace * 1e-6 / n + 1e-12;
		for (int a = 0; a < n; a++) {
			matrix[a * (size + 1) + a] += pull;
			matrix[a * (size + 1) + size] += pull * r_weights[kept[a]];
			matrix[a * (size + 1) + n] = 1.0;
			matrix[n * (size + 1) + a] = 1.0;
		}
		matrix[n * (size + 1) + size] = 1.0;
		if (!_solve(matrix, size)) {
			return;
		}
		int lowest = 0;
		for (int a = 1; a < n; a++) {
			if (matrix[a * (size + 1) + size] < matrix[lowest * (size + 1) + size]) {
				lowest = a;
			}
		}
		if (matrix[lowest * (size + 1) + size] >= -1e-6) {
			float sum = 0.0f;
			for (int i = 0; i < 8; i++) {
				const bool used = i < n;
				r_bones[i] = used ? p_bones[kept[i]] : 0;
				r_weights[i] = used ? MAX((float)matrix[i * (size + 1) + size], 0.0f) : 0.0f;
				sum += r_weights[i];
			}
			for (int i = 0; i < 8; i++) {
				r_weights[i] /= sum;
			}
			return;
		}
		// A negative weight: fit again without that bone.
		kept.remove_at(lowest);
	}
}

void metahuman_quantize_weights(float *r_weights) {
	int stored[8];
	float remainder[8];
	int missing = 65535;
	for (int i = 0; i < 8; i++) {
		const float scaled = r_weights[i] * 65535.0f;
		stored[i] = (int)scaled;
		remainder[i] = scaled - stored[i];
		missing -= stored[i];
	}
	if (missing == 65535) {
		return; // No weights at all.
	}
	// Largest remainders first.
	for (; missing > 0; missing--) {
		int largest = 0;
		for (int i = 1; i < 8; i++) {
			if (remainder[i] > remainder[largest]) {
				largest = i;
			}
		}
		stored[largest]++;
		remainder[largest] = -1.0f;
	}
	for (int i = 0; i < 8; i++) {
		// Half a step up, so that rounding down gives the integer back.
		r_weights[i] = stored[i] > 0 ? (stored[i] + 0.5f) / 65535.0f : 0.0f;
	}
}
