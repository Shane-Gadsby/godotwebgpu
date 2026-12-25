/**************************************************************************/
/*  transform_context.cpp                                                 */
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
#include "../style/style_engine.h"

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
	const String *v = p_dom.get_attribute(p_node, SNAME("points"));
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
		const String *d = p_dom.get_attribute(p_node, SNAME("d"));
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
	auto resolved_display = [&](NodeId p_node, Display &r_display) {
		const ComputedStyle *st = p_tree.styles->get(dom, p_node);
		if (st) {
			r_display = st->display;
			return true;
		}
		if (p_tree.styles->engine) {
			ComputedStyle *tmp = memnew(ComputedStyle);
			const bool ok = p_tree.styles->engine->compute_on_demand(dom, *p_tree.styles, p_node, *tmp);
			if (ok) {
				r_display = tmp->display;
			}
			memdelete(tmp);
			return ok;
		}
		return false;
	};
	auto display_none = [&](NodeId p_node, bool p_in_svg) {
		Display d = DISPLAY_INLINE;
		if (resolved_display(p_node, d) && d == DISPLAY_NONE) {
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
	Display own_display = DISPLAY_INLINE;
	if ((resolved_display(p_target, own_display) && own_display == DISPLAY_CONTENTS) || display_none(p_target, in_svg)) {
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
	if (!st->has_transform_family() && !st->transform3d().backface_hidden) {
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
	if (!pb.style || pb.style->transform3d().perspective <= 0.0f) {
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
	if (parent != INVALID_BOX && p_tree.boxes[parent].style && p_tree.boxes[parent].style->transform3d().perspective > 0.0f && b.style) {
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
	double h[9] = {};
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

// BSP sorting of the planes of a context, as Chrome's compositor does it (cc::BspTree). The planes are convex polygons (their border
// boxes) in the projected space (x / w, y / w, z / w), where the viewer looks along -z and what has a larger z is nearer. A projection
// keeps planes planar and keeps the order along a ray, so a plane there is a plane, and the plane of one polygon cuts another in a
// straight line, which in the cut polygon's own coordinates is a straight line too. Everything is done in those own coordinates: the
// side of a vertex is the sign of a function that is linear in (x, y) of the plane being cut.
struct BspPlane {
	double col[3][4]; // the matrix's columns 0, 1 and 3: how (x, y, 1) of the plane lands in (X, Y, Z, W)
	double pi[4]; // this plane as a homogeneous plane (n, d), |n| = 1, n.z > 0: pi . (X, Y, Z, W) / W is the distance, positive nearer the viewer
	bool usable = false;
};

struct BspPoly {
	int plane = 0;
	int seq = 0;
	LocalVector<Vector2> pts;
	Vector<PlaneCut> cuts;
};

struct BspState {
	LocalVector<BspPlane> planes;
	LocalVector<BspPoly> out;
	int split_budget = 0;
};

const double BSP_W_MIN = 0.02; // what html_ui_project_quad() clips against
const double BSP_EPS = 0.01; // within this (projected pixels) of a plane is on it

double det3(const double a[3], const double b[3], const double c[3]) {
	return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
}

// The null vector of the three columns: the homogeneous plane through them (its sign is arbitrary).
void bsp_plane_of(const double p_col[3][4], double r_pi[4]) {
	for (int i = 0; i < 4; i++) {
		double rows[3][3];
		for (int k = 0; k < 3; k++) {
			int n = 0;
			for (int r = 0; r < 4; r++) {
				if (r != i) {
					rows[k][n++] = p_col[k][r];
				}
			}
		}
		r_pi[i] = ((i & 1) ? -1.0 : 1.0) * det3(rows[0], rows[1], rows[2]);
	}
}

// Keeps the part of the polygon where a * x + b * y + c >= 0 (Sutherland-Hodgman against one line).
void bsp_clip(const LocalVector<Vector2> &p_in, double p_a, double p_b, double p_c, LocalVector<Vector2> &r_out) {
	r_out.clear();
	const uint32_t n = p_in.size();
	for (uint32_t i = 0; i < n; i++) {
		const Vector2 &p = p_in[i];
		const Vector2 &q = p_in[(i + 1) % n];
		const double fp = p_a * p.x + p_b * p.y + p_c;
		const double fq = p_a * q.x + p_b * q.y + p_c;
		if (fp >= 0.0) {
			r_out.push_back(p);
		}
		if ((fp >= 0.0) != (fq >= 0.0)) {
			const double t = fp / (fp - fq);
			r_out.push_back(Vector2((real_t)(p.x + (q.x - p.x) * t), (real_t)(p.y + (q.y - p.y) * t)));
		}
	}
}

double bsp_area(const LocalVector<Vector2> &p_pts) {
	double area = 0.0;
	const uint32_t n = p_pts.size();
	for (uint32_t i = 0; i < n; i++) {
		const Vector2 &p = p_pts[i];
		const Vector2 &q = p_pts[(i + 1) % n];
		area += (double)p.x * q.y - (double)q.x * p.y;
	}
	return Math::abs(area) * 0.5;
}

// The function f of the splitter's plane over a polygon of another plane: f(x, y) = fa * x + fb * y + fc, and W(x, y).
struct BspSide {
	double fa, fb, fc;
	double wa, wb, wc;
};

BspSide bsp_side_of(const BspPlane &p_poly_plane, const BspPlane &p_splitter) {
	BspSide s;
	double v[3] = {};
	for (int k = 0; k < 3; k++) {
		v[k] = 0.0;
		for (int r = 0; r < 4; r++) {
			v[k] += p_splitter.pi[r] * p_poly_plane.col[k][r];
		}
	}
	s.fa = v[0];
	s.fb = v[1];
	s.fc = v[2];
	s.wa = p_poly_plane.col[0][3];
	s.wb = p_poly_plane.col[1][3];
	s.wc = p_poly_plane.col[2][3];
	return s;
}

enum BspClass { BSP_FRONT,
	BSP_BACK,
	BSP_COPLANAR,
	BSP_SPANNING };

BspClass bsp_classify(const BspPoly &p_poly, const BspSide &p_side) {
	bool front = false, back = false;
	for (const Vector2 &p : p_poly.pts) {
		const double w = MAX(p_side.wa * p.x + p_side.wb * p.y + p_side.wc, BSP_W_MIN);
		const double d = (p_side.fa * p.x + p_side.fb * p.y + p_side.fc) / w;
		if (d > BSP_EPS) {
			front = true;
		} else if (d < -BSP_EPS) {
			back = true;
		}
	}
	if (front && back) {
		return BSP_SPANNING;
	}
	return front ? BSP_FRONT : (back ? BSP_BACK : BSP_COPLANAR);
}

// Cuts p_poly along the splitter into the part nearer the viewer and the rest. False when either part vanishes.
bool bsp_split(const BspPoly &p_poly, const BspSide &p_side, BspPoly &r_front, BspPoly &r_back) {
	const double len = Math::sqrt(p_side.fa * p_side.fa + p_side.fb * p_side.fb);
	if (len < 1e-12) {
		return false;
	}
	r_front = BspPoly();
	r_back = BspPoly();
	r_front.plane = r_back.plane = p_poly.plane;
	r_front.seq = r_back.seq = p_poly.seq;
	r_front.cuts = p_poly.cuts;
	r_back.cuts = p_poly.cuts;
	PlaneCut fc{ p_side.fa / len, p_side.fb / len, p_side.fc / len };
	PlaneCut bc{ -fc.a, -fc.b, -fc.c };
	r_front.cuts.push_back(fc);
	r_back.cuts.push_back(bc);
	const uint32_t n = p_poly.pts.size();
	LocalVector<double> f;
	LocalVector<int> cls;
	for (uint32_t i = 0; i < n; i++) {
		const Vector2 &p = p_poly.pts[i];
		const double w = MAX(p_side.wa * p.x + p_side.wb * p.y + p_side.wc, BSP_W_MIN);
		const double fv = p_side.fa * p.x + p_side.fb * p.y + p_side.fc;
		f.push_back(fv);
		const double d = fv / w;
		cls.push_back(d > BSP_EPS ? 1 : (d < -BSP_EPS ? -1 : 0));
	}
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t j = (i + 1) % n;
		const Vector2 &p = p_poly.pts[i];
		const Vector2 &q = p_poly.pts[j];
		if (cls[i] >= 0) {
			r_front.pts.push_back(p);
		}
		if (cls[i] <= 0) {
			r_back.pts.push_back(p);
		}
		if (cls[i] * cls[j] < 0) {
			const double t = f[i] / (f[i] - f[j]);
			const Vector2 x((real_t)(p.x + (q.x - p.x) * t), (real_t)(p.y + (q.y - p.y) * t));
			r_front.pts.push_back(x);
			r_back.pts.push_back(x);
		}
	}
	return r_front.pts.size() >= 3 && r_back.pts.size() >= 3 && bsp_area(r_front.pts) > 1e-6 && bsp_area(r_back.pts) > 1e-6;
}

void bsp_build(BspState &r_state, LocalVector<BspPoly> &p_list) {
	if (p_list.is_empty()) {
		return;
	}
	if (p_list.size() == 1) {
		r_state.out.push_back(p_list[0]);
		return;
	}
	// The splitter that cuts the fewest of the others (the first among equals, so the order stays the document's when nothing crosses).
	uint32_t best = 0;
	int best_spans = INT32_MAX;
	for (uint32_t s = 0; s < p_list.size() && best_spans > 0; s++) {
		int spans = 0;
		for (uint32_t i = 0; i < p_list.size(); i++) {
			if (i != s && p_list[i].plane != p_list[s].plane) {
				const BspSide side = bsp_side_of(r_state.planes[p_list[i].plane], r_state.planes[p_list[s].plane]);
				spans += bsp_classify(p_list[i], side) == BSP_SPANNING ? 1 : 0;
			}
		}
		if (spans < best_spans) {
			best_spans = spans;
			best = s;
		}
	}
	const BspPoly splitter = p_list[best];
	LocalVector<BspPoly> front, back, same;
	same.push_back(splitter);
	for (uint32_t i = 0; i < p_list.size(); i++) {
		if (i == best) {
			continue;
		}
		const BspPoly &poly = p_list[i];
		if (poly.plane == splitter.plane) {
			same.push_back(poly); // pieces of one plane never order against each other
			continue;
		}
		const BspSide side = bsp_side_of(r_state.planes[poly.plane], r_state.planes[splitter.plane]);
		BspClass c = bsp_classify(poly, side);
		if (c == BSP_SPANNING) {
			BspPoly pf, pb;
			if (r_state.split_budget > 0 && bsp_split(poly, side, pf, pb)) {
				r_state.split_budget--;
				front.push_back(pf);
				back.push_back(pb);
				continue;
			}
			// Out of budget, or a sliver: by the side its centre is on.
			Vector2 centre;
			for (const Vector2 &p : poly.pts) {
				centre += p;
			}
			centre /= (real_t)poly.pts.size();
			const double w = MAX(side.wa * centre.x + side.wb * centre.y + side.wc, BSP_W_MIN);
			c = (side.fa * centre.x + side.fb * centre.y + side.fc) / w >= 0.0 ? BSP_FRONT : BSP_BACK;
		}
		switch (c) {
			case BSP_FRONT:
				front.push_back(poly);
				break;
			case BSP_BACK:
				back.push_back(poly);
				break;
			default:
				same.push_back(poly);
				break;
		}
	}
	// Farther than the splitter, the splitter's plane (and what is on it, in document order), then what is nearer.
	bsp_build(r_state, back);
	struct BySeq {
		bool operator()(const BspPoly &a, const BspPoly &b) const { return a.seq < b.seq; }
	};
	same.sort_custom<BySeq>();
	for (const BspPoly &p : same) {
		r_state.out.push_back(p);
	}
	bsp_build(r_state, front);
}

// BSP order of the planes, crossing planes cut. False when there are too many to sort this way (the caller orders by depth).
bool bsp_sort(const LayoutTree &p_tree, LocalVector<TransformPlane> &r_planes, bool p_for_paint) {
	const uint32_t MAX_PLANES = 64;
	if (r_planes.size() < 2 || r_planes.size() > MAX_PLANES) {
		return false;
	}
	BspState state;
	state.split_budget = (int)r_planes.size() * 3 + 8;
	LocalVector<BspPoly> list;
	state.planes.resize(r_planes.size());
	for (uint32_t i = 0; i < r_planes.size(); i++) {
		const TransformPlane &pl = r_planes[i];
		BspPlane &bp = state.planes[i];
		for (int k = 0; k < 3; k++) {
			const int c = k == 2 ? 3 : k;
			for (int r = 0; r < 4; r++) {
				bp.col[k][r] = pl.matrix.m[c * 4 + r];
			}
		}
		bsp_plane_of(bp.col, bp.pi);
		if (bp.pi[2] < 0.0) {
			for (int r = 0; r < 4; r++) {
				bp.pi[r] = -bp.pi[r];
			}
		}
		const double n = Math::sqrt(bp.pi[0] * bp.pi[0] + bp.pi[1] * bp.pi[1] + bp.pi[2] * bp.pi[2]);
		bp.usable = n > 1e-12 && bp.pi[2] > 1e-9 * n;
		if (!bp.usable) {
			continue; // seen edge on (or degenerate): nothing of it is drawn
		}
		for (int r = 0; r < 4; r++) {
			bp.pi[r] /= n;
		}
		const Box &b = p_tree.boxes[pl.box];
		if (!pl.in_front || (b.style && b.style->transform3d().backface_hidden && transform_plane_is_backface(pl.matrix)) || (p_for_paint && !transform_plane_may_paint(p_tree, pl.box))) {
			bp.usable = false;
			continue;
		}
		Rect2 rect = b.border_rect;
		const Vector2 centre = rect.get_center();
		rect.size = rect.size.max(Vector2(1, 1));
		rect.position = centre - rect.size * 0.5f;
		LocalVector<Vector2> quad;
		quad.push_back(rect.position);
		quad.push_back(rect.position + Vector2(rect.size.x, 0));
		quad.push_back(rect.position + rect.size);
		quad.push_back(rect.position + Vector2(0, rect.size.y));
		BspPoly poly;
		poly.plane = (int)i;
		poly.seq = pl.seq;
		// Only what is in front of the viewer takes part.
		bsp_clip(quad, bp.col[0][3], bp.col[1][3], bp.col[2][3] - BSP_W_MIN, poly.pts);
		if (poly.pts.size() < 3) {
			bp.usable = false;
			continue;
		}
		list.push_back(poly);
	}
	bsp_build(state, list);
	LocalVector<TransformPlane> sorted;
	// What takes no part (edge on, turned away, behind the viewer) draws nothing and cannot be hit, but is still a plane whose matrix
	// callers look up (a bounding box): it stays, first.
	for (uint32_t i = 0; i < r_planes.size(); i++) {
		if (!state.planes[i].usable) {
			sorted.push_back(r_planes[i]);
		}
	}
	for (const BspPoly &p : state.out) {
		TransformPlane pl = r_planes[p.plane];
		pl.cuts = p.cuts;
		sorted.push_back(pl);
	}
	r_planes = sorted;
	return true;
}

} // namespace

bool TransformPlane::contains(const Vector2 &p_point) const {
	for (int i = 0; i < cuts.size(); i++) {
		const PlaneCut &c = cuts[i];
		if (c.a * p_point.x + c.b * p_point.y + c.c < 0.0) {
			return false;
		}
	}
	return true;
}

namespace {

bool plane_children_may_paint(const LayoutTree &p_tree, BoxId p_box) {
	for (BoxId c = p_tree.boxes[p_box].first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
		const Box &cb = p_tree.boxes[c];
		if (cb.anonymous && cb.type != BOX_TEXT) {
			if (plane_children_may_paint(p_tree, c)) {
				return true;
			}
			continue;
		}
		if (cb.style && !cb.anonymous && transform_is_participant(p_tree, c)) {
			continue; // a plane of its own
		}
		return true;
	}
	return false;
}

} // namespace

bool transform_plane_may_paint(const LayoutTree &p_tree, BoxId p_box) {
	const Box &b = p_tree.boxes[p_box];
	const ComputedStyle *st = b.style;
	if (!st || b.type == BOX_REPLACED || b.type == BOX_TEXT) {
		return true;
	}
	if (st->background_color.a > 0.0f || !st->background_layers.is_empty() || !st->box_shadow.is_empty() || !st->effects().filter.is_empty() || !st->effects().backdrop_filter.is_empty() || st->has_mask() || !st->mask().box_reflect.none) {
		return true;
	}
	if (st->outline_style != BORDER_NONE && st->outline_width > 0.0f) {
		return true;
	}
	if (b.border.top > 0.0f || b.border.right > 0.0f || b.border.bottom > 0.0f || b.border.left > 0.0f || b.has_border_override) {
		return true;
	}
	if (b.contents_skipped) {
		return false;
	}
	return plane_children_may_paint(p_tree, p_box);
}

void transform_collect_planes(const LayoutTree &p_tree, BoxId p_root, LocalVector<TransformPlane> &r_planes, bool p_for_paint) {
	r_planes.clear();
	int seq = 0;
	bool any = false;
	const Matrix4 root_matrix = transform_box_matrix(p_tree, p_root, &any);
	add_plane(p_tree, p_root, root_matrix, r_planes, seq);
	walk(p_tree, p_root, root_matrix, r_planes, seq);
	if (!bsp_sort(p_tree, r_planes, p_for_paint)) {
		r_planes.sort_custom<PlaneOrder>();
	}
}

} // namespace HtmlUI
