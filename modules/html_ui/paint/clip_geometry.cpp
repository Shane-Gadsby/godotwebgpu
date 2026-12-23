/**************************************************************************/
/*  clip_geometry.cpp                                                     */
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

#include "clip_geometry.h"

#include "../style/css_values.h"

#include "core/os/mutex.h"

namespace HtmlUI {

bool html_ui_rounded_rect_has_point(const RoundedRect &p_shape, const Vector2 &p_point) {
	const Rect2 &r = p_shape.rect;
	if (!r.has_point(p_point) && !(p_point.x == r.position.x + r.size.x || p_point.y == r.position.y + r.size.y)) {
		return false;
	}
	if (p_point.x < r.position.x || p_point.y < r.position.y || p_point.x > r.position.x + r.size.x || p_point.y > r.position.y + r.size.y) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		const Vector2 rad = p_shape.radii[i];
		if (rad.x <= 0.0f || rad.y <= 0.0f) {
			continue;
		}
		// The corner's ellipse is centred rad in from the corner; the point is outside it when it is in the corner's square and beyond.
		const bool right = i == 1 || i == 2, bottom = i == 2 || i == 3;
		const Vector2 centre(right ? r.position.x + r.size.x - rad.x : r.position.x + rad.x, bottom ? r.position.y + r.size.y - rad.y : r.position.y + rad.y);
		const Vector2 d = p_point - centre;
		if ((right ? d.x > 0.0f : d.x < 0.0f) && (bottom ? d.y > 0.0f : d.y < 0.0f)) {
			const Vector2 q(d.x / rad.x, d.y / rad.y);
			if (q.x * q.x + q.y * q.y > 1.0f) {
				return false;
			}
		}
	}
	return true;
}

bool ResolvedClip::contains(const Vector2 &p_point) const {
	switch (kind) {
		case NONE:
		case URL:
			return true;
		case ROUNDED:
			return html_ui_rounded_rect_has_point(shape, p_point);
		case POLYGON: {
			if (!bounds.has_point(p_point)) {
				return false;
			}
			int crossings = 0;
			int winding = 0;
			for (uint32_t i = 0; i + 1 < points.size(); i++) {
				const Vector2 a = points[i], b = points[i + 1];
				if (a.x >= BREAK || b.x >= BREAK) {
					continue;
				}
				const float cross = (b.x - a.x) * (p_point.y - a.y) - (p_point.x - a.x) * (b.y - a.y);
				if (a.y <= p_point.y) {
					if (b.y > p_point.y && cross > 0.0f) {
						winding++;
						crossings++;
					}
				} else if (b.y <= p_point.y && cross < 0.0f) {
					winding--;
					crossings++;
				}
			}
			return evenodd ? (crossings & 1) != 0 : winding != 0;
		}
	}
	return true;
}

RoundedRect html_ui_make_border_shape(const Box &p_box, const ComputedStyle &p_style) {
	return html_ui_make_border_shape(p_box.border_rect, p_box.border_rect.size, p_style);
}

static uint64_t border_radius_resolves = 0;

// A length that resolves to 0 whatever it is resolved against (what almost every border-radius is).
static _FORCE_INLINE_ bool length_is_zero(const Length &p_length) {
	return p_length.kind != Length::FIXED || (p_length.px == 0.0f && p_length.percent == 0.0f && p_length.calc.is_null());
}

uint64_t html_ui_border_radius_resolves() {
	return border_radius_resolves;
}

RoundedRect html_ui_make_border_shape(const Rect2 &p_rect, const Vector2 &p_radius_size, const ComputedStyle &p_style) {
	RoundedRect shape;
	shape.rect = p_rect;
	// A box with no radius (most of them) is the plain rectangle: no length to resolve, nothing to scale (task 720, DL-22).
	bool any_radius = false;
	for (int i = 0; i < 4 && !any_radius; i++) {
		any_radius = !length_is_zero(p_style.border_radius[i].horizontal) || !length_is_zero(p_style.border_radius[i].vertical);
	}
	if (!any_radius) {
		return shape;
	}
	border_radius_resolves++;
	const float w = p_radius_size.x, h = p_radius_size.y;
	for (int i = 0; i < 4; i++) {
		shape.radii[i] = Vector2(MAX(p_style.border_radius[i].horizontal.resolve(w), 0.0f), MAX(p_style.border_radius[i].vertical.resolve(h), 0.0f));
	}
	// CSS Backgrounds 3 section 5.5: when adjacent radii overflow a side, all radii scale down together.
	float f = 1.0f;
	const float top = shape.radii[0].x + shape.radii[1].x;
	const float bottom = shape.radii[3].x + shape.radii[2].x;
	const float left = shape.radii[0].y + shape.radii[3].y;
	const float right = shape.radii[1].y + shape.radii[2].y;
	if (top > w && top > 0.0f) {
		f = MIN(f, w / top);
	}
	if (bottom > w && bottom > 0.0f) {
		f = MIN(f, w / bottom);
	}
	if (left > h && left > 0.0f) {
		f = MIN(f, h / left);
	}
	if (right > h && right > 0.0f) {
		f = MIN(f, h / right);
	}
	if (f < 1.0f) {
		for (int i = 0; i < 4; i++) {
			shape.radii[i] *= f;
		}
	}
	return shape;
}

RoundedRect html_ui_inset_shape(const RoundedRect &p_shape, const EdgeSizes &p_edges) {
	RoundedRect r;
	r.rect = Rect2(p_shape.rect.position + Vector2(p_edges.left, p_edges.top), p_shape.rect.size - Vector2(p_edges.left + p_edges.right, p_edges.top + p_edges.bottom));
	if (r.rect.size.x < 0.0f) {
		r.rect.size.x = 0.0f;
	}
	if (r.rect.size.y < 0.0f) {
		r.rect.size.y = 0.0f;
	}
	r.radii[0] = Vector2(MAX(p_shape.radii[0].x - p_edges.left, 0.0f), MAX(p_shape.radii[0].y - p_edges.top, 0.0f));
	r.radii[1] = Vector2(MAX(p_shape.radii[1].x - p_edges.right, 0.0f), MAX(p_shape.radii[1].y - p_edges.top, 0.0f));
	r.radii[2] = Vector2(MAX(p_shape.radii[2].x - p_edges.right, 0.0f), MAX(p_shape.radii[2].y - p_edges.bottom, 0.0f));
	r.radii[3] = Vector2(MAX(p_shape.radii[3].x - p_edges.left, 0.0f), MAX(p_shape.radii[3].y - p_edges.bottom, 0.0f));
	return r;
}

RoundedRect html_ui_geometry_box_shape(const Box &p_box, const ComputedStyle &p_style, int p_box_kind) {
	RoundedRect border = html_ui_make_border_shape(p_box, p_style);
	switch (p_box_kind) {
		case 1:
			return html_ui_inset_shape(border, p_box.border);
		case 2: {
			EdgeSizes e;
			e.top = p_box.border.top + p_box.padding.top;
			e.right = p_box.border.right + p_box.padding.right;
			e.bottom = p_box.border.bottom + p_box.padding.bottom;
			e.left = p_box.border.left + p_box.padding.left;
			return html_ui_inset_shape(border, e);
		}
		case 3: {
			RoundedRect r;
			r.rect = p_box.margin_rect();
			return r;
		}
		default:
			return border;
	}
}

// ---- path() ----

namespace {

struct PathScanner {
	const String &s;
	int i = 0;
	explicit PathScanner(const String &p_s) :
			s(p_s) {}
	void skip() {
		while (i < s.length() && (s[i] == ' ' || s[i] == ',' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
			i++;
		}
	}
	bool at_end() {
		skip();
		return i >= s.length();
	}
	bool peek_number() {
		skip();
		if (i >= s.length()) {
			return false;
		}
		const char32_t c = s[i];
		return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+';
	}
	bool number(float &r_out) {
		skip();
		const int start = i;
		if (i < s.length() && (s[i] == '-' || s[i] == '+')) {
			i++;
		}
		bool digits = false;
		while (i < s.length() && s[i] >= '0' && s[i] <= '9') {
			i++;
			digits = true;
		}
		if (i < s.length() && s[i] == '.') {
			i++;
			while (i < s.length() && s[i] >= '0' && s[i] <= '9') {
				i++;
				digits = true;
			}
		}
		if (!digits) {
			return false;
		}
		if (i < s.length() && (s[i] == 'e' || s[i] == 'E')) {
			const int save = i;
			i++;
			if (i < s.length() && (s[i] == '-' || s[i] == '+')) {
				i++;
			}
			bool exp = false;
			while (i < s.length() && s[i] >= '0' && s[i] <= '9') {
				i++;
				exp = true;
			}
			if (!exp) {
				i = save;
			}
		}
		r_out = (float)s.substr(start, i - start).to_float();
		return Math::is_finite(r_out);
	}
	bool flag(float &r_out) {
		skip();
		if (i < s.length() && (s[i] == '0' || s[i] == '1')) {
			r_out = s[i] == '1' ? 1.0f : 0.0f;
			i++;
			return true;
		}
		return false;
	}
};

struct Flattener {
	LocalVector<Vector2> &out;
	Vector2 origin;
	float tol; // how far the polygon may stray from the curve, px
	Vector2 start, cur;
	bool open = false;
	bool failed = false;

	void emit(const Vector2 &p_p) {
		if (out.size() > ResolvedClip::MAX_POINTS * 8) {
			failed = true;
			return;
		}
		out.push_back(p_p + origin);
	}
	void close_ring() {
		if (open) {
			emit(start);
			out.push_back(Vector2(ResolvedClip::BREAK, ResolvedClip::BREAK));
			open = false;
		}
	}
	void move_to(const Vector2 &p) {
		close_ring();
		start = cur = p;
		emit(p);
		open = true;
	}
	void line_to(const Vector2 &p) {
		if (!open) {
			move_to(cur);
		}
		emit(p);
		cur = p;
	}
	// The distance from a point to the line through p_a and p_b (to p_a when they coincide).
	static float line_distance(const Vector2 &p_p, const Vector2 &p_a, const Vector2 &p_b) {
		const Vector2 ab = p_b - p_a;
		const float len = ab.length();
		if (len < 1.0e-6f) {
			return (p_p - p_a).length();
		}
		return Math::abs(ab.cross(p_p - p_a)) / len;
	}
	void cubic(const Vector2 &c1, const Vector2 &c2, const Vector2 &e) {
		// The flattening error of n pieces of a cubic is at most 0.75 * (the farthest a control point is from the chord) / n^2.
		const float dmax = MAX(line_distance(c1, cur, e), line_distance(c2, cur, e));
		const int n = CLAMP((int)Math::ceil(Math::sqrt(0.75f * dmax / tol)), 2, 64);
		const Vector2 p0 = cur;
		for (int k = 1; k <= n; k++) {
			const float t = (float)k / n, u = 1.0f - t;
			line_to(p0 * (u * u * u) + c1 * (3 * u * u * t) + c2 * (3 * u * t * t) + e * (t * t * t));
		}
		cur = e;
	}
	void quad(const Vector2 &c, const Vector2 &e) {
		cubic(cur + (c - cur) * (2.0f / 3.0f), e + (c - e) * (2.0f / 3.0f), e);
	}
	void arc(float rx, float ry, float rot_deg, bool large, bool sweep, const Vector2 &e) {
		if (rx == 0.0f || ry == 0.0f || e == cur) {
			line_to(e);
			return;
		}
		rx = Math::abs(rx);
		ry = Math::abs(ry);
		const float phi = Math::deg_to_rad(rot_deg), cp = Math::cos(phi), sp = Math::sin(phi);
		const Vector2 d = (cur - e) * 0.5f;
		const Vector2 p1(cp * d.x + sp * d.y, -sp * d.x + cp * d.y);
		const float lambda = (p1.x * p1.x) / (rx * rx) + (p1.y * p1.y) / (ry * ry);
		if (lambda > 1.0f) {
			const float s = Math::sqrt(lambda);
			rx *= s;
			ry *= s;
		}
		const float num = rx * rx * ry * ry - rx * rx * p1.y * p1.y - ry * ry * p1.x * p1.x;
		const float den = rx * rx * p1.y * p1.y + ry * ry * p1.x * p1.x;
		float k = den == 0.0f ? 0.0f : Math::sqrt(MAX(num / den, 0.0f));
		if (large == sweep) {
			k = -k;
		}
		const Vector2 cq(k * rx * p1.y / ry, -k * ry * p1.x / rx);
		const Vector2 centre(cp * cq.x - sp * cq.y + (cur.x + e.x) * 0.5f, sp * cq.x + cp * cq.y + (cur.y + e.y) * 0.5f);
		auto angle = [](const Vector2 &u, const Vector2 &v) {
			return Math::atan2(u.x * v.y - u.y * v.x, u.x * v.x + u.y * v.y);
		};
		const Vector2 v1((p1.x - cq.x) / rx, (p1.y - cq.y) / ry);
		const Vector2 v2((-p1.x - cq.x) / rx, (-p1.y - cq.y) / ry);
		const float th1 = angle(Vector2(1, 0), v1);
		float dth = angle(v1, v2);
		if (!sweep && dth > 0.0f) {
			dth -= (float)Math::TAU;
		} else if (sweep && dth < 0.0f) {
			dth += (float)Math::TAU;
		}
		const float r_max = MAX(rx, ry);
		const float step = tol >= r_max ? (float)Math::PI / 2.0f : 2.0f * Math::acos(1.0f - tol / r_max);
		const int n = CLAMP((int)Math::ceil(Math::abs(dth) / step), 2, 128);
		for (int j = 1; j <= n; j++) {
			const float th = th1 + dth * (float)j / n;
			const float x = rx * Math::cos(th), y = ry * Math::sin(th);
			line_to(Vector2(cp * x - sp * y + centre.x, sp * x + cp * y + centre.y));
		}
		cur = e;
	}
};

bool flatten_with(const String &p_data, const Vector2 &p_origin, float p_tolerance, LocalVector<Vector2> &r_points) {
	r_points.clear();
	PathScanner sc(p_data);
	Flattener f{ r_points, p_origin, p_tolerance, Vector2(), Vector2() };
	char32_t cmd = 0;
	Vector2 last_c; // the last control point, for the smooth commands
	char32_t last_cmd = 0;
	bool first = true;
	while (!sc.at_end()) {
		if (!sc.peek_number()) {
			cmd = p_data[sc.i++];
		} else if (cmd == 0 || cmd == 'Z' || cmd == 'z') {
			return false;
		} else if (cmd == 'M') {
			cmd = 'L';
		} else if (cmd == 'm') {
			cmd = 'l';
		}
		if (first && cmd != 'M' && cmd != 'm') {
			return false;
		}
		first = false;
		const bool rel = cmd >= 'a' && cmd <= 'z';
		const char32_t up = rel ? cmd - 32 : cmd;
		const Vector2 base = rel ? f.cur : Vector2();
		float v[7] = {};
		auto nums = [&](int n) {
			for (int k = 0; k < n; k++) {
				if (!sc.number(v[k])) {
					return false;
				}
			}
			return true;
		};
		switch (up) {
			case 'M':
				if (!nums(2)) {
					return false;
				}
				f.move_to(base + Vector2(v[0], v[1]));
				break;
			case 'L':
				if (!nums(2)) {
					return false;
				}
				f.line_to(base + Vector2(v[0], v[1]));
				break;
			case 'H':
				if (!nums(1)) {
					return false;
				}
				f.line_to(Vector2((rel ? f.cur.x : 0.0f) + v[0], f.cur.y));
				break;
			case 'V':
				if (!nums(1)) {
					return false;
				}
				f.line_to(Vector2(f.cur.x, (rel ? f.cur.y : 0.0f) + v[0]));
				break;
			case 'C': {
				if (!nums(6)) {
					return false;
				}
				const Vector2 c1 = base + Vector2(v[0], v[1]), c2 = base + Vector2(v[2], v[3]), e = base + Vector2(v[4], v[5]);
				f.cubic(c1, c2, e);
				last_c = c2;
			} break;
			case 'S': {
				if (!nums(4)) {
					return false;
				}
				const bool smooth = last_cmd == 'C' || last_cmd == 'S';
				const Vector2 c1 = smooth ? f.cur * 2.0f - last_c : f.cur;
				const Vector2 c2 = base + Vector2(v[0], v[1]), e = base + Vector2(v[2], v[3]);
				f.cubic(c1, c2, e);
				last_c = c2;
			} break;
			case 'Q': {
				if (!nums(4)) {
					return false;
				}
				const Vector2 c = base + Vector2(v[0], v[1]), e = base + Vector2(v[2], v[3]);
				f.quad(c, e);
				last_c = c;
			} break;
			case 'T': {
				if (!nums(2)) {
					return false;
				}
				const bool smooth = last_cmd == 'Q' || last_cmd == 'T';
				const Vector2 c = smooth ? f.cur * 2.0f - last_c : f.cur;
				f.quad(c, base + Vector2(v[0], v[1]));
				last_c = c;
			} break;
			case 'A': {
				float rx, ry, rot, fl, fs, ex, ey;
				if (!sc.number(rx) || !sc.number(ry) || !sc.number(rot) || !sc.flag(fl) || !sc.flag(fs) || !sc.number(ex) || !sc.number(ey)) {
					return false;
				}
				f.arc(rx, ry, rot, fl != 0.0f, fs != 0.0f, base + Vector2(ex, ey));
			} break;
			case 'Z':
				f.close_ring();
				f.cur = f.start;
				break;
			default:
				return false;
		}
		last_cmd = up;
		if (f.failed) {
			return false;
		}
	}
	f.close_ring();
	return !r_points.is_empty();
}

} // namespace

namespace {

// What a path() flattens to, by its text (task 720, DL-21): the polygon does not depend on where the box is (only the offset added to
// each vertex does), so it is made once at the origin and shifted for each box. Resolving a clip-path runs for every emission of the
// element and for every hit test, and parsing and flattening up to five times each was most of what it cost.
struct FlattenedPath {
	LocalVector<Vector2> points;
	bool ok = false;
};

Mutex &path_cache_mutex() {
	static Mutex mutex;
	return mutex;
}

HashMap<String, FlattenedPath> &path_cache() {
	static HashMap<String, FlattenedPath> cache;
	return cache;
}

uint64_t path_flattens = 0;
bool path_cache_on = true;
constexpr uint32_t PATH_CACHE_MAX = 64;

// As fine as the room for vertices allows: a coarser tolerance until the path fits.
bool flatten_path_at_origin(const String &p_data, LocalVector<Vector2> &r_points) {
	path_flattens++;
	for (float tolerance : { 0.08f, 0.2f, 0.5f, 1.2f, 3.0f }) {
		if (!flatten_with(p_data, Vector2(), tolerance, r_points)) {
			return false;
		}
		if (r_points.size() <= (uint32_t)ResolvedClip::MAX_POINTS) {
			return true;
		}
	}
	return false;
}

} // namespace

bool html_ui_flatten_svg_path(const String &p_data, const Vector2 &p_origin, LocalVector<Vector2> &r_points) {
	MutexLock lock(path_cache_mutex());
	FlattenedPath scratch;
	const FlattenedPath *found = path_cache_on ? path_cache().getptr(p_data) : nullptr;
	if (!found) {
		scratch.ok = flatten_path_at_origin(p_data, scratch.points);
		if (path_cache_on) {
			if (path_cache().size() >= PATH_CACHE_MAX) {
				path_cache().clear(); // the pages moved on: what it holds is not worth keeping
			}
			found = &path_cache().insert(p_data, scratch)->value;
		} else {
			found = &scratch;
		}
	}
	if (!found->ok) {
		r_points.clear();
		return false;
	}
	r_points.resize(found->points.size());
	for (uint32_t i = 0; i < found->points.size(); i++) {
		const Vector2 &p = found->points[i];
		r_points[i] = p.x == ResolvedClip::BREAK ? p : p + p_origin; // (a ring's break is not a place)
	}
	return !r_points.is_empty();
}

uint64_t html_ui_path_flatten_count() {
	MutexLock lock(path_cache_mutex());
	return path_flattens;
}

void html_ui_set_path_cache_for_test(bool p_enabled) {
	MutexLock lock(path_cache_mutex());
	path_cache_on = p_enabled;
	path_cache().clear();
}

// ---- Resolving ----

namespace {

float corner_radius(const Length &p_l, float p_basis) {
	return MAX(p_l.resolve(p_basis), 0.0f);
}

void scale_radii(RoundedRect &r_shape) {
	const float w = r_shape.rect.size.x, h = r_shape.rect.size.y;
	float f = 1.0f;
	const float top = r_shape.radii[0].x + r_shape.radii[1].x, bottom = r_shape.radii[3].x + r_shape.radii[2].x;
	const float left = r_shape.radii[0].y + r_shape.radii[3].y, right = r_shape.radii[1].y + r_shape.radii[2].y;
	if (top > w && top > 0.0f) {
		f = MIN(f, w / top);
	}
	if (bottom > w && bottom > 0.0f) {
		f = MIN(f, w / bottom);
	}
	if (left > h && left > 0.0f) {
		f = MIN(f, h / left);
	}
	if (right > h && right > 0.0f) {
		f = MIN(f, h / right);
	}
	if (f < 1.0f) {
		for (int i = 0; i < 4; i++) {
			r_shape.radii[i] *= f;
		}
	}
}

} // namespace

bool html_ui_resolve_clip_path(const Box &p_box, const ComputedStyle &p_style, ResolvedClip &r_out) {
	r_out = ResolvedClip();
	const ClipPath &cp = p_style.rare().clip_path;
	if (cp.kind == ClipPath::NONE || cp.kind == ClipPath::URL) {
		return false;
	}
	const RoundedRect ref = html_ui_geometry_box_shape(p_box, p_style, cp.box);
	if (cp.kind == ClipPath::BOX) {
		r_out.kind = ResolvedClip::ROUNDED;
		r_out.shape = ref;
		r_out.bounds = ref.rect;
		return true;
	}
	const BasicShape &s = cp.shape;
	const Rect2 R = ref.rect;
	switch (s.kind) {
		case BasicShape::INSET: {
			const float top = s.edge[0].resolve(R.size.y), right = s.edge[1].resolve(R.size.x), bottom = s.edge[2].resolve(R.size.y), left = s.edge[3].resolve(R.size.x);
			RoundedRect sh;
			sh.rect = Rect2(R.position + Vector2(left, top), Vector2(MAX(R.size.x - left - right, 0.0f), MAX(R.size.y - top - bottom, 0.0f)));
			for (int i = 0; i < 4; i++) {
				sh.radii[i] = Vector2(corner_radius(s.corner[i][0], sh.rect.size.x), corner_radius(s.corner[i][1], sh.rect.size.y));
			}
			scale_radii(sh);
			r_out.kind = ResolvedClip::ROUNDED;
			r_out.shape = sh;
			r_out.bounds = sh.rect;
			return true;
		}
		case BasicShape::CIRCLE:
		case BasicShape::ELLIPSE: {
			const Vector2 c(s.center[0].resolve(R.size.x), s.center[1].resolve(R.size.y));
			const float dx[2] = { (float)Math::abs(c.x), (float)Math::abs(R.size.x - c.x) };
			const float dy[2] = { (float)Math::abs(c.y), (float)Math::abs(R.size.y - c.y) };
			Vector2 r;
			if (s.kind == BasicShape::CIRCLE) {
				float rad = 0.0f;
				if (s.radius_keyword[0] == BasicShape::RADIUS_CLOSEST_SIDE) {
					rad = MIN(MIN(dx[0], dx[1]), MIN(dy[0], dy[1]));
				} else if (s.radius_keyword[0] == BasicShape::RADIUS_FARTHEST_SIDE) {
					rad = MAX(MAX(dx[0], dx[1]), MAX(dy[0], dy[1]));
				} else {
					rad = MAX(s.radius[0].resolve(Math::sqrt((R.size.x * R.size.x + R.size.y * R.size.y) * 0.5f)), 0.0f);
				}
				r = Vector2(rad, rad);
			} else {
				for (int a = 0; a < 2; a++) {
					const float *d = a == 0 ? dx : dy;
					if (s.radius_keyword[a] == BasicShape::RADIUS_CLOSEST_SIDE) {
						r[a] = MIN(d[0], d[1]);
					} else if (s.radius_keyword[a] == BasicShape::RADIUS_FARTHEST_SIDE) {
						r[a] = MAX(d[0], d[1]);
					} else {
						r[a] = MAX(s.radius[a].resolve(R.size[a]), 0.0f);
					}
				}
			}
			RoundedRect sh;
			sh.rect = Rect2(R.position + c - r, r * 2.0f);
			for (int i = 0; i < 4; i++) {
				sh.radii[i] = r;
			}
			r_out.kind = ResolvedClip::ROUNDED;
			r_out.shape = sh;
			r_out.bounds = sh.rect;
			return true;
		}
		case BasicShape::POLYGON: {
			LocalVector<Vector2> pts;
			for (int i = 0; i + 1 < s.points.size(); i += 2) {
				pts.push_back(R.position + Vector2(s.points[i].resolve(R.size.x), s.points[i + 1].resolve(R.size.y)));
			}
			if (pts.size() < 1) {
				return false;
			}
			// Too many vertices for the shader's room: keep an even spread of them.
			const uint32_t room = ResolvedClip::MAX_POINTS - 2;
			if (pts.size() > room) {
				LocalVector<Vector2> kept;
				for (uint32_t i = 0; i < room; i++) {
					kept.push_back(pts[(uint64_t)i * pts.size() / room]);
				}
				pts = kept;
			}
			for (const Vector2 &p : pts) {
				r_out.points.push_back(p);
			}
			r_out.points.push_back(pts[0]);
			r_out.points.push_back(Vector2(ResolvedClip::BREAK, ResolvedClip::BREAK));
			r_out.kind = ResolvedClip::POLYGON;
			r_out.evenodd = s.evenodd;
			break;
		}
		case BasicShape::PATH: {
			if (!html_ui_flatten_svg_path(s.path, R.position, r_out.points)) {
				r_out = ResolvedClip();
				return false;
			}
			r_out.kind = ResolvedClip::POLYGON;
			r_out.evenodd = s.evenodd;
			break;
		}
	}
	bool any = false;
	Vector2 lo, hi;
	for (const Vector2 &p : r_out.points) {
		if (p.x >= ResolvedClip::BREAK) {
			continue;
		}
		if (!any) {
			lo = hi = p;
			any = true;
		} else {
			lo = lo.min(p);
			hi = hi.max(p);
		}
	}
	r_out.bounds = Rect2(lo, hi - lo);
	return true;
}

} // namespace HtmlUI
