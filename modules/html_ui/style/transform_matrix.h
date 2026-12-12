/**************************************************************************/
/*  transform_matrix.h                                                    */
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

#include "computed_style.h"

#include "core/math/rect2.h"
#include "core/math/transform_2d.h"

// 4x4 matrices for CSS Transforms 2: building an element's matrix from its computed style, the perspective its children are seen
// through, decomposing and mixing two matrices (the fallback of transform interpolation), and the plane maths hit testing and the
// painter need. Doubles throughout; the display list keeps floats.

namespace HtmlUI {

// Column-major, as matrix3d() writes it: m[column * 4 + row]. A point is a column vector (x, y, z, 1).
struct Matrix4 {
	double m[16];

	Matrix4() {
		for (int i = 0; i < 16; i++) {
			m[i] = (i % 5 == 0) ? 1.0 : 0.0;
		}
	}
	static Matrix4 from_floats(const float *p_16);
	void to_floats(float *r_16) const;

	static Matrix4 translation(double p_x, double p_y, double p_z);
	static Matrix4 scaling(double p_x, double p_y, double p_z);
	// A rotation of p_degrees about the axis (any length; a zero axis gives identity), counter-clockwise looking down the axis as CSS does.
	static Matrix4 rotation(double p_x, double p_y, double p_z, double p_degrees);
	static Matrix4 skew(double p_x_degrees, double p_y_degrees);
	static Matrix4 perspective(double p_distance); // none (identity) for a distance of 0 or less

	double &at(int p_column, int p_row) { return m[p_column * 4 + p_row]; }
	double at(int p_column, int p_row) const { return m[p_column * 4 + p_row]; }

	Matrix4 operator*(const Matrix4 &p_other) const;
	bool inverse(Matrix4 &r_inverse) const;
	bool is_identity() const;
	// The plane z = 0 is mapped affinely (w is 1 whatever x and y are): what to_transform_2d() gives is where it goes.
	bool is_affine_2d() const;
	Transform2D to_transform_2d() const; // the 2D affine part; only meaningful when is_affine_2d()
	static Matrix4 from_transform_2d(const Transform2D &p_t);

	// The homography of the plane z = 0: (x, y, 1) -> (X, Y, W), rows then columns of the 3x3, from the columns 0, 1 and 3 and the
	// rows 0, 1 and 3.
	void plane_homography(double r_h[9]) const;
	// Projects a point of the plane z = 0. False when it lands behind the viewer (w <= 0).
	bool project_plane_point(const Vector2 &p_point, Vector2 &r_out, double *r_depth = nullptr) const;
	// The point of the plane z = 0 that lands on p_screen, and whether it is in front of the viewer. False for a plane seen edge on.
	bool unproject_to_plane(const Vector2 &p_screen, Vector2 &r_plane) const;
};

// The matrix of a list of functions for a border box of this size (a percentage translation resolves against it).
Matrix4 css_transform_list_matrix(const Vector<TransformFunction> &p_list, const Vector2 &p_box_size);
Matrix4 css_transform_function_matrix(const TransformFunction &p_function, const Vector2 &p_box_size);

// The element's own matrix in the coordinates its border box is laid out in: translate(origin) * translate * rotate * scale *
// transform * translate(-origin). Identity for an element with none of them.
struct MotionBoxes;
// p_motion: the boxes of the element's containing block, which offset-path needs (without them the element is its own).
Matrix4 css_element_matrix(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes *p_motion = nullptr);

// The matrix a parent with `perspective` gives its children, in the coordinates of its border box (the perspective origin moved to
// the origin and back). p_scroll is where the parent's own scrolled content sits relative to its box.
Matrix4 css_perspective_matrix(const ComputedStyle &p_parent, const Rect2 &p_parent_border_rect, const Vector2 &p_scroll = Vector2());

// Two matrices mixed by decomposition (CSS Transforms 2, "Interpolation of matrices"): translation, scale and skew linearly,
// the rotation by quaternion slerp, the perspective linearly. False when either does not decompose.
bool css_interpolate_matrices(const Matrix4 &p_from, const Matrix4 &p_to, double p_t, Matrix4 &r_out);

// The same quaternion maths for one rotation: the axis and angle halfway (degrees) between two.
void css_slerp_rotation(const double p_from_axis[3], double p_from_degrees, const double p_to_axis[3], double p_to_degrees, double p_t, double r_axis[3], double &r_degrees);

} // namespace HtmlUI
