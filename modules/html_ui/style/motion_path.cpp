/**************************************************************************/
/*  motion_path.cpp                                                       */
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

#include "motion_path.h"

#include "css_values.h"

#include "core/math/math_funcs.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"

namespace HtmlUI {

namespace {

bool motion_stats_on = false;
MotionPathStats motion_stats;
bool motion_optimise_on = true;

struct MotionContour {
	LocalVector<Vector2> pts;
	LocalVector<uint8_t> smooth; // per vertex: 1 inside a curve (the direction there is the mean of its two chords), 0 at a corner
	LocalVector<double> cum; // cum[i]: the length up to pts[i]
	void add(const Vector2 &p_point, bool p_curve = false) {
		pts.push_back(p_point);
		smooth.push_back(p_curve ? 1 : 0);
	}
	bool closed = false;
	double length() const { return cum.is_empty() ? 0.0 : cum[cum.size() - 1]; }
	Vector2 chord(uint32_t p_i) const { return pts[p_i] - pts[p_i - 1]; } // the segment that ends at vertex p_i
	// Whether the vertex is inside a curve, and then the mean of the chords either side of it (the end of a closed curve joins its start).
	bool is_curve(uint32_t p_i) const {
		const uint32_t last = pts.size() - 1;
		if (closed && last > 1 && smooth[0] && (p_i == 0 || p_i == last)) {
			return true;
		}
		return p_i < smooth.size() && smooth[p_i] && p_i > 0 && p_i < last;
	}
	Vector2 curve_direction(uint32_t p_i) const {
		const uint32_t last = pts.size() - 1;
		const bool wrap = p_i == 0 || p_i == last;
		const Vector2 a = chord(wrap ? last : p_i).normalized(), b = chord(wrap ? 1 : p_i + 1).normalized();
		return (a + b).length_squared() > 1e-12f ? (a + b).normalized() : b;
	}
	void finish() {
		cum.clear();
		double sum = 0.0;
		for (uint32_t i = 0; i < pts.size(); i++) {
			if (i > 0) {
				sum += pts[i].distance_to(pts[i - 1]);
			}
			cum.push_back(sum);
		}
	}
};

struct MotionOutline {
	LocalVector<MotionContour> contours;
	bool wraps = false; // a closed outline on its own: the distance goes round
	double total = 0.0; // length(), kept by seal() so a query does not add the contours up
	double length() const {
		double l = 0.0;
		for (const MotionContour &c : contours) {
			l += c.length();
		}
		return l;
	}
	void seal() { total = length(); }
	// The point and direction (degrees) at p_distance along the contours one after the other.
	bool at(double p_distance, Vector2 &r_point, double &r_angle) const {
		if (contours.is_empty()) {
			return false;
		}
		double d = p_distance;
		if (wraps && total > 0.0) {
			d = Math::fmod(d, total);
			if (d < 0.0) {
				d += total;
			}
		} else {
			d = CLAMP(d, 0.0, total);
		}
		for (uint32_t ci = 0; ci < contours.size(); ci++) {
			const MotionContour &c = contours[ci];
			const double len = c.length();
			if (d > len && ci + 1 < contours.size()) {
				d -= len;
				continue;
			}
			if (c.pts.size() == 1 || len == 0.0) {
				r_point = c.pts[0];
				r_angle = 0.0;
				return true;
			}
			d = MIN(d, len);
			// The segment that holds d (the later one at a vertex, the last at the end): the first vertex past d, by bisection.
			uint32_t lo = 1, hi = c.pts.size() - 1;
			while (lo < hi) {
				const uint32_t mid = (lo + hi) / 2;
				if (c.cum[mid] > d) {
					hi = mid;
				} else {
					lo = mid + 1;
				}
			}
			const uint32_t i = lo;
			const Vector2 a = c.pts[i - 1], b = c.pts[i];
			const double seg = c.cum[i] - c.cum[i - 1];
			const double t = seg > 0.0 ? (d - c.cum[i - 1]) / seg : 0.0;
			r_point = a + (b - a) * (float)t;
			// Between the directions at the two ends of the segment, so a curve turns smoothly instead of in steps. A segment of no length
			// borrows the next one's.
			uint32_t j = i;
			while ((c.pts[j] - c.pts[j - 1]).length_squared() < 1e-12f && j + 1 < c.pts.size()) {
				j++;
			}
			const Vector2 own = c.chord(j).normalized();
			const Vector2 d0 = c.is_curve(j - 1) ? c.curve_direction(j - 1) : own;
			const Vector2 d1 = c.is_curve(j) ? c.curve_direction(j) : own;
			Vector2 dir = d0 + (d1 - d0) * (float)t;
			if (dir.length_squared() < 1e-12f) {
				dir = c.chord(j);
			}
			r_angle = Math::rad_to_deg(Math::atan2((double)dir.y, (double)dir.x));
			return true;
		}
		return false;
	}
};

// ---- SVG path data ----

struct MotionPathReader {
	const String &s;
	int i = 0;
	MotionPathReader(const String &p_s) :
			s(p_s) {}
	void skip() {
		while (i < s.length() && (s[i] == ' ' || s[i] == ',' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
			i++;
		}
	}
	bool more() {
		skip();
		return i < s.length();
	}
	bool peek_number() {
		skip();
		if (i >= s.length()) {
			return false;
		}
		const char32_t c = s[i];
		return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
	}
	bool number(double &r_v) {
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
			if (i < s.length() && s[i] >= '0' && s[i] <= '9') {
				while (i < s.length() && s[i] >= '0' && s[i] <= '9') {
					i++;
				}
			} else {
				i = save;
			}
		}
		r_v = s.substr(start, i - start).to_float();
		return true;
	}
	bool flag(bool &r_v) {
		skip();
		if (i < s.length() && (s[i] == '0' || s[i] == '1')) {
			r_v = s[i] == '1';
			i++;
			return true;
		}
		return false;
	}
};

void motion_add_cubic(MotionContour &r_c, const Vector2 &p0, const Vector2 &p1, const Vector2 &p2, const Vector2 &p3) {
	const double hull = p0.distance_to(p1) + p1.distance_to(p2) + p2.distance_to(p3);
	const int n = CLAMP((int)Math::ceil(hull / 2.0), 12, 400);
	for (int k = 1; k <= n; k++) {
		const double t = (double)k / n, u = 1.0 - t;
		const Vector2 p = p0 * (float)(u * u * u) + p1 * (float)(3 * u * u * t) + p2 * (float)(3 * u * t * t) + p3 * (float)(t * t * t);
		r_c.add(p, k < n);
	}
}

void motion_add_quad(MotionContour &r_c, const Vector2 &p0, const Vector2 &p1, const Vector2 &p2) {
	const double hull = p0.distance_to(p1) + p1.distance_to(p2);
	const int n = CLAMP((int)Math::ceil(hull / 2.0), 10, 400);
	for (int k = 1; k <= n; k++) {
		const double t = (double)k / n, u = 1.0 - t;
		r_c.add(p0 * (float)(u * u) + p1 * (float)(2 * u * t) + p2 * (float)(t * t), k < n);
	}
}

// SVG arc (F.6.5): the endpoint form to a centre and angles, then sampled.
void motion_add_arc(MotionContour &r_c, const Vector2 &p_from, double rx, double ry, double p_rot_deg, bool p_large, bool p_sweep, const Vector2 &p_to) {
	if (p_from == p_to) {
		return;
	}
	rx = Math::abs(rx);
	ry = Math::abs(ry);
	if (rx == 0.0 || ry == 0.0) {
		r_c.add(p_to);
		return;
	}
	const double phi = Math::deg_to_rad(p_rot_deg);
	const double cp = Math::cos(phi), sp = Math::sin(phi);
	const double dx = (p_from.x - p_to.x) / 2.0, dy = (p_from.y - p_to.y) / 2.0;
	const double x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
	const double lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
	if (lambda > 1.0) {
		rx *= Math::sqrt(lambda);
		ry *= Math::sqrt(lambda);
	}
	const double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
	const double den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
	double coef = den == 0.0 ? 0.0 : Math::sqrt(MAX(0.0, num / den));
	if (p_large == p_sweep) {
		coef = -coef;
	}
	const double cxp = coef * (rx * y1 / ry), cyp = coef * (-ry * x1 / rx);
	const double cx = cp * cxp - sp * cyp + (p_from.x + p_to.x) / 2.0;
	const double cy = sp * cxp + cp * cyp + (p_from.y + p_to.y) / 2.0;
	auto angle = [](double ux, double uy, double vx, double vy) {
		const double a = Math::atan2(uy, ux), b = Math::atan2(vy, vx);
		return b - a;
	};
	const double theta1 = Math::atan2((y1 - cyp) / ry, (x1 - cxp) / rx);
	double dtheta = angle((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx, (-y1 - cyp) / ry);
	while (p_sweep && dtheta < 0.0) {
		dtheta += Math::TAU;
	}
	while (!p_sweep && dtheta > 0.0) {
		dtheta -= Math::TAU;
	}
	const int n = CLAMP((int)Math::ceil(Math::abs(dtheta) * MAX(rx, ry) / 2.0), 8, 720);
	for (int k = 1; k <= n; k++) {
		const double t = theta1 + dtheta * k / n;
		const double ex = rx * Math::cos(t), ey = ry * Math::sin(t);
		r_c.add(Vector2((float)(cp * ex - sp * ey + cx), (float)(sp * ex + cp * ey + cy)), k < n);
	}
}

bool motion_parse_svg_path(const String &p_data, const Vector2 &p_origin, MotionOutline &r_out) {
	if (motion_stats_on) {
		motion_stats.path_parses++;
	}
	MotionPathReader r(p_data);
	MotionContour cur;
	bool have_cur = false;
	Vector2 pos, start, last_ctrl;
	char32_t cmd = 0, prev = 0;
	auto flush = [&]() {
		if (have_cur && cur.pts.size() > 0) {
			cur.finish();
			r_out.contours.push_back(cur);
		}
		cur = MotionContour();
		have_cur = false;
	};
	auto begin_at = [&](const Vector2 &p) {
		flush();
		cur.add(p);
		have_cur = true;
		start = p;
	};
	while (r.more()) {
		r.skip();
		const char32_t c = r.s[r.i];
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
			cmd = c;
			r.i++;
		} else if (cmd == 0 || !r.peek_number()) {
			return false;
		} else if (cmd == 'M') {
			cmd = 'L';
		} else if (cmd == 'm') {
			cmd = 'l';
		}
		const bool rel = cmd >= 'a';
		const char32_t u = rel ? cmd - 32 : cmd;
		double v[7] = {};
		auto take = [&](int n) {
			for (int k = 0; k < n; k++) {
				if (!r.number(v[k])) {
					return false;
				}
			}
			return true;
		};
		const Vector2 base = rel ? pos : Vector2();
		switch (u) {
			case 'Z':
				if (have_cur) {
					cur.add(start);
					cur.closed = true;
					pos = start;
					flush();
					// A path that goes on after a Z starts at the start point.
					cur.add(pos);
					have_cur = true;
					cur.closed = false;
				}
				last_ctrl = pos;
				break;
			case 'M':
				if (!take(2)) {
					return false;
				}
				pos = base + Vector2((float)v[0], (float)v[1]);
				begin_at(pos);
				last_ctrl = pos;
				break;
			case 'L':
				if (!take(2) || !have_cur) {
					return false;
				}
				pos = base + Vector2((float)v[0], (float)v[1]);
				cur.add(pos);
				last_ctrl = pos;
				break;
			case 'H':
				if (!take(1) || !have_cur) {
					return false;
				}
				pos.x = (float)(v[0] + (rel ? pos.x : 0.0));
				cur.add(pos);
				last_ctrl = pos;
				break;
			case 'V':
				if (!take(1) || !have_cur) {
					return false;
				}
				pos.y = (float)(v[0] + (rel ? pos.y : 0.0));
				cur.add(pos);
				last_ctrl = pos;
				break;
			case 'C': {
				if (!take(6) || !have_cur) {
					return false;
				}
				const Vector2 c1 = base + Vector2((float)v[0], (float)v[1]), c2 = base + Vector2((float)v[2], (float)v[3]), e = base + Vector2((float)v[4], (float)v[5]);
				motion_add_cubic(cur, pos, c1, c2, e);
				last_ctrl = c2;
				pos = e;
			} break;
			case 'S': {
				if (!take(4) || !have_cur) {
					return false;
				}
				const Vector2 c1 = (prev == 'C' || prev == 'S') ? pos * 2.0f - last_ctrl : pos;
				const Vector2 c2 = base + Vector2((float)v[0], (float)v[1]), e = base + Vector2((float)v[2], (float)v[3]);
				motion_add_cubic(cur, pos, c1, c2, e);
				last_ctrl = c2;
				pos = e;
			} break;
			case 'Q': {
				if (!take(4) || !have_cur) {
					return false;
				}
				const Vector2 c1 = base + Vector2((float)v[0], (float)v[1]), e = base + Vector2((float)v[2], (float)v[3]);
				motion_add_quad(cur, pos, c1, e);
				last_ctrl = c1;
				pos = e;
			} break;
			case 'T': {
				if (!take(2) || !have_cur) {
					return false;
				}
				const Vector2 c1 = (prev == 'Q' || prev == 'T') ? pos * 2.0f - last_ctrl : pos;
				const Vector2 e = base + Vector2((float)v[0], (float)v[1]);
				motion_add_quad(cur, pos, c1, e);
				last_ctrl = c1;
				pos = e;
			} break;
			case 'A': {
				bool large = false, sweep = false;
				if (!r.number(v[0]) || !r.number(v[1]) || !r.number(v[2]) || !r.flag(large) || !r.flag(sweep) || !r.number(v[3]) || !r.number(v[4]) || !have_cur) {
					return false;
				}
				const Vector2 e = base + Vector2((float)v[3], (float)v[4]);
				motion_add_arc(cur, pos, v[0], v[1], v[2], large, sweep, e);
				pos = e;
				last_ctrl = pos;
			} break;
			default:
				return false;
		}
		prev = u;
	}
	flush();
	// A trailing lone point after a Z is not a contour.
	for (int i = (int)r_out.contours.size() - 1; i >= 0; i--) {
		if (r_out.contours[i].pts.size() < 2 && !r_out.contours[i].closed) {
			r_out.contours.remove_at(i);
		}
	}
	for (MotionContour &c : r_out.contours) {
		for (Vector2 &p : c.pts) {
			p += p_origin;
		}
	}
	r_out.wraps = r_out.contours.size() == 1 && r_out.contours[0].closed;
	return !r_out.contours.is_empty();
}

// ---- Basic shapes ----

void motion_add_ellipse(MotionOutline &r_out, const Vector2 &c, double rx, double ry) {
	MotionContour k;
	const int n = 720;
	for (int i = 0; i <= n; i++) {
		const double t = Math::TAU * i / n;
		k.add(Vector2((float)(c.x + rx * Math::cos(t)), (float)(c.y + ry * Math::sin(t))), true);
	}
	k.closed = true;
	k.finish();
	r_out.contours.push_back(k);
	r_out.wraps = true;
}

void motion_add_rounded_rect(MotionOutline &r_out, const Rect2 &p_rect, const Vector2 p_radii[4]) {
	// The corners are quarter ellipses; the outline starts at the end of the top left corner and goes clockwise.
	Vector2 rad[4];
	for (int i = 0; i < 4; i++) {
		rad[i] = Vector2(MAX(0.0f, p_radii[i].x), MAX(0.0f, p_radii[i].y));
	}
	double f = 1.0;
	auto fit = [&](double sum, double room) {
		if (sum > room && sum > 0.0) {
			f = MIN(f, room / sum);
		}
	};
	fit(rad[0].x + rad[1].x, p_rect.size.x);
	fit(rad[3].x + rad[2].x, p_rect.size.x);
	fit(rad[0].y + rad[3].y, p_rect.size.y);
	fit(rad[1].y + rad[2].y, p_rect.size.y);
	for (int i = 0; i < 4; i++) {
		rad[i] *= (float)f;
	}
	MotionContour k;
	const float l = p_rect.position.x, t = p_rect.position.y, r = l + p_rect.size.x, b = t + p_rect.size.y;
	auto arc = [&](float cx, float cy, float rx, float ry, double a0) {
		if (rx <= 0.0f || ry <= 0.0f) {
			k.add(Vector2(cx + (Math::cos(a0) > 0.5 ? rx : 0), cy));
			return;
		}
		for (int i = 0; i <= 32; i++) {
			const double a = a0 + Math::PI / 2.0 * i / 32.0;
			k.add(Vector2((float)(cx + rx * Math::cos(a)), (float)(cy + ry * Math::sin(a))), i > 0 && i < 32);
		}
	};
	k.add(Vector2(l + rad[0].x, t));
	k.add(Vector2(r - rad[1].x, t));
	if (rad[1].x > 0 && rad[1].y > 0) {
		arc(r - rad[1].x, t + rad[1].y, rad[1].x, rad[1].y, -Math::PI / 2.0);
	}
	k.add(Vector2(r, b - rad[2].y));
	if (rad[2].x > 0 && rad[2].y > 0) {
		arc(r - rad[2].x, b - rad[2].y, rad[2].x, rad[2].y, 0.0);
	}
	k.add(Vector2(l + rad[3].x, b));
	if (rad[3].x > 0 && rad[3].y > 0) {
		arc(l + rad[3].x, b - rad[3].y, rad[3].x, rad[3].y, Math::PI / 2.0);
	}
	k.add(Vector2(l, t + rad[0].y));
	if (rad[0].x > 0 && rad[0].y > 0) {
		arc(l + rad[0].x, t + rad[0].y, rad[0].x, rad[0].y, Math::PI);
	}
	k.add(Vector2(l + rad[0].x, t));
	// Drop repeated points: they would give a segment no direction.
	MotionContour clean;
	for (const Vector2 &p : k.pts) {
		if (clean.pts.is_empty() || clean.pts[clean.pts.size() - 1].distance_squared_to(p) > 1e-10f) {
			clean.add(p);
		}
	}
	clean.closed = true;
	clean.finish();
	r_out.contours.push_back(clean);
	r_out.wraps = true;
}

// ---- The outline cache (task 691) ----
// What an outline is made of, as numbers (and the text of a path): two queries with the same spec get the same outline, so it is made once
// and asked many times, whatever else about the element changes (offset-distance above all, which an animation moves every frame).
struct MotionNums {
	float small[32] = {};
	LocalVector<float> big;
	uint32_t n = 0;
	void push(float p_v) {
		if (n < 32) {
			small[n] = p_v;
		} else {
			if (n == 32) {
				for (uint32_t i = 0; i < 32; i++) {
					big.push_back(small[i]);
				}
			}
			big.push_back(p_v);
		}
		n++;
	}
	void push(const Vector2 &p_v) {
		push(p_v.x);
		push(p_v.y);
	}
	const float *data() const { return n <= 32 ? small : big.ptr(); }
};

struct MotionSpec {
	enum Kind : uint8_t {
		SPEC_PATH, // nums: the origin; text: the path data
		SPEC_ELLIPSE, // nums: centre, radii (not equal: a circle is a formula)
		SPEC_ROUNDED_RECT, // nums: the rectangle (position, size), the four corner radii
		SPEC_POLYGON, // nums: the points
	};
	Kind kind = SPEC_PATH;
	String text;
	MotionNums nums;
	uint64_t hash() const {
		uint64_t h = 14695981039346656037ULL ^ kind;
		const float *d = nums.data();
		for (uint32_t i = 0; i < nums.n; i++) {
			uint32_t bits = 0;
			memcpy(&bits, &d[i], sizeof(bits));
			h = (h ^ bits) * 1099511628211ULL;
		}
		return (h ^ (uint64_t)text.hash()) * 1099511628211ULL;
	}
};

struct MotionCircle {
	Vector2 centre;
	double radius = 0.0;
};

enum MotionShapeResult {
	SHAPE_NONE, // does not make a path
	SHAPE_SPEC,
	SHAPE_CIRCLE,
};

MotionShapeResult motion_shape_spec(const MotionStyle &m, const Rect2 &p_ref, const Rect2 &p_element, MotionSpec &r_spec, MotionCircle &r_circle) {
	const BasicShape &s = m.shape;
	const Vector2 size = p_ref.size;
	switch (s.kind) {
		case BasicShape::PATH:
			// A path() is measured from the element's own box (Chrome), whatever the coordinate box.
			r_spec.kind = MotionSpec::SPEC_PATH;
			r_spec.text = s.path;
			r_spec.nums.push(p_element.position);
			return SHAPE_SPEC;
		case BasicShape::CIRCLE:
		case BasicShape::ELLIPSE: {
			const Vector2 c = p_ref.position + Vector2(s.center[0].resolve(size.x), s.center[1].resolve(size.y));
			const float to_l = c.x - p_ref.position.x, to_r = p_ref.position.x + size.x - c.x, to_t = c.y - p_ref.position.y, to_b = p_ref.position.y + size.y - c.y;
			double rad[2] = {};
			for (int a = 0; a < (s.kind == BasicShape::CIRCLE ? 1 : 2); a++) {
				const bool horizontal = a == 0;
				if (s.radius_keyword[a] == BasicShape::RADIUS_LENGTH) {
					const float basis = s.kind == BasicShape::CIRCLE ? Math::sqrt((size.x * size.x + size.y * size.y) / 2.0f) : (horizontal ? size.x : size.y);
					rad[a] = s.radius[a].resolve(basis);
				} else {
					float lo, hi;
					if (s.kind == BasicShape::CIRCLE) {
						lo = MIN(MIN(to_l, to_r), MIN(to_t, to_b));
						hi = MAX(MAX(to_l, to_r), MAX(to_t, to_b));
					} else {
						lo = horizontal ? MIN(to_l, to_r) : MIN(to_t, to_b);
						hi = horizontal ? MAX(to_l, to_r) : MAX(to_t, to_b);
					}
					rad[a] = s.radius_keyword[a] == BasicShape::RADIUS_CLOSEST_SIDE ? lo : hi;
				}
				rad[a] = MAX(rad[a], 0.0);
			}
			const double ry = s.kind == BasicShape::CIRCLE ? rad[0] : rad[1];
			if (rad[0] == ry && motion_optimise_on) {
				r_circle.centre = c;
				r_circle.radius = rad[0];
				return SHAPE_CIRCLE;
			}
			r_spec.kind = MotionSpec::SPEC_ELLIPSE;
			r_spec.nums.push(c);
			r_spec.nums.push((float)rad[0]);
			r_spec.nums.push((float)ry);
			return SHAPE_SPEC;
		}
		case BasicShape::INSET: {
			const float top = s.edge[0].resolve(size.y), right = s.edge[1].resolve(size.x), bottom = s.edge[2].resolve(size.y), left = s.edge[3].resolve(size.x);
			Rect2 box(p_ref.position + Vector2(left, top), Vector2(MAX(0.0f, size.x - left - right), MAX(0.0f, size.y - top - bottom)));
			r_spec.kind = MotionSpec::SPEC_ROUNDED_RECT;
			r_spec.nums.push(box.position);
			r_spec.nums.push(box.size);
			for (int i = 0; i < 4; i++) {
				r_spec.nums.push(Vector2(s.corner[i][0].resolve(box.size.x), s.corner[i][1].resolve(box.size.y)));
			}
			return SHAPE_SPEC;
		}
		case BasicShape::POLYGON: {
			if (s.points.size() < 4) {
				return SHAPE_NONE;
			}
			r_spec.kind = MotionSpec::SPEC_POLYGON;
			for (int i = 0; i + 1 < s.points.size(); i += 2) {
				r_spec.nums.push(p_ref.position + Vector2(s.points[i].resolve(size.x), s.points[i + 1].resolve(size.y)));
			}
			return SHAPE_SPEC;
		}
	}
	return SHAPE_NONE;
}

// The outline a spec describes; false when the data does not parse.
bool motion_build_spec(const MotionSpec &p_spec, MotionOutline &r_out) {
	const float *n = p_spec.nums.data();
	switch (p_spec.kind) {
		case MotionSpec::SPEC_PATH:
			return motion_parse_svg_path(p_spec.text, Vector2(n[0], n[1]), r_out);
		case MotionSpec::SPEC_ELLIPSE:
			motion_add_ellipse(r_out, Vector2(n[0], n[1]), n[2], n[3]);
			return true;
		case MotionSpec::SPEC_ROUNDED_RECT: {
			Vector2 radii[4];
			for (int i = 0; i < 4; i++) {
				radii[i] = Vector2(n[4 + i * 2], n[5 + i * 2]);
			}
			motion_add_rounded_rect(r_out, Rect2(n[0], n[1], n[2], n[3]), radii);
			return true;
		}
		case MotionSpec::SPEC_POLYGON: {
			MotionContour k;
			for (uint32_t i = 0; i + 1 < p_spec.nums.n; i += 2) {
				k.add(Vector2(n[i], n[i + 1]));
			}
			k.add(k.pts[0]);
			k.closed = true;
			k.finish();
			r_out.contours.push_back(k);
			r_out.wraps = true;
			return true;
		}
	}
	return false;
}

struct MotionCacheEntry {
	uint64_t hash = 0;
	MotionSpec::Kind kind = MotionSpec::SPEC_PATH;
	String text;
	LocalVector<float> nums;
	bool ok = false; // the data made an outline (a path that does not parse is remembered too)
	MotionOutline outline;
	uint64_t stamp = 0;
	bool matches(const MotionSpec &p_spec, uint64_t p_hash) const {
		return hash == p_hash && kind == p_spec.kind && nums.size() == p_spec.nums.n && (nums.is_empty() || memcmp(nums.ptr(), p_spec.nums.data(), sizeof(float) * nums.size()) == 0) && text == p_spec.text;
	}
};

const uint32_t MOTION_CACHE_MAX = 24;
Mutex motion_cache_lock;
LocalVector<MotionCacheEntry *> motion_cache;
uint64_t motion_cache_clock = 0;

MotionCacheEntry *motion_cache_find(const MotionSpec &p_spec, uint64_t p_hash) {
	for (MotionCacheEntry *e : motion_cache) {
		if (e->matches(p_spec, p_hash)) {
			e->stamp = ++motion_cache_clock;
			return e;
		}
	}
	return nullptr;
}

// Where the outline of a spec puts a distance: the outline is made on the first query and kept (a few, the least recently asked for
// go first), so the next is a bisection.
bool motion_sample_spec(const MotionSpec &p_spec, const MotionStyle &m, Vector2 &r_point, double &r_angle, double &r_length) {
	if (!motion_optimise_on) {
		// As it was made before the cache: the outline made for this query alone.
		MotionOutline o;
		const bool made = motion_build_spec(p_spec, o) && !o.contours.is_empty();
		o.seal();
		if (motion_stats_on) {
			motion_stats.outline_builds++;
			for (const MotionContour &c : o.contours) {
				motion_stats.outline_points += c.pts.size();
			}
		}
		if (!made) {
			return false;
		}
		r_length = o.total;
		return o.at(m.distance.px + m.distance.percent / 100.0 * r_length, r_point, r_angle);
	}
	const uint64_t h = p_spec.hash();
	{
		MutexLock lock(motion_cache_lock);
		if (const MotionCacheEntry *e = motion_cache_find(p_spec, h)) {
			if (!e->ok) {
				return false;
			}
			r_length = e->outline.total;
			return e->outline.at(m.distance.px + m.distance.percent / 100.0 * r_length, r_point, r_angle);
		}
	}
	MotionCacheEntry *fresh = memnew(MotionCacheEntry);
	fresh->hash = h;
	fresh->kind = p_spec.kind;
	fresh->text = p_spec.text;
	for (uint32_t i = 0; i < p_spec.nums.n; i++) {
		fresh->nums.push_back(p_spec.nums.data()[i]);
	}
	fresh->ok = motion_build_spec(p_spec, fresh->outline) && !fresh->outline.contours.is_empty();
	fresh->outline.seal();
	if (motion_stats_on) {
		motion_stats.outline_builds++;
		for (const MotionContour &c : fresh->outline.contours) {
			motion_stats.outline_points += c.pts.size();
		}
	}
	MutexLock lock(motion_cache_lock);
	if (const MotionCacheEntry *kept = motion_cache_find(p_spec, h)) { // another thread made it meanwhile
		memdelete(fresh);
		fresh = nullptr;
		if (!kept->ok) {
			return false;
		}
		r_length = kept->outline.total;
		return kept->outline.at(m.distance.px + m.distance.percent / 100.0 * r_length, r_point, r_angle);
	}
	fresh->stamp = ++motion_cache_clock;
	if (motion_cache.size() >= MOTION_CACHE_MAX) {
		uint32_t oldest = 0;
		for (uint32_t i = 1; i < motion_cache.size(); i++) {
			if (motion_cache[i]->stamp < motion_cache[oldest]->stamp) {
				oldest = i;
			}
		}
		memdelete(motion_cache[oldest]);
		motion_cache[oldest] = fresh;
	} else {
		motion_cache.push_back(fresh);
	}
	if (!fresh->ok) {
		return false;
	}
	r_length = fresh->outline.total;
	return fresh->outline.at(m.distance.px + m.distance.percent / 100.0 * r_length, r_point, r_angle);
}

// A circle as the 720 sided polygon motion_add_ellipse() makes of it (what Chrome's numbers were tuned on), without making it: the
// vertices are on the circle at equal angles, so the segment a distance falls on is a division, and the direction between the
// directions at its ends is the tangent there.
void motion_sample_circle(const MotionCircle &p_circle, const MotionStyle &m, Vector2 &r_point, double &r_angle, double &r_length) {
	const int n = 720;
	const Vector2 c = p_circle.centre;
	const double r = p_circle.radius;
	auto vertex = [&](int k) {
		const double a = Math::TAU * k / n;
		return Vector2((float)(c.x + r * Math::cos(a)), (float)(c.y + r * Math::sin(a)));
	};
	const double chord = 2.0 * r * Math::sin(Math::PI / n);
	r_length = chord * n;
	if (!(r_length > 0.0)) {
		r_point = vertex(0); // no length: the point it sits on, facing along +x
		r_angle = 0.0;
		return;
	}
	double d = Math::fmod(m.distance.px + m.distance.percent / 100.0 * r_length, r_length);
	if (d < 0.0) {
		d += r_length;
	}
	const int i = CLAMP((int)Math::floor(d / chord) + 1, 1, n);
	const double t = CLAMP((d - (i - 1) * chord) / chord, 0.0, 1.0);
	const Vector2 a = vertex(i - 1), b = vertex(i);
	r_point = a + (b - a) * (float)t;
	auto tangent = [&](int k) {
		const double ang = Math::TAU * k / n;
		return Vector2((float)-Math::sin(ang), (float)Math::cos(ang));
	};
	const Vector2 d0 = tangent(i - 1), d1 = tangent(i);
	const Vector2 dir = d0 + (d1 - d0) * (float)t;
	r_angle = Math::rad_to_deg(Math::atan2((double)dir.y, (double)dir.x));
}

struct MotionSample {
	Vector2 point; // layout coordinates
	double angle = 0.0; // degrees, clockwise from +x
	double length = 0.0; // what a percentage distance is of
	bool ok = false;
};

Rect2 motion_reference_box(const MotionStyle &m, const MotionBoxes &p_boxes) {
	switch (m.box) {
		case 1:
			return p_boxes.padding;
		case 2:
		case 3:
			return p_boxes.content;
		default:
			return p_boxes.border;
	}
}

MotionSample compute_motion(const ComputedStyle &p_style, const Rect2 &p_rect, const MotionBoxes &p_boxes_in) {
	const MotionStyle &m = p_style.motion();
	MotionSample out;
	if (motion_stats_on) {
		motion_stats.queries++;
	}
	MotionBoxes boxes = p_boxes_in;
	if (!boxes.valid) {
		boxes.border = boxes.padding = boxes.content = p_rect;
	}
	// Chrome 159 measures against a containing block of no size, sitting at its origin, when the element's border box is exactly at
	// the origin of its containing block's border box (to 1/64 px, the layout unit): a ray with no `at` and a normal offset-position
	// starts at that corner instead of at the centre, `closest-side` and the like are 0, percentages of a shape or a coord-box path are
	// of 0. Not so when the containing block is the initial one (probed with 66 scenarios: rayq_* in offset_path.json).
	if (boxes.valid && !boxes.initial_containing_block && Math::abs(p_rect.position.x - boxes.border.position.x) < 1.0f / 64.0f && Math::abs(p_rect.position.y - boxes.border.position.y) < 1.0f / 64.0f) {
		boxes.border = boxes.padding = boxes.content = Rect2(boxes.border.position, Vector2());
	}
	const Rect2 ref = motion_reference_box(m, boxes);
	const Vector2 own_size = p_rect.size;
	switch (m.path) {
		case MotionStyle::PATH_RAY: {
			Vector2 start = ref.position + ref.size / 2.0f;
			if (m.ray_has_at) {
				start = ref.position + Vector2(m.ray_at[0].resolve(ref.size.x), m.ray_at[1].resolve(ref.size.y));
			} else if (m.position_kind == MotionStyle::POSITION_AUTO) {
				start = p_rect.position;
			} else if (m.position_kind == MotionStyle::POSITION_VALUE) {
				start = ref.position + Vector2(m.position[0].resolve(ref.size.x), m.position[1].resolve(ref.size.y));
			}
			const double a = Math::deg_to_rad((double)m.ray_angle);
			const Vector2 dir((float)Math::sin(a), (float)-Math::cos(a));
			const float l = start.x - ref.position.x, r = ref.position.x + ref.size.x - start.x, t = start.y - ref.position.y, b = ref.position.y + ref.size.y - start.y;
			double len = 0.0;
			switch (m.ray_size) {
				case 1: // closest-corner
				case 3: { // farthest-corner
					const double dl = Math::sqrt((double)l * l + (double)t * t), dr = Math::sqrt((double)r * r + (double)t * t), dtl = Math::sqrt((double)l * l + (double)b * b), dbr = Math::sqrt((double)r * r + (double)b * b);
					len = m.ray_size == 1 ? MIN(MIN(dl, dr), MIN(dtl, dbr)) : MAX(MAX(dl, dr), MAX(dtl, dbr));
				} break;
				case 2:
					len = MAX(MAX(l, r), MAX(t, b));
					break;
				case 4: { // sides: where the ray leaves the box
					double tx = INFINITY, ty = INFINITY;
					if (dir.x > 1e-9f) {
						tx = r / dir.x;
					} else if (dir.x < -1e-9f) {
						tx = l / -dir.x;
					}
					if (dir.y > 1e-9f) {
						ty = b / dir.y;
					} else if (dir.y < -1e-9f) {
						ty = t / -dir.y;
					}
					len = MIN(tx, ty);
					if (Math::is_inf(len)) {
						len = 0.0;
					}
				} break;
				default:
					len = MIN(MIN(l, r), MIN(t, b));
					break;
			}
			len = MAX(len, 0.0);
			if (m.ray_contain) {
				// Chrome 159 takes half the element's longer side off the length, whatever the angle, the anchor, offset-rotate
				// or a transform (probed on boxes from 10x10 to 200x50 at five angles, with and without an anchor and a rotation).
				len = MAX(0.0, len - MAX(own_size.x, own_size.y) / 2.0);
			}
			out.length = len;
			const double d = m.distance.px + m.distance.percent / 100.0 * len;
			out.point = start + dir * (float)d;
			out.angle = (double)m.ray_angle - 90.0;
			out.ok = true;
			return out;
		}
		case MotionStyle::PATH_URL:
		case MotionStyle::PATH_SHAPE:
		case MotionStyle::PATH_BOX: {
			MotionSpec spec;
			if (m.path == MotionStyle::PATH_URL) {
				// A reference to another document (url(a.svg#p)) moves nothing, as in Chrome; a fragment of this one is measured
				// as a path() of that element's geometry, and one that names nothing is an empty path: a point at its origin.
				if (!m.url.begins_with("#")) {
					return out;
				}
				if (boxes.url_path.is_empty()) {
					out.point = p_rect.position;
					out.ok = true;
					return out;
				}
				spec.kind = MotionSpec::SPEC_PATH;
				spec.text = boxes.url_path;
				spec.nums.push(p_rect.position);
			} else if (m.path == MotionStyle::PATH_BOX) {
				spec.kind = MotionSpec::SPEC_ROUNDED_RECT;
				spec.nums.push(ref.position);
				spec.nums.push(ref.size);
				for (int i = 0; i < 8; i++) {
					spec.nums.push(0.0f);
				}
			} else {
				MotionCircle circle;
				const MotionShapeResult shape = motion_shape_spec(m, ref, p_rect, spec, circle);
				if (shape == SHAPE_NONE) {
					return out;
				}
				if (shape == SHAPE_CIRCLE) {
					motion_sample_circle(circle, m, out.point, out.angle, out.length);
					out.ok = true;
					return out;
				}
			}
			out.ok = motion_sample_spec(spec, m, out.point, out.angle, out.length);
			return out;
		}
		default:
			return out;
	}
}

} // namespace

void css_motion_cache_clear() {
	MutexLock lock(motion_cache_lock);
	for (MotionCacheEntry *e : motion_cache) {
		memdelete(e);
	}
	motion_cache.clear();
}

void css_motion_optimise_enable(bool p_enable) {
	motion_optimise_on = p_enable;
}

void css_motion_stats_enable(bool p_enable) {
	motion_stats_on = p_enable;
}

MotionPathStats css_motion_stats() {
	return motion_stats;
}

void css_motion_stats_reset() {
	motion_stats = MotionPathStats();
}

bool css_motion_point(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes &p_boxes, Vector2 &r_point, double &r_angle, double &r_length) {
	const MotionSample mo = compute_motion(p_style, p_border_rect, p_boxes);
	if (!mo.ok) {
		return false;
	}
	r_point = mo.point;
	r_angle = mo.angle;
	r_length = mo.length;
	return true;
}

String css_svg_path_canonical(const String &p_data) {
	MotionPathReader r(p_data);
	String out;
	Vector2 pos, start;
	char32_t cmd = 0;
	auto num = [](double v) { return css_format_number(v); };
	auto emit = [&](char32_t c, std::initializer_list<double> v) {
		out += (out.is_empty() ? String() : String(" ")) + String::chr(c);
		for (double x : v) {
			out += " " + num(x);
		}
	};
	bool started = false;
	while (r.more()) {
		r.skip();
		const char32_t c = r.s[r.i];
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
			cmd = c;
			r.i++;
		} else if (cmd == 0 || !r.peek_number()) {
			return String();
		} else if (cmd == 'M') {
			cmd = 'L';
		} else if (cmd == 'm') {
			cmd = 'l';
		}
		const bool rel = cmd >= 'a';
		const char32_t u = rel ? cmd - 32 : cmd;
		double v[7] = {};
		auto take = [&](int n) {
			for (int k = 0; k < n; k++) {
				if (!r.number(v[k])) {
					return false;
				}
			}
			return true;
		};
		const Vector2 base = rel ? pos : Vector2();
		if (u != 'M' && !started && u != 'Z') {
			return String();
		}
		switch (u) {
			case 'Z':
				if (!started) {
					return String();
				}
				emit('Z', {});
				pos = start;
				break;
			case 'M':
				if (!take(2)) {
					return String();
				}
				pos = base + Vector2((float)v[0], (float)v[1]);
				start = pos;
				started = true;
				emit('M', { pos.x, pos.y });
				break;
			case 'L':
				if (!take(2)) {
					return String();
				}
				pos = base + Vector2((float)v[0], (float)v[1]);
				emit('L', { pos.x, pos.y });
				break;
			case 'H':
				if (!take(1)) {
					return String();
				}
				pos.x = (float)(v[0] + (rel ? pos.x : 0.0));
				emit('H', { pos.x });
				break;
			case 'V':
				if (!take(1)) {
					return String();
				}
				pos.y = (float)(v[0] + (rel ? pos.y : 0.0));
				emit('V', { pos.y });
				break;
			case 'C': {
				if (!take(6)) {
					return String();
				}
				const Vector2 c1 = base + Vector2((float)v[0], (float)v[1]), c2 = base + Vector2((float)v[2], (float)v[3]);
				pos = base + Vector2((float)v[4], (float)v[5]);
				emit('C', { c1.x, c1.y, c2.x, c2.y, pos.x, pos.y });
			} break;
			case 'S':
			case 'Q': {
				if (!take(4)) {
					return String();
				}
				const Vector2 c1 = base + Vector2((float)v[0], (float)v[1]);
				pos = base + Vector2((float)v[2], (float)v[3]);
				emit(u, { c1.x, c1.y, pos.x, pos.y });
			} break;
			case 'T':
				if (!take(2)) {
					return String();
				}
				pos = base + Vector2((float)v[0], (float)v[1]);
				emit('T', { pos.x, pos.y });
				break;
			case 'A': {
				bool large = false, sweep = false;
				if (!r.number(v[0]) || !r.number(v[1]) || !r.number(v[2]) || !r.flag(large) || !r.flag(sweep) || !r.number(v[3]) || !r.number(v[4])) {
					return String();
				}
				pos = base + Vector2((float)v[3], (float)v[4]);
				emit('A', { v[0], v[1], v[2], large ? 1.0 : 0.0, sweep ? 1.0 : 0.0, pos.x, pos.y });
			} break;
			default:
				return String();
		}
	}
	return out;
}

bool css_svg_path_lerp(const String &p_a, const String &p_b, double p_t, String &r_out) {
	const String ca = css_svg_path_canonical(p_a), cb = css_svg_path_canonical(p_b);
	if (ca.is_empty() || cb.is_empty()) {
		return false;
	}
	const Vector<String> ta = ca.split(" ", false), tb = cb.split(" ", false);
	if (ta.size() != tb.size()) {
		return false;
	}
	String out;
	int arc_number = -1; // the position of the number inside the arc command it belongs to; flags are 3 and 4
	for (int i = 0; i < ta.size(); i++) {
		const bool letter_a = !ta[i].is_valid_float(), letter_b = !tb[i].is_valid_float();
		if (letter_a != letter_b || (letter_a && ta[i] != tb[i])) {
			return false;
		}
		String piece;
		if (letter_a) {
			arc_number = ta[i] == "A" ? 0 : -1;
			piece = ta[i];
		} else {
			const bool flag = arc_number == 3 || arc_number == 4;
			if (flag) {
				if (ta[i] != tb[i]) {
					return false;
				}
				piece = ta[i];
			} else {
				piece = css_format_number(ta[i].to_float() + (tb[i].to_float() - ta[i].to_float()) * p_t);
			}
			if (arc_number >= 0) {
				arc_number++;
			}
		}
		out += (i ? " " : "") + piece;
	}
	r_out = out;
	return true;
}

bool css_motion_matrix(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes &p_boxes, Matrix4 &r_matrix) {
	const MotionSample mo = compute_motion(p_style, p_border_rect, p_boxes);
	if (!mo.ok) {
		return false;
	}
	const MotionStyle &m = p_style.motion();
	const Vector2 size = p_border_rect.size;
	const Vector2 origin(p_style.transform3d().transform_origin[0].resolve(size.x), p_style.transform3d().transform_origin[1].resolve(size.y));
	Vector2 anchor = origin;
	if (!m.anchor_auto) {
		anchor = Vector2(m.anchor[0].resolve(size.x), m.anchor[1].resolve(size.y));
	}
	const double angle = (m.rotate_auto ? mo.angle : 0.0) + m.rotate_angle;
	const Vector2 local = mo.point - p_border_rect.position;
	r_matrix = Matrix4::translation(local.x - origin.x, local.y - origin.y, 0.0) * Matrix4::rotation(0, 0, 1, angle) * Matrix4::translation(origin.x - anchor.x, origin.y - anchor.y, 0.0);
	return true;
}

} // namespace HtmlUI
