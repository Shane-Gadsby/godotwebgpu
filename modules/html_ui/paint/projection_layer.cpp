/**************************************************************************/
/*  projection_layer.cpp                                                    */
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

#include "projection_layer.h"

namespace HtmlUI {

ProjectedQuad html_ui_project_quad(const Matrix4 &p_matrix, const Rect2 &p_rect) {
	ProjectedQuad out;
	double h[9];
	p_matrix.plane_homography(h);
	const double a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7], i = h[8];
	const double det = a * (e * i - f * hh) - b * (d * i - f * g) + c * (d * hh - e * g);
	if (Math::abs(det) < 1e-12) {
		return out; // edge on
	}
	const double inv[9] = {
		(e * i - f * hh) / det, (c * hh - b * i) / det, (b * f - c * e) / det,
		(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
		(d * hh - e * g) / det, (b * g - a * hh) / det, (a * e - b * d) / det
	};
	for (int k = 0; k < 9; k++) {
		out.inverse[k] = inv[k];
	}

	struct H3 {
		double x, y, w;
	};
	const Vector2 corner[4] = { p_rect.position, p_rect.position + Vector2(p_rect.size.x, 0), p_rect.position + p_rect.size, p_rect.position + Vector2(0, p_rect.size.y) };
	H3 poly[8];
	int n = 0;
	for (int k = 0; k < 4; k++) {
		poly[n++] = { h[0] * corner[k].x + h[1] * corner[k].y + h[2], h[3] * corner[k].x + h[4] * corner[k].y + h[5], h[6] * corner[k].x + h[7] * corner[k].y + h[8] };
	}
	// Clip against w >= W_MIN: what is nearer to the viewer's eye than this is behind it or stretched past meaning.
	const double W_MIN = 0.02;
	H3 clipped[8];
	int m = 0;
	for (int k = 0; k < n; k++) {
		const H3 &p = poly[k];
		const H3 &q = poly[(k + 1) % n];
		const bool pin = p.w >= W_MIN, qin = q.w >= W_MIN;
		if (pin) {
			clipped[m++] = p;
		}
		if (pin != qin && m < 8) {
			const double t = (W_MIN - p.w) / (q.w - p.w);
			clipped[m++] = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, W_MIN };
		}
	}
	if (m < 3) {
		return out;
	}
	Vector2 pts[8];
	for (int k = 0; k < m; k++) {
		pts[k] = Vector2((real_t)(clipped[k].x / clipped[k].w), (real_t)(clipped[k].y / clipped[k].w));
	}
	double area = 0.0;
	for (int k = 0; k < m; k++) {
		const Vector2 &p = pts[k], &q = pts[(k + 1) % m];
		area += (double)p.x * q.y - (double)q.x * p.y;
	}
	if (Math::abs(area) < 0.02) {
		return out; // under a hundredth of a pixel: a plane seen edge on
	}
	const double sign = area > 0.0 ? 1.0 : -1.0;
	// Grow the polygon by one pixel: the shader fades the picture's edge over the pixel inside it, so the pixels around the true edge
	// need to be drawn for the edge to be anti-aliased like the page's.
	const real_t grow = 1.0f;
	Vector<Vector2> grown;
	for (int k = 0; k < m; k++) {
		const Vector2 prev = pts[(k + m - 1) % m], cur = pts[k], next = pts[(k + 1) % m];
		Vector2 e1 = cur - prev, e2 = next - cur;
		if (e1.length_squared() < 1e-12f || e2.length_squared() < 1e-12f) {
			grown.push_back(cur);
			continue;
		}
		e1 = e1.normalized();
		e2 = e2.normalized();
		const Vector2 n1 = sign > 0 ? Vector2(e1.y, -e1.x) : Vector2(-e1.y, e1.x);
		const Vector2 n2 = sign > 0 ? Vector2(e2.y, -e2.x) : Vector2(-e2.y, e2.x);
		Vector2 miter = (n1 + n2) / MAX(1.0f + n1.dot(n2), 0.25f);
		if (miter.length() > 3.0f) {
			miter = miter.normalized() * 3.0f;
		}
		grown.push_back(cur + miter * grow);
	}
	out.points = grown;
	out.visible = true;
	return out;
}

static const char *PROJECTION_SHADER = R"(
shader_type canvas_item;
render_mode unshaded;

uniform sampler2D picture : filter_linear, repeat_disable;
uniform vec3 inv0;
uniform vec3 inv1;
uniform vec3 inv2;
uniform vec4 tex_rect = vec4(0.0, 0.0, 1.0, 1.0); // the plane coordinates the texture covers: x, y, width, height
varying vec2 v_pos;

void vertex() {
	v_pos = VERTEX;
}

void fragment() {
	vec3 p = vec3(v_pos, 1.0);
	vec3 q = vec3(dot(inv0, p), dot(inv1, p), dot(inv2, p));
	if (abs(q.z) < 1e-9) {
		discard;
	}
	vec2 uv = (q.xy / q.z - tex_rect.xy) / tex_rect.zw;
	vec2 dx = dFdx(uv);
	vec2 dy = dFdy(uv);
	vec2 ts = vec2(textureSize(picture, 0));
	float foot = max(length(dx * ts), length(dy * ts));
	vec4 c;
	if (foot <= 1.25) {
		c = textureLod(picture, uv, 0.0);
	} else {
		// Seen smaller than its pixels (a card turning away): the footprint of the pixel is averaged, not one point of it.
		int n = foot > 2.5 ? 3 : 2;
		c = vec4(0.0);
		for (int i = 0; i < n; i++) {
			for (int j = 0; j < n; j++) {
				vec2 o = (vec2(float(i), float(j)) + 0.5) / float(n) - 0.5;
				c += textureLod(picture, uv + dx * o.x + dy * o.y, 0.0);
			}
		}
		c /= float(n * n);
	}
	// Coverage of the picture's edge, a pixel wide: the quad was grown to leave room for it.
	vec2 w = max(abs(dx) + abs(dy), vec2(1e-6));
	vec2 cov2 = clamp(uv / w + 0.5, 0.0, 1.0) * clamp((vec2(1.0) - uv) / w + 0.5, 0.0, 1.0);
	float cov = cov2.x * cov2.y;
	if (c.a > 0.0) {
		c.rgb /= c.a;
	}
	COLOR *= vec4(c.rgb, c.a * cov);
}
)";

String html_ui_projection_shader_code() {
	return String(PROJECTION_SHADER);
}

} // namespace HtmlUI
