/**************************************************************************/
/*  projection_layer.h                                                    */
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

#include "../style/transform_matrix.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// A projected layer (CSS Transforms 2: an element that a 3D transform or a perspective takes out of its plane) is its picture, drawn
// into an offscreen viewport, put on the screen as the quad the plane's matrix makes of the picture's rect. The engine's canvas has
// only 2D transforms, so the quad is a polygon in screen space (perspective division done here, on its four corners, clipped to the
// part in front of the viewer) and the picture is mapped onto it per pixel by the inverse of the plane's homography in the fragment
// shader, which is exact where a textured triangle fan would be affine inside each triangle.

namespace HtmlUI {

struct ProjectedQuad {
	bool visible = false; // false: nothing of the plane is in front of the viewer, or it is seen edge on
	Vector<Vector2> points; // the polygon, in the coordinates the matrix maps to, grown by a pixel for the shader's anti-aliasing
	double inverse[9] = {}; // the plane's homography inverted: (screen x, y, 1) to (x, y, 1) times a scale
};

// p_piece: instead of the rectangle, a convex polygon of the plane's own coordinates (x, y) whose z says whether the edge from that vertex
// to the next is an edge of the plane (1: the shader fades it, so the quad grows a pixel there) or a cut made by splitting the plane
// where another crosses it (0: a hard edge, the two pieces tile).
ProjectedQuad html_ui_project_quad(const Matrix4 &p_matrix, const Rect2 &p_rect, const Vector<Vector3> *p_piece = nullptr);

// p_blend: the shader also blends the picture over the copy of the target behind it, with the blend function of a mix-blend-mode.
String html_ui_projection_shader_code(bool p_blend = false);

} // namespace HtmlUI
