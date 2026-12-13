/**************************************************************************/
/*  html_view_3d_gizmo_geometry.cpp                                       */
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


#include "html_view_3d_gizmo_geometry.h"

#include "core/math/geometry_3d.h"
#include "core/math/math_funcs.h"
#include "core/string/ustring.h"

namespace HtmlUI {
namespace PanelGizmo {

static constexpr float MIN_CURVE_DEGREES = 0.5f; // below this a curved panel is flat (view/html_view_3d.cpp)

static bool is_curved(const PanelShape &p_panel) {
	return p_panel.shape == SHAPE_CURVED && Math::abs(p_panel.curve_angle) >= MIN_CURVE_DEGREES;
}

// The point of a curved panel at angle theta (from its middle) and height y: HtmlView3D's cylinder, x = R sin(theta), z = s R (1 - cos(theta)).
static Vector3 arc_point(const PanelShape &p_panel, float p_theta, float p_y) {
	const float a = Math::deg_to_rad(Math::abs(p_panel.curve_angle));
	const float radius = p_panel.size.x / a;
	const float s = p_panel.curve_angle > 0.0f ? 1.0f : -1.0f;
	return Vector3(radius * Math::sin(p_theta), p_y, s * radius * (1.0f - Math::cos(p_theta)));
}

static void add_line(Vector<Vector3> &r_lines, const Vector3 &p_a, const Vector3 &p_b) {
	r_lines.push_back(p_a);
	r_lines.push_back(p_b);
}

Vector<Vector3> outline(const PanelShape &p_panel, int p_arc_segments) {
	Vector<Vector3> lines;
	const float hx = p_panel.size.x * 0.5f, hy = p_panel.size.y * 0.5f;
	if (p_panel.shape == SHAPE_CUSTOM) {
		const AABB b = p_panel.custom_bounds;
		for (int i = 0; i < 12; i++) {
			Vector3 from, to;
			b.get_edge(i, from, to);
			add_line(lines, from, to);
		}
		return lines;
	}
	if (is_curved(p_panel)) {
		const float a = Math::deg_to_rad(Math::abs(p_panel.curve_angle));
		const int n = MAX(p_arc_segments, 2);
		for (int i = 0; i < n; i++) {
			const float t0 = (float(i) / n - 0.5f) * a, t1 = (float(i + 1) / n - 0.5f) * a;
			add_line(lines, arc_point(p_panel, t0, hy), arc_point(p_panel, t1, hy));
			add_line(lines, arc_point(p_panel, t0, -hy), arc_point(p_panel, t1, -hy));
		}
		add_line(lines, arc_point(p_panel, -a * 0.5f, -hy), arc_point(p_panel, -a * 0.5f, hy));
		add_line(lines, arc_point(p_panel, a * 0.5f, -hy), arc_point(p_panel, a * 0.5f, hy));
		return lines;
	}
	const Vector3 c[4] = { Vector3(-hx, -hy, 0), Vector3(hx, -hy, 0), Vector3(hx, hy, 0), Vector3(-hx, hy, 0) };
	for (int i = 0; i < 4; i++) {
		add_line(lines, c[i], c[(i + 1) % 4]);
	}
	return lines;
}

Vector<Vector3> front_arrows(const PanelShape &p_panel) {
	Vector<Vector3> lines;
	const float length = MAX(0.1f, MIN(p_panel.size.x, p_panel.size.y) * 0.3f);
	const float head = length * 0.25f;
	Vector3 base;
	if (p_panel.shape == SHAPE_CUSTOM) {
		base = p_panel.custom_bounds.get_center();
	}
	for (int side = 0; side < (p_panel.double_sided ? 2 : 1); side++) {
		const float s = side == 0 ? 1.0f : -1.0f;
		const Vector3 tip = base + Vector3(0, 0, s * length);
		add_line(lines, base, tip);
		add_line(lines, tip, tip + Vector3(head, 0, -s * head));
		add_line(lines, tip, tip + Vector3(-head, 0, -s * head));
		add_line(lines, tip, tip + Vector3(0, head, -s * head));
		add_line(lines, tip, tip + Vector3(0, -head, -s * head));
	}
	return lines;
}

Vector<Vector3> reach_lines(const PanelShape &p_panel) {
	Vector<Vector3> lines;
	if (!(p_panel.max_pointer_distance > 0.0f)) {
		return lines;
	}
	const float tick = 0.03f;
	add_line(lines, Vector3(), Vector3(0, 0, p_panel.max_pointer_distance));
	for (int m = 1; float(m) < p_panel.max_pointer_distance; m++) {
		add_line(lines, Vector3(-tick, 0, float(m)), Vector3(tick, 0, float(m)));
	}
	add_line(lines, Vector3(-tick * 2.0f, 0, p_panel.max_pointer_distance), Vector3(tick * 2.0f, 0, p_panel.max_pointer_distance));
	return lines;
}

Vector3 handle_position(const PanelShape &p_panel, int p_handle) {
	const float hx = p_panel.size.x * 0.5f, hy = p_panel.size.y * 0.5f;
	switch (p_handle) {
		case HANDLE_WIDTH:
			if (is_curved(p_panel)) {
				return arc_point(p_panel, Math::deg_to_rad(Math::abs(p_panel.curve_angle)) * 0.5f, 0.0f);
			}
			return Vector3(hx, 0, 0);
		case HANDLE_HEIGHT:
			return Vector3(0, hy, 0);
		case HANDLE_CORNER:
			return Vector3(hx, hy, 0);
		case HANDLE_REACH:
			return Vector3(0, 0, p_panel.max_pointer_distance > 0.0f ? p_panel.max_pointer_distance : UNLIMITED_REACH_MARKER);
	}
	return Vector3();
}

Vector<Vector3> handle_positions(const PanelShape &p_panel, Vector<int> &r_ids) {
	Vector<Vector3> positions;
	r_ids.clear();
	if (p_panel.shape != SHAPE_CUSTOM) {
		for (int h : { (int)HANDLE_WIDTH, (int)HANDLE_HEIGHT }) {
			positions.push_back(handle_position(p_panel, h));
			r_ids.push_back(h);
		}
		if (!is_curved(p_panel)) {
			positions.push_back(handle_position(p_panel, HANDLE_CORNER));
			r_ids.push_back(HANDLE_CORNER);
		}
	}
	positions.push_back(handle_position(p_panel, HANDLE_REACH));
	r_ids.push_back(HANDLE_REACH);
	return positions;
}

static float snapped(float p_value, float p_snap) {
	return p_snap > 0.0f ? Math::snapped(p_value, p_snap) : p_value;
}

// The point on the line (through p_origin along p_dir) that is closest to the ray, as a distance along p_dir.
static float along_line(const Vector3 &p_origin, const Vector3 &p_dir, const Vector3 &p_ray_from, const Vector3 &p_ray_to) {
	const Vector3 d = p_dir.normalized();
	Vector3 on_line, on_ray;
	Geometry3D::get_closest_points_between_segments(p_origin - d * 256.0f, p_origin + d * 256.0f, p_ray_from, p_ray_to, on_line, on_ray);
	return (on_line - p_origin).dot(d);
}

Vector2 size_from_ray(const PanelShape &p_panel, int p_handle, const Vector3 &p_ray_from, const Vector3 &p_ray_to, float p_snap) {
	Vector2 size = p_panel.size;
	switch (p_handle) {
		case HANDLE_WIDTH: {
			if (is_curved(p_panel)) {
				// The handle slides along the chord line through the edge; half the chord is R sin(a/2), and the width is R a.
				const float a = Math::deg_to_rad(Math::abs(p_panel.curve_angle));
				const Vector3 edge = handle_position(p_panel, HANDLE_WIDTH);
				const float half_chord = MAX(Math::abs(along_line(Vector3(0, 0, edge.z), Vector3(1, 0, 0), p_ray_from, p_ray_to)), 1e-4f);
				size.x = a * half_chord / Math::sin(a * 0.5f);
			} else {
				size.x = 2.0f * Math::abs(along_line(Vector3(), Vector3(1, 0, 0), p_ray_from, p_ray_to));
			}
		} break;
		case HANDLE_HEIGHT: {
			size.y = 2.0f * Math::abs(along_line(Vector3(), Vector3(0, 1, 0), p_ray_from, p_ray_to));
		} break;
		case HANDLE_CORNER: {
			const Vector2 half = p_panel.size * 0.5f;
			const float diagonal = half.length();
			if (diagonal > 1e-6f) {
				const Vector3 dir(half.x / diagonal, half.y / diagonal, 0.0f);
				const float t = Math::abs(along_line(Vector3(), dir, p_ray_from, p_ray_to));
				size = p_panel.size * (t / diagonal);
			}
		} break;
		default:
			return size;
	}
	size.x = MAX(snapped(size.x, p_snap), MIN_SIZE);
	size.y = MAX(snapped(size.y, p_snap), MIN_SIZE);
	return size;
}

float reach_from_ray(const Vector3 &p_ray_from, const Vector3 &p_ray_to, float p_snap) {
	const float t = snapped(MAX(along_line(Vector3(), Vector3(0, 0, 1), p_ray_from, p_ray_to), 0.0f), p_snap);
	return t < REACH_UNLIMITED_BELOW ? 0.0f : t;
}

String handle_name(int p_handle) {
	switch (p_handle) {
		case HANDLE_WIDTH:
			return "Panel Width";
		case HANDLE_HEIGHT:
			return "Panel Height";
		case HANDLE_CORNER:
			return "Panel Size";
		case HANDLE_REACH:
			return "Pointer Reach (0 is unlimited)";
	}
	return String();
}

} // namespace PanelGizmo
} // namespace HtmlUI
