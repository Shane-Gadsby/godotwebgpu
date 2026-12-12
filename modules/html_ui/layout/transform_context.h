/**************************************************************************/
/*  transform_context.h                                                    */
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

#include "../style/motion_path.h"
#include "../style/transform_matrix.h"
#include "layout_tree.h"

// CSS Transforms 2: 3D rendering contexts. The builder (paint) and hit testing both need to know which boxes are planes of one
// context, with what matrix and in what depth order, so the rules live here once.
//
// An element with the used value `transform-style: preserve-3d` (ComputedStyle::used_preserve_3d()) lets its children keep their own
// planes: a child that has a transform (any of the four properties), a perspective or preserve-3d of its own, or backface-visibility:
// hidden, is a participant, and is drawn as a plane of its own with the matrix of everything above it. The children of a participant
// that is not itself preserve-3d are flattened into it. The element where a chain of preserve-3d starts is the context root.
// Planes are ordered by the depth of their centres (back to front), which is what Chrome's compositor does apart from splitting
// planes that cross: two planes that intersect are not cut along the line.

namespace HtmlUI {

struct TransformPlane {
	BoxId box = INVALID_BOX;
	// Layout coordinates of the box's own frame to the coordinates of the context root's parent (perspective of the parent and
	// every transform of the chain included).
	Matrix4 matrix;
	double depth = 0.0; // z / w of the centre: larger is nearer the viewer
	bool in_front = true; // the centre is in front of the viewer (w > 0)
	int seq = 0; // the order the planes were found in: the tie-break
};

// The box's parent, skipping anonymous boxes.
BoxId transform_logical_parent(const LayoutTree &p_tree, BoxId p_box);

// The containing block's boxes for offset-path (an absolute or fixed box's containing block, else its parent).
MotionBoxes transform_motion_boxes(const LayoutTree &p_tree, BoxId p_box);

// A box that joins the 3D rendering context of its parent (the parent has the used value preserve-3d).
bool transform_is_participant(const LayoutTree &p_tree, BoxId p_box);

// A box with the used value preserve-3d that is not itself a participant.
bool transform_is_context_root(const LayoutTree &p_tree, BoxId p_box);

// Perspective of the parent times the box's own matrix, in the layout coordinates its parent's content is drawn in. Identity for a
// box with neither. `r_any` says whether it is anything.
Matrix4 transform_box_matrix(const LayoutTree &p_tree, BoxId p_box, bool *r_any = nullptr);

// The perspective of the logical parent (with its scrolled content accounted for) alone.
Matrix4 transform_parent_perspective(const LayoutTree &p_tree, BoxId p_box);

// The planes of the 3D rendering context rooted at p_root (the root's own first), back to front.
void transform_collect_planes(const LayoutTree &p_tree, BoxId p_root, LocalVector<TransformPlane> &r_planes);

// Whether the plane's front is turned away from the viewer: the mirror image (negative determinant of the plane's homography).
bool transform_plane_is_backface(const Matrix4 &p_matrix);

} // namespace HtmlUI
