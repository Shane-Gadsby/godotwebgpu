/**************************************************************************/
/*  transform_matrix.cpp                                                  */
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

#include "transform_matrix.h"

#include "motion_path.h"

#include "core/math/math_funcs.h"

namespace HtmlUI {

// ---- Matrix4 ----

Matrix4 Matrix4::from_floats(const float *p_16) {
	Matrix4 r;
	for (int i = 0; i < 16; i++) {
		r.m[i] = p_16[i];
	}
	return r;
}

void Matrix4::to_floats(float *r_16) const {
	for (int i = 0; i < 16; i++) {
		r_16[i] = (float)m[i];
	}
}

Matrix4 Matrix4::translation(double p_x, double p_y, double p_z) {
	Matrix4 r;
	r.m[12] = p_x;
	r.m[13] = p_y;
	r.m[14] = p_z;
	return r;
}

Matrix4 Matrix4::scaling(double p_x, double p_y, double p_z) {
	Matrix4 r;
	r.m[0] = p_x;
	r.m[5] = p_y;
	r.m[10] = p_z;
	return r;
}

Matrix4 Matrix4::rotation(double p_x, double p_y, double p_z, double p_degrees) {
	Matrix4 r;
	const double len = Math::sqrt(p_x * p_x + p_y * p_y + p_z * p_z);
	if (len < 1e-12) {
		return r;
	}
	const double x = p_x / len, y = p_y / len, z = p_z / len;
	const double half = Math::deg_to_rad(p_degrees) * 0.5;
	const double sc = Math::sin(half) * Math::cos(half);
	const double sq = Math::sin(half) * Math::sin(half);
	// CSS Transforms 2, rotate3d(): column-major, so m[column * 4 + row].
	r.m[0] = 1 - 2 * (y * y + z * z) * sq;
	r.m[1] = 2 * (x * y * sq + z * sc);
	r.m[2] = 2 * (x * z * sq - y * sc);
	r.m[4] = 2 * (x * y * sq - z * sc);
	r.m[5] = 1 - 2 * (x * x + z * z) * sq;
	r.m[6] = 2 * (y * z * sq + x * sc);
	r.m[8] = 2 * (x * z * sq + y * sc);
	r.m[9] = 2 * (y * z * sq - x * sc);
	r.m[10] = 1 - 2 * (x * x + y * y) * sq;
	return r;
}

Matrix4 Matrix4::skew(double p_x_degrees, double p_y_degrees) {
	Matrix4 r;
	r.m[4] = Math::tan(Math::deg_to_rad(p_x_degrees)); // column 1, row 0
	r.m[1] = Math::tan(Math::deg_to_rad(p_y_degrees)); // column 0, row 1
	return r;
}

Matrix4 Matrix4::perspective(double p_distance) {
	Matrix4 r;
	if (p_distance > 0.0) {
		r.m[11] = -1.0 / p_distance; // column 2, row 3
	}
	return r;
}

Matrix4 Matrix4::operator*(const Matrix4 &p_o) const {
	Matrix4 r;
	for (int c = 0; c < 4; c++) {
		for (int row = 0; row < 4; row++) {
			double s = 0;
			for (int k = 0; k < 4; k++) {
				s += m[k * 4 + row] * p_o.m[c * 4 + k];
			}
			r.m[c * 4 + row] = s;
		}
	}
	return r;
}

bool Matrix4::inverse(Matrix4 &r_inverse) const {
	// Gauss-Jordan with partial pivoting on [M | I].
	double a[4][8];
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			a[r][c] = m[c * 4 + r];
			a[r][c + 4] = (r == c) ? 1.0 : 0.0;
		}
	}
	for (int col = 0; col < 4; col++) {
		int pivot = col;
		for (int r = col + 1; r < 4; r++) {
			if (Math::abs(a[r][col]) > Math::abs(a[pivot][col])) {
				pivot = r;
			}
		}
		if (Math::abs(a[pivot][col]) < 1e-14) {
			return false;
		}
		if (pivot != col) {
			for (int c = 0; c < 8; c++) {
				SWAP(a[pivot][c], a[col][c]);
			}
		}
		const double inv = 1.0 / a[col][col];
		for (int c = 0; c < 8; c++) {
			a[col][c] *= inv;
		}
		for (int r = 0; r < 4; r++) {
			if (r == col) {
				continue;
			}
			const double f = a[r][col];
			if (f == 0.0) {
				continue;
			}
			for (int c = 0; c < 8; c++) {
				a[r][c] -= f * a[col][c];
			}
		}
	}
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			r_inverse.m[c * 4 + r] = a[r][c + 4];
		}
	}
	return true;
}

bool Matrix4::is_identity() const {
	for (int i = 0; i < 16; i++) {
		if (m[i] != ((i % 5 == 0) ? 1.0 : 0.0)) {
			return false;
		}
	}
	return true;
}

bool Matrix4::is_affine_2d() const {
	const double e = 1e-9;
	// What the plane z = 0 is mapped to is affine: w does not depend on x or y (m[3], m[7]) and is 1 (m[15]). What happens to points
	// off the plane (m[8], m[9], m[11]) is not asked: the content of an element is flat, and what has depth is a plane of its own.
	return Math::abs(m[3]) < e && Math::abs(m[7]) < e && Math::abs(m[15] - 1.0) < e;
}

Transform2D Matrix4::to_transform_2d() const {
	return Transform2D((real_t)m[0], (real_t)m[1], (real_t)m[4], (real_t)m[5], (real_t)m[12], (real_t)m[13]);
}

Matrix4 Matrix4::from_transform_2d(const Transform2D &p_t) {
	Matrix4 r;
	r.m[0] = p_t.columns[0].x;
	r.m[1] = p_t.columns[0].y;
	r.m[4] = p_t.columns[1].x;
	r.m[5] = p_t.columns[1].y;
	r.m[12] = p_t.columns[2].x;
	r.m[13] = p_t.columns[2].y;
	return r;
}

void Matrix4::plane_homography(double r_h[9]) const {
	// Rows of (X, Y, W) from (x, y, 1): the matrix rows 0, 1 and 3 over the columns 0, 1 and 3.
	const int rows[3] = { 0, 1, 3 };
	const int cols[3] = { 0, 1, 3 };
	for (int r = 0; r < 3; r++) {
		for (int c = 0; c < 3; c++) {
			r_h[r * 3 + c] = m[cols[c] * 4 + rows[r]];
		}
	}
}

bool Matrix4::project_plane_point(const Vector2 &p_point, Vector2 &r_out, double *r_depth) const {
	const double x = p_point.x, y = p_point.y;
	const double w = m[3] * x + m[7] * y + m[15];
	if (w <= 1e-9) {
		return false;
	}
	r_out = Vector2((real_t)((m[0] * x + m[4] * y + m[12]) / w), (real_t)((m[1] * x + m[5] * y + m[13]) / w));
	if (r_depth) {
		*r_depth = (m[2] * x + m[6] * y + m[14]) / w;
	}
	return true;
}

bool Matrix4::unproject_to_plane(const Vector2 &p_screen, Vector2 &r_plane) const {
	double h[9] = {};
	plane_homography(h);
	// Invert the 3x3 (adjugate over the determinant).
	const double a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7], i = h[8];
	const double det = a * (e * i - f * hh) - b * (d * i - f * g) + c * (d * hh - e * g);
	if (Math::abs(det) < 1e-12) {
		return false;
	}
	const double inv[9] = {
		(e * i - f * hh) / det, (c * hh - b * i) / det, (b * f - c * e) / det,
		(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
		(d * hh - e * g) / det, (b * g - a * hh) / det, (a * e - b * d) / det
	};
	const double sx = p_screen.x, sy = p_screen.y;
	const double x = inv[0] * sx + inv[1] * sy + inv[2];
	const double y = inv[3] * sx + inv[4] * sy + inv[5];
	const double s = inv[6] * sx + inv[7] * sy + inv[8];
	if (Math::abs(s) < 1e-12) {
		return false;
	}
	const double px = x / s, py = y / s;
	// The forward w of that point must be positive: the plane is in front of the viewer there, not mirrored through the eye.
	const double w = m[3] * px + m[7] * py + m[15];
	if (w <= 1e-9) {
		return false;
	}
	r_plane = Vector2((real_t)px, (real_t)py);
	return true;
}

// ---- Building matrices ----

Matrix4 css_transform_function_matrix(const TransformFunction &p_f, const Vector2 &p_box_size) {
	switch (p_f.kind) {
		case TransformFunction::TRANSLATE:
			return Matrix4::translation(p_f.args[0].resolve(p_box_size.x), p_f.args[1].resolve(p_box_size.y), p_f.z);
		case TransformFunction::SCALE:
			return Matrix4::scaling(p_f.args[0].px, p_f.args[1].px, p_f.z);
		case TransformFunction::ROTATE:
			return Matrix4::rotation(0, 0, 1, p_f.args[0].px);
		case TransformFunction::ROTATE3D:
			return Matrix4::rotation(p_f.axis[0], p_f.axis[1], p_f.axis[2], p_f.args[0].px);
		case TransformFunction::SKEW:
			return Matrix4::skew(p_f.args[0].px, p_f.args[1].px);
		case TransformFunction::PERSPECTIVE:
			return Matrix4::perspective(p_f.args[0].px);
		case TransformFunction::MATRIX:
		case TransformFunction::MATRIX3D:
			return Matrix4::from_floats(p_f.matrix);
		case TransformFunction::BLEND: {
			const TransformBlend *b = static_cast<const TransformBlend *>(p_f.blend.ptr());
			if (!b) {
				return Matrix4();
			}
			Matrix4 out;
			if (!css_interpolate_matrices(css_transform_list_matrix(b->from, p_box_size), css_transform_list_matrix(b->to, p_box_size), b->t, out)) {
				return b->t < 0.5 ? css_transform_list_matrix(b->from, p_box_size) : css_transform_list_matrix(b->to, p_box_size);
			}
			return out;
		}
	}
	return Matrix4();
}

Matrix4 css_transform_list_matrix(const Vector<TransformFunction> &p_list, const Vector2 &p_box_size) {
	Matrix4 r;
	for (const TransformFunction &f : p_list) {
		r = r * css_transform_function_matrix(f, p_box_size);
	}
	return r;
}

Matrix4 css_element_matrix(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes *p_motion) {
	if (!p_style.has_transform()) {
		return Matrix4();
	}
	const Vector2 size = p_border_rect.size;
	Matrix4 m;
	if (p_style.transform3d().translate_property.set) {
		const TranslateProperty &t = p_style.transform3d().translate_property;
		m = m * Matrix4::translation(t.x.resolve(size.x), t.y.resolve(size.y), t.z);
	}
	if (p_style.transform3d().rotate_property.set) {
		const RotateProperty &r = p_style.transform3d().rotate_property;
		m = m * Matrix4::rotation(r.axis[0], r.axis[1], r.axis[2], r.angle);
	}
	if (p_style.transform3d().scale_property.set) {
		const ScaleProperty &s = p_style.transform3d().scale_property;
		m = m * Matrix4::scaling(s.s[0], s.s[1], s.s[2]);
	}
	if (p_style.has_motion_path()) {
		// translate rotate scale offset transform: the motion along offset-path goes between the individual properties and `transform`.
		Matrix4 motion;
		if (css_motion_matrix(p_style, p_border_rect, p_motion ? *p_motion : MotionBoxes(), motion)) {
			m = m * motion;
		}
	}
	m = m * css_transform_list_matrix(p_style.transform, size);
	const double ox = p_border_rect.position.x + p_style.transform3d().transform_origin[0].resolve(size.x);
	const double oy = p_border_rect.position.y + p_style.transform3d().transform_origin[1].resolve(size.y);
	const double oz = p_style.transform3d().transform_origin_z;
	return Matrix4::translation(ox, oy, oz) * m * Matrix4::translation(-ox, -oy, -oz);
}

Matrix4 css_perspective_matrix(const ComputedStyle &p_parent, const Rect2 &p_parent_border_rect, const Vector2 &p_scroll) {
	if (p_parent.transform3d().perspective <= 0.0f) {
		return Matrix4();
	}
	const Vector2 size = p_parent_border_rect.size;
	const double ox = p_parent_border_rect.position.x + p_scroll.x + p_parent.transform3d().perspective_origin[0].resolve(size.x);
	const double oy = p_parent_border_rect.position.y + p_scroll.y + p_parent.transform3d().perspective_origin[1].resolve(size.y);
	return Matrix4::translation(ox, oy, 0) * Matrix4::perspective(p_parent.transform3d().perspective) * Matrix4::translation(-ox, -oy, 0);
}

// ---- Decomposition ----

namespace {

struct Decomposed {
	double translate[3] = {};
	double scale[3] = { 1, 1, 1 };
	double skew[3] = {}; // xy, xz, yz
	double perspective[4] = { 0, 0, 0, 1 };
	double q[4] = { 0, 0, 0, 1 }; // x, y, z, w
};

double dot3(const double *a, const double *b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void cross3(const double *a, const double *b, double *r) {
	r[0] = a[1] * b[2] - a[2] * b[1];
	r[1] = a[2] * b[0] - a[0] * b[2];
	r[2] = a[0] * b[1] - a[1] * b[0];
}

void normalize3(double *a) {
	const double l = Math::sqrt(dot3(a, a));
	if (l > 0.0) {
		a[0] /= l;
		a[1] /= l;
		a[2] /= l;
	}
}

void combine3(const double *a, const double *b, double sa, double sb, double *r) {
	for (int i = 0; i < 3; i++) {
		r[i] = a[i] * sa + b[i] * sb;
	}
}

// CSS Transforms 2, "Decomposing a 3D matrix" (the unmatrix algorithm).
bool decompose(const Matrix4 &p_in, Decomposed &r_out) {
	Matrix4 mat = p_in;
	if (mat.at(3, 3) == 0.0) {
		return false;
	}
	for (int i = 0; i < 16; i++) {
		mat.m[i] /= p_in.at(3, 3);
	}
	Matrix4 pm = mat;
	pm.at(0, 3) = 0;
	pm.at(1, 3) = 0;
	pm.at(2, 3) = 0;
	pm.at(3, 3) = 1;
	Matrix4 pm_inv;
	if (!pm.inverse(pm_inv)) {
		return false;
	}
	if (mat.at(0, 3) != 0.0 || mat.at(1, 3) != 0.0 || mat.at(2, 3) != 0.0) {
		// perspective = rhs * inverse(transpose(pm)): the transpose's inverse is the inverse's transpose.
		const double rhs[4] = { mat.at(0, 3), mat.at(1, 3), mat.at(2, 3), mat.at(3, 3) };
		for (int c = 0; c < 4; c++) {
			double s = 0;
			for (int r = 0; r < 4; r++) {
				// The row vector rhs times the inverse: rhs[r] * (row r, column c of it).
				s += pm_inv.at(c, r) * rhs[r];
			}
			r_out.perspective[c] = s;
		}
		mat.at(0, 3) = 0;
		mat.at(1, 3) = 0;
		mat.at(2, 3) = 0;
		mat.at(3, 3) = 1;
	} else {
		r_out.perspective[0] = r_out.perspective[1] = r_out.perspective[2] = 0;
		r_out.perspective[3] = 1;
	}
	for (int i = 0; i < 3; i++) {
		r_out.translate[i] = mat.at(3, i);
		mat.at(3, i) = 0;
	}
	double row[3][3];
	for (int c = 0; c < 3; c++) {
		for (int r = 0; r < 3; r++) {
			row[c][r] = mat.at(c, r);
		}
	}
	r_out.scale[0] = Math::sqrt(dot3(row[0], row[0]));
	normalize3(row[0]);
	r_out.skew[0] = dot3(row[0], row[1]);
	combine3(row[1], row[0], 1.0, -r_out.skew[0], row[1]);
	r_out.scale[1] = Math::sqrt(dot3(row[1], row[1]));
	normalize3(row[1]);
	r_out.skew[0] /= r_out.scale[1] != 0.0 ? r_out.scale[1] : 1.0;
	r_out.skew[1] = dot3(row[0], row[2]);
	combine3(row[2], row[0], 1.0, -r_out.skew[1], row[2]);
	r_out.skew[2] = dot3(row[1], row[2]);
	combine3(row[2], row[1], 1.0, -r_out.skew[2], row[2]);
	r_out.scale[2] = Math::sqrt(dot3(row[2], row[2]));
	normalize3(row[2]);
	const double s2 = r_out.scale[2] != 0.0 ? r_out.scale[2] : 1.0;
	r_out.skew[1] /= s2;
	r_out.skew[2] /= s2;
	double pdum[3] = {};
	cross3(row[1], row[2], pdum);
	if (dot3(row[0], pdum) < 0.0) {
		for (int i = 0; i < 3; i++) {
			r_out.scale[i] = -r_out.scale[i];
			for (int k = 0; k < 3; k++) {
				row[i][k] = -row[i][k];
			}
		}
	}
	// Quaternion from the rotation whose columns are row[0..2] (row[c][r] is column c, row r).
	const double r00 = row[0][0], r10 = row[0][1], r20 = row[0][2];
	const double r01 = row[1][0], r11 = row[1][1], r21 = row[1][2];
	const double r02 = row[2][0], r12 = row[2][1], r22 = row[2][2];
	const double tr = r00 + r11 + r22;
	double x, y, z, w;
	if (tr > 0.0) {
		const double s = Math::sqrt(tr + 1.0) * 2.0;
		w = 0.25 * s;
		x = (r21 - r12) / s;
		y = (r02 - r20) / s;
		z = (r10 - r01) / s;
	} else if (r00 > r11 && r00 > r22) {
		const double s = Math::sqrt(1.0 + r00 - r11 - r22) * 2.0;
		w = (r21 - r12) / s;
		x = 0.25 * s;
		y = (r01 + r10) / s;
		z = (r02 + r20) / s;
	} else if (r11 > r22) {
		const double s = Math::sqrt(1.0 + r11 - r00 - r22) * 2.0;
		w = (r02 - r20) / s;
		x = (r01 + r10) / s;
		y = 0.25 * s;
		z = (r12 + r21) / s;
	} else {
		const double s = Math::sqrt(1.0 + r22 - r00 - r11) * 2.0;
		w = (r10 - r01) / s;
		x = (r02 + r20) / s;
		y = (r12 + r21) / s;
		z = 0.25 * s;
	}
	r_out.q[0] = x;
	r_out.q[1] = y;
	r_out.q[2] = z;
	r_out.q[3] = w;
	return true;
}

Matrix4 recompose(const Decomposed &p_d) {
	Matrix4 mat;
	for (int i = 0; i < 4; i++) {
		mat.at(i, 3) = p_d.perspective[i];
	}
	mat = mat * Matrix4::translation(p_d.translate[0], p_d.translate[1], p_d.translate[2]);
	// Rotation from the quaternion (columns are the rotated axes).
	const double x = p_d.q[0], y = p_d.q[1], z = p_d.q[2], w = p_d.q[3];
	Matrix4 rot;
	rot.at(0, 0) = 1 - 2 * (y * y + z * z);
	rot.at(0, 1) = 2 * (x * y + z * w);
	rot.at(0, 2) = 2 * (x * z - y * w);
	rot.at(1, 0) = 2 * (x * y - z * w);
	rot.at(1, 1) = 1 - 2 * (x * x + z * z);
	rot.at(1, 2) = 2 * (y * z + x * w);
	rot.at(2, 0) = 2 * (x * z + y * w);
	rot.at(2, 1) = 2 * (y * z - x * w);
	rot.at(2, 2) = 1 - 2 * (x * x + y * y);
	mat = mat * rot;
	if (p_d.skew[2] != 0.0) {
		Matrix4 t;
		t.at(2, 1) = p_d.skew[2];
		mat = mat * t;
	}
	if (p_d.skew[1] != 0.0) {
		Matrix4 t;
		t.at(2, 0) = p_d.skew[1];
		mat = mat * t;
	}
	if (p_d.skew[0] != 0.0) {
		Matrix4 t;
		t.at(1, 0) = p_d.skew[0];
		mat = mat * t;
	}
	return mat * Matrix4::scaling(p_d.scale[0], p_d.scale[1], p_d.scale[2]);
}

void slerp(const double *a, const double *b, double t, double *r) {
	double cos_half = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	double bb[4] = { b[0], b[1], b[2], b[3] };
	if (cos_half < 0.0) {
		cos_half = -cos_half;
		for (int i = 0; i < 4; i++) {
			bb[i] = -bb[i];
		}
	}
	if (cos_half > 0.9995) {
		double l = 0;
		for (int i = 0; i < 4; i++) {
			r[i] = a[i] + (bb[i] - a[i]) * t;
			l += r[i] * r[i];
		}
		l = Math::sqrt(l);
		for (int i = 0; i < 4; i++) {
			r[i] /= l;
		}
		return;
	}
	const double half = Math::acos(CLAMP(cos_half, -1.0, 1.0));
	const double sh = Math::sin(half);
	const double wa = Math::sin((1.0 - t) * half) / sh;
	const double wb = Math::sin(t * half) / sh;
	for (int i = 0; i < 4; i++) {
		r[i] = a[i] * wa + bb[i] * wb;
	}
}

} // namespace

bool css_interpolate_matrices(const Matrix4 &p_from, const Matrix4 &p_to, double p_t, Matrix4 &r_out) {
	Decomposed a, b;
	if (!decompose(p_from, a) || !decompose(p_to, b)) {
		return false;
	}
	Decomposed d;
	for (int i = 0; i < 3; i++) {
		d.translate[i] = a.translate[i] + (b.translate[i] - a.translate[i]) * p_t;
		d.scale[i] = a.scale[i] + (b.scale[i] - a.scale[i]) * p_t;
		d.skew[i] = a.skew[i] + (b.skew[i] - a.skew[i]) * p_t;
	}
	for (int i = 0; i < 4; i++) {
		d.perspective[i] = a.perspective[i] + (b.perspective[i] - a.perspective[i]) * p_t;
	}
	slerp(a.q, b.q, p_t, d.q);
	r_out = recompose(d);
	return true;
}

void css_slerp_rotation(const double p_from_axis[3], double p_from_degrees, const double p_to_axis[3], double p_to_degrees, double p_t, double r_axis[3], double &r_degrees) {
	auto quat = [](const double *axis, double deg, double *q) {
		double a[3] = { axis[0], axis[1], axis[2] };
		normalize3(a);
		const double h = Math::deg_to_rad(deg) * 0.5;
		const double s = Math::sin(h);
		q[0] = a[0] * s;
		q[1] = a[1] * s;
		q[2] = a[2] * s;
		q[3] = Math::cos(h);
	};
	double qa[4], qb[4], q[4];
	quat(p_from_axis, p_from_degrees, qa);
	quat(p_to_axis, p_to_degrees, qb);
	slerp(qa, qb, p_t, q);
	const double s = Math::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
	if (s < 1e-12) {
		r_axis[0] = 0;
		r_axis[1] = 0;
		r_axis[2] = 1;
		r_degrees = 0;
		return;
	}
	r_axis[0] = q[0] / s;
	r_axis[1] = q[1] / s;
	r_axis[2] = q[2] / s;
	r_degrees = Math::rad_to_deg(2.0 * Math::atan2(s, q[3]));
}

} // namespace HtmlUI
