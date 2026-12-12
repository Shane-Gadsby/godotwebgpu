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

#include "../dom/html_dom.h"

#include "core/string/string_builder.h"
#include "core/templates/sort_array.h"

namespace HtmlUI {

namespace {

// A number of an SVG shape's attribute: user units, with an optional px. Anything else (a percentage, em) reads as the fallback.
float svg_attr_number(const Dom &p_dom, NodeId p_node, const char *p_name, float p_default = 0.0f) {
	const String *v = p_dom.get_attribute(p_node, StringName(p_name));
	if (!v) {
		return p_default;
	}
	String t = v->strip_edges();
	if (t.ends_with("px")) {
		t = t.substr(0, t.length() - 2);
	}
	return t.is_valid_float() ? t.to_float() : p_default;
}

String svg_num(float p_v) {
	return String::num(p_v, 4);
}

// The points="x,y x,y ..." list of a polyline or polygon, as the commands of a path (Chrome measures nothing for fewer than one point;
// an odd trailing number is dropped).
String svg_points_path(const Dom &p_dom, NodeId p_node, bool p_close) {
	const String *v = p_dom.get_attribute(p_node, StringName("points"));
	if (!v) {
		return String();
	}
	const Vector<String> parts = v->replace(",", " ").split_spaces();
	String out;
	for (int i = 0; i + 1 < parts.size(); i += 2) {
		if (!parts[i].is_valid_float() || !parts[i + 1].is_valid_float()) {
			break;
		}
		out += String(i == 0 ? "M " : " L ") + parts[i] + " " + parts[i + 1];
	}
	return out.is_empty() || !p_close ? out : out + " Z";
}

// The path data an element of an SVG document stands for, as offset-path: url(#id) measures it: a <path>'s d, or the outline of a shape
// element in the order Chrome draws it (a circle or ellipse from its rightmost point clockwise, a rectangle from its top left corner or,
// with rounded corners, from the end of the first corner's arc along the top edge). Empty for anything without geometry (a group, an HTML
// element); the element's own transform and its style are not looked at.
String svg_element_path_data(const Dom &p_dom, NodeId p_node) {
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return String();
	}
	const String tag = String(p_dom.get(p_node).tag);
	if (tag == "path") {
		const String *d = p_dom.get_attribute(p_node, StringName("d"));
		return d ? *d : String();
	}
	if (tag == "circle" || tag == "ellipse") {
		const float cx = svg_attr_number(p_dom, p_node, "cx"), cy = svg_attr_number(p_dom, p_node, "cy");
		float rx, ry;
		if (tag == "circle") {
			rx = ry = svg_attr_number(p_dom, p_node, "r");
		} else {
			rx = svg_attr_number(p_dom, p_node, "rx");
			ry = svg_attr_number(p_dom, p_node, "ry");
		}
		if (rx <= 0.0f || ry <= 0.0f) {
			return String();
		}
		const String arc = "A " + svg_num(rx) + " " + svg_num(ry) + " 0 1 1 ";
		return "M " + svg_num(cx + rx) + " " + svg_num(cy) + " " + arc + svg_num(cx - rx) + " " + svg_num(cy) + " " + arc + svg_num(cx + rx) + " " + svg_num(cy) + " Z";
	}
	if (tag == "rect") {
		const float x = svg_attr_number(p_dom, p_node, "x"), y = svg_attr_number(p_dom, p_node, "y");
		const float w = svg_attr_number(p_dom, p_node, "width"), h = svg_attr_number(p_dom, p_node, "height");
		if (w <= 0.0f || h <= 0.0f) {
			return String();
		}
		float rx = svg_attr_number(p_dom, p_node, "rx", -1.0f), ry = svg_attr_number(p_dom, p_node, "ry", -1.0f);
		if (rx < 0.0f) {
			rx = ry;
		}
		if (ry < 0.0f) {
			ry = rx;
		}
		rx = MIN(MAX(rx, 0.0f), w / 2.0f);
		ry = MIN(MAX(ry, 0.0f), h / 2.0f);
		if (rx <= 0.0f || ry <= 0.0f) {
			return "M " + svg_num(x) + " " + svg_num(y) + " H " + svg_num(x + w) + " V " + svg_num(y + h) + " H " + svg_num(x) + " Z";
		}
		const String r = svg_num(rx) + " " + svg_num(ry) + " 0 0 1 ";
		return "M " + svg_num(x + rx) + " " + svg_num(y) + " H " + svg_num(x + w - rx) + " A " + r + svg_num(x + w) + " " + svg_num(y + ry) + " V " + svg_num(y + h - ry) + " A " + r + svg_num(x + w - rx) + " " + svg_num(y + h) + " H " + svg_num(x + rx) + " A " + r + svg_num(x) + " " + svg_num(y + h - ry) + " V " + svg_num(y + ry) + " A " + r + svg_num(x + rx) + " " + svg_num(y) + " Z";
	}
	if (tag == "line") {
		return "M " + svg_num(svg_attr_number(p_dom, p_node, "x1")) + " " + svg_num(svg_attr_number(p_dom, p_node, "y1")) + " L " + svg_num(svg_attr_number(p_dom, p_node, "x2")) + " " + svg_num(svg_attr_number(p_dom, p_node, "y2"));
	}
	if (tag == "polyline" || tag == "polygon") {
		return svg_points_path(p_dom, p_node, tag == "polygon");
	}
	return String();
}

// Chrome follows a url(#id) only to an element it renders (probed in 59 scenarios, url_hidden_* in offset_path.json): one that is
// display: none or display: contents itself, or inside one that is display: none (an <svg>, a <defs>, a <symbol>, a <clipPath>, an
// <a>, an HTML ancestor, ...), except under a <g> or a <marker>, which hide their contents without taking away the reference. The
// presentation attribute display="none" counts as the property on SVG elements. Visibility, opacity and being in a <defs> do not matter.
bool svg_target_is_rendered(const LayoutTree &p_tree, NodeId p_target) {
	if (!p_tree.styles || !p_tree.dom) {
		return true;
	}
	const Dom &dom = *p_tree.dom;
	static const StringName t_g("g"), t_marker("marker"), t_svg("svg"), a_display("display");
	auto display_none = [&](NodeId p_node, bool p_in_svg) {
		const ComputedStyle *st = p_tree.styles->get(dom, p_node);
		if (st && st->display == DISPLAY_NONE) {
			return true;
		}
		if (p_in_svg) {
			const String *attr = dom.get_attribute(p_node, a_display);
			return attr && attr->strip_edges().to_lower() == "none";
		}
		return false;
	};
	bool in_svg = false;
	for (NodeId n = p_target; n != INVALID_NODE; n = dom.get(n).parent) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == t_svg) {
			in_svg = true;
			break;
		}
	}
	const ComputedStyle *own = p_tree.styles->get(dom, p_target);
	if ((own && own->display == DISPLAY_CONTENTS) || display_none(p_target, in_svg)) {
		return false;
	}
	for (NodeId n = dom.get(p_target).parent; n != INVALID_NODE && n != dom.get_document(); n = dom.get(n).parent) {
		const HtmlUI::Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT || node.tag == t_g || node.tag == t_marker) {
			continue;
		}
		if (display_none(n, in_svg)) {
			return false;
		}
	}
	return true;
}

} // namespace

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
	if (b.style && b.style->motion().path == MotionStyle::PATH_URL && p_tree.dom && b.style->motion().url.begins_with("#")) {
		const NodeId target = p_tree.dom->get_element_by_id(StringName(b.style->motion().url.substr(1)));
		if (target != INVALID_NODE && svg_target_is_rendered(p_tree, target)) {
			mb.url_path = svg_element_path_data(*p_tree.dom, target);
		}
	}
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
	mb.initial_containing_block = cb == 0;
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
		if (b.style->has_motion_path()) {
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
