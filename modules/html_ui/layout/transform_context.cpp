/**************************************************************************/
/*  transform_context.cpp                                                    */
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

#include "transform_context.h"

#include "core/templates/sort_array.h"

namespace HtmlUI {

BoxId transform_logical_parent(const LayoutTree &p_tree, BoxId p_box) {
	BoxId p = p_tree.boxes[p_box].parent;
	while (p != INVALID_BOX && p_tree.boxes[p].anonymous) {
		p = p_tree.boxes[p].parent;
	}
	return p;
}

bool transform_is_participant(const LayoutTree &p_tree, BoxId p_box) {
	const Box &b = p_tree.boxes[p_box];
	const ComputedStyle *st = b.style;
	if (!st || b.anonymous || b.type == BOX_TEXT || b.type == BOX_INLINE || st->position == POSITION_FIXED) {
		return false;
	}
	if (!st->has_transform_family() && !st->backface_hidden) {
		return false;
	}
	const BoxId parent = transform_logical_parent(p_tree, p_box);
	if (parent == INVALID_BOX) {
		return false;
	}
	const ComputedStyle *ps = p_tree.boxes[parent].style;
	return ps && ps->used_preserve_3d();
}

bool transform_is_context_root(const LayoutTree &p_tree, BoxId p_box) {
	const Box &b = p_tree.boxes[p_box];
	const ComputedStyle *st = b.style;
	if (!st || b.anonymous || b.type == BOX_TEXT || b.type == BOX_INLINE || !st->used_preserve_3d()) {
		return false;
	}
	return !transform_is_participant(p_tree, p_box);
}

MotionBoxes transform_motion_boxes(const LayoutTree &p_tree, BoxId p_box) {
	MotionBoxes mb;
	const Box &b = p_tree.boxes[p_box];
	BoxId cb = INVALID_BOX;
	if (b.style && (b.style->position == POSITION_ABSOLUTE || b.style->position == POSITION_FIXED) && b.containing_block != INVALID_BOX) {
		cb = b.containing_block;
	} else {
		cb = transform_logical_parent(p_tree, p_box);
	}
	if (cb == INVALID_BOX) {
		return mb;
	}
	const Box &c = p_tree.boxes[cb];
	mb.valid = true;
	mb.border = c.border_rect;
	mb.padding = c.padding_rect();
	mb.content = c.content_rect();
	return mb;
}

Matrix4 transform_parent_perspective(const LayoutTree &p_tree, BoxId p_box) {
	const BoxId parent = transform_logical_parent(p_tree, p_box);
	if (parent == INVALID_BOX) {
		return Matrix4();
	}
	const Box &pb = p_tree.boxes[parent];
	if (!pb.style || pb.style->perspective <= 0.0f) {
		return Matrix4();
	}
	// Inside a scroll container the content is laid out where it is and drawn moved by the scroll; the perspective origin stays on the box.
	const Vector2 scroll = pb.style->is_scroll_container() ? pb.scroll_offset : Vector2();
	return css_perspective_matrix(*pb.style, pb.border_rect, scroll);
}

Matrix4 transform_box_matrix(const LayoutTree &p_tree, BoxId p_box, bool *r_any) {
	const Box &b = p_tree.boxes[p_box];
	bool any = false;
	Matrix4 m;
	const BoxId parent = transform_logical_parent(p_tree, p_box);
	if (parent != INVALID_BOX && p_tree.boxes[parent].style && p_tree.boxes[parent].style->perspective > 0.0f && b.style) {
		m = transform_parent_perspective(p_tree, p_box);
		any = true;
	}
	if (b.style && b.style->has_transform()) {
		if (b.style->motion.path != MotionStyle::PATH_NONE) {
			const MotionBoxes boxes = transform_motion_boxes(p_tree, p_box);
			m = m * css_element_matrix(*b.style, b.border_rect, &boxes);
		} else {
			m = m * css_element_matrix(*b.style, b.border_rect);
		}
		any = true;
	}
	if (r_any) {
		*r_any = any;
	}
	return m;
}

bool transform_plane_is_backface(const Matrix4 &p_matrix) {
	double h[9];
	p_matrix.plane_homography(h);
	const double det = h[0] * (h[4] * h[8] - h[5] * h[7]) - h[1] * (h[3] * h[8] - h[5] * h[6]) + h[2] * (h[3] * h[7] - h[4] * h[6]);
	return det < 0.0;
}

namespace {

void add_plane(const LayoutTree &p_tree, BoxId p_box, const Matrix4 &p_matrix, LocalVector<TransformPlane> &r_planes, int &r_seq) {
	TransformPlane pl;
	pl.box = p_box;
	pl.matrix = p_matrix;
	pl.seq = r_seq++;
	const Rect2 &rect = p_tree.boxes[p_box].border_rect;
	Vector2 out;
	double depth = 0.0;
	pl.in_front = p_matrix.project_plane_point(rect.get_center(), out, &depth);
	pl.depth = pl.in_front ? depth : -1e30;
	r_planes.push_back(pl);
}

// Walks the children of p_parent (anonymous boxes are looked through) for participants.
void walk(const LayoutTree &p_tree, BoxId p_box, const Matrix4 &p_parent_matrix, LocalVector<TransformPlane> &r_planes, int &r_seq) {
	for (BoxId c = p_tree.boxes[p_box].first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
		const Box &cb = p_tree.boxes[c];
		if (cb.anonymous) {
			walk(p_tree, c, p_parent_matrix, r_planes, r_seq);
			continue;
		}
		if (!transform_is_participant(p_tree, c)) {
			continue;
		}
		Matrix4 m = p_parent_matrix * transform_parent_perspective(p_tree, c);
		if (cb.style->has_transform()) {
			const MotionBoxes boxes = transform_motion_boxes(p_tree, c);
			m = m * css_element_matrix(*cb.style, cb.border_rect, &boxes);
		}
		add_plane(p_tree, c, m, r_planes, r_seq);
		if (cb.style->used_preserve_3d()) {
			walk(p_tree, c, m, r_planes, r_seq);
		}
	}
}

struct PlaneOrder {
	bool operator()(const TransformPlane &a, const TransformPlane &b) const {
		if (a.depth != b.depth) {
			return a.depth < b.depth;
		}
		return a.seq < b.seq;
	}
};

} // namespace

void transform_collect_planes(const LayoutTree &p_tree, BoxId p_root, LocalVector<TransformPlane> &r_planes) {
	r_planes.clear();
	int seq = 0;
	bool any = false;
	const Matrix4 root_matrix = transform_box_matrix(p_tree, p_root, &any);
	add_plane(p_tree, p_root, root_matrix, r_planes, seq);
	walk(p_tree, p_root, root_matrix, r_planes, seq);
	r_planes.sort_custom<PlaneOrder>();
}

} // namespace HtmlUI
