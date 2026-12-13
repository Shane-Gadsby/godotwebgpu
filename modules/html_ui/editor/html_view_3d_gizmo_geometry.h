/**************************************************************************/
/*  html_view_3d_gizmo_geometry.h                                         */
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

#include "core/math/aabb.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// The editor gizmo of an HtmlView3D panel, as pure geometry (no editor classes, so it is unit tested): the outline of the surface, the
// arrow of the side pointers can hit, the reach of the pointer, the handles that change the size and the reach, and what a ray
// dragging a handle makes of them. Everything is in the panel's local space, like the node's own geometry (view/html_view_3d.cpp).

namespace HtmlUI {
namespace PanelGizmo {

// HtmlView3D::Shape.
enum Shape {
	SHAPE_QUAD,
	SHAPE_CURVED,
	SHAPE_CUSTOM,
};

struct PanelShape {
	Shape shape = SHAPE_QUAD;
	Vector2 size = Vector2(1.6f, 0.9f);
	float curve_angle = 60.0f; // degrees
	float max_pointer_distance = 0.0f; // 0 is unlimited
	bool double_sided = false;
	AABB custom_bounds; // SHAPE_CUSTOM: the mesh's box
};

enum Handle {
	HANDLE_WIDTH, // the middle of the right edge
	HANDLE_HEIGHT, // the middle of the top edge
	HANDLE_CORNER, // the top right corner: both, keeping the shape (a quad only)
	HANDLE_REACH, // along the front, where max_pointer_distance ends
};

// Where the handle for "no limit" (max_pointer_distance 0) sits, in metres in front of the surface.
constexpr float UNLIMITED_REACH_MARKER = 1.5f;
// Dragging the reach below this puts it back to 0, unlimited.
constexpr float REACH_UNLIMITED_BELOW = 0.05f;
constexpr float MIN_SIZE = 0.01f;

// Line segments (pairs of points): the edge of the surface (a rectangle, an arc with its two sides, the custom mesh's box).
Vector<Vector3> outline(const PanelShape &p_panel, int p_arc_segments = 24);
// The arrow along the front (the side a pointer can hit), and a second one behind when the panel is double sided.
Vector<Vector3> front_arrows(const PanelShape &p_panel);
// The reach: a line along the front with a tick every metre, up to max_pointer_distance (nothing when it is unlimited).
Vector<Vector3> reach_lines(const PanelShape &p_panel);
// The handles available for the panel's shape, in space, with their ids (Handle).
Vector<Vector3> handle_positions(const PanelShape &p_panel, Vector<int> &r_ids);
Vector3 handle_position(const PanelShape &p_panel, int p_handle);

// A size handle dragged by the ray (a segment in local space): the new size, never below MIN_SIZE. Curved panels keep their angle;
// the width is the arc length, so the chord the handle sits on gives the radius. p_snap > 0 rounds the size to its multiples.
Vector2 size_from_ray(const PanelShape &p_panel, int p_handle, const Vector3 &p_ray_from, const Vector3 &p_ray_to, float p_snap = 0.0f);
// The reach handle dragged by the ray: metres, or 0 for unlimited when it is brought to the surface.
float reach_from_ray(const Vector3 &p_ray_from, const Vector3 &p_ray_to, float p_snap = 0.0f);

String handle_name(int p_handle);

} // namespace PanelGizmo
} // namespace HtmlUI
