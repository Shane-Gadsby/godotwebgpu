/**************************************************************************/
/*  projection_layer.cpp                                                  */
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

#include "filter_effects.h"

namespace HtmlUI {

ProjectedQuad html_ui_project_quad(const Matrix4 &p_matrix, const Rect2 &p_rect, const Vector<Vector3> *p_piece) {
	ProjectedQuad out;
	double h[9] = {};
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
		double edge; // 1: the edge to the next vertex is the plane's own (fades in the shader), 0: a cut
	};
	H3 poly[16];
	int n = 0;
	auto project = [&](const Vector2 &p_c, double p_edge) {
		return H3{ h[0] * p_c.x + h[1] * p_c.y + h[2], h[3] * p_c.x + h[4] * p_c.y + h[5], h[6] * p_c.x + h[7] * p_c.y + h[8], p_edge };
	};
	if (p_piece && p_piece->size() >= 3) {
		for (int k = 0; k < p_piece->size() && n < 15; k++) {
			poly[n++] = project(Vector2((*p_piece)[k].x, (*p_piece)[k].y), (*p_piece)[k].z);
		}
	} else {
		const Vector2 corner[4] = { p_rect.position, p_rect.position + Vector2(p_rect.size.x, 0), p_rect.position + p_rect.size, p_rect.position + Vector2(0, p_rect.size.y) };
		for (int k = 0; k < 4; k++) {
			poly[n++] = project(corner[k], 1.0);
		}
	}
	// Clip against w >= W_MIN: what is nearer to the viewer's eye than this is behind it or stretched past meaning.
	const double W_MIN = 0.02;
	H3 clipped[16];
	int m = 0;
	for (int k = 0; k < n; k++) {
		const H3 &p = poly[k];
		const H3 &q = poly[(k + 1) % n];
		const bool pin = p.w >= W_MIN, qin = q.w >= W_MIN;
		if (pin && m < 15) {
			clipped[m++] = p;
		}
		if (pin != qin && m < 15) {
			const double t = (W_MIN - p.w) / (q.w - p.w);
			// Leaving: the edge that follows is the clip's, which is drawn like the plane's own. Entering: the rest of the edge is p's.
			clipped[m++] = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, W_MIN, pin ? 1.0 : p.edge };
		}
	}
	if (m < 3) {
		return out;
	}
	Vector2 pts[16];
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
	// Grow the polygon by one pixel along the plane's own edges: the shader fades the picture's edge over the pixel inside it, so the
	// pixels around the true edge need to be drawn for the edge to be anti-aliased like the page's. A cut edge is not grown.
	Vector<Vector2> grown;
	for (int k = 0; k < m; k++) {
		const Vector2 prev = pts[(k + m - 1) % m], cur = pts[k], next = pts[(k + 1) % m];
		const real_t g1 = (real_t)clipped[(k + m - 1) % m].edge, g2 = (real_t)clipped[k].edge;
		Vector2 e1 = cur - prev, e2 = next - cur;
		if (e1.length_squared() < 1e-12f || e2.length_squared() < 1e-12f) {
			grown.push_back(cur);
			continue;
		}
		e1 = e1.normalized();
		e2 = e2.normalized();
		const Vector2 n1 = sign > 0 ? Vector2(e1.y, -e1.x) : Vector2(-e1.y, e1.x);
		const Vector2 n2 = sign > 0 ? Vector2(e2.y, -e2.x) : Vector2(-e2.y, e2.x);
		Vector2 miter;
		const real_t miter_det = n1.x * n2.y - n1.y * n2.x;
		if (g1 == g2) {
			miter = (n1 + n2) / MAX(1.0f + n1.dot(n2), 0.25f) * g1;
		} else if (Math::abs(miter_det) > 0.2f) {
			// n1 . o = g1 and n2 . o = g2.
			miter = Vector2(g1 * n2.y - g2 * n1.y, g2 * n1.x - g1 * n2.x) / miter_det;
		} else {
			miter = g1 > g2 ? n1 * g1 : n2 * g2;
		}
		if (miter.length() > 3.0f) {
			miter = miter.normalized() * 3.0f;
		}
		grown.push_back(cur + miter);
	}
	out.points = grown;
	out.visible = true;
	return out;
}

static const char *PROJECTION_SHADER = R"(
shader_type canvas_item;
render_mode unshaded@RENDER_MODE@;

uniform sampler2D picture : filter_linear, repeat_disable;
uniform vec3 inv0;
uniform vec3 inv1;
uniform vec3 inv2;
uniform vec4 tex_rect = vec4(0.0, 0.0, 1.0, 1.0); // the plane coordinates the texture covers: x, y, width, height
@BLEND_UNIFORMS@
varying vec2 v_pos;

@BLEND_FUNCTIONS@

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
	// How many of the picture's pixels one screen pixel spans. Up to four, one bilinear tap is what Chrome draws a plane with, and what keeps
	// text on a card turned away sharp: averaging a footprint of two blurs every stem.
	float foot = max(length(dx * ts), length(dy * ts));
	vec4 c;
	if (foot <= 4.0) {
		c = textureLod(picture, uv, 0.0);
	} else {
		// Seen under a quarter of its size (a card almost edge on): the footprint of the pixel is averaged, not one point of it.
		int n = 3;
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
@FINISH@
}
)";

static const char *PROJECTION_FINISH_NORMAL = R"(
	if (c.a > 0.0) {
		c.rgb /= c.a;
	}
	COLOR *= vec4(c.rgb, c.a * cov);
)";

// mix-blend-mode on the plane: the picture (premultiplied, faded by the item's alpha) over the copy of the target made just before,
// with the blend function where both have colour, written over the target as the blend shader does it.
static const char *PROJECTION_FINISH_BLEND = R"(
	vec4 src = c * cov * COLOR.a; // premultiplied
	vec4 b = textureLod(screen_texture, SCREEN_UV, 0.0); // premultiplied
	if (blend_mode == 16) { // plus-lighter
		COLOR = min(src + b, vec4(1.0));
	} else {
		float sa = src.a;
		float ba = b.a;
		vec3 cs = sa > 0.0 ? src.rgb / sa : vec3(0.0);
		vec3 cb = ba > 0.0 ? b.rgb / ba : vec3(0.0);
		vec3 mixed = blend_mode == 0 ? cs : blend(blend_mode, cb, cs);
		COLOR = vec4(src.rgb * (1.0 - ba) + b.rgb * (1.0 - sa) + sa * ba * mixed, sa + ba - sa * ba);
	}
)";

String html_ui_projection_shader_code(bool p_blend) {
	String code = PROJECTION_SHADER;
	code = code.replace("@RENDER_MODE@", p_blend ? ", blend_disabled" : "");
	code = code.replace("@BLEND_UNIFORMS@", p_blend ? "uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;\nuniform int blend_mode = 0;" : "");
	code = code.replace("@BLEND_FUNCTIONS@", p_blend ? html_ui_blend_functions_code() : String());
	code = code.replace("@FINISH@", p_blend ? PROJECTION_FINISH_BLEND : PROJECTION_FINISH_NORMAL);
	return code;
}

} // namespace HtmlUI
